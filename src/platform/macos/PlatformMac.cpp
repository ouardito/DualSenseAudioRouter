#include "Platform.h"

#include <AudioToolbox/AudioToolbox.h>
#include <AudioUnit/AudioUnit.h>
#include <CoreAudio/CoreAudio.h>
#include <CoreFoundation/CoreFoundation.h>
#include <IOKit/hid/IOHIDKeys.h>
#include <IOKit/hid/IOHIDManager.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <iostream>
#include <mutex>
#include <stdexcept>
#include <string>
#include <vector>

namespace
{
constexpr int SonyVid = 0x054C;
constexpr int DualSensePid = 0x0CE6;
constexpr UInt32 SpeakerChannel = 1;

struct MacAudioDevice
{
    AudioDeviceID id = kAudioObjectUnknown;
    std::string name;
    UInt32 channels = 0;
    Float64 sampleRate = 0.0;
};

std::string CFStringToUtf8(CFStringRef value)
{
    if (!value)
    {
        return {};
    }

    const CFIndex length = CFStringGetLength(value);
    const CFIndex maxSize = CFStringGetMaximumSizeForEncoding(length, kCFStringEncodingUTF8) + 1;
    std::vector<char> buffer(static_cast<size_t>(maxSize));

    if (!CFStringGetCString(value, buffer.data(), maxSize, kCFStringEncodingUTF8))
    {
        return {};
    }

    return buffer.data();
}

std::string DeviceName(AudioDeviceID device)
{
    AudioObjectPropertyAddress address{kAudioObjectPropertyName, kAudioObjectPropertyScopeGlobal, kAudioObjectPropertyElementMain};
    CFStringRef name = nullptr;
    UInt32 size = sizeof(name);

    if (AudioObjectGetPropertyData(device, &address, 0, nullptr, &size, &name) != noErr)
    {
        return {};
    }

    const std::string result = CFStringToUtf8(name);

    if (name)
    {
        CFRelease(name);
    }

    return result;
}

UInt32 DeviceChannels(AudioDeviceID device)
{
    AudioObjectPropertyAddress address{kAudioDevicePropertyStreamConfiguration, kAudioDevicePropertyScopeOutput, kAudioObjectPropertyElementMain};
    UInt32 size = 0;

    if (AudioObjectGetPropertyDataSize(device, &address, 0, nullptr, &size) != noErr || size == 0)
    {
        return 0;
    }

    std::vector<unsigned char> storage(size);
    auto list = reinterpret_cast<AudioBufferList*>(storage.data());

    if (AudioObjectGetPropertyData(device, &address, 0, nullptr, &size, list) != noErr)
    {
        return 0;
    }

    UInt32 channels = 0;

    for (UInt32 i = 0; i < list->mNumberBuffers; ++i)
    {
        channels += list->mBuffers[i].mNumberChannels;
    }

    return channels;
}

Float64 DeviceSampleRate(AudioDeviceID device)
{
    AudioObjectPropertyAddress address{kAudioDevicePropertyNominalSampleRate, kAudioObjectPropertyScopeGlobal, kAudioObjectPropertyElementMain};
    Float64 rate = 0.0;
    UInt32 size = sizeof(rate);
    AudioObjectGetPropertyData(device, &address, 0, nullptr, &size, &rate);
    return rate;
}

MacAudioDevice MakeDevice(AudioDeviceID id)
{
    return {id, DeviceName(id), DeviceChannels(id), DeviceSampleRate(id)};
}

MacAudioDevice DefaultOutput()
{
    AudioObjectPropertyAddress address{kAudioHardwarePropertyDefaultOutputDevice, kAudioObjectPropertyScopeGlobal, kAudioObjectPropertyElementMain};
    AudioDeviceID id = kAudioObjectUnknown;
    UInt32 size = sizeof(id);

    if (AudioObjectGetPropertyData(kAudioObjectSystemObject, &address, 0, nullptr, &size, &id) != noErr || id == kAudioObjectUnknown)
    {
        throw std::runtime_error("Could not get the default macOS output device.");
    }

    return MakeDevice(id);
}

MacAudioDevice FindDualSenseAudio()
{
    AudioObjectPropertyAddress address{kAudioHardwarePropertyDevices, kAudioObjectPropertyScopeGlobal, kAudioObjectPropertyElementMain};
    UInt32 size = 0;

    if (AudioObjectGetPropertyDataSize(kAudioObjectSystemObject, &address, 0, nullptr, &size) != noErr)
    {
        throw std::runtime_error("Could not enumerate macOS audio devices.");
    }

    std::vector<AudioDeviceID> ids(size / sizeof(AudioDeviceID));
    AudioObjectGetPropertyData(kAudioObjectSystemObject, &address, 0, nullptr, &size, ids.data());

    for (AudioDeviceID id : ids)
    {
        MacAudioDevice device = MakeDevice(id);
        std::string lower = device.name;
        std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });

        if (device.channels > 0 && (lower.find("dualsense") != std::string::npos || lower.find("wireless controller") != std::string::npos))
        {
            return device;
        }
    }

    throw std::runtime_error("DualSense macOS audio endpoint not found.");
}

int HidIntProperty(IOHIDDeviceRef device, CFStringRef key)
{
    CFTypeRef value = IOHIDDeviceGetProperty(device, key);

    if (!value || CFGetTypeID(value) != CFNumberGetTypeID())
    {
        return -1;
    }

    int result = -1;
    CFNumberGetValue(static_cast<CFNumberRef>(value), kCFNumberIntType, &result);
    return result;
}

class MacAudioStream
{
public:
    ~MacAudioStream()
    {
        Shutdown();
    }

    bool Initialize(const MacAudioDevice& device, const AudioClip& clip, bool speakerOnly, UInt32 targetChannel, bool loop)
    {
        Shutdown();

        if (device.channels == 0)
        {
            return false;
        }

        if (speakerOnly && targetChannel >= device.channels)
        {
            return false;
        }

        clip_ = clip;
        deviceChannels_ = device.channels;
        speakerOnly_ = speakerOnly;
        targetChannel_ = targetChannel;
        deviceSampleRate_ = device.sampleRate > 0.0 ? device.sampleRate : 48000.0;
        loop_ = loop;

        AudioComponentDescription description{};
        description.componentType = kAudioUnitType_Output;
        description.componentSubType = kAudioUnitSubType_HALOutput;
        description.componentManufacturer = kAudioUnitManufacturer_Apple;

        AudioComponent component = AudioComponentFindNext(nullptr, &description);

        if (!component || AudioComponentInstanceNew(component, &audioUnit_) != noErr)
        {
            return false;
        }

        UInt32 enable = 1;

        if (AudioUnitSetProperty(audioUnit_, kAudioOutputUnitProperty_EnableIO, kAudioUnitScope_Output, 0, &enable, sizeof(enable)) != noErr)
        {
            Shutdown();
            return false;
        }

        AudioDeviceID id = device.id;

        if (AudioUnitSetProperty(audioUnit_, kAudioOutputUnitProperty_CurrentDevice, kAudioUnitScope_Global, 0, &id, sizeof(id)) != noErr)
        {
            Shutdown();
            return false;
        }

        AudioStreamBasicDescription format{};
        format.mSampleRate = deviceSampleRate_;
        format.mFormatID = kAudioFormatLinearPCM;
        format.mFormatFlags = kAudioFormatFlagIsFloat | kAudioFormatFlagIsPacked;
        format.mBytesPerPacket = static_cast<UInt32>(sizeof(float) * deviceChannels_);
        format.mFramesPerPacket = 1;
        format.mBytesPerFrame = static_cast<UInt32>(sizeof(float) * deviceChannels_);
        format.mChannelsPerFrame = deviceChannels_;
        format.mBitsPerChannel = 32;

        if (AudioUnitSetProperty(audioUnit_, kAudioUnitProperty_StreamFormat, kAudioUnitScope_Input, 0, &format, sizeof(format)) != noErr)
        {
            Shutdown();
            return false;
        }

        AURenderCallbackStruct callback{};
        callback.inputProc = &MacAudioStream::RenderCallback;
        callback.inputProcRefCon = this;

        if (AudioUnitSetProperty(audioUnit_, kAudioUnitProperty_SetRenderCallback, kAudioUnitScope_Input, 0, &callback, sizeof(callback)) != noErr)
        {
            Shutdown();
            return false;
        }

        if (AudioUnitInitialize(audioUnit_) != noErr || AudioOutputUnitStart(audioUnit_) != noErr)
        {
            Shutdown();
            return false;
        }

        return true;
    }

    void Play()
    {
        std::lock_guard<std::mutex> lock(mutex_);
        sourcePosition_ = 0.0;
        playing_.store(true);
    }

    void Stop()
    {
        playing_.store(false);
    }

    void SetVolume(float value)
    {
        volume_ = value;
    }

    void Shutdown()
    {
        Stop();

        if (audioUnit_)
        {
            AudioOutputUnitStop(audioUnit_);
            AudioUnitUninitialize(audioUnit_);
            AudioComponentInstanceDispose(audioUnit_);
            audioUnit_ = nullptr;
        }
    }

private:
    static OSStatus RenderCallback(void* refCon, AudioUnitRenderActionFlags*, const AudioTimeStamp*, UInt32, UInt32 frames, AudioBufferList* ioData)
    {
        return static_cast<MacAudioStream*>(refCon)->Render(frames, ioData);
    }

    OSStatus Render(UInt32 frames, AudioBufferList* ioData)
    {
        for (UInt32 i = 0; i < ioData->mNumberBuffers; ++i)
        {
            if (ioData->mBuffers[i].mData)
            {
                std::memset(ioData->mBuffers[i].mData, 0, ioData->mBuffers[i].mDataByteSize);
            }
        }

        if (!playing_.load() || clip_.Empty())
        {
            return noErr;
        }

        std::lock_guard<std::mutex> lock(mutex_);
        const double step = static_cast<double>(clip_.sampleRate) / deviceSampleRate_;
        const size_t sourceFrames = clip_.FrameCount();

        for (UInt32 frame = 0; frame < frames; ++frame)
        {
            if (sourcePosition_ >= static_cast<double>(sourceFrames))
            {
                if (loop_)
                {
                    sourcePosition_ = 0.0;
                }
                else
                {
                    playing_.store(false);
                    break;
                }
            }

            const size_t i0 = static_cast<size_t>(sourcePosition_);
            const size_t i1 = std::min(i0 + 1, sourceFrames - 1);
            const double frac = sourcePosition_ - static_cast<double>(i0);

            auto interpolatedSourceSample = [&](UInt32 sourceChannel)
            {
                const UInt32 safeSourceChannel = std::min<UInt32>(sourceChannel, clip_.channels - 1);
                const float a = clip_.samples[i0 * clip_.channels + safeSourceChannel];
                const float b = clip_.samples[i1 * clip_.channels + safeSourceChannel];
                return static_cast<float>(a + (b - a) * frac) * volume_;
            };

            UInt32 absoluteChannel = 0;

            for (UInt32 bufferIndex = 0; bufferIndex < ioData->mNumberBuffers; ++bufferIndex)
            {
                AudioBuffer& buffer = ioData->mBuffers[bufferIndex];
                auto* output = static_cast<float*>(buffer.mData);

                if (!output)
                {
                    absoluteChannel += buffer.mNumberChannels;
                    continue;
                }

                for (UInt32 localChannel = 0; localChannel < buffer.mNumberChannels; ++localChannel)
                {
                    const UInt32 destinationChannel = absoluteChannel + localChannel;

                    if (speakerOnly_)
                    {
                        if (destinationChannel == targetChannel_)
                        {
                            output[frame * buffer.mNumberChannels + localChannel] = interpolatedSourceSample(0);
                        }
                    }
                    else if (destinationChannel < 2)
                    {
                        const UInt32 sourceChannel = clip_.channels == 1 ? 0 : destinationChannel;
                        output[frame * buffer.mNumberChannels + localChannel] = interpolatedSourceSample(sourceChannel);
                    }
                }

                absoluteChannel += buffer.mNumberChannels;
            }

            sourcePosition_ += step;
        }

        return noErr;
    }

    AudioUnit audioUnit_ = nullptr;
    AudioClip clip_;
    UInt32 deviceChannels_ = 0;
    bool speakerOnly_ = false;
    UInt32 targetChannel_ = 0;
    double deviceSampleRate_ = 48000.0;
    double sourcePosition_ = 0.0;
    float volume_ = 1.0f;
    bool loop_ = false;
    std::atomic<bool> playing_{false};
    std::mutex mutex_;
};
}

struct DualSenseController::Impl
{
    IOHIDManagerRef manager = nullptr;
    IOHIDDeviceRef device = nullptr;
};

DualSenseController::DualSenseController() : impl_(std::make_unique<Impl>())
{
}

DualSenseController::~DualSenseController()
{
    Close();
}

bool DualSenseController::Open()
{
    Close();

    impl_->manager = IOHIDManagerCreate(kCFAllocatorDefault, kIOHIDManagerOptionNone);

    if (!impl_->manager)
    {
        return false;
    }

    IOHIDManagerSetDeviceMatching(impl_->manager, nullptr);

    if (IOHIDManagerOpen(impl_->manager, kIOHIDOptionsTypeNone) != kIOReturnSuccess)
    {
        Close();
        return false;
    }

    CFSetRef devices = IOHIDManagerCopyDevices(impl_->manager);

    if (!devices)
    {
        Close();
        return false;
    }

    std::vector<const void*> values(static_cast<size_t>(CFSetGetCount(devices)));
    CFSetGetValues(devices, values.data());

    for (const void* value : values)
    {
        auto candidate = reinterpret_cast<IOHIDDeviceRef>(const_cast<void*>(value));

        if (HidIntProperty(candidate, CFSTR(kIOHIDVendorIDKey)) != SonyVid || HidIntProperty(candidate, CFSTR(kIOHIDProductIDKey)) != DualSensePid)
        {
            continue;
        }

        if (!IOHIDDeviceConformsTo(candidate, 0x01, 0x05))
        {
            continue;
        }

        if (IOHIDDeviceOpen(candidate, kIOHIDOptionsTypeNone) != kIOReturnSuccess)
        {
            continue;
        }

        impl_->device = candidate;
        CFRetain(impl_->device);
        CFRelease(devices);
        return true;
    }

    CFRelease(devices);
    Close();
    return false;
}

bool DualSenseController::EnableInternalSpeaker(unsigned char volume)
{
    if (!impl_->device)
    {
        return false;
    }

    std::vector<uint8_t> report(63, 0);
    report[0] = 0x02;
    report[1] = 0xA0;
    report[6] = volume;
    report[8] = 0x30;

    return IOHIDDeviceSetReport(impl_->device, kIOHIDReportTypeOutput, 0x02, report.data(), static_cast<CFIndex>(report.size())) == kIOReturnSuccess;
}

void DualSenseController::Close()
{
    if (!impl_)
    {
        return;
    }

    if (impl_->device)
    {
        IOHIDDeviceClose(impl_->device, kIOHIDOptionsTypeNone);
        CFRelease(impl_->device);
        impl_->device = nullptr;
    }

    if (impl_->manager)
    {
        IOHIDManagerClose(impl_->manager, kIOHIDOptionsTypeNone);
        CFRelease(impl_->manager);
        impl_->manager = nullptr;
    }
}

struct PlatformAudio::Impl
{
    MacAudioStream music;
    MacAudioStream dispatch;
    MacAudioDevice musicDevice;
    MacAudioDevice dualSenseDevice;
};

PlatformAudio::PlatformAudio() : impl_(std::make_unique<Impl>())
{
}

PlatformAudio::~PlatformAudio()
{
    Shutdown();
}

bool PlatformAudio::Initialize(const AudioClip& music, const AudioClip& dispatch)
{
    try
    {
        impl_->musicDevice = DefaultOutput();
        impl_->dualSenseDevice = FindDualSenseAudio();

        if (!impl_->music.Initialize(impl_->musicDevice, music, false, 0, true))
        {
            throw std::runtime_error("Could not initialize macOS music output.");
        }

        if (!impl_->dispatch.Initialize(impl_->dualSenseDevice, dispatch, true, SpeakerChannel, false))
        {
            throw std::runtime_error("Could not initialize macOS DualSense output.");
        }

        return true;
    }
    catch (const std::exception& e)
    {
        std::cerr << "macOS audio initialization failed: " << e.what() << "\n";
        Shutdown();
        return false;
    }
}

void PlatformAudio::PlayMusic()
{
    impl_->music.Play();
}

void PlatformAudio::StopMusic()
{
    impl_->music.Stop();
}

void PlatformAudio::PlayDispatch()
{
    impl_->dispatch.Play();
}

void PlatformAudio::SetMusicVolume(float volume)
{
    impl_->music.SetVolume(volume);
}

void PlatformAudio::SetDispatchVolume(float volume)
{
    impl_->dispatch.SetVolume(volume);
}

void PlatformAudio::Shutdown()
{
    if (impl_)
    {
        impl_->dispatch.Shutdown();
        impl_->music.Shutdown();
    }
}

std::string PlatformAudio::MusicOutputName() const
{
    return impl_->musicDevice.name;
}

std::string PlatformAudio::DualSenseOutputName() const
{
    return impl_->dualSenseDevice.name;
}

unsigned int PlatformAudio::DualSenseChannelCount() const
{
    return impl_->dualSenseDevice.channels;
}

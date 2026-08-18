#define NOMINMAX

#include "Platform.h"

#include <windows.h>
#include <mmdeviceapi.h>
#include <functiondiscoverykeys_devpkey.h>
#include <setupapi.h>
#include <hidsdi.h>
#include <hidpi.h>
#include <xaudio2.h>

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>
#include <cwctype>

namespace
{
constexpr USHORT SonyVid = 0x054C;
constexpr USHORT DualSensePid = 0x0CE6;
constexpr UINT32 SpeakerChannel = 1;

struct WinAudioDevice
{
    std::wstring id;
    std::wstring name;
};

std::string Narrow(const std::wstring& value)
{
    if (value.empty())
    {
        return {};
    }

    const int size = WideCharToMultiByte(CP_UTF8, 0, value.c_str(), static_cast<int>(value.size()), nullptr, 0, nullptr, nullptr);

    if (size <= 0)
    {
        return {};
    }

    std::string result(static_cast<size_t>(size), '\0');
    WideCharToMultiByte(CP_UTF8, 0, value.c_str(), static_cast<int>(value.size()), result.data(), size, nullptr, nullptr);
    return result;
}

std::wstring ToLower(std::wstring value)
{
    std::transform(value.begin(), value.end(), value.begin(), [](wchar_t c) { return static_cast<wchar_t>(std::towlower(c)); });
    return value;
}

std::vector<WinAudioDevice> EnumerateRenderDevices()
{
    IMMDeviceEnumerator* enumerator = nullptr;
    HRESULT hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, __uuidof(IMMDeviceEnumerator), reinterpret_cast<void**>(&enumerator));

    if (FAILED(hr))
    {
        throw std::runtime_error("Could not create MMDeviceEnumerator.");
    }

    IMMDeviceCollection* collection = nullptr;
    hr = enumerator->EnumAudioEndpoints(eRender, DEVICE_STATE_ACTIVE, &collection);

    if (FAILED(hr))
    {
        enumerator->Release();
        throw std::runtime_error("Could not enumerate Windows playback devices.");
    }

    UINT count = 0;
    collection->GetCount(&count);
    std::vector<WinAudioDevice> result;

    for (UINT i = 0; i < count; ++i)
    {
        IMMDevice* device = nullptr;

        if (FAILED(collection->Item(i, &device)))
        {
            continue;
        }

        LPWSTR id = nullptr;
        IPropertyStore* store = nullptr;

        if (SUCCEEDED(device->GetId(&id)) && SUCCEEDED(device->OpenPropertyStore(STGM_READ, &store)))
        {
            PROPVARIANT value;
            PropVariantInit(&value);

            if (SUCCEEDED(store->GetValue(PKEY_Device_FriendlyName, &value)) && value.vt == VT_LPWSTR && value.pwszVal)
            {
                result.push_back({id, value.pwszVal});
            }

            PropVariantClear(&value);
        }

        if (store)
        {
            store->Release();
        }

        if (id)
        {
            CoTaskMemFree(id);
        }

        device->Release();
    }

    collection->Release();
    enumerator->Release();
    return result;
}

WinAudioDevice GetDefaultRenderDevice()
{
    IMMDeviceEnumerator* enumerator = nullptr;

    if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, __uuidof(IMMDeviceEnumerator), reinterpret_cast<void**>(&enumerator))))
    {
        throw std::runtime_error("Could not create MMDeviceEnumerator.");
    }

    IMMDevice* device = nullptr;

    if (FAILED(enumerator->GetDefaultAudioEndpoint(eRender, eConsole, &device)))
    {
        enumerator->Release();
        throw std::runtime_error("Could not get default Windows playback device.");
    }

    LPWSTR id = nullptr;
    IPropertyStore* store = nullptr;
    WinAudioDevice result;

    if (SUCCEEDED(device->GetId(&id)))
    {
        result.id = id;
    }

    if (SUCCEEDED(device->OpenPropertyStore(STGM_READ, &store)))
    {
        PROPVARIANT value;
        PropVariantInit(&value);

        if (SUCCEEDED(store->GetValue(PKEY_Device_FriendlyName, &value)) && value.vt == VT_LPWSTR && value.pwszVal)
        {
            result.name = value.pwszVal;
        }

        PropVariantClear(&value);
        store->Release();
    }

    if (id)
    {
        CoTaskMemFree(id);
    }

    device->Release();
    enumerator->Release();
    return result;
}

WinAudioDevice FindDualSenseAudio()
{
    for (const WinAudioDevice& device : EnumerateRenderDevices())
    {
        const std::wstring name = ToLower(device.name);

        if (name.find(L"dualsense") != std::wstring::npos || name.find(L"wireless controller") != std::wstring::npos)
        {
            return device;
        }
    }

    throw std::runtime_error("DualSense Windows audio endpoint not found.");
}

std::vector<int16_t> FloatToPcm16(const AudioClip& clip)
{
    std::vector<int16_t> result(clip.samples.size());

    for (size_t i = 0; i < clip.samples.size(); ++i)
    {
        const float value = std::clamp(clip.samples[i], -1.0f, 1.0f);
        result[i] = static_cast<int16_t>(value * 32767.0f);
    }

    return result;
}

WAVEFORMATEX MakeWaveFormat(const AudioClip& clip)
{
    WAVEFORMATEX format{};
    format.wFormatTag = WAVE_FORMAT_PCM;
    format.nChannels = clip.channels;
    format.nSamplesPerSec = clip.sampleRate;
    format.wBitsPerSample = 16;
    format.nBlockAlign = static_cast<WORD>(format.nChannels * format.wBitsPerSample / 8);
    format.nAvgBytesPerSec = format.nSamplesPerSec * format.nBlockAlign;
    return format;
}

class XAudioStream
{
public:
    ~XAudioStream()
    {
        Shutdown();
    }

    void Initialize(const WinAudioDevice& device, const AudioClip& clip, bool loop, bool dispatch)
    {
        Shutdown();

        data_ = FloatToPcm16(clip);
        format_ = MakeWaveFormat(clip);
        loop_ = loop;

        if (FAILED(XAudio2Create(&engine_, 0, XAUDIO2_DEFAULT_PROCESSOR)))
        {
            throw std::runtime_error("XAudio2Create failed.");
        }

        if (FAILED(engine_->CreateMasteringVoice(&master_, XAUDIO2_DEFAULT_CHANNELS, XAUDIO2_DEFAULT_SAMPLERATE, 0, device.id.c_str(), nullptr, dispatch ? AudioCategory_GameEffects : AudioCategory_GameMedia)))
        {
            throw std::runtime_error("CreateMasteringVoice failed.");
        }

        XAUDIO2_VOICE_DETAILS details{};
        master_->GetVoiceDetails(&details);
        destinationChannels_ = details.InputChannels;

        if (dispatch && destinationChannels_ <= SpeakerChannel)
        {
            throw std::runtime_error("DualSense output does not expose destination channel 1.");
        }

        if (FAILED(engine_->CreateSourceVoice(&source_, &format_)))
        {
            throw std::runtime_error("CreateSourceVoice failed.");
        }

        ZeroMemory(&buffer_, sizeof(buffer_));
        buffer_.AudioBytes = static_cast<UINT32>(data_.size() * sizeof(int16_t));
        buffer_.pAudioData = reinterpret_cast<const BYTE*>(data_.data());
        buffer_.Flags = XAUDIO2_END_OF_STREAM;
        buffer_.LoopCount = loop ? XAUDIO2_LOOP_INFINITE : 0;

        if (dispatch)
        {
            std::vector<float> matrix(static_cast<size_t>(clip.channels) * destinationChannels_, 0.0f);
            matrix[SpeakerChannel] = 1.0f;

            if (FAILED(source_->SetOutputMatrix(master_, clip.channels, destinationChannels_, matrix.data())))
            {
                throw std::runtime_error("Could not route dispatch to DualSense speaker channel.");
            }
        }
    }

    void Play()
    {
        if (!source_)
        {
            return;
        }

        if (!loop_)
        {
            source_->Stop(0);
            source_->FlushSourceBuffers();
        }

        XAUDIO2_VOICE_STATE state{};
        source_->GetState(&state, XAUDIO2_VOICE_NOSAMPLESPLAYED);

        if (state.BuffersQueued == 0)
        {
            source_->SubmitSourceBuffer(&buffer_);
        }

        source_->Start(0);
    }

    void Stop()
    {
        if (source_)
        {
            source_->Stop(0);
        }
    }

    void SetVolume(float volume)
    {
        if (source_)
        {
            source_->SetVolume(volume);
        }
    }

    UINT32 Channels() const
    {
        return destinationChannels_;
    }

    void Shutdown()
    {
        if (source_)
        {
            source_->Stop(0);
            source_->DestroyVoice();
            source_ = nullptr;
        }

        if (master_)
        {
            master_->DestroyVoice();
            master_ = nullptr;
        }

        if (engine_)
        {
            engine_->Release();
            engine_ = nullptr;
        }

        data_.clear();
        destinationChannels_ = 0;
    }

private:
    IXAudio2* engine_ = nullptr;
    IXAudio2MasteringVoice* master_ = nullptr;
    IXAudio2SourceVoice* source_ = nullptr;
    WAVEFORMATEX format_{};
    XAUDIO2_BUFFER buffer_{};
    std::vector<int16_t> data_;
    UINT32 destinationChannels_ = 0;
    bool loop_ = false;
};
}

struct DualSenseController::Impl
{
    HANDLE handle = INVALID_HANDLE_VALUE;
    bool comInitialized = false;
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

    const HRESULT comResult = CoInitializeEx(nullptr, COINIT_MULTITHREADED);

    if (SUCCEEDED(comResult))
    {
        impl_->comInitialized = true;
    }
    else if (comResult != RPC_E_CHANGED_MODE)
    {
        return false;
    }

    GUID hidGuid{};
    HidD_GetHidGuid(&hidGuid);

    HDEVINFO deviceInfo = SetupDiGetClassDevsW(&hidGuid, nullptr, nullptr, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);

    if (deviceInfo == INVALID_HANDLE_VALUE)
    {
        return false;
    }

    SP_DEVICE_INTERFACE_DATA interfaceData{};
    interfaceData.cbSize = sizeof(interfaceData);

    for (DWORD index = 0;; ++index)
    {
        if (!SetupDiEnumDeviceInterfaces(deviceInfo, nullptr, &hidGuid, index, &interfaceData))
        {
            break;
        }

        DWORD requiredSize = 0;
        SetupDiGetDeviceInterfaceDetailW(deviceInfo, &interfaceData, nullptr, 0, &requiredSize, nullptr);

        if (requiredSize == 0)
        {
            continue;
        }

        std::vector<BYTE> detailBuffer(requiredSize);
        auto detail = reinterpret_cast<PSP_DEVICE_INTERFACE_DETAIL_DATA_W>(detailBuffer.data());
        detail->cbSize = sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W);

        if (!SetupDiGetDeviceInterfaceDetailW(deviceInfo, &interfaceData, detail, requiredSize, nullptr, nullptr))
        {
            continue;
        }

        HANDLE handle = CreateFileW(detail->DevicePath, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);

        if (handle == INVALID_HANDLE_VALUE)
        {
            continue;
        }

        HIDD_ATTRIBUTES attributes{};
        attributes.Size = sizeof(attributes);

        if (!HidD_GetAttributes(handle, &attributes) || attributes.VendorID != SonyVid || attributes.ProductID != DualSensePid)
        {
            CloseHandle(handle);
            continue;
        }

        PHIDP_PREPARSED_DATA preparsed = nullptr;

        if (!HidD_GetPreparsedData(handle, &preparsed))
        {
            CloseHandle(handle);
            continue;
        }

        HIDP_CAPS caps{};
        const NTSTATUS status = HidP_GetCaps(preparsed, &caps);
        HidD_FreePreparsedData(preparsed);

        const bool correct = status == HIDP_STATUS_SUCCESS && caps.UsagePage == 0x01 && caps.Usage == 0x05 && caps.InputReportByteLength == 64 && caps.OutputReportByteLength == 48;

        if (correct)
        {
            impl_->handle = handle;
            SetupDiDestroyDeviceInfoList(deviceInfo);
            return true;
        }

        CloseHandle(handle);
    }

    SetupDiDestroyDeviceInfoList(deviceInfo);
    return false;
}

bool DualSenseController::EnableInternalSpeaker(unsigned char volume)
{
    if (impl_->handle == INVALID_HANDLE_VALUE)
    {
        return false;
    }

    std::vector<uint8_t> report(48, 0);
    report[0] = 0x02;
    report[1] = 0xA0;
    report[6] = volume;
    report[8] = 0x30;

    DWORD written = 0;
    return WriteFile(impl_->handle, report.data(), static_cast<DWORD>(report.size()), &written, nullptr) && written == report.size();
}

void DualSenseController::Close()
{
    if (!impl_)
    {
        return;
    }

    if (impl_->handle != INVALID_HANDLE_VALUE)
    {
        CloseHandle(impl_->handle);
        impl_->handle = INVALID_HANDLE_VALUE;
    }

    if (impl_->comInitialized)
    {
        CoUninitialize();
        impl_->comInitialized = false;
    }
}

struct PlatformAudio::Impl
{
    XAudioStream music;
    XAudioStream dispatch;
    WinAudioDevice musicDevice;
    WinAudioDevice dualSenseDevice;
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
        impl_->musicDevice = GetDefaultRenderDevice();
        impl_->dualSenseDevice = FindDualSenseAudio();
        impl_->music.Initialize(impl_->musicDevice, music, true, false);
        impl_->dispatch.Initialize(impl_->dualSenseDevice, dispatch, false, true);
        return true;
    }
    catch (const std::exception& e)
    {
        std::cerr << "Windows audio initialization failed: " << e.what() << "\n";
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
    return Narrow(impl_->musicDevice.name);
}

std::string PlatformAudio::DualSenseOutputName() const
{
    return Narrow(impl_->dualSenseDevice.name);
}

unsigned int PlatformAudio::DualSenseChannelCount() const
{
    return impl_->dispatch.Channels();
}

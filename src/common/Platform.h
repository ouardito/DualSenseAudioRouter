#pragma once

#include "AudioClip.h"

#include <memory>
#include <string>

class DualSenseController
{
public:
    DualSenseController();
    ~DualSenseController();

    DualSenseController(const DualSenseController&) = delete;
    DualSenseController& operator=(const DualSenseController&) = delete;

    bool Open();
    bool EnableInternalSpeaker(unsigned char volume = 0x64);
    void Close();

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

class PlatformAudio
{
public:
    PlatformAudio();
    ~PlatformAudio();

    PlatformAudio(const PlatformAudio&) = delete;
    PlatformAudio& operator=(const PlatformAudio&) = delete;

    bool Initialize(const AudioClip& music, const AudioClip& dispatch);
    void PlayMusic();
    void StopMusic();
    void PlayDispatch();
    void SetMusicVolume(float volume);
    void SetDispatchVolume(float volume);
    void Shutdown();

    std::string MusicOutputName() const;
    std::string DualSenseOutputName() const;
    unsigned int DualSenseChannelCount() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

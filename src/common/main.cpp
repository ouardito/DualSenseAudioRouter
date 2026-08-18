#include "Platform.h"
#include "VoiceDSP.h"
#include "WaveFile.h"

#include <filesystem>
#include <iostream>
#include <stdexcept>

#ifdef _WIN32
#include <conio.h>
#elif defined(__APPLE__)
#include <termios.h>
#include <unistd.h>
#endif

namespace
{
    std::filesystem::path AssetPath(const char *filename)
    {
        return std::filesystem::path("assets") / filename;
    }
}

char ReadKeyImmediate()
{
#ifdef _WIN32
    return static_cast<char>(_getch());

#elif defined(__APPLE__)
    termios oldSettings{};
    termios newSettings{};

    tcgetattr(STDIN_FILENO, &oldSettings);

    newSettings = oldSettings;
    newSettings.c_lflag &= static_cast<tcflag_t>(~(ICANON | ECHO));

    tcsetattr(STDIN_FILENO, TCSANOW, &newSettings);

    const int character = getchar();

    tcsetattr(STDIN_FILENO, TCSANOW, &oldSettings);

    return static_cast<char>(character);

#else
#error Unsupported platform
#endif
}

int main()
{
    try
    {
#if defined(_WIN32)
        std::cout << "Platform: Windows\n";
#elif defined(__APPLE__)
        std::cout << "Platform: macOS\n";
#else
        std::cout << "Platform: unsupported\n";
#endif

        const AudioClip music = LoadWave16Pcm(AssetPath("music.wav"));
        const AudioClip rawDispatch = LoadWave16Pcm(AssetPath("dispatch.wav"));
        const AudioClip dispatch = BuildDispatchVoice(rawDispatch);

        DualSenseController controller;

        if (!controller.Open())
        {
            throw std::runtime_error("Could not open the USB DualSense HID interface.");
        }

        if (!controller.EnableInternalSpeaker(0x64))
        {
            throw std::runtime_error("Could not enable the DualSense internal speaker.");
        }

        PlatformAudio audio;

        if (!audio.Initialize(music, dispatch))
        {
            throw std::runtime_error("Could not initialize platform audio.");
        }

        audio.SetMusicVolume(0.60f);
        audio.SetDispatchVolume(1.25f);
        audio.PlayMusic();

        std::cout << "\n==========================================\n";
        std::cout << " DualSense Audio Router\n";
        std::cout << "==========================================\n";
        std::cout << "Music output: " << audio.MusicOutputName() << "\n";
        std::cout << "DualSense output: " << audio.DualSenseOutputName() << "\n";
        std::cout << "DualSense channels: " << audio.DualSenseChannelCount() << "\n\n";
        std::cout << "D = play dispatch through DualSense speaker\n";
        std::cout << "M = toggle music\n";
        std::cout << "R = resend DualSense speaker configuration\n";
        std::cout << "Q = quit\n\n";

        bool musicPlaying = true;

        while (true)
        {
            const char key = ReadKeyImmediate();

            std::cout << "[DEBUG] Key pressed: '" << key << "'\n";

            if (key == 'q' || key == 'Q')
            {
                std::cout << "[DEBUG] Action: QUIT\n";
                break;
            }

            if (key == 'd' || key == 'D')
            {
                std::cout << "[DEBUG] Action: PLAY DISPATCH\n";

                const bool speakerEnabled = controller.EnableInternalSpeaker(0x64);

                std::cout << "[DEBUG] DualSense speaker enable: " << (speakerEnabled ? "SUCCESS" : "FAILED") << "\n";

                audio.PlayDispatch();

                std::cout << "[DEBUG] Dispatch playback requested\n";
                continue;
            }

            if (key == 'm' || key == 'M')
            {
                musicPlaying = !musicPlaying;

                std::cout << "[DEBUG] Action: MUSIC TOGGLE\n";

                if (musicPlaying)
                {
                    audio.PlayMusic();
                    std::cout << "[DEBUG] Music: ON\n";
                }
                else
                {
                    audio.StopMusic();
                    std::cout << "[DEBUG] Music: OFF\n";
                }

                continue;
            }

            if (key == 'r' || key == 'R')
            {
                std::cout << "[DEBUG] Action: RESEND DUALSENSE SPEAKER CONFIG\n";

                const bool result = controller.EnableInternalSpeaker(0x64);

                std::cout << "[DEBUG] Speaker configuration: " << (result ? "SUCCESS" : "FAILED") << "\n";
                continue;
            }

            std::cout << "[DEBUG] Action: NONE / UNMAPPED KEY\n";
        }
        audio.Shutdown();
        controller.Close();
    }
    catch (const std::exception &e)
    {
        std::cerr << "\nFATAL ERROR: " << e.what() << "\n";
        return 1;
    }

    return 0;
}

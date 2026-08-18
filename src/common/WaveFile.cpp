#include "WaveFile.h"

#include <cstdint>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <vector>

namespace
{
bool FourCC(const char value[4], const char* expected)
{
    return value[0] == expected[0] && value[1] == expected[1] && value[2] == expected[2] && value[3] == expected[3];
}
}

AudioClip LoadWave16Pcm(const std::filesystem::path& filename)
{
    std::ifstream file(filename, std::ios::binary);

    if (!file)
    {
        throw std::runtime_error("Could not open WAV file: " + filename.string());
    }

    char riff[4]{};
    uint32_t riffSize = 0;
    char wave[4]{};

    file.read(riff, 4);
    file.read(reinterpret_cast<char*>(&riffSize), sizeof(riffSize));
    file.read(wave, 4);

    if (!file || !FourCC(riff, "RIFF") || !FourCC(wave, "WAVE"))
    {
        throw std::runtime_error("Invalid RIFF/WAVE file: " + filename.string());
    }

    uint16_t formatTag = 0;
    uint16_t channels = 0;
    uint32_t sampleRate = 0;
    uint16_t bitsPerSample = 0;
    std::vector<uint8_t> rawData;
    bool haveFormat = false;
    bool haveData = false;

    while (file && (!haveFormat || !haveData))
    {
        char chunkId[4]{};
        uint32_t chunkSize = 0;

        file.read(chunkId, 4);
        file.read(reinterpret_cast<char*>(&chunkSize), sizeof(chunkSize));

        if (!file)
        {
            break;
        }

        if (FourCC(chunkId, "fmt "))
        {
            if (chunkSize < 16)
            {
                throw std::runtime_error("Invalid WAV fmt chunk.");
            }

            uint32_t byteRate = 0;
            uint16_t blockAlign = 0;

            file.read(reinterpret_cast<char*>(&formatTag), sizeof(formatTag));
            file.read(reinterpret_cast<char*>(&channels), sizeof(channels));
            file.read(reinterpret_cast<char*>(&sampleRate), sizeof(sampleRate));
            file.read(reinterpret_cast<char*>(&byteRate), sizeof(byteRate));
            file.read(reinterpret_cast<char*>(&blockAlign), sizeof(blockAlign));
            file.read(reinterpret_cast<char*>(&bitsPerSample), sizeof(bitsPerSample));

            if (chunkSize > 16)
            {
                file.seekg(chunkSize - 16, std::ios::cur);
            }

            haveFormat = true;
        }
        else if (FourCC(chunkId, "data"))
        {
            rawData.resize(chunkSize);
            file.read(reinterpret_cast<char*>(rawData.data()), chunkSize);
            haveData = true;
        }
        else
        {
            file.seekg(chunkSize, std::ios::cur);
        }

        if (chunkSize & 1)
        {
            file.seekg(1, std::ios::cur);
        }
    }

    if (!haveFormat || !haveData)
    {
        throw std::runtime_error("Incomplete WAV file: " + filename.string());
    }

    if (formatTag != 1 || bitsPerSample != 16)
    {
        throw std::runtime_error("Only 16-bit PCM WAV files are supported: " + filename.string());
    }

    if (channels != 1 && channels != 2)
    {
        throw std::runtime_error("Only mono or stereo WAV files are supported: " + filename.string());
    }

    const auto* input = reinterpret_cast<const int16_t*>(rawData.data());
    const size_t sampleCount = rawData.size() / sizeof(int16_t);

    AudioClip result;
    result.sampleRate = sampleRate;
    result.channels = channels;
    result.samples.resize(sampleCount);

    for (size_t i = 0; i < sampleCount; ++i)
    {
        result.samples[i] = static_cast<float>(input[i]) / 32768.0f;
    }

    std::cout << "Loaded " << filename.string() << ": " << channels << " ch, " << sampleRate << " Hz, 16-bit PCM\n";
    return result;
}

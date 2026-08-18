#pragma once

#include <cstdint>
#include <vector>

struct AudioClip
{
    uint32_t sampleRate = 0;
    uint16_t channels = 0;
    std::vector<float> samples;

    size_t FrameCount() const
    {
        return channels == 0 ? 0 : samples.size() / channels;
    }

    bool Empty() const
    {
        return samples.empty() || channels == 0 || sampleRate == 0;
    }
};

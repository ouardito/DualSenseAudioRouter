#include "VoiceDSP.h"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <vector>

namespace
{
std::vector<float> ConvertToMono(const AudioClip& source)
{
    if (source.channels == 1)
    {
        return source.samples;
    }

    if (source.channels != 2)
    {
        throw std::runtime_error("Dispatch source must be mono or stereo.");
    }

    const size_t frames = source.FrameCount();
    std::vector<float> mono(frames);

    double leftEnergy = 0.0;
    double rightEnergy = 0.0;
    double sumEnergy = 0.0;

    for (size_t i = 0; i < frames; ++i)
    {
        const float left = source.samples[i * 2];
        const float right = source.samples[i * 2 + 1];
        const float sum = 0.5f * (left + right);

        leftEnergy += static_cast<double>(left) * left;
        rightEnergy += static_cast<double>(right) * right;
        sumEnergy += static_cast<double>(sum) * sum;
    }

    const double strongest = std::max(leftEnergy, rightEnergy);
    const bool cancellation = strongest > 0.0 && sumEnergy < strongest * 0.35;

    for (size_t i = 0; i < frames; ++i)
    {
        const float left = source.samples[i * 2];
        const float right = source.samples[i * 2 + 1];
        mono[i] = cancellation ? (leftEnergy >= rightEnergy ? left : right) : 0.5f * (left + right);
    }

    if (cancellation)
    {
        std::cout << "Dispatch stereo phase cancellation detected; using the stronger channel.\n";
    }

    return mono;
}

void HighPass(std::vector<float>& samples, float sampleRate, float cutoffHz)
{
    if (samples.empty())
    {
        return;
    }

    constexpr float pi = 3.14159265358979323846f;
    const float rc = 1.0f / (2.0f * pi * cutoffHz);
    const float dt = 1.0f / sampleRate;
    const float alpha = rc / (rc + dt);

    float previousInput = samples[0];
    float previousOutput = 0.0f;

    for (float& sample : samples)
    {
        const float currentInput = sample;
        const float output = alpha * (previousOutput + currentInput - previousInput);
        previousInput = currentInput;
        previousOutput = output;
        sample = output;
    }
}

void LowPass(std::vector<float>& samples, float sampleRate, float cutoffHz)
{
    if (samples.empty())
    {
        return;
    }

    constexpr float pi = 3.14159265358979323846f;
    const float rc = 1.0f / (2.0f * pi * cutoffHz);
    const float dt = 1.0f / sampleRate;
    const float alpha = dt / (rc + dt);

    float output = samples[0];

    for (float& sample : samples)
    {
        output += alpha * (sample - output);
        sample = output;
    }
}

void Compress(std::vector<float>& samples)
{
    constexpr float drive = 2.6f;
    const float denominator = std::tanh(drive);

    for (float& sample : samples)
    {
        sample = std::tanh(sample * drive) / denominator;
    }
}

void Normalize(std::vector<float>& samples, float targetPeak)
{
    float peak = 0.0f;

    for (float sample : samples)
    {
        peak = std::max(peak, std::abs(sample));
    }

    if (peak <= 0.0001f)
    {
        return;
    }

    const float gain = targetPeak / peak;

    for (float& sample : samples)
    {
        sample = std::clamp(sample * gain, -1.0f, 1.0f);
    }
}
}

AudioClip BuildDispatchVoice(const AudioClip& source)
{
    AudioClip result;
    result.sampleRate = source.sampleRate;
    result.channels = 1;
    result.samples = ConvertToMono(source);

    HighPass(result.samples, static_cast<float>(result.sampleRate), 280.0f);
    LowPass(result.samples, static_cast<float>(result.sampleRate), 5200.0f);
    Compress(result.samples);
    Normalize(result.samples, 0.92f);

    std::cout << "Dispatch DSP: mono, HPF 280 Hz, LPF 5200 Hz, compression, normalized to 92%.\n";
    return result;
}

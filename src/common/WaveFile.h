#pragma once

#include "AudioClip.h"

#include <filesystem>

AudioClip LoadWave16Pcm(const std::filesystem::path& filename);

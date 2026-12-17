#pragma once
#include "audio_control.hpp"
#include <cstdint>
#include <filesystem>
#include <vector>

namespace localmusic {
// Windows worker thread. Returns interleaved stereo PCM16 at 44100 Hz.
std::vector<int16_t> decodeMediaFoundation(const std::filesystem::path& path, const Cancellation& stop = {});
} // namespace localmusic

#pragma once
#include "audio_control.hpp"
#include <cstdint>
#include <filesystem>
#include <vector>

namespace localmusic {
// Fast extension check for the song selector. decode() also validates the file.
bool supported(const std::filesystem::path& path);
// Interleaved left/right, 44100 stereo frames per second. Throws std::runtime_error
// if the file is unreadable, invalid, or exceeds twenty minutes.
std::vector<int16_t> decode(const std::filesystem::path& path, const Cancellation& stop = {});
} // namespace localmusic

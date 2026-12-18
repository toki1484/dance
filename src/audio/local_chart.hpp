#pragma once
#include "audio_control.hpp"
#include "game/game.hpp"

namespace localmusic {
struct Analysis {
    double bpm;
    std::array<std::vector<Note>, 3> charts;
    // Source beats, before the count-in, with a final zero for interpolation.
    std::vector<float> highlights;
};

// Interleaved stereo PCM16 at 44100 Hz. Beat zero is the first input sample.
// The player adds its own count-in and trailing playback margin.
Analysis analyze(const std::vector<int16_t>& stereo, const Cancellation& stop = {});
} // namespace localmusic

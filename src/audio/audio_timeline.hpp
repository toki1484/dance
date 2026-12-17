#pragma once
#include "audio_control.hpp"
#include <cstdint>
#include <vector>

namespace localmusic {
// Media Foundation timestamps are in 100 ns units. Compare absolute
// positions so rounding each individual packet cannot accumulate drift.
class Timeline {
    static constexpr int64_t ticks = 10000000, hz = 44100, limit = 1200 * ticks;
    bool started = false, gap = false;
    int64_t origin = 0;

    static size_t samples(int64_t time) {
        if (time < 0 || time > limit)
            throw AudioError("Invalid audio timeline");
        return size_t(2 * ((time * hz + ticks / 2) / ticks));
    }

  public:
    void position(std::vector<int16_t>& pcm, int64_t timestamp, bool streamTick) {
        if (timestamp < -ticks || timestamp > limit)
            throw AudioError("Invalid audio timestamp");
        // Some AAC decoders include a small, negative priming offset.
        if (!started) {
            origin = timestamp < 0 ? timestamp : 0;
            started = true;
        }
        auto target = samples(timestamp - origin);
        // Accommodate timestamp rounding and small resampler latencies.
        const size_t tolerance = 2 * hz / 100;
        if (target > pcm.size() + tolerance)
            pcm.resize(target, 0);
        else if (target + 2 * hz / 10 < pcm.size())
            throw AudioError("Audio timestamps run backwards");
        gap = streamTick;
    }
    void finish(std::vector<int16_t>& pcm, uint64_t duration) const {
        if (!duration)
            return;
        if (duration > uint64_t(limit))
            throw AudioError("Audio exceeds 20 minutes");
        auto expected = samples(int64_t(duration));
        if (gap && expected > pcm.size())
            pcm.resize(expected, 0);
        // Codec padding and container durations can differ slightly. Do not
        // accept a short decode of an otherwise complete-looking recording.
        if (pcm.size() + 2 * hz / 4 < expected)
            throw AudioError("Audio ended before its declared duration");
    }
};
} // namespace localmusic

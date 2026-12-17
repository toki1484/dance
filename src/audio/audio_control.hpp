#pragma once
#include <atomic>
#include <cstddef>
#include <stdexcept>

namespace localmusic {
// Decoder messages are fixed descriptions, never paths or backend error strings.
struct AudioError : std::runtime_error {
    template <size_t N> explicit AudioError(const char (&message)[N]) : std::runtime_error(message) {}
};

struct Cancelled : std::runtime_error {
    Cancelled() : std::runtime_error("Audio import cancelled") {}
};

class Cancellation {
    std::atomic<bool> requested{false};

  public:
    void cancel() noexcept { requested.store(true, std::memory_order_relaxed); }
    bool stopped() const noexcept { return requested.load(std::memory_order_relaxed); }
    void check() const {
        if (stopped())
            throw Cancelled();
    }
};

// Reserve the four-beat count-in at the slowest supported tempo (72 BPM)
// and the 1.5 s judgement margin before the first PCM block is written.
inline constexpr size_t playbackMargin = 2 * 44100 * 5;
} // namespace localmusic

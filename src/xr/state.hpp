#pragma once
#include "game/game.hpp"
#include <array>
#include <chrono>
#include <cstdint>
#include <optional>

// Startup, missing frames and head tracking have independent lifetimes.
// Timestamps use the monotonic host clock, including while the song is paused.
class XrState {
    using Time = std::chrono::steady_clock::time_point;
    static constexpr auto maxSampleAge = std::chrono::milliseconds(250);
    static constexpr auto pauseDelay = std::chrono::seconds(1);
    std::optional<Time> startup, missing;
    bool everLive = false, delayedFrame = false;
    Time sampled{};
    std::uint64_t generation = 0;

    void lost(Time now) {
        if (everLive && !missing)
            missing = now;
        if (head.ready)
            resetTracking();
    }

  public:
    using Eye = std::array<float, 3>; // viewerMM in panel coordinates
    Lean head;

    void resetTracking() {
        ++generation;
        head = {};
    }
    std::uint64_t trackingGeneration() const { return generation; }
    bool freshTracking(Time now) {
        if (head.ready && now - sampled >= maxSampleAge)
            resetTracking();
        return head.ready;
    }
    void disconnected(Time now) {
        lost(now);
        startup.reset();
    }
    void opened(Time now) {
        lost(now);
        startup = now;
    }
    void waiting(Time now) {
        // An idle/held transition must not renew the deadline.
        lost(now);
    }
    bool timedOut(Time now) const {
        if (startup)
            return now - *startup >= std::chrono::seconds(45);
        return missing && now - *missing >= std::chrono::seconds(10);
    }
    bool stalled(Time now) const { return delayedFrame || (missing && now - *missing >= pauseDelay); }
    void submitted(Time begin, Time now, bool tracked, const Eye& left, const Eye& right) {
        // xrWaitFrame has no timeout argument. If the runtime returns after
        // a long wait, surface the gap to the game even on a successful frame.
        delayedFrame = everLive && (now - begin >= pauseDelay || (missing && now - *missing >= pauseDelay));
        everLive = true;
        startup.reset();
        missing.reset();
        // A missed tracking interval must cancel a pending return even if
        // a new pose arrives before the next game tick.
        freshTracking(begin);
        // Project the eye midpoint onto the stand's vertical axis (Kit
        // OPTICS.ja.md). Panel Y alone counts leaning forward as ducking.
        const float y = (left[1] + right[1]) * .5f;
        const float z = (left[2] + right[2]) * .5f;
        const float height = .90630779f * y + .42261826f * z; // cos/sin 25 degrees
        const bool wasReady = head.ready;
        head.sample(tracked && now - begin < maxSampleAge, left[0], right[0], height);
        if (head.ready)
            sampled = begin;
        else if (wasReady)
            ++generation;
    }
};

#pragma once
#include "game/game.hpp"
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
    bool stalled(Time now) const {
        return delayedFrame || (missing && now - *missing >= pauseDelay);
    }
    void submitted(Time begin, Time now, bool tracked, float left, float right) {
        // xrWaitFrame has no timeout argument. If the runtime returns after
        // a long wait, surface the gap to the game even on a successful frame.
        delayedFrame = everLive && (now - begin >= pauseDelay || (missing && now - *missing >= pauseDelay));
        everLive = true;
        startup.reset();
        missing.reset();
        // A missed tracking interval must cancel a pending return even if
        // a new pose arrives before the next game tick.
        freshTracking(begin);
        if (tracked && now - begin < maxSampleAge && std::isfinite((left + right) * .5f)) {
            sampled = begin;
            head.sample(true, left, right);
        } else if (head.ready) {
            resetTracking();
        }
    }
};

#pragma once
#include <algorithm>
#include <cmath>
#include <stdexcept>

// Audio position is authoritative. Wall time is only a watchdog. Pausing
// freezes the watchdog too, including when the window loses focus.
class PlaybackClock {
    double duration, start, progress, last = 0, pausedAt = 0;
    bool paused = false;

  public:
    PlaybackClock(double length, double now) : duration(length), start(now), progress(now) {}
    double sample(double position, bool done, double now) {
        if (paused)
            return last;
        if (done) {
            if (now - start + .5 < duration)
                throw std::runtime_error("Audio playback ended unexpectedly");
            return last = duration;
        }
        if (!std::isfinite(position) || position < 0 || position > duration + .5 ||
            position > now - start + .5)
            throw std::runtime_error("Invalid audio position");
        if (position > last) {
            last = std::min(duration, position);
            progress = now;
        } else if (now - progress > 3)
            throw std::runtime_error("Audio clock stopped");
        return last;
    }
    void pause(double now) {
        pausedAt = now;
        paused = true;
    }
    void resume(double now) {
        if (paused) {
            start += now - pausedAt;
            progress += now - pausedAt;
            paused = false;
        }
    }
};

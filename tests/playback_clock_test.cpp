#include "audio/playback_clock.hpp"
#include <cassert>
#include <limits>

int main() {
    PlaybackClock clock(30, 10);
    assert(clock.sample(1, false, 11) == 1);
    assert(clock.sample(.99, false, 11.1) == 1);
    clock.pause(11.1);
    assert(clock.sample(0, false, 400) == 1);
    clock.resume(411.1);
    assert(clock.sample(2, false, 412) == 2);
    auto reject = [&](double position, bool done, double at) {
        try {
            clock.sample(position, done, at);
            assert(false);
        } catch (const std::runtime_error&) {
        }
    };
    reject(2, true, 412.1);
    reject(25, false, 413);
    reject(std::numeric_limits<double>::quiet_NaN(), false, 413);
    reject(2, false, 416);
    assert(clock.sample(0, true, 440) == 30);
}

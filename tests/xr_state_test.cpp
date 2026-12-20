#include "xr/state.hpp"
#include <cassert>
#include <limits>

using namespace std::chrono_literals;
using Time = std::chrono::steady_clock::time_point;

static void displayLoss() {
    XrState xr;
    Time start{};
    assert(!xr.stalled(start + 5min)); // PC only
    xr.opened(start);
    xr.waiting(start + 20s);
    xr.resetTracking();
    assert(!xr.timedOut(start + 44999ms));
    assert(xr.timedOut(start + 45s));
    xr.disconnected(start + 45s);
    assert(!xr.stalled(start + 60s)); // Never sent stereo.

    xr.opened(start + 60s);
    xr.submitted(start + 61s, start + 61s, true, {-32, 0, 400}, {32, 0, 400});
    auto loss = start + 180s;
    xr.resetTracking(); // C long after startup must not end the session.
    xr.waiting(loss);
    assert(!xr.timedOut(loss));
    assert(!xr.stalled(loss + 999ms));
    xr.waiting(loss + 1s); // Alternating idle/held cannot reset the timer.
    assert(xr.stalled(loss + 1s));
    assert(!xr.timedOut(loss + 9999ms));
    assert(xr.timedOut(loss + 10s));
    xr.disconnected(loss + 10s);
    assert(xr.stalled(loss + 11s));

    auto restart = loss + 20s;
    xr.opened(restart);
    assert(!xr.timedOut(restart));
    xr.submitted(restart, restart, true, {-32, 0, 400}, {32, 0, 400});
    xr.submitted(restart + 20ms, restart + 20ms, true, {-32, 0, 400}, {32, 0, 400});
    assert(!xr.stalled(restart + 20ms));
    xr.waiting(restart + 40ms);
    xr.submitted(restart + 90ms, restart + 100ms, true, {-32, 0, 400}, {32, 0, 400});
    assert(!xr.stalled(restart + 100ms));
    xr.submitted(restart + 120ms, restart + 2s, true, {-32, 0, 400}, {32, 0, 400});
    assert(xr.stalled(restart + 2s)); // Blocking call eventually returned.
    assert(!xr.freshTracking(restart + 2s));
}

static void trackingAge() {
    XrState xr;
    Time t{};
    xr.opened(t);
    xr.submitted(t, t + 10ms, true, {-32, 0, 400}, {32, 0, 400});
    auto generation = xr.trackingGeneration();
    xr.submitted(t + 20ms, t + 30ms, true, {-10, 0, 400}, {54, 0, 400});
    assert(xr.freshTracking(t + 269ms) && xr.head.mm == 22);
    assert(!xr.freshTracking(t + 270ms) && xr.head.mm == 0);
    assert(generation != xr.trackingGeneration());
    xr.submitted(t + 300ms, t + 310ms, true, {-10, 0, 400}, {54, 0, 400});
    assert(xr.head.ready && xr.head.mm == 0);
    generation = xr.trackingGeneration();
    xr.submitted(t + 600ms, t + 610ms, true, {-32, 0, 400}, {32, 0, 400});
    assert(xr.head.mm == 0 && generation != xr.trackingGeneration());
    xr.submitted(t + 620ms, t + 630ms, true, {-32, 0, 400},
                 {std::numeric_limits<float>::quiet_NaN(), 0, 400});
    assert(!xr.head.ready);
}

static void duckTracking() {
    XrState xr;
    Time t{};
    xr.opened(t);
    // Unequal Y/Z simulate head roll and yaw. Their midpoint stays put.
    xr.submitted(t, t, true, {-32, 12, 403}, {32, 8, 397});
    assert(xr.head.ready && xr.head.downMM == 0);
    xr.submitted(t + 10ms, t + 10ms, true, {-32, 6, 392}, {32, 14, 408});
    assert(xr.head.downMM == 0);
    const float angle = 25.f * std::acos(-1.f) / 180.f;
    const float c = std::cos(angle), s = std::sin(angle);
    auto move = [&](Time when, float drop, float distance) {
        auto y = 10 - c * drop - s * distance, z = 400 - s * drop + c * distance;
        xr.submitted(when, when, true, {-12, y, z}, {52, y, z});
    };
    move(t + 20ms, 0, 80);
    assert(std::abs(xr.head.downMM) < .001f && xr.head.mm == 20);
    move(t + 30ms, 24, -30);
    assert(std::abs(xr.head.downMM - 24) < .001f && xr.head.mm == 20);
    move(t + 40ms, -14, 0);
    assert(std::abs(xr.head.downMM + 14) < .001f);
    xr.resetTracking();
    move(t + 50ms, 24, 0);
    assert(xr.head.ready && xr.head.downMM == 0 && xr.head.mm == 0);
    move(t + 60ms, 48, 0);
    assert(std::abs(xr.head.downMM - 24) < .001f);
    assert(!xr.freshTracking(t + 310ms) && xr.head.downMM == 0);
    for (int axis : {1, 2}) {
        move(t + 320ms, 8, 0);
        const auto generation = xr.trackingGeneration();
        XrState::Eye left{-32, 10, 400}, right{32, 10, 400};
        if (axis == 1)
            left[axis] = std::numeric_limits<float>::quiet_NaN();
        else
            right[axis] = std::numeric_limits<float>::infinity();
        xr.submitted(t + 340ms, t + 345ms, true, left, right);
        assert(!xr.head.ready && xr.head.mm == 0 && xr.head.downMM == 0);
        assert(xr.trackingGeneration() != generation);
        t += 40ms;
    }
}

static void pausedReturn(bool manual, bool recenter) {
    Game game;
    XrState xr;
    Time t{};
    xr.opened(t);
    xr.submitted(t, t, true, {-32, 0, 400}, {32, 0, 400});
    xr.submitted(t + 20ms, t + 24ms, true, {-52, 0, 400}, {12, 0, 400});
    auto generation = xr.trackingGeneration();
    game.tick(12, xr.head.mm, xr.head.ready, manual ? -25 : 0);
    assert(game.score == 1500 && game.home == 16);
    // No song tick between losing the old origin and sampling a new one.
    if (recenter)
        xr.resetTracking();
    else
        xr.submitted(t + 40ms, t + 44ms, false, {-52, 0, 400}, {12, 0, 400});
    xr.submitted(t + 60ms, t + 64ms, true, {-52, 0, 400}, {12, 0, 400});
    assert(xr.head.ready && xr.head.mm == 0);
    if (generation != xr.trackingGeneration())
        game.loseTracking();
    game.tick(16, xr.head.mm, xr.head.ready, 0);
    assert(game.score == (manual ? 2000 : 1500));
}

int main() {
    displayLoss();
    trackingAge();
    duckTracking();
    for (bool manual : {false, true})
        for (bool recenter : {false, true})
            pausedReturn(manual, recenter);
}

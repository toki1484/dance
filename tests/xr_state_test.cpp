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
    xr.submitted(start + 61s, start + 61s, true, -32, 32);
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
    xr.submitted(restart, restart, true, -32, 32);
    xr.submitted(restart + 20ms, restart + 20ms, true, -32, 32);
    assert(!xr.stalled(restart + 20ms));
    xr.waiting(restart + 40ms);
    xr.submitted(restart + 90ms, restart + 100ms, true, -32, 32);
    assert(!xr.stalled(restart + 100ms));
    xr.submitted(restart + 120ms, restart + 2s, true, -32, 32);
    assert(xr.stalled(restart + 2s)); // Blocking call eventually returned.
    assert(!xr.freshTracking(restart + 2s));
}

static void trackingAge() {
    XrState xr;
    Time t{};
    xr.opened(t);
    xr.submitted(t, t + 10ms, true, -32, 32);
    auto generation = xr.trackingGeneration();
    xr.submitted(t + 20ms, t + 30ms, true, -10, 54);
    assert(xr.freshTracking(t + 269ms) && xr.head.mm == 22);
    assert(!xr.freshTracking(t + 270ms) && xr.head.mm == 0);
    assert(generation != xr.trackingGeneration());
    xr.submitted(t + 300ms, t + 310ms, true, -10, 54);
    assert(xr.head.ready && xr.head.mm == 0);
    generation = xr.trackingGeneration();
    xr.submitted(t + 600ms, t + 610ms, true, -32, 32);
    assert(xr.head.mm == 0 && generation != xr.trackingGeneration());
    xr.submitted(t + 620ms, t + 630ms, true, -32, std::numeric_limits<float>::quiet_NaN());
    assert(!xr.head.ready);
}

static void pausedReturn(bool manual, bool recenter) {
    Game game;
    XrState xr;
    Time t{};
    xr.opened(t);
    xr.submitted(t, t, true, -32, 32);
    xr.submitted(t + 20ms, t + 24ms, true, -52, 12);
    auto generation = xr.trackingGeneration();
    game.tick(12, xr.head.mm, xr.head.ready, manual ? -25 : 0);
    assert(game.score == 1500 && game.home == 16);
    // No song tick between losing the old origin and sampling a new one.
    if (recenter)
        xr.resetTracking();
    else
        xr.submitted(t + 40ms, t + 44ms, false, -52, 12);
    xr.submitted(t + 60ms, t + 64ms, true, -52, 12);
    assert(xr.head.ready && xr.head.mm == 0);
    if (generation != xr.trackingGeneration())
        game.loseTracking();
    game.tick(16, xr.head.mm, xr.head.ready, 0);
    assert(game.score == (manual ? 2000 : 1500));
}

int main() {
    displayLoss();
    trackingAge();
    for (bool manual : {false, true})
        for (bool recenter : {false, true})
            pausedReturn(manual, recenter);
}

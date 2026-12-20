#include "game/game.hpp"
#include <cassert>
#include <cmath>
int main() {
    Game g;
    g.start(0);
    assert(!g.live.level && !g.live.total && !g.live.power(400));
    for (int k = 1; k <= 16; k++) {
        g.beat = k;
        const auto previous = g.live.power(k);
        g.judge(k % 3, 0);
        assert(g.live.level == k / 4 && g.live.percent() == 100 && g.live.overall() == 100);
        assert(g.live.power(k) == previous);
        assert(g.live.power(k + 1.5) == .25f * (k / 4));
    }
    assert(g.live.power(18) == 1);
    g.beat = 18;
    g.judge(3, 1);
    assert(g.live.percent() == 94 && g.live.level == 4);
    g.judge(3, 2);
    assert(g.live.level == 3 && g.live.power(18) == 1);
    for (int i = 0; i < 6; i++)
        g.judge(3, 0);
    assert(g.live.level == 0 && !g.live.power(22));
    for (int i = 0; i < 16; i++)
        g.judge(1, 0);
    assert(g.live.level == 4 && g.live.percent() == 100 && g.live.overall() == 80);
    g.start(0);
    assert(!g.live.total && !g.live.level);
    g.notes = {{12, 0, false, 2.0}, {12, 2}};
    g.tick(12, -22);
    assert(g.bonus == 1 && g.live.total == 1 && g.live.hits == 1);
    g.press(0);
    g.press(2);
    assert(g.live.total == 2 && g.live.hits == 2);
    g.tick(13, -22);
    g.release(0);
    g.release(0);
    assert(g.live.total == 3 && g.live.hits == 2 && g.live.percent() == 67);
    g.tick(16, 0);
    assert(g.returns == 1 && g.live.total == 4 && g.live.hits == 3 && g.live.percent() == 75);
    g.tick(20, 0, true, 0, 20);
    assert(g.ducksCleared == 1 && g.live.total == 5 && g.live.hits == 4 && g.live.percent() == 80);
    g.tick(24, 0);
    assert(g.rises == 1 && g.live.total == 6 && g.live.hits == 5 && g.live.percent() == 83);
    g.tick(29, 0);
    assert(g.headCounts[3] == 1 && g.live.total == 7 && g.live.hits == 5 && g.live.percent() == 71);
    g.start(5);
    for (int i = 0; i < 1000; i++) {
        g.beat = i * .25;
        g.judge(i % 4, 1);
        assert(g.live.power(g.beat) >= 0 && g.live.power(g.beat) <= 1);
    }
    assert(g.live.samples == 16 && g.live.hits == 12 && g.live.level == 2);

    LiveMeter result;
    assert(result.overallLabel() == "0%");
    for (int i = 0; i < 203; ++i)
        result.record(0, i);
    assert(result.overallLabel() == "100%");
    result.record(3, 203);
    assert(result.overallLabel() == "99.5%");
    for (int i = 204; i < 5000; ++i)
        result.record(0, i);
    assert(result.overallLabel() == "99.9%");
}

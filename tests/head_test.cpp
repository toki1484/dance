#include "game/game.hpp"
#include <cassert>

int main() {
    Game g;
    g.tick(11, -24);
    g.tick(12, 17);
    assert(!g.bonus && !g.home);
    g.tick(12.2, -19);
    assert(g.bonus == 1 && g.home == 16 && g.score == 1500 && g.headSide == -1);
    g.tick(12.3, -22);
    g.tick(15.4, 0);
    g.tick(16, 8);
    assert(g.score == 1500 && !g.returns);
    g.tick(16.1, 7);
    g.tick(16.3, 0);
    assert(g.returns == 1 && g.score == 2000 && !g.home && !g.headSide);
    g.tick(28, 18);
    assert(g.bonus == 2 && g.home == 32);
    g.tick(32, 0, false);
    g.tick(32.1, 0, true);
    assert(g.returns == 1 && !g.home); // tracking loss cannot masquerade as a return
    g.tick(44, -25, false);
    assert(g.bonus == 2);
    g.tick(44.1, 0, false, -25);
    g.tick(48, 0, false, -25);
    g.tick(48.3, 0, false, 0);
    assert(g.returns == 2 && g.bonus == 3 && g.score == 5500);
    g.tick(60, 25);
    g.tick(65, 0);
    assert(g.returns == 2 && !g.home && g.hp == 100 && !g.live.total);
    g.tick(92, 18);
    assert(g.route == 1 && g.home == 96 && g.bonus == 5);
    g.tick(96, 0);
    assert(g.returns == 3);
    g.start(0);
    assert(!g.bonus && !g.returns && g.gate == 12 && !g.home);
    g.musicEnd = 14;
    g.notes.clear();
    g.tick(12, -18);
    assert(g.bonus == 1 && g.home == 13);

    // Tracking loss and reacquisition can both happen with the clock paused.
    for (bool manual : {false, true}) {
        Game paused;
        paused.tick(12, -18, true, manual ? -25 : 0);
        assert(paused.home == 16);
        paused.loseTracking();
        paused.tick(16, 0, true);
        assert(paused.bonus == 1 && paused.returns == int(manual));
        assert(paused.score == (manual ? 2000 : 1500));
    }
}

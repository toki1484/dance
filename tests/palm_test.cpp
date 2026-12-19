#include "game/duet.hpp"
#include <cassert>
#include <limits>

int main() {
    Game g;
    g.start(7);
    const auto bad = std::numeric_limits<float>::quiet_NaN();
    g.beat = 73;
    assert(g.palmCue().reach > 0 && !g.meetPalm(-17, true, 0, 11, -11));
    g.beat = 74;
    assert(!g.meetPalm(-17, false, 0, 11, -11));
    assert(!g.meetPalm(-17, true, Game::conflict, 11, -11));
    assert(!g.meetPalm(0, false, 25, 11, -11));
    assert(!g.meetPalm(17, true, 0, 11, -11));
    assert(!g.meetPalm(0, true, 0, 11, -11));
    assert(!g.meetPalm(-30, true, 0, 11, -11));
    assert(!g.meetPalm(-17, true, 0, 11, bad));
    assert(!g.meetPalm(bad, true, 0, 11, -11));
    // The cursor needs to meet the posed hand, rather than only its side.
    assert(!g.meetPalm(-12, true, 0, 11, -13));
    assert(g.meetPalm(-12, true, 0, 11, -10));
    assert(!g.meetPalm(-12, true, 0, 11, -10));
    assert(g.palm.side == -1 && g.palm.count == 1 && !g.palmCue().reach);
    assert(g.hp == 100 && !g.score && !g.combo && !g.live.total && !g.route);
    Duet duet;
    auto smile = [&](double beat, bool paused = false) {
        g.beat = beat;
        return duet.sample(g, 0, -17, true, paused, false).palmJoy;
    };
    assert(smile(74) == 0 && smile(74.08) > 0 && smile(74.15) > .99f);
    assert(smile(75, true) == 1 && smile(75, true) == 1);
    assert(smile(76) > 0 && smile(76) < 1 && smile(76.5) == 0);
    g.beat = 94;
    assert(g.meetPalm(0, false, 25, 11, -11) && g.palm.count == 2 && g.palm.side == 1);

    for (int id = 0; id < int(std::size(songs)); ++id) {
        g.start(id);
        assert(!g.palm.count);
        int offers = 0;
        for (int bar = 68; bar < 100; bar += 4) {
            g.beat = bar + (bar % 16 == 0 ? 2.8 : 2.);
            auto move = g.soloAt(g.beat);
            if (move.reach < Game::PalmTap::open)
                continue;
            ++offers;
            int side = move.twoHands() ? -1 : int(move.hand);
            assert(g.meetPalm(17.f * side, true, 0, 11, -11));
            assert(!g.meetPalm(-17.f * side, true, 0, 11, -11));
            assert(g.palm.count == offers && g.palm.side == side);
        }
        assert(offers > 0);
    }

    // Both hands are live between CHOOSE and CENTER. Holding through the
    // reach doesn't consume the later release or modify any score.
    for (bool keys : {false, true}) {
        for (int side : {-1, 1}) {
            g.start(2);
            g.gate = 76;
            g.notes.clear();
            auto step = [&](double beat, int dir) {
                g.tick(beat, keys ? 0.f : dir * 19.f, !keys, keys ? dir * 25 : 0);
            };
            step(76, side);
            step(78, side);
            assert(g.home == 80 && g.palmCue().twoHands());
            assert(g.meetPalm(19.f * side, !keys, keys ? side * 25 : 0, 11, -11));
            assert(g.home == 80 && g.route == side && g.score == 1500);
            step(80, 0);
            assert(g.returns == 1 && g.score == 2000 && g.combo == 2 && g.live.total == 2);
        }
    }
    // A weak section in an import should not show an unreachable target.
    g.start(0);
    g.localStyle = 7;
    g.localBpm = 145;
    g.highlights.assign(100, .4f);
    g.beat = 74;
    assert(!g.palmCue().reach && !g.meetPalm(-17, true, 0, 11, -11));
    g.highlights.assign(100, .95f);
    g.hp = 0;
    assert(!g.palmCue().reach && !g.meetPalm(-17, true, 0, 11, -11));
    g.difficulty = 0;
    assert(g.palmCue().reach && g.meetPalm(-17, true, 0, 11, -11));
}

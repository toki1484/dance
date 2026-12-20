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
        g.start(id, 0);
        // Deliberately miss the notes and the scored head cues. Neither
        // interrupts a high-five streak, even on EASY with no life left.
        assert(!g.palm.count && !g.palm.streak && !g.palm.finales);
        int offers = 0;
        for (int bar = 68; bar < 100; bar += 4) {
            g.advance(bar + (bar % 16 == 0 ? 2.8 : 2.));
            auto move = g.soloAt(g.beat);
            if (move.reach < Game::PalmTap::open)
                continue;
            ++offers;
            int side = move.twoHands() ? -1 : int(move.hand);
            assert(g.meetPalm(17.f * side, true, 0, 11, -11));
            assert(!g.meetPalm(-17.f * side, true, 0, 11, -11));
            assert(g.palm.count == offers && g.palm.side == side && g.palm.streak == offers);
            assert(g.palm.steps(g.beat) == offers - 1);
            assert(g.palm.steps(g.beat + 1.25) == offers);
            assert(g.palm.finales == int(offers == 3));
        }
        assert(offers == 3 && g.palm.finaleAt == 99.5 && g.hp == 0 && !g.score);
        assert(g.palm.age(99.49) < 0 && g.palm.age(99.5) == 0);
        g.advance(101.65);
        auto gift = duet.sample(g, 1, 0, true, false, false);
        assert(gift.heartAge == Game::PalmTap::release && gift.palmJoy == 1);
        assert(duet.sample(g, 1000, -15, true, true, false).heartAge == gift.heartAge);
        assert(g.palm.age(103.75) < 0 && g.palm.steps(103.75) == 0);
        // The gift travels opposite the last hand. Keeping that last
        // position, losing tracking, or pressing both keys cannot catch it.
        assert(g.palm.catchSide == -g.palm.side && !g.palm.caught());
        const float target = g.palm.catchSide * Game::PalmTap::catchMM;
        g.tick(102.39, target);
        g.tick(102.4, -target);
        g.tick(102.41, target, false);
        g.tick(102.42, bad);
        g.tick(102.43, target, true, Game::conflict);
        g.tick(102.44, target, true, g.palm.side * 25);
        g.tick(102.45, target * 1.31f);
        g.tick(102.46, target * .69f);
        assert(!g.palm.catches && !g.palm.caught());
        auto skipped = g;
        skipped.tick(102.95, target);
        assert(!skipped.palm.caught() && !duet.sample(skipped, 2, target, true, false, false).catchWink);
        if (id % 2)
            g.tick(102.47, bad, false, g.palm.catchSide * 25);
        else
            g.tick(102.47, target + 5);
        assert(g.palm.caught() && g.palm.catches == 1 && g.palm.caughtAt == 102.47);
        g.tick(102.8, target);
        assert(g.palm.catches == 1 && g.palm.caughtAt == 102.47);
        assert(!g.hp && !g.score && !g.combo && g.live.total == skipped.live.total);
        assert(duet.sample(g, 2, target, true, false, false).catchWink == 1);
        assert(duet.sample(g, 800, 0, true, true, false).catchWink == 1);
        assert(!duet.sample(g, 801, target, false, false, true).catchWink);
        g.advance(103.99);
        assert(duet.sample(g, 1001, 0, true, false, false).heartAge == 3.25f);
        assert(duet.sample(g, 1001, 0, false, false, true).heartAge < 0);
    }

    // A long frame may span an entire missed offer. Count successes
    // separately from the consecutive chain. A missed reach has no cost.
    g.start(2);
    g.notes.clear();
    g.ducks.clear();
    g.gate = 108;
    g.advance(78);
    assert(g.meetPalm(0, false, 25, 11, -11));
    g.advance(91.49);
    assert(g.palm.streak == 1 && g.palm.steps(g.beat) == 1);
    g.advance(91.5);
    assert(!g.palm.streak && g.palm.steps(g.beat) == 1);
    g.advance(99);
    assert(!g.palm.steps(g.beat) && g.meetPalm(0, false, -25, 11, -11));
    g.advance(102);
    assert(g.palm.count == 2 && g.palm.streak == 1 && !g.palm.finales && g.palm.age(g.beat) < 0);
    assert(!g.score && !g.live.total && g.hp == 100);
    g.start(2, 0);
    g.advance(78);
    assert(g.meetPalm(-17, true, 0, 11, -11));
    g.advance(98.9);
    assert(!g.palm.streak && g.meetPalm(-17, true, 0, 11, -11));
    assert(g.palm.streak == 1 && !g.palm.finales);

    // Both hands are live between the two walls. Holding through the
    // reach doesn't consume the later release or modify any score.
    for (bool keys : {false, true}) {
        for (int side : {-1, 1}) {
            g.start(2);
            g.ducks.clear();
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

    // A short imported outro still contains the release, without
    // extending the song. No ordinary invitation during the special.
    g.musicEnd = 100;
    g.finishBeat = 102;
    for (double b : {94., 99.}) {
        g.advance(b);
        assert(g.meetPalm(17, true, 0, 11, -11));
    }
    assert(g.palm.finales == 1 && g.palm.age(101) > Game::PalmTap::release && g.palm.age(102) < 0);
    assert(g.palm.catchSide == -1);
    // Use normalized travel time even on a compressed imported ending.
    g.tick(g.palm.finaleAt + 3.1 * g.palm.duration / Game::PalmTap::span, -17);
    assert(g.palm.catches == 1);
    g.musicEnd = 170;
    g.finishBeat = 172;
    g.highlights.resize(175, 1);
    assert(!g.soloAt(101).jump && !g.palmCue().reach);
    g.advance(106);
    assert(g.meetPalm(-17, true, 0, 11, -11) && g.palm.streak == 1 && g.palm.count == 4);
    // Imported choruses can line up with an incoming wall.
    // Preserve the normal gift, without an invisible catch over the cue.
    g.start(2, 0);
    g.localBpm = 130;
    g.localStyle = 2;
    g.musicEnd = 140;
    g.finishBeat = 142;
    g.highlights.assign(145, 1.f);
    g.gate = 104;
    for (double b : {78., 90., 99.}) {
        g.advance(b);
        assert(g.meetPalm(17, true, 0, 11, -11));
    }
    g.tick(102.75, -17);
    assert(g.palm.finales == 1 && !g.palm.catchSide && !g.palm.catches);
    g.start(0);
    assert(!g.palm.caught() && !g.palm.catches && !g.palm.catchSide);
}

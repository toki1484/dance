#include "input/chord.hpp"
#include "input/head.hpp"
#include <cassert>

int main() {
    std::vector<Press> events{{'F', 42, true}, {'D', 42}, {'F', 42}, {'D', 42, false, true},
                              {'D', 42},       {'P', 42}, {'J', 42}, {'K', 43}};
    size_t index = 0;
    assert(chord(events, index) == 3 && index == 2);
    ++index;
    assert(chord(events, index) == 0 && index == 3);
    ++index;
    assert(chord(events, index) == 1 && index == 4);
    index = 6;
    assert(chord(events, index) == 4 && index == 6);
    ++index;
    assert(chord(events, index) == 8 && index == 7);
    assert(laneIndex('P') == -1);

    // Actual intervals from a slow software renderer. No frame landed
    // anywhere in the timing window, but no button changed in it either.
    for (unsigned held : {1u, 2u, 4u, 8u}) {
        Game g;
        g.tick(11.830, 0, false, headDirection(held));
        advanceButtons(g, 12.675, held);
        assert(g.score == 1500 && g.headAt == 12 && g.home == 16 && g.manualHome);
        advanceButtons(g, 15.5, held);
        g.headBeat(0, false, 0);
        advanceButtons(g, 16.55, 0);
        assert(g.returns == 1 && g.headAt == 16 && g.score == 2000);
        advanceButtons(g, 27.690, 0);
        g.headBeat(0, false, headDirection(held));
        advanceButtons(g, 28.535, held);
        assert(g.bonus == 2 && g.headCounts[0] == 3 && g.headSide == (held & 5 ? -1 : 1));
        advanceButtons(g, 33, held);
        assert(g.headCounts[3] == 1 && !g.home);
    }
    for (unsigned held : {0u, 3u, 6u, 9u, 12u}) {
        Game g;
        advanceButtons(g, 12.7, held);
        g.headBeat(0, false, -25); // a new press cannot retroactively dodge
        assert(!g.bonus && g.headCounts[3] == 1 && g.hp == 90);
    }
    // A keyboard-to-pad handoff in one timestamp is not a rise.
    std::vector<Press> handoff{{'S', 41}, {'S', 42, false, true}, {'S', 42, true}, {'S', 43, true, true}};
    index = 0;
    unsigned held = headChord(handoff, index, 0);
    assert(headDuck(held) && !headDirection(held) && index == 0);
    held = headChord(handoff, ++index, held);
    assert(headDuck(held) && index == 2);
    assert(!headDuck(headChord(handoff, ++index, held)));

    for (bool pad : {false, true}) {
        const auto down = dualsense::headBit('S', pad);
        const auto left = dualsense::headBit('Q', pad);
        const auto right = dualsense::headBit('E', pad);
        Game normal;
        normal.start(0, 1);
        normal.notes.clear();
        normal.advance(17);
        auto g = normal;
        advanceButtons(g, 20.6, down);
        assert(g.manualRise && g.ducksCleared == 1 && g.headAt == 20);
        advanceButtons(g, 24.6, 0);
        assert(g.rises == 1 && g.headAt == 24);
        g = normal;
        advanceButtons(g, 24.6, down);
        assert(g.ducksCleared == 1 && g.rises == 0 && g.headCounts[3] == 2);
        g = normal;
        g.tick(20, 0, true, 0, Game::duckMM);
        advanceButtons(g, 24.6, 0);
        assert(g.ducksCleared == 1 && !g.rises && !g.manualRise);

        Game hard;
        hard.start(0, 2);
        hard.notes.clear();
        hard.tick(12, 20);
        hard.tick(16, 0);
        assert(hard.dodgeKind() == Game::Wall::Weave && hard.dodgeBeat() == 18);
        g = hard;
        advanceButtons(g, 18.6, left);
        advanceButtons(g, 20.6, left | down);
        advanceButtons(g, 22.6, right | down);
        advanceButtons(g, 24.6, right);
        assert(g.weavesCleared == 4 && g.headCounts[0] == 6 && g.score == 4000);
        assert(g.route == 1 && g.bonus == 1 && g.returns == 1);
        // Holding one position through a stall can satisfy only one corner.
        for (unsigned keys : {left, left | down, right | down, right}) {
            g = hard;
            advanceButtons(g, 24.6, keys);
            assert(g.weavesCleared == 1 && g.headCounts[3] == 3 && g.dodgeBeat() == 28);
        }
        for (unsigned keys : {down, left | right, left | right | down}) {
            g = hard;
            advanceButtons(g, 24.6, keys);
            assert(!g.weavesCleared && g.headCounts[3] == 4 && !g.score);
        }
        // Manual direction takes precedence over both axes of a live pose.
        g = hard;
        g.tick(18, 20, true, -25, 25);
        g.tick(20, 20, true, -25, 0, true);
        g.tick(22, -20, true, 25, 0, true);
        g.tick(24, -20, true, 25, 25);
        assert(g.weavesCleared == 4 && g.headCounts[0] == 6);
    }
    Game tracked;
    tracked.tick(12, -18);
    advanceButtons(tracked, 16.7, 0);
    assert(!tracked.returns && tracked.headCounts[3] == 1);
    Game failed;
    failed.hp = 10;
    failed.notes = {{11, 0}};
    advanceButtons(failed, 12.7, 1);
    assert(failed.failed() && !failed.bonus && !failed.headCounts[0]);
}

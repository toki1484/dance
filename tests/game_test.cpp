#include "game/game.hpp"
#include <cassert>
#include <iostream>
#include <limits>
#include <set>

static void checkDeadlines() {
    // Supernova HARD: hold K from 8 to 10 and miss F at 9.5. The 75 ms
    // from 9.8 to 10 spans the miss deadline and the end of the hold.
    Game base;
    base.start(9, 2);
    base.hp = 10;
    for (const auto& n : base.notes) {
        if (n.beat >= 9.5)
            break;
        base.tick(n.beat + (n.duration ? 0. : .060 / base.seconds(1)), 0);
        base.press(n.lane);
    }
    base.tick(9.8, 0);
    assert(base.hp == 10 && base.score == 6000 && base.holding(3));
    for (int hp : {10, 11}) {
        Game smooth = base, stalled = base;
        smooth.hp = stalled.hp = hp;
        smooth.tick(9.9, 0);
        smooth.tick(10, 0);
        stalled.tick(10, 0);
        assert(stalled.failed() == (hp == 10));
        assert(stalled.hp == (hp == 10 ? 0 : 2) && stalled.score == (hp == 10 ? 6000 : 7000));
        assert(smooth.beat == stalled.beat && smooth.hp == stalled.hp && smooth.score == stalled.score);
        assert(smooth.combo == stalled.combo && smooth.live.history == stalled.live.history);
    }

    // A hold completing exactly at a tap's last playable instant scores first.
    Game tie;
    tie.hp = 10;
    double deadline = 4 + Game::hitWindow * tie.tempo() / 60;
    tie.notes = {{2, 0, false, deadline - 2}, {4, 1}};
    tie.tick(2, 0);
    tie.press(0);
    tie.tick(5, 0);
    assert(tie.hp == 1 && tie.score == 1000 && tie.combo == 0);
}

static void checkRepeatedPresses() {
    Game g;
    g.start(9, 2);
    g.tick(4, 0);
    g.press(1);
    g.tick(4 + .030 / g.seconds(1), 0);
    g.press(1);
    assert(g.score == 1000 && g.counts[3] == 1 && !g.notes[1].done);
    g.tick(4.5, 0);
    g.press(2);
    g.tick(5, 0);
    g.press(1);
    assert(g.score == 3000 && g.counts[3] == 1);

    for (int ms : {130, 131, 189, 190, 191}) {
        g.start(0);
        g.tick(4 - ms * .001 / g.seconds(1), 0);
        g.press(1); // D is the only target in range, F is an extra press
        assert(g.counts[3] == 1 && g.notes[0].done == (ms == 130));
    }
}

static void checkSimultaneousPresses() {
    // The opening notes of these four songs cover all four lanes.
    for (int id : {0, 6, 1, 7}) {
        for (int extra = 0; extra < 4; ++extra) {
            Game g;
            g.start(id);
            int lane = g.notes.front().lane;
            g.tick(4, 0);
            g.pressMask((1u << extra) | (1u << lane));
            assert(g.score == 1000 && g.counts[0] == 1 && g.counts[3] == int(extra != lane));
        }
    }
    for (unsigned extra : {0u, 1u, 4u, 5u}) {
        Game g;
        g.notes = {{4, 1}, {4, 3}};
        g.tick(4, 0);
        g.pressMask(10u | extra);
        assert(g.score == 2000 && g.counts[0] == 2);
        assert(g.counts[3] == int(bool(extra & 1)) + int(bool(extra & 4)));
    }
}

static void checkRank() {
    Game g;
    g.start(0);
    assert(g.notes.size() == 120);
    int previous = 0;
    for (int cutoff : {55200, 80400, 99600, 112800}) {
        for (int delta : {-1, 0, 1}) {
            g.score = cutoff + delta;
            assert(g.rank() == previous + (delta >= 0));
        }
        ++previous;
    }
}

int main() {
    checkDeadlines();
    checkRepeatedPresses();
    checkSimultaneousPresses();
    checkRank();
    for (int i = 0; i < 4; i++) {
        float arrival = Flight::fraction(8, 8);
        assert(Flight::fraction(8 - Flight::flightBeats, 8) == 0 && arrival == 1);
        assert(Flight::z(0) < footZ && Flight::z(arrival) > 0);
        assert(Flight::y(0) > Flight::y(arrival));
        assert(std::abs(Flight::z(arrival) - Flight::keyboardZ) < 1e-4);
        assert(Flight::y(arrival) == Flight::keyboardY);
        assert(Flight::y(arrival, true) == Flight::keyboardY);
        assert(std::abs(Flight::x(i, arrival, true)) > std::abs(Flight::x(i, arrival)));
        for (bool wide : {false, true}) {
            assert(Flight::z(arrival, wide) == Flight::keyboardZ);
            assert(Flight::capZ > 0 && Flight::capZ < Flight::keyboardZ);
            assert(Flight::capY(wide) < Flight::keyboardY);
            // The fastest imported tempo has the greatest travel during
            // the late judgement window. The old flight duration is fixed.
            assert(Flight::flightBeats == 4.75f);
            float late = Flight::fraction(8 + .130 * 185 / 60, 8);
            assert(Flight::y(late, wide) < Flight::keyboardY && Flight::z(late, wide) < Flight::keyboardZ);
            assert(Flight::z(late, wide) < (Flight::y(late, wide) + 68.04f) * .46631f);
        }
    }
    for (int size = 0; size < 3; ++size) {
        for (int depth = 0; depth < 3; ++depth) {
            Placement p{depth, size};
            float tilt = std::tan(25.f * circleRad / 360.f);
            assert(std::abs(p.y() - footY + tilt * (p.z() - footZ)) < .001f);
            assert(p.z() < 0 && p.z() > Flight::z(0));
            assert(p.frontLimit() - p.z() > 33.f);
            if (depth == 1)
                assert(p.z() > -4.f);
            if (depth == 2)
                assert(p.z() > -1.f);
            assert(p.percent() == (size == 0 ? 100 : size == 1 ? 110 : 90));
        }
    }
    Game game;
    assert(game.difficulty == 1);
    // Hash the v1.3 beat, lane and hold sequences on the half-beat grid.
    // NORMAL records stay comparable only if the original charts are intact.
    constexpr uint64_t original[] = {1418782670856541686ull, 6019138259592574902ull,  11228503927496449304ull,
                                     1052504434482098974ull, 14339447820235800560ull, 9500211536397279636ull,
                                     5201122133387425514ull, 15826862499209778870ull, 17879471085354585578ull,
                                     9074314241981447820ull};
    auto checkChart = [&](int id, int level) {
        game.start(id, level);
        assert(game.id == id && game.difficulty == level);
        std::set<int> lanes;
        double last = -1;
        std::array<double, 4> ends{};
        int previous = -1, holds = 0, pairs = 0, offbeatPairs = 0;
        uint64_t hash = 14695981039346656037ull;
        for (auto& note : game.notes) {
            assert(!note.done && !note.holding && note.beat >= last && note.beat >= 4 && note.end() < 100);
            assert(note.lane >= 0 && note.lane < 4);
            assert(note.beat * 2 == int(note.beat * 2) && note.duration * 2 == int(note.duration * 2));
            for (int value : {int(note.beat * 2), note.lane, int(note.duration * 2)})
                hash = (hash ^ uint64_t(value)) * 1099511628211ull;
            lanes.insert(note.lane);
            assert(note.beat >= ends[note.lane] + 1);
            assert(ends[3 - note.lane] < note.beat); // no opposite XInput buttons
            ends[note.lane] = note.end();
            int fingers = 0;
            for (double end : ends)
                fingers += end >= note.beat;
            assert(fingers <= 2);
            if (level == 0)
                assert(fingers == 1 && note.beat == int(note.beat) && note.beat - last >= 1);
            if (note.beat == last) {
                assert(note.duration == 0 && (note.lane ^ previous) == 2);
                ++pairs;
                offbeatPairs += note.beat != int(note.beat);
            }
            if (note.duration != 0) {
                assert(note.duration >= 1 && note.duration <= 2.5);
                assert(note.beat == 8 + (level == 0 ? 16 : 8) * holds);
                assert(level != 0 || note.duration == 1.5);
                ++holds;
            }
            previous = note.lane;
            last = note.beat;
            // Follow the three pre-chorus phrases independently of the scheduler.
            const double phase = std::fmod(note.beat, 16.);
            const int group = int(note.beat / 16) - 1;
            float lean = phase >= 12 ? -18.f : 0.f;
            bool duck = false;
            if (group >= 0 && group < 3) {
                if (level == 2 && phase >= 2 && phase <= 8) {
                    float start = (id + group) % 2 ? 18.f : -18.f;
                    lean = phase < 6 ? start : -start;
                    duck = phase >= 4 && phase < 8;
                } else if (level != 2)
                    duck = phase == (level == 0 ? 6 : 4);
            }
            game.tick(note.beat, lean, true, 0, duck ? 18.f : 0.f);
            game.press(note.lane);
            assert(game.holding(note.lane) == (note.duration != 0));
        }
        assert(lanes.size() == 4);
        if (level == 0)
            assert(holds == 6 && pairs == 0 && game.notes.size() == 72);
        else if (level == 1) {
            assert(hash == original[id]);
            assert(holds == 12 && pairs == (id < 3 ? 1 : id < 7 ? 4 : 6));
            assert(game.notes.size() == (id < 3 ? 120 : id < 7 ? 144 : 174));
        } else
            assert(holds == 12 && pairs == 24 && offbeatPairs == 12 && game.notes.size() == 204);
        assert(!game.over());
        game.tick(endBeat, 0);
        int size = int(game.notes.size());
        const int ducks = level == 2 ? 0 : 3, rises = level == 1 ? 3 : 0, weaves = level == 2 ? 12 : 0;
        const int walls = 12 + ducks + rises + weaves;
        assert(game.ducksCleared == ducks && game.rises == rises && !game.dodgeBeat());
        assert(game.weavesCleared == weaves && !game.weave());
        assert(game.over() && game.best == size + walls && game.hp == 100);
        assert(game.counts[0] == size && game.headCounts[0] == walls);
        assert(game.bonus == 6 && game.returns == 6 && game.live.total == size + walls);
        assert(game.links == 6 && game.score == size * 1000 + 12000 + 6000 + (ducks + rises + weaves) * 500);
        for (auto& note : game.notes)
            assert(note.done && !note.holding);
    };
    for (int id = 0; id < int(std::size(songs)); id++) {
        for (int level = 0; level < int(std::size(difficulties)); ++level)
            checkChart(id, level);
        game.start(id);
        assert(game.difficulty == 1);
        // Each hold counts once, using its head timing. Releasing the tail
        // more than 90 ms early breaks the combo and deals one Fail.
        for (int early : {91, 90, 0, -100}) {
            game.start(id);
            game.notes = {{8, 0, false, 2}, {9, 2}};
            game.tick(8 + .060 / game.seconds(1), 0);
            game.press(0);
            game.press(0); // duplicate edge from a second device
            assert(game.holding(0) && game.hits[0].grade == 1 && game.score == 0);
            game.tick(9, 0);
            game.press(2);
            game.release(2);
            assert(game.holding(0) && game.score == 1000 && game.combo == 1);
            game.tick(10 - early * .001 / game.seconds(1), 0);
            assert(game.holding(0) == (early > 0));
            game.release(0);
            game.release(0);
            game.tick(11, 0);
            assert(!game.holding(0) && game.notes[0].done);
            if (early > 90)
                assert(game.hp == 90 && game.combo == 0 && game.counts[3] == 1 && game.score == 1000);
            else
                assert(game.hp == 100 && game.combo == 2 && game.counts[1] == 1 && game.score == 1600);
        }
        game.start(id);
        game.notes = {{8, 0, false, 2}};
        game.tick(10, 0);
        game.release(0);
        assert(game.counts[3] == 1 && game.hp == 90 && !game.holding(0));
        game.start(id);
        game.notes = {{8, 1}, {8, 3}};
        game.tick(8, 0);
        game.press(3);
        game.press(1);
        assert(game.counts[0] == 2 && game.combo == 2);
        game.start(id);
        game.notes = {{8, 1}, {8, 3}, {8.5, 2}};
        game.tick(8 + .140 / game.seconds(1), 0);
        game.press(3);
        game.press(1);
        assert(game.counts[3] == 2 && game.hp == 80 && !game.notes[2].done);
        game.tick(8.5, 0);
        game.press(2);
        assert(game.counts[0] == 1);
        for (int sign : {-1, 1})
            for (int ms : {0, 45, 46, 90, 91, 130, 131, 165}) {
                game.start(id);
                int grade = ms <= 45 ? 0 : ms <= 90 ? 1 : ms <= 130 ? 2 : 3;
                int points[] = {1000, 600, 300, 0};
                game.tick(4 + ms * sign * .001 / game.seconds(1), 0);
                game.press(game.notes[0].lane);
                game.tick(4.4, 0);
                assert(game.grade == grade && game.score == points[grade]);
                assert(game.counts[grade] == 1 && game.notes[0].done);
                assert(game.hp == (grade == 3 ? 90 : 100));
            }
        game.start(id);
        game.tick(4, 0);
        game.press((game.notes[0].lane + 1) % 4);
        game.tick(4.8, 0);
        assert(game.hp == 90 && game.counts[3] == 1);
        game.tick(5, 0);
        game.press(game.notes[1].lane);
        assert(game.hp == 91 && game.combo == 1);
        game.tick(game.notes[2].beat + .4, 0);
        assert(game.combo == 0 && game.best == 1 && game.hp == 81);
        for (int level : {0, 1, 2}) {
            game.start(id, level);
            game.tick(60, 0);
            assert(game.noFail() == (level == 0) && game.hp == 0);
            if (level == 0) {
                assert(!game.failed() && !game.over() && game.counts[3] > 10);
                game.tick(endBeat, 0);
                assert(game.over() && !game.failed() && game.counts[3] == int(game.notes.size()));
            } else {
                assert(game.failed() && game.over() && game.counts[3] == 10);
                game.press(0);
                game.tick(80, 0);
                assert(game.counts[3] == 10 && game.score == 0);
            }
        }
    }
    // EASY still judges wrong buttons, early releases and missed notes at zero HP.
    game.start(0, 0);
    game.notes = {{4, 0}, {5, 1, false, 2}, {8, 2, false, 2}, {11, 3}, {16, 0}};
    game.hp = 10;
    game.tick(4, 0);
    game.press(1);
    assert(game.hp == 0 && !game.over() && game.counts[3] == 1);
    game.tick(5, 0);
    game.press(1);
    game.release(1);
    assert(game.hp == 0 && game.counts[3] == 2 && !game.holding(1));
    game.tick(8, 0);
    game.press(2);
    assert(game.holding(2));
    game.tick(10, 0);
    assert(game.hp == 1 && game.combo == 1 && game.score == 1000);
    game.tick(12, -18);
    assert(game.hp == 1 && game.counts[3] == 3 && game.combo == 1 && game.bonus == 1);
    game.tick(16, 0);
    game.press(0);
    assert(game.returns == 1 && game.hp == 3 && game.score == 4000);
    game.start(9);
    game.notes = {{10, 0}, {10.5, 1}};
    game.tick(10.2, 0);
    game.press(1); // windows overlap
    assert(game.notes[1].done && !game.notes[0].done && game.grade == 2);
    game.start(0);
    game.notes.clear();
    game.tick(11.54f, 28); // too early even though either side is playable
    game.tick(11.8, 0);    // rearm before leaning the other way
    game.tick(12, -17.5f);
    assert(game.bonus == 0);
    game.tick(12.2f, -18);
    game.tick(12.3f, -18);
    assert(game.bonus == 1 && game.headCounts[2] == 1);
    game.tick(29, 19);
    // Skipped the return at 16, the duck at 20 (no rise due), then the next side at 28.
    assert(game.bonus == 1 && game.hp == 70 && game.headCounts[3] == 3);
    Lean head;
    head.sample(true, -24, 40);
    assert(head.ready && head.mm == 0);
    head.sample(true, -44, 20);
    assert(head.mm == -20);
    head.sample(false, 0, 0);
    assert(!head.ready && head.mm == 0);
    head.sample(true, 0, 64);
    assert(head.mm == 0);
    head.sample(true, 0, std::numeric_limits<float>::quiet_NaN());
    assert(!head.ready);
    std::cout << "30 charts, timing windows, holds, paired taps, fail/HP, overlap, head tracking passed\n";
}

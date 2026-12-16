#include "game.hpp"
#include <cassert>
#include <iostream>
#include <limits>
#include <set>

int main() {
    for (int i = 0; i < 4; i++) {
        float arrival = Flight::fraction(8, 8);
        assert(Flight::fraction(5, 8) == 0 && arrival == 1);
        assert(Flight::z(0) < footZ && Flight::z(arrival) > 0);
        assert(Flight::y(0) > Flight::y(arrival));
        assert(std::abs(Flight::z(arrival) - Flight::keyboardZ) < 1e-4);
        assert(Flight::y(arrival) == Flight::keyboardY);
    }
    Game game;
    for (int id = 0; id < 10; id++) {
        game.start(id);
        std::set<int> lanes;
        double last = -1;
        int previous = -1;
        for (auto& note : game.notes) {
            assert(!note.done && note.beat > last && note.beat >= 4 && note.beat < 100);
            assert(note.lane >= 0 && note.lane < 4);
            lanes.insert(note.lane);
            if (note.beat - last == .5)
                assert(previous != note.lane);
            previous = note.lane;
            last = note.beat;
            game.tick(note.beat, game.side * 18.f);
            game.press(note.lane);
        }
        assert(lanes.size() == 4);
        assert(!game.over());
        game.tick(endBeat, 0);
        int size = int(game.notes.size());
        assert(game.over() && game.best == size && game.hp == 100);
        assert(game.counts[0] == size && game.bonus == 6);
        assert(game.score == size * 1000 + 9000);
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
        game.start(id);
        game.tick(60, 0);
        assert(game.hp == 0 && game.over() && game.counts[3] == 10);
        game.press(0);
        game.tick(80, 0);
        assert(game.counts[3] == 10 && game.score == 0);
    }
    game.start(9);
    game.notes = {{10, 0}, {10.5, 1}};
    game.tick(10.2, 0);
    game.press(1); // windows overlap
    assert(game.notes[1].done && !game.notes[0].done && game.grade == 2);
    game.start(0);
    game.notes.clear();
    game.tick(11.8f, 28);
    game.tick(12, -17.5f);
    assert(game.bonus == 0);
    game.tick(12.2f, -18);
    game.tick(12.3f, -18);
    assert(game.bonus == 1);
    game.tick(29, 19);
    assert(game.bonus == 1 && game.hp == 100);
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
    std::cout << "10 charts, timing windows, fail/HP, overlap, head tracking passed\n";
}

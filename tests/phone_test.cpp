#include "input/phone.hpp"
#include <cassert>
#include <limits>

static void touches() {
    phone::Keys keys;
    Game game;
    game.notes = {{4, 1, false, 1.5}, {4, 2}, {6, 1}, {7, 0, false, 2}};
    game.advance(4);
    const uint64_t finger = 1ULL << 45;
    assert(!keys.begin(finger, -1) && !keys.begin(13, 4));
    unsigned mask = keys.begin(finger, 1);
    assert(!keys.begin(finger, 0)); // Extra begin or drag.
    mask |= keys.begin(0, 2);
    mask |= keys.begin(2, 2);
    assert(mask == 6 && keys.held() == 6);
    game.pressMask(mask);
    assert(game.holding(1) && game.combo == 1 && game.counts[0] == 1);
    assert(!keys.begin(3, 1)); // A second finger takes over the hold.
    keys.end(game, finger);
    keys.end(game, 2);
    keys.end(game, 2);
    assert(game.holding(1) && keys.held() == 6);
    keys.end(game, 0);
    assert(keys.held() == 2);
    game.advance(5.5);
    assert(game.combo == 2 && !game.holding(1));
    keys.end(game, 3);
    assert(!keys.held());
    game.advance(6);
    game.pressMask(keys.begin(finger, 1)); // IDs can be reused.
    assert(game.combo == 3);
    game.advance(7);
    game.pressMask(keys.begin(3, 0));
    assert(game.holding(0));
    keys.cancel(game); // iOS interruption before the tail.
    keys.cancel(game);
    keys.end(game, 3);
    assert(!keys.held() && !game.holding(0) && game.counts[3] == 1);
    game.notes = {{8, 0}};
    game.advance(8);
    game.pressMask(keys.begin(3, 0));
    assert(game.combo == 1 && game.counts[0] == 4);

    // Even if the OS sends the wrong finger first in a batch, both
    // correct lanes must be judged before it can consume either note.
    game.notes = {{9, 1}, {9, 2}};
    keys.cancel(game);
    game.advance(9);
    mask = 0;
    for (int i : {0, 2, 1})
        mask |= keys.begin(i, i);
    game.pressMask(mask);
    assert(game.counts[0] == 6 && game.counts[3] == 2);
    keys.cancel(game);
    for (int i = 0; i < 12; ++i)
        assert(keys.begin(i, 2) == (i == 0 ? 4u : 0u));
    assert(keys.held() == 4);
    for (int i = 0; i < 12; ++i)
        keys.end(game, i);
    assert(!keys.held());
}

static void gravity() {
    const double nan = std::numeric_limits<double>::quiet_NaN();
    phone::Tilt tilt;
    assert(!tilt.sample(0, 0, 0, 1).tracked);
    assert(!tilt.sample(1, 0, 0, 1).tracked);
    assert(!tilt.sample(0, -1, 0, nan).tracked);
    assert(!tilt.sample(0, -1, nan, 1).tracked);
    auto first = tilt.sample(0, -1, 0, 1);
    assert(first.tracked && !first.lean && !first.drop);
    auto tiny = tilt.sample(.04, -.999, -.04, 1.01);
    assert(tiny.tracked && !tiny.lean && !tiny.drop);
    auto moving = tilt.sample(.31, -.946, 0, 1.02);
    assert(moving.lean > 0 && moving.lean < Game::sideMM);
    assert(tilt.sample(-.31, -.946, 0, 1.02).lean == moving.lean);
    assert(tilt.sample(-.31, -.946, 0, 1.01).lean == moving.lean);
    assert(!tilt.sample(0, 0, 4, 1.12).tracked);
    auto right = tilt.sample(.31, -.946, 0, 1.2);
    assert(right.lean >= Game::sideMM && right.lean <= 25 && !right.drop);
    auto up = tilt.sample(0, -.946, .31, 1.4);
    assert(up.lean < Game::homeMM && !up.drop);

    // Calibrate to a comfortable recline. A left or right tilt should
    // still work while tipping the top away for the two low corners.
    for (double angle : {0., .75, 1.3}) {
        const double c = std::cos(angle), s = std::sin(angle);
        tilt = {};
        assert(tilt.sample(0, -c, -s, 0).tracked);
        Game game;
        game.start(2, 2);
        game.notes.clear();
        game.tick(12, -25);
        game.tick(16, 0);
        for (int i = 0; i < 4; ++i) {
            const auto& cue = game.weaves[i];
            double x = .25 * cue.side;
            double drop = cue.low() ? .25 : 0.;
            double f = std::sqrt(1 - x * x - drop * drop);
            auto p = tilt.sample(x, -c * f + s * drop, -s * f - c * drop, .25 * (i + 1));
            assert(p.tracked && game.dodgeRoute(p.lean, p.tracked, 0, p.drop) == cue.side);
            game.tick(cue.beat, p.lean, p.tracked, 0, p.drop);
        }
        assert(game.weavesCleared == 4 && game.weaves[3].streak == 4);
        auto neutral = tilt.sample(0, -c, -s, 500);
        assert(std::abs(neutral.lean) < .01f && neutral.drop < .01f);
    }
}

static void assistance() {
    for (int id = 0; id < int(std::size(songs)); ++id)
        for (int level : {0, 1, 2}) {
            Game game;
            game.start(id, level);
            game.notes.clear();
            Game stalled = game;
            int route = id % 2 ? 1 : -1;
            auto p = phone::assist(game, 12, route);
            assert(p.tracked && p.lean * route >= Game::sideMM && game.route == route);
            phone::assist(game, 12, route);
            phone::assist(game, 11, route);
            auto center = phone::assist(game, 16, route);
            assert(game.bonus == 1 && game.returns == 1 && std::abs(center.lean) <= Game::homeMM);
            for (int frame = 16 * 24; frame <= endBeat * 24; ++frame) {
                p = phone::assist(game, frame / 24., route);
                if (level == 2 && frame == 20 * 24)
                    assert(p.drop >= Game::duckMM && p.lean * game.weaves[1].side >= Game::sideMM);
            }
            phone::assist(stalled, endBeat, route);
            for (auto* g : {&game, &stalled}) {
                assert(g->over() && g->headCounts[0] == (level == 2 ? 24 : level == 1 ? 18 : 15));
                assert(!g->headCounts[3] && g->route == route && g->bonus == 6 && g->returns == 6);
                assert(g->weavesCleared == (level == 2 ? 12 : 0));
                assert(g->ducksCleared == (level == 2 ? 0 : 3));
                assert(g->rises == (level == 1 ? 3 : 0));
                assert(g->score == game.score && g->hp == 100);
            }
        }
    Game g;
    g.start(2, 2);
    g.notes = {{12, 3}, {16, 0}, {19, 1}};
    assert(!phone::assist(g, std::numeric_limits<double>::infinity()).tracked && !g.beat);
    phone::assist(g, 25);
    assert(g.counts[3] == 3 && !g.counts[0] && g.headCounts[0] == 6);
    g.start(2, 2);
    phone::assist(g, endBeat);
    assert(g.failed() && !g.bonus); // No automatic key presses.
    g.start(2, 2);
    g.notes.clear();
    for (int i = 0; i <= 103 * 24; ++i) {
        auto p = phone::assist(g, i / 24.);
        g.meetPalm(p.lean, p.tracked, 0, 17, -17);
    }
    assert(g.palm.count == 3 && g.palm.catches == 1 && g.headCounts[0] == 24);
}

int main() {
    touches();
    gravity();
    assistance();
}

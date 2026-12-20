#include "game/game.hpp"
#include <cassert>
#include <limits>

static void timing(int id, int ms, int grade) {
    constexpr int side[] = {1500, 900, 450}, center[] = {500, 300, 150};
    Game g;
    g.id = id;
    const auto d = ms * g.tempo() / 60000.;
    g.tick(12 + d, -Game::sideMM);
    if (grade == 3) {
        g.tick(13, -25);
        assert(!g.bonus && !g.home && g.headGrade == 3 && g.hp == 90 && !g.score);
        // A missed side never creates a second deadline.
        g.tick(17, 0);
        assert(g.headCounts[3] == 1 && g.live.total == 1);
        g.tick(28, 18);
        g.tick(32 + d, 0);
        g.tick(33, 0);
        assert(g.headCounts[3] == 2 && g.score == 1000 && !g.returns && g.hp == 81);
        return;
    }
    assert(g.headGrade == grade && g.headErrorMs == ms && g.score == side[grade]);
    assert(g.bonus == 1 && g.home == 16 && g.route == -1 && g.gate == 28);
    g.tick(13, -19);
    g.tick(14, -8);
    g.tick(16 + d, -Game::homeMM);
    assert(g.headGrade == grade && g.headErrorMs == ms && g.score == side[grade] + center[grade]);
    g.tick(17, 0);
    assert(g.returns == 1 && !g.home && !g.headSide && g.live.total == 2);
    assert(g.combo == 2 && g.best == 2 && g.headCounts[grade] == 2 && g.counts[grade] == 0);
}

static void vertical() {
    for (int level : {0, 1, 2}) {
        for (int delay : {0, 45, 46, 90, 91, 130, 131}) {
            Game g;
            g.start(2, level);
            g.notes.clear();
            g.tick(12, -20);
            g.tick(16, 0);
            const int first = level == 0 ? 22 : level == 1 ? 20 : 18;
            assert(g.dodgeBeat() == first && g.dodgeKind() == Game::Wall::Duck);
            assert(!g.dodgeRoute(25, true, 0, Game::duckMM - .01f));
            assert(!g.dodgeRoute(25, false, 0, 25));
            assert(!g.dodgeRoute(0, true, 0, std::numeric_limits<float>::infinity()));
            const int grade = delay <= 45 ? 0 : delay <= 90 ? 1 : delay <= 130 ? 2 : 3;
            const double late = delay * g.tempo() / 60000;
            g.tick(first + late, 0, true, 0, Game::duckMM);
            assert(g.lastWall == Game::Wall::Duck && g.headGrade == grade);
            const int points[] = {500, 300, 150, -500};
            assert(g.score == 2000 + points[grade] && g.route == -1 && g.bonus == 1 && g.returns == 1);
            if (grade == 3 || !level) {
                assert(!g.rise && g.dodgeBeat() == (level == 2 ? 22 : 28));
                continue;
            }
            const int at = level == 2 ? 20 : 24;
            assert(g.dodgeBeat() == at && g.dodgeKind() == Game::Wall::Rise);
            assert(!g.dodgeRoute(0, true, 0, Game::uprightMM + .01f));
            assert(!g.dodgeRoute(0, false, 0));
            g.tick(at + late, 0, true, 0, Game::uprightMM);
            assert(!g.rise && g.headGrade == grade && g.rises == 1);
            assert(g.score == 2000 + 2 * points[grade] && g.live.total == 4);
        }
    }
    Game g;
    g.start(0, 2);
    g.notes.clear();
    g.tick(17, 0);
    g.tick(17.88, 0, true, 0, 23);
    g.tick(18, 0, true, 0, 24);
    assert(g.ducksCleared == 1 && g.rise == 20 && !g.manualRise);
    g.tick(20, 0, false);
    assert(!g.rise && !g.rises && g.dodgeBeat() == 22);
    g.tick(22, 0, true, 0, 23);
    g.tick(24.5, 0, true, 0, 23);
    assert(!g.rises && g.ducksCleared == 2 && g.headGrade == 3 && g.dodgeBeat() == 28);
    g.start(0, 2);
    g.notes.clear();
    g.tick(17, 0);
    g.hp = 10;
    g.tick(25, 0);
    assert(g.failed() && g.lastWall == Game::Wall::Duck && g.beat < 19);
    g.start(0, 0);
    g.notes.clear();
    g.hp = 0;
    g.tick(99, 0);
    assert(!g.failed() && g.headCounts[3] == 9);
    g.start(0, 2);
    g.localBpm = 130;
    g.highlights.assign(100, 1.f);
    g.prepareGates();
    assert(g.ducks.empty());
    g.musicEnd = 24.25;
    g.highlights.clear();
    g.prepareGates();
    assert(g.ducks.empty());
    g.musicEnd = 24.5;
    g.prepareGates();
    assert(g.ducks.size() == 2 && g.ducks[0] == 18 && g.ducks[1] == 22);
}

int main() {
    vertical();
    for (int id = 0; id < 10; ++id) {
        timing(id, 0, 0);
        timing(id, 45, 0);
        timing(id, 46, 1);
        timing(id, 90, 1);
        timing(id, 91, 2);
        timing(id, 130, 2);
        timing(id, 131, 3);
    }

    Game g;
    // Move early, change openings, then stay put. Only passage counts.
    g.tick(11, 24);
    g.tick(11.9, -19);
    assert(!g.bonus && !g.home && !g.score);
    g.tick(12, -18);
    g.tick(12, -18);
    assert(g.score == 1500 && g.headSide == -1);
    g.tick(15, 0);
    g.tick(16, 0);
    assert(g.returns == 1 && g.score == 2000);
    // Returning to safety too briefly is still a collision.
    g.tick(28, 18);
    g.tick(31.9, 0);
    g.tick(32, 8);
    g.tick(33, 0);
    assert(g.hp == 90 && !g.combo && g.score == 3000 && g.headPoints == -500 &&
           g.lastWall == Game::Wall::Center);
    g.tick(43.95, -23);
    g.tick(44, std::numeric_limits<float>::quiet_NaN());
    assert(g.bonus == 2);
    g.tick(44, 18);
    g.tick(48, 0, false);
    g.tick(48.1, 0, true);
    assert(g.returns == 1 && !g.home); // Tracking loss cannot masquerade as a return.
    g.tick(60, 25, false, Game::conflict);
    assert(g.bonus == 3);
    g.tick(60, 0, false, -25);
    g.tick(64, 0, false, Game::conflict);
    assert(g.home == 64 && g.manualHome && g.returns == 1);
    g.tick(64, 0, false, 0);
    assert(g.returns == 2 && g.bonus == 4);
    g.tick(75, 0, false, 25);
    g.tick(76, 0, false, 25);
    g.tick(77, 0, false);
    g.tick(80, 0, false);
    assert(g.bonus == 5 && g.returns == 3);
    g.tick(91.95, 25);
    g.tick(92, 0);
    g.tick(93, 0);
    assert(g.bonus == 5 && !g.home && g.headGrade == 3 && g.lastWall == Game::Wall::Side);

    for (bool keys : {false, true}) {
        Game slow;
        double delta = slow.tempo() * .1 / 60;
        for (int sign : {-1, 1})
            slow.tick(12 + sign * delta, 21, !keys, keys ? 25 : 0);
        for (int sign : {-1, 1})
            slow.tick(16 + sign * delta, 0, !keys, 0);
        assert(slow.headCounts[0] == 2 && slow.score == 2000);
        slow.tick(28 - delta, 21);
        slow.loseTracking();
        slow.tick(28 + delta, 21);
        assert(slow.headGrade == 2);
    }
    g.start(0);
    assert(!g.bonus && !g.returns && g.gate == 12 && !g.home && g.headGrade == -1);
    g.musicEnd = 14;
    g.notes.clear();
    g.tick(12, -18);
    assert(g.bonus == 1 && g.home == 13);

    for (bool manual : {false, true}) {
        Game paused;
        paused.tick(12, -18, true, manual ? -25 : 0);
        assert(paused.home == 16);
        paused.loseTracking();
        paused.tick(16, 0, true);
        assert(paused.bonus == 1 && paused.returns == int(manual));
        assert(paused.score == (manual ? 2000 : 1500));
    }
    for (int difficulty : {0, 1, 2}) {
        Game stalled;
        stalled.difficulty = difficulty;
        stalled.hp = 9;
        stalled.score = 2750;
        stalled.tick(98, 0, false);
        if (difficulty) {
            assert(stalled.failed() && stalled.headCounts[3] == 1 && stalled.score == 2250);
            assert(std::abs(stalled.beat - 12 - stalled.headWindow()) < .00001);
        } else {
            assert(!stalled.over() && !stalled.hp && !stalled.score && stalled.headCounts[3] == 6);
        }
    }
    // Expiration of a missed head cue follows the hold end, before a late tap.
    Game sorted;
    sorted.hp = 10;
    sorted.notes = {{11, 0, false, 1}, {13, 1}};
    sorted.tick(11, 0);
    sorted.press(0);
    sorted.tick(15, 0);
    assert(sorted.failed() && sorted.counts[0] == 1 && sorted.headCounts[3] == 1 && sorted.counts[3] == 1);
    assert(sorted.score == 500 && sorted.live.total == 3);

    Game song;
    assert(song.chorusAt(4) == 0 && song.chorusAt(67.5) == 0 && song.chorusAt(67.75) == .5f);
    assert(song.chorusAt(68) == 1 && song.chorusAt(99) == 1 && song.chorusAt(100) == 0);
    song.localBpm = 107;
    song.highlights = {0.f, 1.f, 1.f, 0.f};
    assert(song.chorusAt(3.9) == 0 && song.chorusAt(4.5) == .5f && song.chorusAt(5) == 1);
    assert(song.chorusAt(6.5) == .5f && song.chorusAt(68) == 0);
}

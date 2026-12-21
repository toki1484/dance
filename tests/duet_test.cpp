#include "game/duet.hpp"
#include <cassert>
#include <limits>

static void weaveDance() {
    Game g;
    Duet scene;
    auto pose = [&](double beat) {
        g.beat = beat;
        return scene.sample(g, 0, 0, true, false, false).weave;
    };
    for (int song = 0; song < 10; ++song) {
        for (int level : {0, 1}) {
            g.start(song, level);
            assert(pose(20).amount == 0);
        }
        g.start(song, 2);
        g.notes.clear();
        assert(pose(16).amount == 0 && pose(68).amount == 0);
        for (const auto& target : g.weaves) {
            // Only the broad direction and level coincide with the
            // opening. The weight should still be moving on every hit.
            auto before = pose(target.beat - .1);
            auto mark = pose(target.beat);
            auto after = pose(target.beat + .1);
            assert(mark.amount == 1 && mark.side * target.side > .6f);
            assert(target.low() ? mark.low > .95f : mark.low < .05f);
            assert(std::abs(after.side - before.side) > .07f);
            // The musical phrase continues through a missed wall and
            // freezes on pause, independently of the viewer's motion.
            g.hp = 100;
            double late = target.beat + g.headWindow() + .01;
            auto expected = pose(late);
            g.beat = target.beat;
            g.advance(late);
            auto missed = pose(g.beat);
            auto paused = scene.sample(g, 12, 25, true, true, false).weave;
            for (auto sample : {missed, paused}) {
                assert(sample.amount == expected.amount && sample.side == expected.side);
                assert(sample.low == expected.low && sample.turn == expected.turn);
            }
            if (target.step == 3) {
                auto sweep = pose(target.beat - 1);
                assert(std::abs(sweep.side) < .01f && sweep.turn * target.side > .9f);
                assert(sweep.low > .3f && sweep.low < .7f);
            }
            if (target.step == 4)
                assert(pose(target.beat + 1.5).amount == 0);
        }
        g.weaves.clear();
        assert(pose(20).amount == 0);
    }
}

static void weaveStreak() {
    Game g;
    Duet duet;
    auto frame = [&](bool paused = false) { return duet.sample(g, 0, 0, true, paused, false); };
    for (int song = 0; song < 10; ++song) {
        g.start(song, 2);
        g.notes.clear();
        bool marks[10]{};
        for (const auto& cue : g.weaves) {
            if (cue.step == 1) {
                g.tick(cue.beat - 6, -23);
                g.tick(cue.beat - 2, 0);
                assert(frame().weave.streak == 0);
            }
            // All three passing grades qualify, independently of note combo.
            const double delay = cue.step == 2 ? .075 : cue.step == 4 ? .115 : 0.;
            g.tick(cue.beat + delay * g.tempo() / 60, 23 * cue.side, true, 0, cue.low() ? 25 : 0);
            assert(g.headGrade == (cue.step == 2 ? 1 : cue.step == 4 ? 2 : 0));
            assert(cue.streak == cue.step && frame().weave.streak == cue.step);
            if (cue.step == 3)
                g.judge(3, 0);
            g.advance(cue.judgedAt + .5);
            auto w = frame().weave;
            if (cue.step < 4) {
                assert(std::abs(w.drive - cue.step / 3.f) < .001f && w.finish == 0);
                continue;
            }
            assert(w.finish > 0 && w.finish < 1 && frame(true).weave.finish == w.finish);
            const int score = g.score;
            g.advance(cue.beat + 1.3);
            auto peak = frame();
            assert(peak.weave.finish == 1 && peak.weave.amount == 0 && peak.solo.pose == 1);
            assert(!marks[peak.solo.style] && !peak.solo.reach && !g.palmCue().reach);
            marks[peak.solo.style] = true;
            g.advance(cue.beat + 3);
            assert(!frame().weave.finish && !frame().solo.pose && g.score == score);
        }
        assert(g.weavesCleared == 12);
    }
    // An import can put an invitation directly after the fourth wall.
    // The shorter pose should still peak, then yield to the real hand.
    for (int onset : {25, 26, 27}) {
        g.start(0, 2);
        g.notes.clear();
        g.localBpm = 125;
        g.localStyle = 1;
        g.variant = 1; // Poolside FM, slot 6 is a reach.
        g.highlights.assign(96, 0);
        std::fill(g.highlights.begin() + onset - 4, g.highlights.end(), 1.f);
        g.prepareGates();
        g.tick(12, 23);
        g.tick(16, 0);
        assert(g.weaves.size() == 4);
        for (const auto& cue : g.weaves)
            g.tick(cue.beat, 23 * cue.side, true, 0, cue.low() ? 25 : 0);
        g.advance(25);
        auto pose = frame();
        assert(pose.weave.finish == 1 && pose.solo.pose == 1 && !pose.solo.reach);
        g.advance(26);
        assert(!frame().weave.finish && frame().solo.reach == g.soloAt(26).reach);
        if (onset <= 26)
            assert(frame().solo.reach == 1 && g.palmCue().reach == 1);
    }
    for (int miss = 1; miss <= 4; ++miss) {
        g.start(2, 2);
        g.notes.clear();
        g.tick(12, -23);
        g.tick(16, 0);
        for (int i = 0; i < 4; ++i) {
            const auto& cue = g.weaves[i];
            assert(cue.judgedAt < 0 && !cue.streak);
            if (cue.step == miss)
                g.advance(cue.beat + g.headWindow() + .01);
            else
                g.tick(cue.beat, 23 * cue.side, true, 0, cue.low() ? 25 : 0);
            assert(frame().weave.streak == cue.step - (cue.step >= miss ? miss : 0));
            assert(frame().weave.amount > 0);
        }
        g.advance(25.2);
        assert(g.weavesCleared == 3 && !frame().weave.finish && !frame().solo.pose);
    }
    g.start(2, 2);
    g.notes.clear();
    g.advance(25.3); // One slow frame across a whole group.
    assert(g.nextWeave == 4 && !frame().weave.streak && !frame().weave.finish);
}

int main() {
    weaveDance();
    weaveStreak();
    Game g;
    Duet scene;
    auto frame = [&](float time, float lean, bool paused = false) {
        return scene.sample(g, time, lean, true, paused, false);
    };
    auto menu = scene.sample(g, 0, -25, false, false, false);
    assert(menu.gaze < -.8f && menu.route == 0 && menu.choice == 0);
    g.tick(10, 0);
    assert(frame(1, 25).choice == 1);
    assert(frame(1.1f, 25).gaze > .9f);
    assert(frame(1.3f, -25, true).gaze > .9f);
    g.tick(12, 25);
    assert(g.route == 1 && g.score == 1500 && g.goal() == 2);
    assert(frame(2, 25).routeMix == 0 && frame(2, 25).previousRoute == 0);
    assert(frame(2, 25).route == 1);
    g.tick(12.1, -25);
    assert(g.route == 1 && g.bonus == 1);
    g.judge(1, 0);
    g.judge(0, 1);
    g.judge(3, 2);
    assert(g.progress == 1 && g.combo == 0);
    g.tick(13, 25);
    assert(frame(3, 25).cheer > 0 && !frame(3, 25).choice);
    g.judge(0, 0);
    assert(g.score == 5100 && g.links == 1 && g.linkAt == 13 && !g.linking());
    assert(frame(3.1f, 25).perfect == 1);
    g.judge(0, 2);
    assert(g.links == 1);
    g.tick(16, 0);
    g.tick(16.3, 0);
    assert(g.returns == 1 && frame(4, 0).highFive > .95f);
    g.tick(20, 0);
    assert(frame(5, 0).highFive == 0);
    g.tick(28, 0, false, -25);
    assert(g.route == -1 && g.goal() == 3 && g.linking() && !g.progress);
    assert(frame(5, 0).routeMix == 0 && frame(5, 0).previousRoute == 1);
    g.tick(28.35, 0, false, -25);
    assert(std::abs(frame(5, 0).routeMix - .5f) < .001f);
    g.tick(28.75, 0, false, -25);
    assert(frame(5, 0).routeMix == 1);

    g.judge(1, 0);
    g.judge(2, 0);
    g.judge(3, 0);
    assert(!g.progress && g.links == 1);
    for (int i : {2, 0, 1})
        g.judge(i, 1);
    assert(g.links == 2 && g.progress == 3);
    g.tick(32, 0, false, 0);
    assert(g.returns == 2);
    g.tick(44, -24);
    assert(g.linking() && g.progress == 0);
    g.tick(60, 0);
    assert(!g.linking() && g.route == -1);
    g.tick(76, std::numeric_limits<float>::quiet_NaN());
    assert(g.bonus == 3 && std::isfinite(frame(6, NAN).gaze));
    g.start(1);
    assert(!g.links && !g.route && !g.linking());
    g.notes.clear();
    g.musicEnd = 7.6;
    g.prepareGates();
    assert(g.gate == 6);
    g.tick(6, 25);
    g.tick(7, 0);
    assert(g.bonus == 1 && g.returns == 1);
    for (int i = 0; i < 9; ++i)
        g.judge(1, 2);
    g.judge(3, 1);
    assert(!g.starClear());
    g.tick(g.finishBeat, 0);
    assert(g.starClear());
    g.hp = 0;
    assert(!g.starClear());

    g.start(1);
    g.notes = {{4, 0}, {4, 1}, {4, 3}, {4.5, 0}, {5, 1, false, 1.5}, {6, 3}};
    g.tick(4, 0);
    g.pressMask(11);
    assert(g.strokes[1].lanes == 3 && g.strokes[0].lanes == 8);
    g.tick(4.5, 0);
    g.press(0);
    auto contact = frame(7, 0);
    assert(contact.touch[0] == Game::Stroke::contact && contact.touch[1] == Game::Stroke::contact);
    assert(g.combo == 4 && g.strokes[1].at == 4);
    g.tick(5, 0);
    g.press(1);
    assert(g.holding(1) && g.strokes[1].at == 5 && g.strokes[1].lanes == 2);
    g.tick(6, 0);
    g.press(2);
    assert(g.grade == 3 && g.strokes[0].at == 4 && frame(8, 0).touch[0] < 0);
    g.tick(6.5, 0);
    assert(g.strokes[1].at == 5 && !g.holding(1));
    g.start(2);
    assert(!g.strokes[0].lanes && !g.strokes[1].lanes);
    g.notes.clear();
    g.tick(g.finishBeat, 0);
    g.live.total = 3001;
    g.live.successes = 2700;
    assert(!g.starClear() && g.live.overallLabel() == "89.9%");
    g.live.total = 3000;
    assert(g.starClear() && g.live.overallLabel() == "90%");
}

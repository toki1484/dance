#pragma once
#include "game.hpp"
#include "reaction.hpp"

// Evaluated once before skinning. Wall time only smooths the viewer position,
// while gestures run on the song clock and freeze whenever playback stops.
class Duet {
    float gaze = 0, previous = -1;
    static float ramp(double t) {
        float u = float(std::clamp(t, 0., 1.));
        return u * u * (3 - 2 * u);
    }

    // Sample the chart, including already judged steps. A late input or a
    // miss must never reset the dance or change the direction of the cue.
    static Reaction::Weave weaveAt(const Game& g) {
        auto first = std::lower_bound(g.weaves.begin(), g.weaves.end(), g.beat - 1.5,
                                      [](const Game::Weave& w, double b) { return w.beat < b; });
        if (first == g.weaves.end() || first->beat - g.beat > 2)
            return {};
        // Groups contain four marks. Round back to the opening even
        // between steps, without relying on the current scoring cursor.
        first -= (first - g.weaves.begin()) % 4;
        if (g.weaves.end() - first < 4)
            return {};
        auto into = [&](int step, double lead, double duration) {
            return ramp((g.beat - first[step].beat + lead) / duration);
        };
        Reaction::Weave w;
        w.amount = into(0, 1.72, 1.39) * (1 - into(3, -.42, 1.08));
        w.side = first[0].side * (1 - 2 * into(2, 1.52, 1.34));
        w.lead = first[0].side * (1 - 2 * into(2, 1.65, .92));
        w.rise = into(3, 1.44, 1.23);
        w.low = into(1, 1.5, 1.32) * (1 - w.rise);
        return w;
    }

  public:
    Reaction sample(const Game& g, float time, float lean, bool playing, bool paused, bool result) {
        float dt = previous >= 0 ? std::clamp(time - previous, 0.f, .2f) : .2f;
        previous = time;
        float target = std::isfinite(lean) ? std::clamp(lean / 25.f, -1.f, 1.f) : 0;
        if (!paused)
            gaze += (target - gaze) * (1 - std::exp(-dt * 14.f));
        Reaction r;
        r.gaze = gaze;
        if (playing || result)
            r.route = g.route;
        if (!playing) {
            if (result)
                (g.failed() ? r.cheer : r.perfect) = .65f;
            return r;
        }
        for (int i = 0; i < 2; ++i) {
            double age = g.beat - g.strokes[i].at;
            if (age >= 0 && age <= Game::Stroke::duration)
                r.touch[i] = float(age);
        }
        const double sinceTap = g.beat - g.palm.at;
        r.palmJoy = ramp(sinceTap / .15) * (1 - ramp((sinceTap - 1.4) / 1.1));
        r.heartAge = g.palm.age(g.palmPoseBeat());
        if (r.heartAge >= 0)
            r.palmJoy =
                std::max(r.palmJoy, ramp((r.heartAge - .96) / .68) * (1 - ramp((r.heartAge - 3.34) / .91)));
        if (r.heartAge >= 0 && g.palm.caught()) {
            // Use song seconds so the wink remains legible at high BPM,
            // freezes on pause, and yields to the next imported phrase.
            double t = g.seconds(g.beat - g.palm.caughtAt);
            r.catchWink = ramp(t / .075) * (1 - ramp((t - .52) / .14));
            if (g.localBpm > 0)
                r.catchWink *= 1 - ramp((r.heartAge - 3.98) / .27);
        }
        r.chorus = g.chorusAt(g.beat);
        r.variant = g.variant;
        r.solo = g.soloAt(g.beat);
        r.weave = weaveAt(g);
        r.previousRoute = g.previousRoute;
        r.routeMix = ramp((g.beat - g.chosenAt) / .7);
        if (g.gate < g.musicEnd)
            r.choice = ramp(g.beat - g.gate + 4);
        // Ease out after an unanswered cue too. The next target is exactly
        // sixteen beats away, even for short imported tracks.
        if (g.gate >= 22 && g.gate - 16 < g.musicEnd && g.chosenAt < g.gate - 16 - g.headWindow())
            r.choice = std::max(r.choice, 1 - ramp((g.beat - (g.gate - 16) - g.headWindow()) / .65));
        if (g.route)
            r.choice = std::max(r.choice, 1.f - ramp(g.beat - g.chosenAt));
        if (g.headGrade == 3) {
            double t = g.beat - g.headAt;
            r.cheer = ramp(t / .2) * (1.f - ramp(t / 1.3));
        }
        if (g.returns && !g.headSide) {
            auto since = g.beat - g.flash;
            r.highFive = ramp(since / .34) * (1 - ramp((since - .55) / 1.25));
        }
        for (auto hit : g.hits)
            if (!hit.grade)
                r.perfect = std::max(r.perfect, 1.f - ramp((g.beat - hit.beat) / .7));
        for (auto hit : g.hits) {
            double t = g.beat - hit.beat;
            if (hit.grade == 3)
                r.cheer = std::max(r.cheer, ramp(t / .2) * (1.f - ramp(t / 1.3)));
        }
        return r;
    }
};

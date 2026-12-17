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
        if (g.gate < g.musicEnd)
            r.choice = ramp(g.beat - g.gate + 4);
        if (g.route)
            r.choice = std::max(r.choice, 1.f - ramp(g.beat - g.chosenAt));
        if (g.returns && !g.headSide) {
            auto since = g.beat - g.flash;
            r.highFive = ramp(since / .20) * (1 - ramp((since - .55) / 1.25));
        }
        for (auto hit : g.hits)
            if (!hit.grade)
                r.perfect = std::max(r.perfect, 1.f - ramp((g.beat - hit.beat) / .7));
        if (g.grade == 3)
            r.cheer = 1.f - ramp((g.beat - g.last) / 1.3);
        return r;
    }
};

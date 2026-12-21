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

    // Land on the next downbeat, hold the pose and then clear the next
    // cue. An imported refrain can follow the last wall immediately.
    static void finishWeave(const Game& g, const Game::Weave& last, Reaction::Weave& w, ChorusMove& solo) {
        double age = g.beat - last.judgedAt;
        for (int beat = last.beat + 1; beat <= last.beat + 3; ++beat) {
            if (!g.chorusAt(beat))
                continue;
            // Use the incoming lead hand and release it before a high five.
            w.finish = ramp(age / .62) * (1 - ramp((w.count - 9.) / .5));
            if (w.finish > 0) {
                const auto upcoming = g.soloAt(beat);
                solo.style = upcoming.style;
                solo.hand = upcoming.hand;
                solo.turn *= 1 - w.finish;
                solo.angle *= 1 - w.finish;
                solo.reach *= 1 - w.finish;
                solo.pose += (1 - solo.pose) * w.finish;
            }
            return;
        }
        w.finish = ramp(age / .85) * (1 - ramp((w.count - 9.7) / 1.15));
        if (w.finish > 0) {
            // On the third pass return to the song's signature pose.
            constexpr int offsets[] = {3, 7, 0};
            const int song = g.localBpm > 0 ? g.localStyle : g.id;
            solo.style = (song + offsets[w.phrase % std::size(offsets)]) % std::size(songs);
            solo.hand = -w.lead;
            solo.pose = w.finish;
        }
    }

    // A phrase takes its opening count and handedness from the chart.
    // Judgements change the energy of a step, never its timing.
    static Reaction::Weave weaveAt(const Game& g, ChorusMove& solo) {
        auto first = std::lower_bound(g.weaves.begin(), g.weaves.end(), g.beat - 3,
                                      [](const Game::Weave& w, double b) { return w.beat < b; });
        if (first == g.weaves.end())
            return {};
        first -= (first - g.weaves.begin()) % 4;
        const float count = float(g.beat - first->beat + 2);
        if (count <= 0 || count >= 11 || g.weaves.end() - first < 4)
            return {};

        // One continuous side-to-side arc over eight counts. The hips
        // pass through the downbeats and turn back on the intervening beats.
        const float phase = (count - 1) * circleRad / 8;
        const float side = first->side * std::sin(phase);
        const float turn = first->side * std::cos(phase);
        // Let the knees spring back between the two bass accents.
        const float dip = ramp((count - 2) / 2) * (1 - ramp((count - 6) / 2));
        const float rebound = .5f - .5f * std::cos((count - 4) * circleRad / 2);
        Reaction::Weave w{ramp((count - .95) / .95) * (1 - ramp((count - 8) / 1.5)),
                          side,
                          dip * (1 - .52f * rebound),
                          turn,
                          count,
                          float(first->side)};
        w.phrase = int((first - g.weaves.begin()) / 4);
        // Sample the last resolved cue on the song clock. The same frame
        // can be drawn twice or held on pause without advancing the streak.
        for (auto it = first; it != first + 4; ++it) {
            if (it->judgedAt < 0 || it->judgedAt > g.beat)
                break;
            double age = g.beat - it->judgedAt;
            float blend = ramp(age / .44);
            w.drive = (w.streak + (it->streak - w.streak) * blend) / 3.f;
            w.streak = it->streak;
        }
        if (w.streak == 4)
            finishWeave(g, first[3], w, solo);
        w.amount *= 1 - w.finish;
        w.drive = std::min(1.f, w.drive) * w.amount;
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
        // Pose only the rendered singer. Palm judgement uses the chart.
        r.weave = weaveAt(g, r.solo);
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

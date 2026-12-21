#pragma once
#include "live_meter.hpp"
#include "chorus.hpp"
#include <array>
#include <vector>
#include <cmath>
#include <algorithm>
#include <cstdint>
#include <string>
#include <stdexcept>

struct Song {
    const char* title;
    int bpm, key;
    std::array<int, 4> roots;
    std::array<int, 8> hook;
    unsigned accent;
};
inline const Song songs[] = {{"Lemon Orbit", 108, 62, {0, 7, 9, 5}, {4, 7, 9, 7, 12, 11, 9, 7}, 0xffda55},
                             {"Poolside FM", 112, 60, {5, 7, 4, 9}, {9, 12, 14, 16, 14, 12, 9, 7}, 0x48eaff},
                             {"Peach Radio", 116, 65, {0, 5, 7, 0}, {12, 7, 4, 7, 9, 5, 4, 2}, 0xff8297},
                             {"Velvet Sky", 120, 59, {9, 5, 0, 7}, {9, 11, 12, 16, 14, 11, 7, 4}, 0xba90ff},
                             {"Bubble Rush", 126, 63, {5, 4, 9, 7}, {12, 16, 19, 16, 14, 9, 12, 7}, 0x54ffc8},
                             {"Moon Taxi", 132, 57, {2, 7, 0, 9}, {5, 9, 12, 9, 11, 14, 7, 4}, 0xffa451},
                             {"Pixel Picnic", 138, 64, {0, 4, 5, 7}, {7, 12, 7, 16, 12, 9, 11, 14}, 0xa8ff51},
                             {"Star Relay", 144, 61, {9, 7, 5, 0}, {16, 12, 9, 7, 11, 7, 5, 7}, 0xff69d2},
                             {"Neon Comet", 150, 60, {5, 9, 2, 7}, {9, 16, 12, 19, 17, 14, 12, 11}, 0x49baff},
                             {"Supernova", 160, 62, {9, 5, 7, 4}, {12, 11, 9, 16, 14, 12, 19, 16}, 0xff5578}};
inline constexpr const char* difficulties[] = {"EASY", "NORMAL", "HARD"};
constexpr int rate = 44100, endBeat = 104;
constexpr float circleRad = 6.28318530718f;
struct Note {
    double beat;
    int lane;
    bool done = false;
    double duration = 0;
    bool holding = false;
    int headGrade = -1;
    double end() const { return beat + duration; }
};
inline std::vector<Note> chart(int id, int difficulty = 1) {
    if (difficulty < 0 || difficulty > 2)
        throw std::out_of_range("Unknown chart difficulty");
    std::vector<Note> out;
    // Give each finger a full beat between a tail (or tap) and the next head.
    std::array<double, 4> ready{};
    auto add = [&](double beat, int lane, double duration = 0.) {
        for (int k = 0; k < 4; ++k) {
            int candidate = (lane + k) % 4;
            // X+B and A+Y are opposite buttons. Avoid reaching across a
            // sustained gamepad button, including on its release beat.
            if (beat >= ready[candidate] && ready[3 - candidate] < beat + 1) {
                out.push_back({beat, candidate, false, duration});
                ready[candidate] = beat + duration + 1;
                return;
            }
        }
        throw std::logic_error("No free lane for chart note");
    };
    auto strike = [&](double beat, int lane, bool pair, double duration = 0.) {
        if (pair && (ready[lane] > beat || ready[lane ^ 2] > beat))
            lane ^= 1; // switch between D+J and F+K, adjacent buttons on XInput
        add(beat, lane, duration);
        if (pair)
            add(beat, lane ^ 2);
        return lane;
    };
    constexpr double lengths[] = {2, 1.5, 1, 2.5, 1.5, 2};
    const bool hard = difficulty == 2;
    int pairInterval = id < 3 ? 96 : id < 7 ? 24 : 16;
    for (int i = 0; i < 96; i++) {
        double beat = 4. + i;
        int lane = (songs[id].hook[i % 8] + i / 8 + id + i) % 4;
        if (difficulty == 0) {
            // Leave space to release the hold and move into each LEAN cue.
            int step = i % 16;
            if (step != 5 && step != 7 && step != 9 && step != 15)
                add(beat, lane, step == 4 ? 1.5 : 0.);
            continue;
        }
        bool pair = hard ? i % 8 == 2 : i % pairInterval == 10;
        lane = strike(beat, lane, pair, i % 8 == 4 ? lengths[i / 8 % 6] : 0.);
        // Keep the original NORMAL accents. HARD adds eighth-note runs
        // around each hold and a two-key pickup into the next two bars.
        bool upbeat = (i % 8 == 2 && i > 2 && (!pair || id >= 7)) || i == 88 || i % 8 == 6 ||
                      (id >= 3 && i % 4 == 1) || (id >= 7 && i % 4 == 3);
        if (hard ? i % 8 != 4 : upbeat)
            strike(beat + .5, (lane + 1 + i % 3) % 4, hard && i % 8 == 7);
    }
    return out;
}
// Calibrate from a complete, tracked stereo pair. Losing tracking invalidates
// both the last reading and the origin; it must never award a stale bonus.
struct Lean {
    bool ready = false;
    float neutral = 0, mm = 0, neutralHeight = 0, downMM = 0;
    void sample(bool tracked, float left, float right, float height = 0) {
        const float x = (left + right) * .5f;
        if (!tracked || !std::isfinite(x - neutral) || !std::isfinite(neutralHeight - height)) {
            *this = Lean{};
            return;
        }
        if (!ready) {
            neutral = x;
            neutralHeight = height;
            ready = true;
        }
        mm = x - neutral;
        downMM = neutralHeight - height;
    }
};
// Shared dimensions for the dancer, podium and keyboard, in panel mm.
constexpr float footY = -21.5f, footZ = -9.f;
// The stand is tilted 25 degrees. Moving along its floor changes panel Y
// as well as Z. This transform is shared by both eyes, never applied to the
// note highway or the viewer's calibrated projection.
struct Placement {
    int depth = 1, size = 0;
    float extraHeight = 0; // Transient staging in mm. Never saved to the size preset.
    // Nominal travel towards the viewer. The posed mesh can require a
    // little extra space for a raised hand, especially at 110% scale.
    float slide() const { return depth == 0 ? -4.8f : depth == 2 ? 8.8f : 5.6f; }
    float y() const { return footY - .46630766f * slide(); }
    float z() const { return footZ + slide(); }
    int percent() const { return size == 1 ? 110 : size == 2 ? 90 : 100; }
    float height() const { return .65f * percent() + extraHeight; }
    float frontLimit() const { return 27.f + depth * 3.5f; }
};
struct Flight {
    static constexpr float flightBeats = 4.75f;
    // Panel millimetres. The timing plate and the arriving head share one
    // plane. The lower key faces tilt back towards the foot of the display.
    static constexpr float keyboardY = -48.f, keyboardZ = 6.4f;
    static constexpr float capZ = 3.6f, capTilt = .24f, pressDepth = .35f;
    static float fraction(double now, double beat) { return 1.f - float(beat - now) / flightBeats; }
    static float capY(bool wide) { return keyboardY - (wide ? 9.6f : 8.2f); }
    static float drop(float t, bool wide) { return (t - 1) * ((wide ? 14.5f : -13.5f) - keyboardY); }
    static float spread(float t, bool wide = false) {
        if (t > 1)
            return (wide ? 40.f : 15.f) * (1 + .01f * drop(t, wide));
        return wide ? 13.5f + 26.5f * t : 6.f + 9.f * t;
    }
    static float x(int lane, float t, bool wide = false) { return (lane - 1.5f) * spread(t, wide); }
    static float y(float t, bool wide = false) { return keyboardY - drop(t, wide); }
    static float z(float t, bool wide = false) {
        // A late note follows the deck back under the keys, never farther
        // out into the limited space at the lower edge of the panel.
        return t <= 1 ? keyboardZ + (t - 1) * (keyboardZ + 44.f) : keyboardZ - .64f * drop(t, wide);
    }
};
struct Game {
    LiveMeter live;
    // Optional audience interaction. A two-hand offer still belongs to one
    // bar and can trigger just once. It is independent of scored head cues.
    struct PalmTap {
        int count = 0, side = 0, streak = 0, finales = 0;
        double at = -10, changedAt = -10, finaleAt = -10, duration = 0;
        int catchSide = 0, catches = 0;
        double caughtAt = -10;
        static constexpr float catchOpen = 2.9f, catchClose = 3.44f, catchMM = 17.f;
        bool caught() const { return caughtAt >= 0; }
        bool aligned(float lean, bool tracked, int manual) const {
            if (!catchSide || manual == conflict)
                return false;
            if (manual)
                return (manual < 0 ? -1 : 1) == catchSide;
            return tracked && std::isfinite(lean) && std::abs(lean - catchSide * catchMM) <= tolerance;
        }
        // The viewer can settle into the ring before the heart arrives.
        // Always check the live position, never a previous tracking sample.
        void receive(double b, float lean, bool tracked, int manual) {
            if (!catchSide || caught())
                return;
            float t = age(b);
            if (t >= catchOpen && t <= catchClose && aligned(lean, tracked, manual)) {
                caughtAt = b;
                ++catches;
            }
        }
        float previous = 0;
        static constexpr int goal = 3;
        static constexpr float span = 4.25f, release = 2.15f;
        static float ease(double t) {
            float u = float(std::clamp(t, 0., 1.));
            return u * u * (3 - 2 * u);
        }
        // The last four beats of the built-in track are the curtain call.
        // Shorter imported endings compress the pose, never extend playback.
        float age(double b) const {
            if (!duration || b < finaleAt || b >= finaleAt + duration)
                return -1;
            return float((b - finaleAt) * span / duration);
        }
        float steps(double b) const {
            float u = ease((b - changedAt) / 1.25);
            float level = previous + (streak - previous) * u;
            if (streak == goal)
                level *= 1 - ease(((b - finaleAt) / duration - .77) / .23);
            return level;
        }
        void change(int next, double b) {
            previous = steps(b);
            changedAt = b;
            streak = next;
        }
        void hit(int direction, double b, double end) {
            change(streak % goal + 1, b);
            ++count;
            side = direction;
            at = b;
            if (streak == goal) {
                ++finales;
                finaleAt = std::clamp(std::floor(b / 4) * 4 + 3.5, b, std::max(b, end - span - .05));
                duration = std::min(double(span), end - finaleAt);
            }
        }
        static constexpr float open = .75f, tolerance = 5.f;
        bool consumed(double now) const { return std::floor(at / 4) == std::floor(now / 4); }
        // Project the posed hand onto the same mm scale as the head rail.
        // Keep even a small avatar's hands outside the neutral band.
        static float target(int side, float handX) {
            return side * std::clamp(1.5f * side * handX, 15.f, 19.f);
        }
    } palm;
    int difficulty = 1;
    int id = 0, hp = 100, score = 0, combo = 0, best = 0, counts[4] = {}, bonus = 0, grade = -1, hitLane = 0;
    double beat = 0, last = -10, flash = -10, fever = -10;
    // Each side of a chord gets its own grace interval. A late press must
    // not pay twice or consume the next eighth note on a different lane.
    std::array<double, 4> expired{-10, -10, -10, -10};
    struct Hit {
        double beat = -10;
        int grade = 3, chain = 0;
    };
    std::array<Hit, 4> hits{};
    struct Stroke {
        double at = -10;
        unsigned lanes = 0;
        int route = 0;
        static constexpr double contact = .5, duration = 1.25;
    };
    std::array<Stroke, 2> strokes{};
    void volley(int lane) {
        // The performer's right hand is on the viewer's left. Chords on
        // the same side converge on one palm. Never restart a swing halfway.
        auto& strike = strokes[lane < 2 ? 1 : 0];
        if (beat - strike.at >= .93)
            strike = {beat, 1u << lane, route};
        else if (beat - strike.at < .1)
            strike.lanes |= 1u << lane;
    }
    // A head phrase starts at a side target and resolves at the centre.
    // If the side was hit with a key, releasing that key counts as centre.
    int gate = 12, route = 0, previousRoute = 0; // Left = LOVE, right = BEAT. Last choice is the finale.
    double chosenAt = -10, linkAt = -10, linkUntil = -10;
    int progress = 0, links = 0;
    int goal() const { return route < 0 ? 3 : 2; }
    bool linking() const { return route && beat < linkUntil && progress < goal(); }
    bool starClear() const {
        return over() && !failed() && live.total && 10LL * live.successes >= 9LL * live.total;
    }
    enum class Wall { Side, Center, Duck, Rise, Weave };
    Wall lastWall = Wall::Side;
    // The four corners of a U in viewer space, one pose every two beats.
    // Keep the complete phrase for the dancer even if a target was missed.
    struct Weave {
        int beat, side, step;
        double judgedAt = -1;
        int streak = 0; // Consecutive clears within this four-wall phrase.
        bool low() const { return step == 2 || step == 3; }
    };
    std::vector<Weave> weaves;
    size_t nextWeave = 0;
    int weavesCleared = 0;
    std::vector<int> ducks;
    size_t nextDuck = 0;
    int rise = 0, ducksCleared = 0, rises = 0;
    bool manualRise = false;
    static constexpr float duckMM = 18, uprightMM = 7;

    // Use the rest between lateral pairs. Keep each group complete and
    // leave the refrain and optional hand interactions to the singer.
    void prepareGates() {
        gate = std::clamp(int(musicEnd - 4.5), 6, 12);
        weaves.clear();
        nextWeave = 0;
        ducks.clear();
        nextDuck = 0;
        for (int bar = 16; bar + (difficulty ? 8 : 6) <= musicEnd - .5; bar += 16) {
            int first = bar + (difficulty == 2 ? 2 : difficulty == 1 ? 4 : 6);
            int last = bar + (difficulty ? 8 : 6);
            bool clear = true;
            for (int i = first - 4; i <= last; ++i)
                if (chorusAt(i) >= .7f) {
                    clear = false;
                    break;
                }
            if (!clear)
                continue;
            if (difficulty == 2) {
                // Mirror each playable phrase, even when an imported
                // chorus has displaced the intervening group.
                const int song = localBpm > 0 ? localStyle : id;
                const int start = (song + weaves.size() / 4) % 2 ? 1 : -1;
                for (int i = 0; i < 4; ++i)
                    weaves.push_back({first + 2 * i, i < 2 ? start : -start, i + 1});
            } else
                ducks.push_back(first);
        }
    }
    int home = 0, returns = 0, headPoints = 0, headSide = 0;
    bool manualHome = false;
    static constexpr float sideMM = 18, homeMM = 7;
    int approachSide = 0;
    bool approachManual = false;
    static constexpr int conflict = 1; // Both manual directions held. Never count as center.
    int headGrade = -1, headCounts[4]{}, headErrorMs = 0;
    int dodgesCleared() const { return bonus + returns + ducksCleared + rises + weavesCleared; }
    double headAt = -10;
    static int timingGrade(double error) {
        return error <= .045001 ? 0 : error <= .090001 ? 1 : error <= hitWindow ? 2 : 3;
    }
    double headWindow() const { return hitWindow * tempo() / 60; }
    static constexpr double hitWindow = .130001; // seconds
    static constexpr int rankPoints[] = {460, 670, 830, 940};
    std::vector<Note> notes;
    // For a local recording, beat 4 is frame zero of the source. The last
    // playable beat and the end of the results lead-out are distinct.
    double localBpm = 0, musicEnd = 100, finishBeat = endBeat;
    // Built-in tracks double the lead and add sixteenth hats for bars 17-24.
    // Imported weights start at the first audio sample after the count-in.
    std::vector<float> highlights;
    int variant = 0, localStyle = 0;
    float chorusAt(double b) const {
        if (!std::isfinite(b) || b < 4 || b >= musicEnd)
            return 0;
        auto ease = [](double t) {
            float u = float(std::clamp(t, 0., 1.));
            return u * u * (3 - 2 * u);
        };
        if (localBpm <= 0)
            return ease((b - 67.5) * 2) * ease(100 - b);
        double i = b - 4;
        if (i + 1 >= highlights.size())
            return 0;
        size_t k = size_t(i);
        return highlights[k] + (highlights[k + 1] - highlights[k]) * ease(i - k);
    }
    ChorusMove soloAt(double b) const {
        static_assert(std::size(ChorusMove::bars) == std::size(songs));
        float power = chorusAt(b);
        if (power <= 0 || (localBpm <= 0 && b < 68))
            return {};
        int bar = int(b / 4) - 1;
        int start = (bar + 1) * 4;
        // Reserve the bar after a successful trio for the gift. In an
        // import this may otherwise start a spin or a fourth invitation.
        if (palm.streak == PalmTap::goal && start == int(palm.at / 4) * 4 + 4)
            return {};
        bool fullBar = true;
        if (localBpm > 0)
            for (int i = 0; i <= 4; ++i)
                fullBar &= chorusAt(start + i) >= .7f;
        return ChorusMove::sample(localBpm > 0 ? localStyle : id, variant, bar, float(b - start), power,
                                  fullBar);
    }
    // The centre of each reach plateau is on a whole beat. Use the same
    // eligibility rule for invitations, collisions and skipped-frame misses.
    bool palmOffered(double b) const {
        int bar = int(b / 4);
        return soloAt(4 * bar + (bar % 4 == 0 ? 3 : 2)).reach >= PalmTap::open;
    }
    // Hold the arms-open pose through the last chord. Particles keep
    // running on real song time, and imported songs resume their dance.
    double palmPoseBeat() const {
        return localBpm <= 0 && palm.finales ? std::min(beat, palm.finaleAt + 3.25) : beat;
    }
    ChorusMove palmCue() const {
        if (over() || palm.consumed(beat) || !palmOffered(beat))
            return {};
        // Lead the hand by a fraction of a beat, but never invite a touch
        // for a weak or fading highlight that doesn't open the palm.
        auto move = soloAt(beat);
        if (move.reach >= PalmTap::open)
            return move;
        auto next = soloAt(beat + .8);
        return next.reach >= PalmTap::open ? next : ChorusMove{};
    }
    bool meetPalm(float lean, bool tracked, int manual, float rightX, float leftX) {
        if (over() || palm.consumed(beat) || manual == conflict ||
            (!manual && (!tracked || !std::isfinite(lean))))
            return false;
        const auto move = soloAt(beat);
        int side = (manual ? manual : lean) < 0 ? -1 : 1;
        float x = side > 0 ? rightX : leftX;
        if (move.reach < PalmTap::open || !palmOffered(beat) || !move.offers(side) || !std::isfinite(x))
            return false;
        if (!manual && std::abs(lean - PalmTap::target(side, x)) > PalmTap::tolerance)
            return false;
        palm.hit(side, beat, finishBeat);
        if (palm.streak == PalmTap::goal) {
            // Never displace a scored wall in imported music.
            // Keep the ordinary gift if there isn't time for a clear invitation.
            bool free = !dodgeBeat() || dodgeBeat() > palm.finaleAt + palm.duration + 4;
            palm.catchSide = free && palm.duration >= 2.0 ? -side : 0;
            palm.caughtAt = -10;
        }
        return true;
    }
    double tempo() const { return localBpm > 0 ? localBpm : songs[id].bpm; }
    bool noFail() const { return difficulty == 0; }
    bool failed() const { return !noFail() && hp <= 0; }
    bool over() const { return failed() || beat >= finishBeat; }
    int rank() const {
        if (notes.empty())
            return 0;
        int result = 0;
        for (int points : rankPoints)
            result += score >= int64_t(notes.size()) * points;
        return result;
    }
    void start(int song, int difficulty = 1) {
        *this = Game{};
        id = song;
        this->difficulty = difficulty;
        notes = chart(id, difficulty);
        prepareGates();
    }
    double seconds(double beats) const { return beats * 60 / tempo(); }
    bool holding(int lane) const {
        return std::any_of(notes.begin(), notes.end(),
                           [lane](const Note& n) { return n.lane == lane && n.holding; });
    }
    // Only the source of a judgement differs. Both kinds affect the combo,
    // life meter, recent hit rate, STAR eligibility and the result breakdown.
    void award(int g, int points) {
        live.record(g, beat);
        score = std::max(0, score + points);
        if (g == 3) {
            hp = std::max(0, hp - 10);
            combo = 0;
            if (linking() && route < 0)
                progress = 0;
            return;
        }
        best = std::max(best, ++combo);
        if (combo % 8 == 0)
            fever = beat;
        if (!g)
            hp = std::min(100, hp + 1);
    }
    void judge(int g, int lane) {
        grade = g;
        last = beat;
        hitLane = lane;
        counts[g]++;
        hits[lane] = {beat, g, g == 3 ? 0 : combo + 1};
        // Only completed judgements count, including the tail of a hold.
        // LOVE builds a streak. BEAT collects perfect timings in any order.
        if (linking()) {
            if (route < 0)
                progress = g == 3 ? 0 : progress + 1;
            else if (g == 0)
                ++progress;
            if (progress == goal()) {
                ++links;
                linkAt = beat;
                score += 1000;
            }
        }
        constexpr int points[] = {1000, 600, 300, 0};
        award(g, points[g]);
    }
    void finishHold(Note& n) {
        n.holding = false;
        n.done = true;
        judge(seconds(n.end() - beat) <= .090001 ? n.headGrade : 3, n.lane);
    }
    void release(int lane) {
        if (over())
            return;
        for (auto& n : notes)
            if (n.lane == lane && n.holding) {
                finishHold(n);
                return;
            }
    }
    // A new tracking origin cannot complete a movement from the previous one.
    // This can also be called while the song clock is paused.
    void loseTracking() {
        if (!approachManual)
            approachSide = 0;
        if (!manualHome)
            home = 0;
        if (!manualRise)
            rise = 0;
    }

    void judgeHead(int side, bool manual = false, bool held = false) {
        approachSide = 0;
        const int at = dodgeBeat();
        lastWall = dodgeKind();
        double dt = held ? 0 : seconds(beat - at);
        headGrade = side == 0 ? 3 : timingGrade(std::abs(dt));
        headAt = beat;
        headErrorMs = int(std::lround(dt * 1000));
        ++headCounts[headGrade];
        constexpr int sidePoints[] = {1500, 900, 450, -500}, otherPoints[] = {500, 300, 150, -500};
        headPoints = (lastWall == Wall::Side ? sidePoints : otherPoints)[headGrade];
        award(headGrade, headPoints);
        const bool success = headGrade < 3;
        switch (lastWall) {
        case Wall::Weave: {
            auto& cue = weaves[nextWeave];
            cue.judgedAt = beat;
            const int previous = cue.step > 1 && nextWeave ? weaves[nextWeave - 1].streak : 0;
            cue.streak = success ? previous + 1 : 0;
            ++nextWeave;
            weavesCleared += success;
            return;
        }
        case Wall::Duck:
            ++nextDuck;
            if (success) {
                ++ducksCleared;
                if (difficulty) {
                    rise = at + 4;
                    manualRise = manual;
                }
            }
            return;
        case Wall::Rise:
            rise = 0;
            rises += success;
            return;
        case Wall::Center:
            home = 0;
            if (success) {
                flash = beat;
                ++returns;
                headSide = 0;
            }
            return;
        case Wall::Side:
            gate += 16;
            break;
        }
        if (!success)
            return;
        flash = beat;
        ++bonus;
        previousRoute = route;
        route = headSide = side;
        chosenAt = beat;
        linkUntil = std::min(musicEnd, gate - headWindow());
        progress = 0;
        const int back = std::min(at + 4, int(musicEnd - .5));
        if (back > at) {
            home = back;
            manualHome = manual;
        }
    }

    int duckBeat() const {
        return nextDuck < ducks.size() && ducks[nextDuck] < musicEnd ? ducks[nextDuck] : 0;
    }
    const Weave* weave() const {
        if (home || rise || nextWeave >= weaves.size())
            return nullptr;
        const auto& cue = weaves[nextWeave];
        return cue.beat < gate && cue.beat < musicEnd ? &cue : nullptr;
    }
    int dodgeBeat() const {
        if (home || rise)
            return home ? home : rise;
        if (auto cue = weave())
            return cue->beat;
        const int duck = duckBeat();
        if (duck && duck < gate)
            return duck;
        return gate < musicEnd ? gate : 0;
    }
    Wall dodgeKind() const {
        if (home)
            return Wall::Center;
        if (rise)
            return Wall::Rise;
        if (weave())
            return Wall::Weave;
        return duckBeat() && duckBeat() < gate ? Wall::Duck : Wall::Side;
    }
    // A nonzero value means the head is safe. Only a lateral wall selects a route.
    int dodgeRoute(float lean, bool tracked, int manual, float downMM = 0, bool duck = false) const {
        if (manual == conflict)
            return 0;
        if (auto cue = weave()) {
            // A held shoulder/key supplies the whole pose, just as it
            // does between button timestamps without a fresh XR sample.
            if (manual)
                return float(manual) * cue->side >= sideMM && duck == cue->low() ? cue->side : 0;
            if (!tracked || !std::isfinite(lean) || lean * cue->side < sideMM)
                return 0;
            const bool height =
                duck ? cue->low()
                     : std::isfinite(downMM) && (cue->low() ? downMM >= duckMM : downMM <= uprightMM);
            return height ? cue->side : 0;
        }
        if (dodgeKind() == Wall::Duck)
            return duck || (tracked && std::isfinite(downMM) && downMM >= duckMM);
        if (rise)
            return !duck && (manualRise || (tracked && std::isfinite(downMM) && downMM <= uprightMM));
        if (home && !manualHome && manual)
            return 0;
        const bool buttons = manual || (home && manualHome);
        if (!buttons && (!tracked || !std::isfinite(lean)))
            return 0;
        const float position = buttons ? float(manual) : lean;
        if (home)
            return std::abs(position) <= homeMM ? headSide : 0;
        return std::abs(position) >= sideMM ? (position < 0 ? -1 : 1) : 0;
    }
    void headBeat(float lean, bool tracked, int manual, float downMM = 0, bool duck = false) {
        if (over())
            return;
        if (manual != conflict)
            palm.receive(beat, lean, tracked, manual);
        const int at = dodgeBeat();
        if (!at || std::abs(beat - at) > headWindow())
            return;
        // Judge the passage, not the first movement. A safe position on both
        // sides of the beat still earns PERFECT across a slow display frame.
        const int side = dodgeRoute(lean, tracked, manual, downMM, duck);
        const bool buttons = dodgeKind() == Wall::Duck ? duck
                             : rise                    ? manualRise
                                                       : manual || (home && manualHome);
        if (beat < at) {
            approachSide = side;
            approachManual = buttons;
        } else if (side)
            judgeHead(side, buttons, side == approachSide && approachManual == buttons);
        else
            approachSide = 0;
    }

    void tick(double b, float lean, bool tracked = true, int manual = 0, float downMM = 0,
              bool duck = false) {
        if (!tracked)
            loseTracking();
        advance(b);
        headBeat(lean, tracked, manual, downMM, duck);
    }
    void advance(double b) {
        if (over() || !std::isfinite(b))
            return;
        // A missed tap may expire before the tail of an earlier hold. Process
        // both at their own deadlines even when a frame spans several of them.
        const double target = std::max(beat, b);
        // Close the offer only after the fingers have withdrawn. Crossing
        // an entire bar in one update must not silently preserve a chain.
        if (palm.streak && palm.streak < PalmTap::goal) {
            for (double close = std::floor((beat + .5) / 4) * 4 + 3.5;
                 close <= target && close < musicEnd + 4; close += 4)
                if (!palm.consumed(close) && palmOffered(close)) {
                    palm.change(0, close);
                    break;
                }
        }
        const double grace = hitWindow * tempo() / 60;
        struct Event {
            double at;
            Note* note;
        };
        std::vector<Event> due;
        for (auto& n : notes) {
            if (n.done)
                continue;
            if (n.holding && target >= n.end())
                due.push_back({n.end(), &n});
            else if (!n.holding && target > n.beat + grace)
                due.push_back({n.beat + grace, &n});
        }
        // Expire missed head cues in the same ordered queue as key releases.
        // A missed side consumes its entire phrase, with no second penalty.
        if (rise && target > rise + grace)
            due.push_back({rise + grace, nullptr});
        for (size_t i = nextDuck; i < ducks.size() && ducks[i] < musicEnd && target > ducks[i] + grace; ++i)
            due.push_back({ducks[i] + grace, nullptr});
        for (size_t i = nextWeave; i < weaves.size(); ++i) {
            const int at = weaves[i].beat;
            if (at >= musicEnd || target <= at + grace)
                break;
            due.push_back({at + grace, nullptr});
        }
        if (home && target > home + grace)
            due.push_back({home + grace, nullptr});
        for (int at = gate; at < musicEnd && target > at + grace; at += 16)
            due.push_back({at + grace, nullptr});
        // At an exact tie the hold succeeds first: a tap is still playable
        // on its boundary. Keep chart order within the same kind of event.
        std::stable_sort(due.begin(), due.end(), [](const Event& a, const Event& b) {
            return a.at == b.at ? (a.note && a.note->holding) > (b.note && b.note->holding) : a.at < b.at;
        });
        for (const auto& event : due) {
            beat = event.at;
            if (!event.note) {
                judgeHead(0);
                if (failed())
                    return;
                continue;
            }
            auto& n = *event.note;
            if (n.holding) {
                finishHold(n);
            } else {
                expired[n.lane] = n.beat;
                n.done = true;
                judge(3, n.lane);
                if (failed())
                    return;
            }
        }
        beat = target;
    }
    // One down-edge mask per input timestamp, in D/F/J/K bit order.
    // Reserve correct lanes before a wrong button can consume their notes.
    void pressMask(unsigned lanes) {
        if (over() || !lanes)
            return;
        unsigned matches = 0;
        for (const auto& n : notes)
            if (!n.done && !n.holding && std::abs(seconds(beat - n.beat)) <= hitWindow)
                matches |= 1u << n.lane;
        for (unsigned group : {lanes & matches, lanes & ~matches})
            for (int lane = 0; lane < 4; ++lane)
                if (group & (1u << lane))
                    press(lane);
    }
    void press(int lane) {
        if (over() || holding(lane))
            return;
        Note* nearest = nullptr;
        double diff = hitWindow;
        for (auto& n : notes)
            if (!n.done && !n.holding) {
                double d = std::abs(seconds(beat - n.beat));
                // Two timing windows can overlap on eighth notes. Prefer the
                // matching lane, then choose its closest unresolved note.
                if (d > hitWindow)
                    continue;
                if (!nearest || (n.lane == lane && nearest->lane != lane) ||
                    ((n.lane == lane) == (nearest->lane == lane) && d < diff)) {
                    nearest = &n;
                    diff = d;
                }
            }
        if ((!nearest || nearest->lane != lane) && seconds(beat - expired[lane]) <= .19) {
            expired[lane] = -10;
            return;
        }
        expired[lane] = -10;
        // Outside the judgement window an early press can only resolve its
        // own lane. A repeated tap must not erase a different upcoming note.
        if (!nearest) {
            for (auto& n : notes)
                if (!n.done && !n.holding && n.lane == lane && seconds(n.beat - beat) < .19) {
                    n.done = true;
                    break;
                }
            judge(3, lane);
            return;
        }
        int g = nearest->lane != lane ? 3 : timingGrade(diff);
        if (g != 3)
            volley(lane);
        if (nearest->duration > 0 && g != 3) {
            // Show the hit immediately, but count the note only once, at its tail.
            nearest->holding = true;
            nearest->headGrade = g;
            hits[lane] = {beat, g};
            return;
        }
        nearest->done = true;
        judge(g, lane);
    }
};

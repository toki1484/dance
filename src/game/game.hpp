#pragma once
#include "live_meter.hpp"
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
    float neutral = 0, mm = 0;
    void sample(bool tracked, float left, float right) {
        float x = (left + right) * .5f;
        if (!tracked || !std::isfinite(x)) {
            *this = Lean{};
            return;
        }
        if (!ready) {
            neutral = x;
            ready = true;
        }
        mm = x - neutral;
    }
};
// Shared dimensions for the dancer, podium and keyboard, in panel mm.
constexpr float footY = -21.5f, footZ = -9.f;
// The stand is tilted 25 degrees. Moving along its floor changes panel Y
// as well as Z. This transform is shared by both eyes, never applied to the
// note highway or the viewer's calibrated projection.
struct Placement {
    int depth = 1, size = 0;
    // Nominal travel towards the viewer. The posed mesh can require a
    // little extra space for a raised hand, especially at 110% scale.
    float slide() const { return depth == 0 ? -4.8f : depth == 2 ? 8.8f : 5.6f; }
    float y() const { return footY - .46630766f * slide(); }
    float z() const { return footZ + slide(); }
    int percent() const { return size == 1 ? 110 : size == 2 ? 90 : 100; }
    float height() const { return .65f * percent(); }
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
    // Give even a three-second import a choice within the recording.
    void prepareGates() {
        if (musicEnd < 16.5)
            gate = std::clamp(int(musicEnd - 4.5), 6, 12);
    }
    int home = 0, returns = 0, headPoints = 0, headSide = 0;
    bool manualHome = false;
    static constexpr float sideMM = 18, homeMM = 7;
    static constexpr double headWindow = .45;
    static constexpr double hitWindow = .130001; // seconds
    static constexpr int rankPoints[] = {460, 670, 830, 940};
    std::vector<Note> notes;
    // For a local recording, beat 4 is frame zero of the source. The last
    // playable beat and the end of the results lead-out are distinct.
    double localBpm = 0, musicEnd = 100, finishBeat = endBeat;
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
    }
    double seconds(double beats) const { return beats * 60 / tempo(); }
    bool holding(int lane) const {
        return std::any_of(notes.begin(), notes.end(),
                           [lane](const Note& n) { return n.lane == lane && n.holding; });
    }
    void judge(int g, int lane) {
        grade = g;
        last = beat;
        hitLane = lane;
        counts[g]++;
        live.record(g, beat);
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
        if (g == 3) {
            hp = std::max(0, hp - 10);
            combo = 0;
            return;
        }
        score += g == 0 ? 1000 : g == 1 ? 600 : 300;
        best = std::max(best, ++combo);
        if (combo % 8 == 0)
            fever = beat;
        if (!g)
            hp = std::min(100, hp + 1);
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
        if (!manualHome)
            home = 0;
    }
    void headBeat(float lean, bool tracked, int manual) {
        if (!tracked)
            loseTracking();
        while (gate < beat - headWindow)
            gate += 16;
        if (home) {
            if (beat > home + headWindow) {
                home = 0;
            } else if (std::abs(beat - home) <= headWindow &&
                       (manualHome ? manual == 0 : !manual && std::abs(lean) <= homeMM)) {
                ++returns;
                score += 500;
                flash = beat;
                headPoints = 500;
                headSide = 0;
                home = 0;
            }
        }
        if (gate >= musicEnd || std::abs(beat - gate) > headWindow)
            return;
        const float position = manual ? float(manual) : lean;
        if ((!manual && !tracked) || !std::isfinite(position) || std::abs(position) < sideMM)
            return;
        score += 1500;
        ++bonus;
        flash = beat;
        headPoints = 1500;
        previousRoute = route;
        route = headSide = position < 0 ? -1 : 1;
        chosenAt = beat;
        linkUntil = std::min(musicEnd, gate + 16 - headWindow);
        progress = 0;
        int back = std::min(gate + 4, int(musicEnd - .5));
        if (back > gate) {
            home = back;
            manualHome = manual != 0;
        }
        gate += 16;
    }
    void tick(double b, float lean, bool tracked = true, int manual = 0) {
        if (over())
            return;
        // A missed tap may expire before the tail of an earlier hold. Process
        // both at their own deadlines even when a frame spans several of them.
        const double target = std::max(beat, b);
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
        // At an exact tie the hold succeeds first: a tap is still playable
        // on its boundary. Keep chart order within the same kind of event.
        std::stable_sort(due.begin(), due.end(), [](const Event& a, const Event& b) {
            return a.at == b.at ? a.note->holding > b.note->holding : a.at < b.at;
        });
        for (const auto& event : due) {
            auto& n = *event.note;
            beat = event.at;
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
        headBeat(lean, tracked, manual);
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
        int g = nearest->lane != lane ? 3 : diff <= .045001 ? 0 : diff <= .090001 ? 1 : 2;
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

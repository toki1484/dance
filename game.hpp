#pragma once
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
inline std::vector<Note> chart(int id) {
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
    constexpr double lengths[] = {2, 1.5, 1, 2.5, 1.5, 2};
    int pairInterval = id < 3 ? 96 : id < 7 ? 24 : 16;
    for (int i = 0; i < 96; i++) {
        double beat = 4. + i;
        int lane = (songs[id].hook[i % 8] + i / 8 + id + i) % 4;
        bool pair = i % pairInterval == 10;
        // One downbeat hold every two bars. Paired taps occur between holds.
        if (pair && (ready[lane] > beat || ready[lane ^ 2] > beat))
            lane ^= 1; // switch between D+J and F+K, adjacent buttons on XInput
        add(beat, lane, i % 8 == 4 ? lengths[i / 8 % 6] : 0.);
        if (pair)
            add(beat, lane ^ 2);
        bool upbeat = (i % 8 == 2 && i > 2 && (!pair || id >= 7)) || i == 88;
        if (upbeat || i % 8 == 6 || (id >= 3 && i % 4 == 1) || (id >= 7 && i % 4 == 3))
            add(beat + .5, (lane + 1 + i % 3) % 4);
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
    float slide() const { return depth == 0 ? -4.8f : depth == 2 ? 3.2f : 0.f; }
    float y() const { return footY - .46630766f * slide(); }
    float z() const { return footZ + slide(); }
    int percent() const { return size == 1 ? 110 : size == 2 ? 90 : 100; }
    float height() const { return .65f * percent(); }
    float frontLimit() const { return 27.f + depth * 3.5f; }
};
struct Flight {
    static constexpr float flightBeats = 4.75f;
    static constexpr float keyboardY = -48.f, keyboardZ = 4.2f;
    static float fraction(double now, double beat) { return 1.f - float(beat - now) / flightBeats; }
    static float spread(float t, bool wide = false) { return wide ? 13.5f + 26.5f * t : 6.f + 9.f * t; }
    static float x(int lane, float t, bool wide = false) { return (lane - 1.5f) * spread(t, wide); }
    static float y(float t, bool wide = false) {
        const float origin = wide ? 14.5f : -13.5f;
        return origin + (keyboardY - origin) * t;
    }
    static float z(float t) { return -44.f + (keyboardZ + 44.f) * t; }
};
struct Game {
    int id = 0, hp = 100, score = 0, combo = 0, best = 0, counts[4] = {}, bonus = 0, grade = -1, hitLane = 0;
    double beat = 0, last = -10, flash = -10, fever = -10;
    // Each side of a chord gets its own grace interval. A late press must
    // not pay twice or consume the next eighth note on a different lane.
    std::array<double, 4> expired{-10, -10, -10, -10};
    struct Hit {
        double beat = -10;
        int grade = 3;
    };
    std::array<Hit, 4> hits{};
    int gate = 12, side = -1;
    std::vector<Note> notes;
    bool over() const { return hp <= 0 || beat >= endBeat; }
    void start(int song) {
        *this = Game{};
        id = song;
        notes = chart(id);
    }
    double seconds(double beats) const { return beats * 60 / songs[id].bpm; }
    bool holding(int lane) const {
        return std::any_of(notes.begin(), notes.end(),
                           [lane](const Note& n) { return n.lane == lane && n.holding; });
    }
    void judge(int g, int lane) {
        grade = g;
        last = beat;
        hitLane = lane;
        counts[g]++;
        hits[lane] = {beat, g};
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
    void tick(double b, float lean) {
        if (over())
            return;
        beat = std::max(beat, b);
        for (auto& n : notes) {
            if (n.holding) {
                if (beat >= n.end())
                    finishHold(n);
            } else if (!n.done && seconds(beat - n.beat) > .130001) {
                expired[n.lane] = n.beat;
                n.done = true;
                judge(3, n.lane);
                if (!hp)
                    return;
            }
        }
        if (gate < 100 && std::abs(beat - gate) <= .45 && lean * side >= 18) {
            score += 1500;
            bonus++;
            flash = beat;
            gate += 16;
            side = -side;
        }
        while (gate < beat - .45) {
            gate += 16;
            side = -side;
        }
    }
    void press(int lane) {
        if (over() || holding(lane))
            return;
        Note* nearest = nullptr;
        double diff = .130001;
        for (auto& n : notes)
            if (!n.done && !n.holding) {
                double d = std::abs(seconds(beat - n.beat));
                // Two timing windows can overlap on eighth notes. Prefer the
                // matching lane, then choose its closest unresolved note.
                if (d > .130001)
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
        // An early fail just outside the window also resolves one note.
        if (!nearest) {
            for (auto& n : notes)
                if (!n.done && !n.holding && seconds(n.beat - beat) < .19) {
                    if (!nearest)
                        nearest = &n;
                    if (n.lane == lane) {
                        nearest = &n;
                        break;
                    }
                }
            if (nearest)
                nearest->done = true;
            judge(3, lane);
            return;
        }
        int g = nearest->lane != lane ? 3 : diff <= .045001 ? 0 : diff <= .090001 ? 1 : 2;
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

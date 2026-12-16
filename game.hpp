#pragma once
#include <array>
#include <vector>
#include <cmath>
#include <algorithm>
#include <cstdint>
#include <string>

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
};
inline std::vector<Note> chart(int id) {
    std::vector<Note> out;
    for (int i = 0; i < 96; i++) {
        auto lane = [&](int j) { return (songs[id].hook[j % 8] + j / 8 + id + j) % 4; };
        out.push_back({4. + i, lane(i)});
        if (i % 8 == 6 || (id >= 3 && i % 4 == 1) || (id >= 7 && i % 4 == 3)) {
            int extra = (lane(i) + 1 + i % 3) % 4;
            while (extra == lane(i + 1) || extra == lane(i))
                extra = (extra + 1) % 4;
            out.push_back({4.5 + i, extra});
        }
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
struct Flight {
    static constexpr float flightBeats = 3.f;
    static constexpr float keyboardY = -51.5f, keyboardZ = 2.35f;
    static float fraction(double now, double beat) { return 1.f - float(beat - now) / flightBeats; }
    static float x(int lane, float t) { return (lane - 1.5f) * 15 * (.46f + .54f * t); }
    static float y(float t) { return -23 + (keyboardY + 23) * t; }
    static float z(float t) { return -42 + (keyboardZ + 42) * t; }
};
struct Game {
    int id = 0, hp = 100, score = 0, combo = 0, best = 0, counts[4] = {}, bonus = 0, grade = -1, hitLane = 0;
    double beat = 0, last = -10, flash = -10, fever = -10;
    // One short grace interval prevents a single late press from being
    // charged twice (expired note followed by unmatched key).
    double expired = -10;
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
    void tick(double b, float lean) {
        if (over())
            return;
        beat = std::max(beat, b);
        for (auto& n : notes)
            if (!n.done && seconds(beat - n.beat) > .130001) {
                expired = n.beat;
                n.done = true;
                judge(3, n.lane);
                if (!hp)
                    return;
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
        if (over())
            return;
        Note* nearest = nullptr;
        double diff = .130001;
        for (auto& n : notes)
            if (!n.done) {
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
        if (!nearest && seconds(beat - expired) <= .19) {
            expired = -10;
            return;
        }
        // An early fail just outside the window also resolves one note.
        if (!nearest) {
            for (auto& n : notes)
                if (!n.done && seconds(n.beat - beat) < .19) {
                    n.done = true;
                    break;
                }
        } else
            nearest->done = true;
        expired = -10;
        judge(!nearest || nearest->lane != lane ? 3 : diff <= .045001 ? 0 : diff <= .090001 ? 1 : 2, lane);
    }
};

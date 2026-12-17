#pragma once
#include "game/game.hpp"
#include <iterator>

// All event times are absolute beats. The song plays from one PCM buffer,
// so the clock that drives the notes need only count output samples.
namespace music {
struct Arrangement {
    const char *kick, *bass, *snare; // One bar, 16th-note grid. '+' raises the bass an octave.
    float harmonics[7];              // Relative amplitude above the lead's fundamental
    float sustain, detune, swing;
};
inline constexpr Arrangement styles[] = {
    {"x...x...x...x...",
     "..x...+.x.+...x.",
     "....x.......x...",
     {.36f, .18f, 0, .09f},
     .28f,
     .003f,
     0}, // Lemon Orbit
    {"x.....x.x..x....",
     "x..x..+...x..x..",
     "....x.......x...",
     {.05f, .42f, 0, .12f, 0, .08f},
     .21f,
     .001f,
     .06f}, // Poolside FM
    {"x...x...x.x...x.",
     "x..+..x.x..+..x.",
     "....x.......x...",
     {.56f, .08f, .18f, 0, .05f},
     .35f,
     .004f,
     .03f},
    {"x..x......x...x.", "x.....+...x..+..", "........x.......", {.26f, .13f, .04f}, .69f, .006f, 0},
    {"x...x...x...x...",
     "..x...x...+...x.",
     "....x.......x...",
     {.60f, .25f, .1f, .05f, .04f},
     .13f,
     .002f,
     0},
    {"x.....x.x...x.x.",
     "x.x...+.x...+..x",
     "....x.......x...",
     {.33f, .28f, .16f, .14f, .07f, .06f},
     .53f,
     .005f,
     .05f},
    {"x...x.x.x...x...", "..x.+...x.+...+.", "....x.......x...", {0, .41f, 0, .24f, 0, .15f}, .65f, 0, 0},
    {"x...x...x...x...",
     "x.+...+.x.+...+.",
     "....x.......x...",
     {.39f, .09f, .02f, .12f, .06f},
     .43f,
     .005f,
     0},
    {"x.....x...x..x..",
     "x..x..+.x.x..x+.",
     "....x.......x...",
     {.40f, .3f, .26f, .16f, .14f, .09f, .08f},
     .34f,
     .006f,
     0},
    {"x...x...x.x.x...",
     "..x.x.+...x.x.+.",
     "....x.......x...",
     {.18f, .46f, .04f, .18f, .03f, .11f, .03f},
     .48f,
     .004f,
     0}};
static_assert(std::size(styles) == std::size(songs));

enum Instrument { Lead, Bass, Pad, Bell };
struct Bank {
    // Unsigned phase wraps exactly at one period. No per-sample trigonometry
    // is needed while layering pitched instruments.
    float table[4][4096];
    std::vector<float> kick, snare, hat;
    explicit Bank(const Arrangement& style) {
        for (int i = 0; i < 4096; i++) {
            float p = circleRad * i / 4096, lead = std::sin(p);
            for (int h = 0; h < 7; h++)
                lead += style.harmonics[h] * std::sin((h + 2) * p);
            table[Lead][i] = lead * .76f;
            table[Bass][i] = std::sin(p) + .35f * std::sin(2 * p) + .11f * std::sin(3 * p);
            table[Pad][i] = std::sin(p) + .22f * std::sin(2 * p) + .12f * std::sin(3 * p);
            table[Bell][i] = std::sin(p) + .35f * std::sin(3 * p) + .21f * std::sin(6 * p);
        }
        uint32_t rng = 7351;
        float prev = 0, low = 0;
        for (int i = 0; i < rate / 2; i++) {
            float t = float(i) / rate;
            rng = rng * 1664525u + 1013904223u;
            float noise = float(rng >> 8) / 8388608 - 1;
            low += .44f * (noise - low);
            float sweep = 320 * t + 18 * (1 - std::exp(-57 * t));
            kick.push_back(std::sin(sweep) * std::exp(-13 * t) + .45f * noise * std::exp(-530 * t));
            float clap = std::exp(-24 * t) * (t < .028f ? .55f + .45f * std::cos(t * 640) : 1.f);
            snare.push_back(.53f * std::sin(1210 * t) * std::exp(-32 * t) + (noise + low) * clap);
            hat.push_back((noise - prev) * std::exp(-49 * t));
            prev = noise;
        }
    }
};

class Track {
    const Song& song;
    const Arrangement& style;
    const Bank bank;
    const double unit;
    std::vector<float> mix;
    int frame(double beat) const { return int(std::lround(beat * unit)); }
    void drum(double beat, const std::vector<float>& sound, float gain) {
        int pos = frame(beat);
        for (size_t j = 0; j < sound.size() && pos + j < mix.size(); j++)
            mix[pos + j] += gain * sound[j];
    }
    void tone(Instrument inst, double start, double length, int midi, float gain) {
        const int pos = frame(start), count = std::min(int(mix.size()) - pos, frame(length));
        const float offset = inst == Lead ? style.detune : inst == Pad ? .003f : 0;
        const double step = 440 * std::exp2((midi - 69) / 12.) * 4294967296. / rate;
        const uint32_t stepA = uint32_t(step * (1 - offset)), stepB = uint32_t(step * (1 + offset));
        uint32_t phaseA = 0, phaseB = 0;
        const float attack = 1.f / (rate * (inst == Pad ? .044f : .002f));
        const float release = 1.f / (rate * (inst == Pad ? .099f : .018f));
        const float sustain = inst == Lead ? style.sustain : inst == Pad ? .79f : inst == Bell ? .03f : .41f;
        const float decay = std::exp(-4.f / count);
        float env = 1 - sustain;
        const float* wave = bank.table[inst];
        for (int i = 0; i < count; i++) {
            float sample = .5f * (wave[phaseA >> 20] + wave[phaseB >> 20]);
            float gate = std::min(1.f, std::min(i * attack, (count - i) * release));
            mix[pos + i] += sample * gain * gate * (sustain + env);
            phaseA += stepA;
            phaseB += stepB;
            env *= decay;
        }
    }
    // Make the exposed downbeats resolve to the chord without losing the hook.
    int root(int bar) const { return song.roots[(bar + (bar / 8 == 1 ? 2 : 0)) % 4]; }
    static int third(int r) { return r == 2 || r == 4 || r == 9 ? 3 : 4; }
    int resolve(int pitch, int r) const {
        int best = pitch, distance = 13;
        for (int octave : {-12, 0, 12, 24})
            for (int n : {0, third(r), 7}) {
                int k = r + n + octave;
                if (std::abs(k - pitch) < distance) {
                    best = k;
                    distance = std::abs(k - pitch);
                }
            }
        return best;
    }
    void melody(int id, int difficulty) {
        auto notes = chart(id, difficulty);
        for (size_t i = 0; i < notes.size(); i++) {
            double b = notes[i].beat;
            int beat = int(b) - 4, bar = beat / 4;
            int step = beat % 8;
            if (bar / 8 == 1)
                step = 7 - step;
            int pitch = song.hook[step];
            if (b != int(b))
                pitch = song.hook[(step + 3) % 8];
            else if (beat % 4 == 0)
                pitch = resolve(pitch, root(bar));
            if (bar / 8 == 1)
                pitch -= 12;
            // A pair shares one attack. Give it a second chord tone rather
            // than synthesizing a zero-length lead before the next head.
            bool pair = i + 1 < notes.size() && notes[i + 1].beat == b;
            if (pair)
                ++i;
            double next = i + 1 < notes.size() ? notes[i + 1].beat : endBeat - 4;
            double hold = (next - b) * (id == 6 ? .67 : .94);
            int midi = song.key + pitch;
            tone(Lead, b, hold, midi, .37f);
            tone(Bell, b, .19, midi + 12, .08f); // attacks mark even the closely spaced notes
            if (pair)
                tone(Lead, b, hold, song.key + resolve(pitch + 4, root(bar)), .19f);
            if (notes[i].duration > 0)
                tone(Pad, b, notes[i].duration, midi - 12, .14f);
            if (bar >= 16)
                tone(Lead, b, hold, midi - 12, .12f);
        }
    }
    void harmony() {
        for (int bar = 0; bar < 24; bar++) {
            int b = 4 + 4 * bar, r = root(bar);
            int chord[] = {r, r + third(r), r + 7, r + 12};
            for (int i = 0; i < 3; i++) {
                int n = chord[i];
                tone(Pad, b, 4, song.key + n - (n >= 12 ? 24 : 12), .105f);
            }
            if (bar >= 12 || bar % 4 == 3)
                for (int i = 0; i < 4; i++)
                    tone(Bell, b + i + .5 + style.swing, .44, song.key + chord[i], .117f);
        }
        for (int n : {0, 4, 7, 12})
            tone(Bell, endBeat - 4, 4, song.key + n, .22f);
        // A dotted eighth echo of melodic layers only, fading out before stop.
        int lag = frame(.75), fade = frame(1);
        for (int i = lag; i < frame(endBeat); i++)
            mix[i] += .19f * mix[i - lag] * std::min(1.f, float(frame(endBeat) - i) / fade);
    }
    void groove() {
        for (int bar = 0; bar < 24; bar++) {
            int r = root(bar);
            for (int tick = 0; tick < 16; tick++) {
                double b = 4 + bar * 4 + .25 * tick + (tick % 4 >= 2 ? style.swing : 0);
                bool quiet = bar == 8 || bar == 9;
                if ((quiet ? tick == 0 : style.kick[tick] == 'x'))
                    drum(b, bank.kick, .63f);
                if (quiet)
                    continue;
                if (style.snare[tick] == 'x')
                    drum(b, bank.snare, .37f);
                if (tick % 4 == 2)
                    drum(b, bank.hat, .13f);
                else if (bar >= 16 || tick % 2 == 0)
                    drum(b, bank.hat, .048f);
                if (bar % 8 == 7 && tick > 12)
                    drum(b, bank.snare, .065f * (tick - 11));
                char note = style.bass[tick];
                if (note != '.')
                    tone(Bass, b, .45, song.key + r - 24 + (note == '+' ? 12 : 0), .34f);
            }
        }
        drum(endBeat - 4, bank.kick, .62f);
        tone(Bass, endBeat - 4, 2, song.key - 24, .38f);
    }

  public:
    explicit Track(int id, int difficulty = 1)
        : song(songs[id]), style(styles[id]), bank(style), unit(rate * 60. / song.bpm),
          mix(size_t(unit * (endBeat + 1))) {
        melody(id, difficulty);
        harmony();
        groove();
        for (int i = 0; i < 4; i++)
            tone(Bell, i, .24, i == 3 ? 88 : 81, .34f);
    }
    std::vector<int16_t> pcm() const {
        std::vector<int16_t> out(mix.size());
        for (size_t i = 0; i < out.size(); i++) {
            float x = mix[i] * 1.5f;
            out[i] = int16_t(30000 * x / std::sqrt(1 + x * x));
        }
        return out;
    }
};
} // namespace music
inline std::vector<int16_t> compose(int id, int difficulty = 1) {
    return music::Track(id, difficulty).pcm();
}

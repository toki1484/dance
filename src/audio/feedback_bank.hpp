#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <vector>

// One immutable bank for both real-time effects and offline preview audio.
// Stereo PCM16. An effect starts at frame zero, independent of song position.
namespace orbitfx {
inline constexpr int rate = 44100;
using Cue = std::vector<int16_t>;

namespace detail {
constexpr float tau = 6.28318530718f;
inline int frames(float seconds) {
    return int(seconds * rate + .5f);
}

// Build short, overlapping notes at launch. A subtle stereo offset follows
// the hand position without dropping any part of a cue on mono systems.
class Phrase {
    std::vector<float> samples;

    template <class Voice> void layer(float at, float duration, float gain, float pan, Voice voice) {
        int first = frames(at), count = frames(duration);
        samples.resize(std::max(samples.size(), size_t(2 * (first + count))));
        float left = gain * std::sqrt(1.f - pan), right = gain * std::sqrt(1.f + pan);
        for (int i = 0; i < count; ++i) {
            float t = float(i) / rate;
            float edge = std::min({1.f, t * 1500, float(count - 1 - i) / 220});
            float s = voice(t) * edge;
            samples[2 * (first + i)] += left * s;
            samples[2 * (first + i) + 1] += right * s;
        }
    }

  public:
    void bell(float at, float hz, float duration, float volume, float pan, float brightness) {
        layer(at, duration, volume, pan, [=](float t) {
            float x = tau * hz * t;
            float shimmer = brightness * std::exp(-47 * t);
            float body = std::sin(x + shimmer * std::sin(x * 2.03f)) + .17f * std::sin(x * 2.005f);
            float strike = .42f * shimmer * std::sin(x * 4.08f);
            return (body + strike) * std::exp(-4.6f * t / duration);
        });
    }

    void glide(float from, float to, float duration, float volume) {
        layer(0, duration, volume, 0, [=](float t) {
            // Integrate the linear frequency ramp to land on the final chime.
            float u = t / duration;
            float phase = tau * t * (from + .5f * (to - from) * u);
            return std::sin(phase) * std::sin(.5f * tau * u);
        });
    }

    void punch(float at, float hz, float duration, float volume, float pan) {
        layer(at, duration, volume, pan, [=](float t) {
            float x = tau * hz * t + 11.f * (1 - std::exp(-126 * t));
            return (std::sin(x) + .32f * std::sin(2 * x)) * std::exp(-4.f * t / duration);
        });
    }

    void snap(float at, float duration, float volume, float pan) {
        uint32_t seed = 17u + frames(at);
        layer(at, duration, volume, pan, [=, previous = 0.f](float t) mutable {
            seed = seed * 1664525u + 1013904223u;
            float noise = float(seed >> 8) / 8388608.f - 1;
            float high = noise - previous;
            previous = noise;
            return high * std::exp(-5.f * t / duration);
        });
    }

    void slice(float volume, float pan) {
        // A narrow sweep of filtered air, just behind the percussive attack.
        // The falling cutoff keeps the bright edge brief on fast runs.
        constexpr float duration = .071f;
        layer(.002f, duration, volume, pan, [seed = 749u, low = 0.f, band = 0.f](float t) mutable {
            seed = seed * 1664525u + 1013904223u;
            float noise = float(seed >> 8) / 8388608.f - 1;
            float u = t / duration;
            float hz = 1500 + 5300 * (1 - u) * (1 - u);
            float f = 2 * std::sin(.5f * tau * hz / rate);
            low += f * band;
            band += f * (noise - low - .55f * band);
            return .55f * band * (6.75f * u * (1 - u) * (1 - u));
        });
    }

    void wind(float duration, float pan, uint32_t seed) {
        // Sweep the low-pass resonance up as the wall approaches. Keep
        // the high hiss out of the band occupied by the note attacks.
        layer(0, duration, .20f, pan, [=, low = 0.f, band = 0.f](float t) mutable {
            seed = seed * 1664525u + 1013904223u;
            float noise = float(seed >> 8) / 8388608.f - 1;
            float u = t / duration;
            float hz = 260 + 1160 * u * u;
            float f = 2 * std::sin(.5f * tau * hz / rate);
            low += f * band;
            band += f * (noise - low - .66f * band);
            return low * (6.75f * u * u * (1 - u));
        });
    }

    Cue finish(float softCeiling = 0) const {
        Cue pcm;
        pcm.reserve(samples.size());
        for (float s : samples) {
            if (softCeiling > 0)
                s = softCeiling * std::tanh(s / softCeiling);
            pcm.push_back(int16_t(std::clamp(s, -.42f, .42f) * 32767));
        }
        return pcm;
    }
};

inline Cue tap(int lane, int route, bool perfect) {
    constexpr float tones[] = {784, 880, 1046.5f, 1174.66f};
    float pitch = tones[lane], pan = .21f * (lane - 1.5f);
    Phrase p;
    if (route > 0) {
        p.punch(0, pitch * .38f, .084f, perfect ? .186f : .113f, pan);
        p.snap(0, .027f, perfect ? .073f : .031f, pan);
        p.slice(perfect ? .143f : .072f, pan);
        if (perfect)
            p.bell(.004f, pitch * 1.5f, .055f, .105f, pan, .6f);
    } else {
        p.bell(0, pitch, route < 0 ? .151f : .106f, perfect ? .185f : .105f, pan, perfect ? .87f : .13f);
        p.snap(0, .018f, perfect ? .073f : .021f, pan);
        if (route < 0)
            p.bell(.014f, pitch * 1.5f, .125f, perfect ? .084f : .05f, -pan, .27f);
    }
    return p.finish();
}

inline Cue milestone(int route) {
    Phrase p;
    p.bell(.016f, 1568, .11f, .125f, -.34f, .82f);
    p.bell(.061f, 2093, .14f, .122f, .34f, .36f);
    if (route > 0)
        p.punch(.045f, 116, .118f, .15f, 0);
    if (route < 0)
        p.bell(.107f, 2637, .137f, .089f, 0, .22f);
    return p.finish();
}

inline Cue choose(int route) {
    Phrase p;
    if (route < 0) {
        // LOVE: a rising major ninth with a soft octave reflection.
        constexpr float notes[] = {523.25f, 659.25f, 784, 987.77f, 1174.66f};
        for (int i = 0; i < 5; ++i) {
            float pan = (i - 2) * .24f;
            p.bell(.055f * i, notes[i], .26f, .157f, pan, .68f);
            p.bell(.055f * i + .032f, notes[i] * 2, .164f, .062f, -pan, .18f);
        }
    } else {
        // BEAT: short descending toms, hats and a doubled kick.
        p.punch(0, 88, .15f, .25f, 0);
        p.punch(.086f, 294, .084f, .15f, -.38f);
        p.punch(.129f, 196, .085f, .16f, .38f);
        p.punch(.172f, 88, .151f, .24f, 0);
        p.snap(.172f, .104f, .138f, 0);
        for (int i = 0; i < 4; ++i)
            p.snap(.043f + i * .086f, .055f, .092f, i % 2 ? -.42f : .42f);
    }
    return p.finish();
}

inline Cue link(int route) {
    Phrase p;
    if (route < 0) {
        p.bell(0, 1046.5f, .189f, .168f, -.32f, .63f);
        p.bell(.046f, 1318.5f, .175f, .156f, .32f, .46f);
        p.bell(.092f, 1568, .204f, .15f, 0, .32f);
    } else {
        p.punch(0, 110, .131f, .225f, 0);
        p.snap(.012f, .065f, .102f, 0);
        p.bell(.035f, 1175, .107f, .175f, -.27f, .78f);
        p.bell(.081f, 1760, .147f, .14f, .27f, .54f);
    }
    return p.finish();
}

inline Cue highFive(int route) {
    Phrase p;
    // The double transient and low palm impact are common to both routes.
    p.snap(0, .067f, .218f, -.32f);
    p.snap(.012f, .078f, .176f, .32f);
    p.punch(0, 212, .096f, .187f, 0);
    if (route > 0) {
        p.punch(.059f, 92, .163f, .214f, 0);
        p.snap(.106f, .081f, .10f, .35f);
    }
    p.bell(.027f, 1046.5f, .21f, .143f, -.32f, .7f);
    p.bell(.068f, 1568, .245f, .151f, .32f, .54f);
    if (route < 0)
        p.bell(.118f, 2093, .247f, .125f, 0, .22f);
    return p.finish();
}

inline Cue heart() {
    Phrase p;
    // Open fifths over C fit Peach Radio's F major without imposing a
    // major or minor third on other tracks. Sweep left to right and resolve
    // in the centre with two quieter, alternating octave reflections.
    constexpr float notes[] = {523.25f, 784, 1046.5f, 1174.66f, 1568};
    constexpr float step = .051f;
    for (int i = 0; i < 5; ++i)
        p.bell(i * step, notes[i], .215f, .135f, (i - 2) * .22f, .41f);
    p.glide(notes[0], 2093, 5 * step, .051f);
    p.bell(5 * step, 2093, .395f, .155f, 0, .36f);
    p.bell(.329f, 3136, .204f, .061f, -.56f, .16f);
    p.bell(.401f, 4186, .222f, .048f, .56f, .10f);
    // Keep the overlapping bells within the built-in music's headroom.
    return p.finish(.125f);
}

inline Cue catchHeart() {
    Phrase p;
    // Answer the release with a softer G to C chime. Its octave echoes
    // spread apart briefly as the two lower bells settle in the centre.
    p.bell(0, 1568, .144f, .057f, 0, .22f);
    p.bell(.014f, 3136, .105f, .031f, -.44f, .12f);
    p.bell(.045f, 2093, .205f, .071f, 0, .19f);
    p.bell(.082f, 4186, .128f, .029f, .44f, .10f);
    return p.finish(.066f);
}

inline Cue dodge() {
    Phrase p;
    // A centred warning for either path. Leave a short gap before passage.
    constexpr float duration = .25f;
    p.wind(duration, -.53f, 787u);
    p.wind(duration, .53f, 1489u);
    p.glide(165, 440, duration, .024f);
    return p.finish(.108f);
}
} // namespace detail

class Bank {
    struct Timbre {
        std::array<Cue, 4> perfect, soft;
        Cue combo, choose, link, highFive;
    };
    std::array<Timbre, 3> sounds;
    Cue heartSound = detail::heart();
    Cue catchSound = detail::catchHeart();
    Cue dodgeSound = detail::dodge();
    const Timbre& get(int route) const noexcept { return sounds[std::clamp(route, -1, 1) + 1]; }

  public:
    Bank() {
        for (int route : {-1, 0, 1}) {
            auto& s = sounds[route + 1];
            for (int i = 0; i < 4; ++i) {
                s.perfect[i] = detail::tap(i, route, true);
                s.soft[i] = detail::tap(i, route, false);
            }
            s.combo = detail::milestone(route);
            s.highFive = detail::highFive(route);
            if (route) {
                s.choose = detail::choose(route);
                s.link = detail::link(route);
            }
        }
    }

    template <class Play> void hit(int grade, int lane, int combo, int route, Play emit) const {
        if (grade < 0 || grade > 2 || lane < 0 || lane >= 4)
            return;
        const auto& s = get(route);
        emit(grade == 0 ? s.perfect[lane] : s.soft[lane]);
        if (combo > 0 && combo % 8 == 0)
            emit(s.combo);
    }
    const Cue& choose(int route) const noexcept { return get(route).choose; }
    const Cue& highFive(int route) const noexcept { return get(route).highFive; }
    const Cue& heart() const noexcept { return heartSound; }
    const Cue& catchHeart() const noexcept { return catchSound; }
    const Cue& dodge() const noexcept { return dodgeSound; }
    const Cue& link(int route) const noexcept { return get(route).link; }
};
} // namespace orbitfx

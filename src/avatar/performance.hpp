#pragma once
#include "game/reaction.hpp"
#include "render/render.hpp"

// Phrases start after the count-in. The middle of each sixteen-beat section
// returns the spotlight to the singer, even if the player stays on one route.
struct Performance {
    float sing, cute, cool, t, accent, pulse, lean, turn;
    Performance(float b, int song, const Reaction& r) {
        float phase = b * circleRad;
        t = fmodf(b + 4.f, 8.f);
        float bar = fmodf(b, 4.f);
        int index = int(b / 4);
        auto mode = [song](int i, int route) {
            const vec3 vocal(1, 0, 0), sweet(0, 1, 0), sharp(0, 0, 1);
            if (i <= 0)
                return sweet;
            if (i <= 2)
                return vocal;
            int section = (i - 3) / 4, step = (i - 3) % 4;
            bool pretty = route ? route < 0 : ((section + song) % 2 == 0);
            if (step <= 1)
                return pretty ? sweet : sharp;
            if (step == 2 || (section + song) % 3 == 0)
                return vocal;
            return pretty ? sharp : sweet;
        };
        auto phrase = [&](int i) { return mix(mode(i, r.previousRoute), mode(i, r.route), r.routeMix); };
        vec3 weights = mix(phrase(index - 1), phrase(index), smoothstep(.0f, .74f, bar));
        // During the refrain the singer frees both hands. Keep the choice
        // of dance and the changeover on the same clock as the music.
        auto dance = [song](int route) {
            return (route ? route < 0 : song % 2 == 0) ? vec3(0, 1, 0) : vec3(0, 0, 1);
        };
        auto refrain = mix(dance(r.previousRoute), dance(r.route), r.routeMix);
        weights += (refrain - vec3(1, 0, 0)) * (clamp(r.chorus, 0.f, 1.f) * weights.x);
        sing = weights.x;
        cute = weights.y;
        cool = weights.z;
        // Weight arrives first. The chest follows, then the eyes and wrists.
        pulse = .5f + .5f * cosf(phase - .48f);
        lean = sinf(.25f * phase - .56f);
        turn = sinf(.25f * phase - .94f);
        accent = 2.f * smoothstep(-.78f, .78f, cosf(phase * .5f - .53f)) - 1.f;
    }

    struct Key {
        float at;
        vec3 wrist; // side-relative, from shoulder midpoint in body heights
    };
    template <size_t N> vec3 track(const Key (&keys)[N], float time, float attack) const {
        for (size_t i = 1; i < N; ++i) {
            if (time > keys[i].at)
                continue;
            float from = std::max(keys[i - 1].at, keys[i].at - attack);
            float u = smoothstep(from, keys[i].at, time);
            vec3 p = mix(keys[i - 1].wrist, keys[i].wrist, u);
            p.z += .025f * (4 * u * (1 - u));
            return p;
        }
        return keys[N - 1].wrist;
    }
    float hold(float start, float end, float fade = .35f) const {
        return smoothstep(start - fade, start, t) * (1 - smoothstep(end, end + fade, t));
    }
    // Singing: gather at the heart, open to the audience, skyward point,
    // reach out for the sustained note and listen for the audience response.
    vec3 call() const {
        static const Key keys[] = {
            {0, {.13f, -.155f, .075f}},     {.85f, {.038f, -.056f, .117f}}, {1.6f, {.038f, -.056f, .117f}},
            {2.55f, {.16f, -.03f, .192f}},  {3.45f, {.265f, .054f, .065f}}, {4.28f, {.147f, .196f, .04f}},
            {4.97f, {.147f, .196f, .04f}},  {5.88f, {.205f, .07f, .106f}},  {6.55f, {.11f, .036f, .179f}},
            {7.08f, {.113f, .064f, .048f}}, {7.47f, {.113f, .064f, .048f}}, {8, {.13f, -.155f, .075f}}};
        return track(keys, t, 1.1f);
    }
    // Two hands framing the face, a heart at the chest, bouncing paws,
    // then a one-sided V next to the cheek. Each silhouette has a hold.
    vec3 idol(float s) const {
        static const Key keys[] = {
            {0, {.14f, -.112f, .1f}},       {.91f, {.077f, .03f, .093f}},   {1.78f, {.077f, .03f, .093f}},
            {2.38f, {.05f, -.021f, .131f}}, {3.5f, {.05f, -.021f, .131f}},  {4.23f, {.134f, .017f, .135f}},
            {5.64f, {.134f, .017f, .135f}}, {6.18f, {.139f, -.01f, .162f}}, {6.91f, {.086f, .048f, .068f}},
            {7.65f, {.086f, .048f, .068f}}, {8, {.14f, -.112f, .1f}}};
        auto p = track(keys, t, .66f);
        float paw = hold(4.26f, 5.41f);
        p.y += paw * .042f * s * accent + .012f * (1 - pulse);
        p.z += paw * .020f * s * accent;
        if (s < 0)
            p = mix(p, vec3(.107f, -.154f, .062f), hold(6.92f, 7.58f, .42f));
        return p;
    }
    // Hits land just after the beat, with a short preparation and a clean stop.
    // Use different trajectories for the two arms, including a diagonal sweep.
    vec3 breakDance(float s) const {
        bool lead = s > 0;
        const vec3 guard(.055f, -.034f, .134f), hip(.112f, -.17f, .074f);
        const Key keys[] = {{0, {.15f, -.07f, .118f}},
                            {.54f, {-.035f, lead ? .023f : -.061f, lead ? .16f : .137f}},
                            {1.13f, lead ? vec3(.216f, .144f, .04f) : hip},
                            {1.62f, lead ? vec3(.216f, .144f, .04f) : hip},
                            {2.12f, lead ? guard : vec3(.096f, -.032f, .237f)},
                            {2.65f, lead ? vec3(.077f, .052f, .21f) : guard},
                            {3.14f, lead ? vec3(.239f, -.084f, .099f) : vec3(.087f, .072f, .072f)},
                            {3.65f, lead ? vec3(.239f, -.084f, .099f) : vec3(.087f, .072f, .072f)},
                            {4.22f, lead ? vec3(.116f, -.18f, .088f) : vec3(.216f, .126f, .061f)},
                            {5.05f, lead ? vec3(-.061f, .027f, .147f) : vec3(.189f, -.014f, .139f)},
                            {5.6f, lead ? guard : vec3(.063f, .034f, .21f)},
                            {6.21f, lead ? vec3(.221f, .083f, .075f) : vec3(-.058f, -.014f, .152f)},
                            {6.82f, lead ? vec3(.117f, .082f, .06f) : hip},
                            {7.46f, lead ? vec3(.117f, .082f, .06f) : hip},
                            {8, {.15f, -.07f, .118f}}};
        return track(keys, t, .48f);
    }
};

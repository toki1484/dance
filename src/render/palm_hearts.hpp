#pragma once
#include "concert.hpp"
#include <array>

// Build a domed candy heart. The bright rolled edge and curved reflection
// follow the surface when the heart pitches across the two views.
inline void candyHeart(Batch& out, vec3 p, float r, float roll, float yaw, Color hue, float alpha) {
    mat3 basis(rot(roll, Z) * rot(yaw, Y));
    auto at = [&](vec3 v) { return p + basis * (r * v); };
    constexpr int count = 40;
    static const auto outline = [] {
        std::array<vec3, count + 1> points;
        for (int i = 0; i < count; ++i)
            points[i] = Concert::heartEdge(i * circleRad / count);
        points[count] = points[0];
        return points;
    }();
    for (int i = 0; i < count; ++i) {
        vec3 a = outline[i], b = outline[i + 1];
        auto light = clamp(.45f + .36f * a.y - .18f * a.x, 0.f, 1.f);
        vec4 body = mix(rgba(hue, alpha), rgba(0xffc1d4, alpha), light * .72f);
        vec4 shadow = mix(rgba(0xb91056, alpha), rgba(hue, alpha), light);
        vec3 u = at(.63f * a + .38f * Z), v = at(.63f * b + .38f * Z);
        vec3 s = at(.90f * a + .16f * Z), t = at(.90f * b + .16f * Z);
        out.tri(at(.52f * Z), u, v, body);
        out.fade(u, v, t, s, body, shadow);
        out.fade(s, t, at(b), at(a), rgba(white, alpha), rgba(0xffc3dd, alpha));
    }
    auto gloss = [&](float angle) { return at(.69f * Concert::heartEdge(angle) + .35f * Z); };
    for (int i = 0; i < 7; ++i) {
        float a = -1.43f + i * .103f;
        out.line(gloss(a), gloss(a + .109f), r * (.106f - .006f * (i - 3) * (i - 3)), rgba(white, alpha));
    }
    Concert::sparkle(out, at({.52f, .41f, .42f}), .19f * r, white, alpha);
}

// Age is measured from the successful contact in song beats. Keep the flash
// on the palm while the sweets fan out from behind it towards the glass.
inline void palmHearts(Concert& c, vec3 origin, float age, int side, float maxDepth, vec2 face = {0, 30}) {
    if (age < 0 || age >= 2.5f)
        return;
    // Reserve both-eye clearance at maximum projection, including the
    // outer glints. Never let the burst cross the HUD or the note highway.
    const vec2 space = c.room({0, 0, maxDepth});
    const float edge = space.x - .2f;
    const float floor = std::max(1.f, -space.y + .3f);
    constexpr float top = 45.f;
    origin.z = std::min(origin.z, maxDepth - .1f);
    if (age < .6f) {
        float t = age / .6f, a = 1 - t;
        float r = std::min({3.8f + 4 * t, edge - std::abs(origin.x), origin.y - floor, top - origin.y});
        if (r > 0) {
            c.halo(c.glow, origin, r, r, 0xff58a3, a);
            Concert::sparkle(c.front, origin, r, white, a);
        }
    }
    struct Sweet {
        float x, y, r, delay, span, tilt;
        Color hue;
    };
    constexpr Sweet fan[] = {
        {12, 39, 2.1f, .16f, 1.88f, .33f, 0xff4aac},  {22, 11, 2.2f, .32f, 1.81f, -.42f, 0xfb3495},
        {21, 33, 3.1f, .04f, 1.73f, -.27f, 0xff2873}, {9, 11, 2.9f, .10f, 1.64f, .24f, 0xff524d},
        {17, 23, 5.4f, 0, 2.5f, -.12f, 0xff105f},
    };
    for (auto f : fan) {
        float t = (age - f.delay) / f.span;
        if (t <= 0 || t >= 1)
            continue;
        float a = smoothstep(0.f, .12f, t) * (1 - smoothstep(.70f, 1.f, t));
        float u = 1 - (1 - t) * (1 - t) * (1 - t);
        float r = f.r * (.13f + .87f * smoothstep(0.f, .48f, t)) * (1 + .1f * sinf(age * circleRad));
        float pad = 1.22f * r;
        vec3 p = mix(origin, vec3(side * f.x, f.y, 0), u);
        p.y += 2.4f * sinf(t * circleRad * .5f);
        // The singer moves again before the last heart fades. Divert the
        // flight around her smile and dim any glints trapped at the edge.
        vec2 away = vec2(p) - face;
        float dist = length(away);
        p += vec3(away, 0) * (a * std::max(0.f, 9 + r - dist) / std::max(2.f, dist));
        p.y = clamp(p.y, floor + pad, top - pad);
        float inner = 1 + 8 * smoothstep(18.f, 25.f, p.y);
        p.x = side * clamp(side * p.x, inner + pad, edge - pad);
        a *= smoothstep(4.f + r, 8.f + r, distance(face, vec2(p)));
        p.z = mix(origin.z - 19.f, maxDepth - .64f * r, smoothstep(0.f, .76f, t));
        float wave = sinf(circleRad * t + f.tilt * 4);
        candyHeart(c.front, p, r, side * (f.tilt + .18f * wave), .30f * wave, f.hue, a);
        c.halo(c.glow, p, pad, pad, 0xff69b7, .22f * a);
        for (int i : {-1, 1}) {
            vec3 star = p + vec3(i * .88f * r, i * .79f * r, .26f * r);
            float size = (.23f + .10f * i * wave) * r;
            Concert::sparkle(c.front, star, size, i > 0 ? gold : white, a);
        }
    }
}

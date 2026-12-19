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

// The caller follows the two palms up to release, then holds that position.
// The entire finale is sampled from song time so both eyes see the same pose.
inline void heartFinale(Concert& c, vec3 origin, float age, float maxDepth, vec2 face, int side,
                        bool caught) {
    if (age < .45f || age >= 4.25f)
        return;
    const float trace = smoothstep(.45f, 1.25f, age);
    const float flight = smoothstep(2.15f, 3.25f, age);
    const float burst = clamp(age - 3.25f, 0.f, 1.f);
    const float solid = 1 - smoothstep(0.f, .32f, burst);
    const bool celebrate = caught && age >= 2.9f;
    // The head tilts as the eyes open. Leave extra space for the moving
    // cheek and mouth as the arcs sweep up past the face.
    const float clearance = 5.f + (celebrate ? 6.5f * smoothstep(3.05f, 3.38f, age) : 0.f);
    auto room = [&](vec3 p) {
        auto space = c.room(p);
        return std::min({space.x, space.y, p.y, 45.f - p.y, distance(face, vec2(p)) - clearance}) - .3f;
    };
    auto glint = [&](vec3 p, float r, Color hue, float alpha) {
        r = std::min(r, room(p));
        if (r <= 0)
            return;
        Concert::sparkle(c.front, p, r, hue, alpha);
        c.halo(c.glow, p, r, r, hue, .82f * alpha);
    };
    // Trace at the fingers, then draw the rim in to meet the jewel. Keeping
    // both surfaces together avoids a doubled edge in off-axis views.
    float size = clamp(.5f * (face.y - 6.f), 7.f, 14.f);
    float hold = 2.2f + .13f * sinf(age * circleRad * 2.f) + 1.65f * smoothstep(1.65f, 2.15f, age);
    float r = mix(hold, size, flight);
    // Aim the leading lobe at the selected side. Account for the rolled
    // rim's depth at full size before choosing the end of the arc.
    float target = std::min(12.5f, c.room({0, 0, maxDepth - .3f * size}).x - 1.11f * size - .3f);
    float arc = sinf(.5f * circleRad * flight);
    vec3 p = mix(origin, vec3(side * target, r + 2.f, 0), flight);
    p += vec3(side * 1.6f, 1.3f, 0) * arc;
    p.z = mix(clamp(origin.z - 4.f, 4.f, maxDepth - 12.f), maxDepth - .56f * r, flight);
    float edge = c.room({0, 0, p.z + .26f * r}).x - 1.11f * r - .3f;
    p.x = clamp(p.x, -edge, edge);
    p.y = clamp(p.y, r + 1.f, std::max(r + 1.f, face.y - 5.f - .92f * r));
    float wave = side * sinf(circleRad * flight);
    float yaw = .24f * wave, roll = -.14f * wave;
    mat3 basis(rot(roll, Z) * rot(yaw, Y));
    float rimZ = mix(std::min(origin.z, maxDepth - .5f), p.z, smoothstep(.91f, 1.25f, age));

    // Twin twisting satin tails bow out behind the two lobes.
    if (flight > 0 && solid > 0) {
        for (int wing : {-1, 1})
            for (int strand : {-1, 1}) {
                vec3 left{}, right{};
                vec4 shade{};
                for (int i = 0; i <= 30; ++i) {
                    float t = i / 30.f;
                    float a = circleRad * (t - .57f * flight);
                    float fold = strand * cosf(a);
                    float x = .45f * r + (5.f + 10.f * flight) * sinf(3.f * t) + fold * 2.5f;
                    vec3 q = p + vec3(wing * x, mix(-.55f * r, 20.f, t), -13.f * t + 2.5f * strand * sinf(a));
                    q.x -= side * flight * (6.f * t + 5.f * sinf(3.f * t));
                    q.z = std::max(.1f, q.z);
                    float space = room(q);
                    if (space <= 0) {
                        shade.a = 0;
                        continue;
                    }
                    float w = std::min(.86f * space, (1 - t) * (.32f + 1.1f * std::abs(fold)));
                    vec3 span = vec3(wing, -.5f * cosf(3.f * t), 0) * w;
                    auto col =
                        mix(rgba(strand > 0 ? 0xff277c : 0xff973f), rgba(0xffecf7), .42f + .42f * fold);
                    col.a = flight * solid * (1 - t * t);
                    if (shade.a > 0) {
                        c.front.fade(left, right, q - span, q + span, shade, col);
                        c.glow.line(left, q + span, .19f, rgba(white, col.a * w * .5f));
                    }
                    left = q + span;
                    right = q - span;
                    shade = col;
                    if (i % 6 == 3)
                        glint(q, 1.f + .35f * fold, white, col.a);
                }
            }
    }

    if (solid > 0) {
        float fill = smoothstep(.91f, 1.27f, age);
        if (fill > 0)
            candyHeart(c.front, p, r * (.2f + .8f * fill), roll, yaw, 0xff0959, fill * solid);
        float h = std::min({p.y - .5f, 45.f - p.y, r * 1.6f});
        c.halo(c.glow, p, std::min(1.6f * r, c.room(p).x - .3f), h, 0xff4196, solid * (.29f + .33f * flight));
        for (int wing : {-1, 1}) {
            auto at = [&](float t) {
                return vec3(p.x, p.y, rimZ) +
                       basis * (Concert::heartEdge(t * wing * circleRad * .5f) * (1.1f * r));
            };
            vec3 prev = at(0);
            for (int i = 1; i <= 32; ++i) {
                float t = std::min(trace, i / 32.f);
                vec3 q = at(t);
                float w = std::min({room(prev), room(q), .22f + .3f * flight});
                if (w > 0) {
                    c.front.line(prev, q, 2 * w, rgba(celebrate ? gold : 0xff4596, solid));
                    c.glow.line(prev, q, w, rgba(white, solid));
                }
                if (i % 7 == 4)
                    glint(q, (.71f + .91f * flight) * (1 + .46f * sinf(age * 11.f + i)), gold, solid);
                prev = q;
                if (t >= trace)
                    break;
            }
            glint(prev, 1.5f, white, solid * (1 - fill));
            // A spray of light catches the upper edge as it comes forward.
            for (int i = 0; i < 4; ++i) {
                float t = fract(age * 1.3f + .25f * i);
                vec3 q = p + vec3(wing * (.72f + .15f * i), .82f - .15f * i, .24f) * r +
                         vec3(wing * 2.5f, 6, -4) * t;
                glint(q, (1.8f + .44f * (i % 2)) * sinf(t * circleRad * .5f), i % 2 ? gold : white,
                      solid * fill);
            }
        }
    }
    // Two counter-rotating arcs flash around the caught heart. Keep their
    // highlights outside the singer's wink as the halo opens into a shower.
    if (celebrate) {
        float shine = 1 - smoothstep(.35f, .94f, burst);
        for (int band : {-1, 1}) {
            float radius = r + 2.9f + burst * 5.f + band * .85f;
            vec3 previous{};
            float space = 0;
            Color hue = band > 0 ? gold : Concert::ice;
            for (int i = 0; i <= 72; ++i) {
                float a = circleRad * i / 72 + band * (age - 2.9f) * 1.8f;
                vec3 q = p + vec3(radius * cosf(a), .83f * radius * sinf(a), r * .37f * band * cosf(a));
                q.x -= side * burst * 6.f;
                q.y += burst * 6.f;
                float available = room(q);
                float w = std::min({.38f, space, available});
                if (w > 0 && i % 12 < 10) {
                    c.front.line(previous, q, w * 1.6f, rgba(hue, shine));
                    c.glow.line(previous, q, w * 3.f, rgba(hue, .56f * shine));
                }
                if (i % 12 == 4)
                    glint(q, 2.6f, hue, shine);
                previous = q;
                space = available;
            }
        }
    }
    if (burst <= 0)
        return;
    // A shower of smaller jewels and streaks shoots out from the silhouette.
    float u = 1 - (1 - burst) * (1 - burst);
    float alpha = smoothstep(0.f, .10f, burst) * (1 - smoothstep(.52f, 1.f, burst));
    for (int i = 0; i < 30; ++i) {
        float a = (i + .5f) * circleRad / 30 + .2f * u;
        vec3 d = Concert::radial(a);
        vec3 q = p + d * (r * .58f + u * (10.f + i % 5 * 2.1f));
        q.x -= side * u * 8.f;
        q.y += u * 8.f;
        q.z = mix(p.z - 9.f + i % 4 * 2.f, maxDepth - 1.8f, u);
        // The tip of a domed heart can clear the inclined stand while its
        // raised centre clips it. Reserve the entire dome, in both eyes.
        bool bonus = celebrate && i % 6 == 4;
        bool jewel = i % 3 == 0 || bonus;
        float extent = room(q + Z * (jewel ? 1.8f : 0.f));
        if (extent <= 0)
            continue;
        if (jewel) {
            float scale = std::min(extent * .8f, 1.9f + .74f * sinf(a * 4 + burst * 6));
            Color hue = bonus ? 0xff970d : i % 2 ? 0xff176e : 0xff639a;
            candyHeart(c.front, q, scale, .5f * sinf(a + u * 5), .21f * cosf(a), hue, alpha);
            c.halo(c.glow, q, scale, scale, pink, .67f * alpha);
        } else {
            auto hue = i % 2 ? gold : celebrate ? Concert::ice : white;
            vec3 tail = q - d * std::min(extent, 4.f * (1 - u));
            c.front.line(tail, q, .28f, rgba(hue, alpha * (1 - u)));
            glint(q, 1.75f - .25f * (i % 4), hue, alpha);
        }
    }
}

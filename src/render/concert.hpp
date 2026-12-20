#pragma once
#include "avatar/avatar.hpp"
#include "game/reaction.hpp"

// All geometry is expressed in panel mm. The PC view expands horizontally.
// Only the optical display gets the two per-eye transforms from the runtime.
struct Concert {
    static constexpr Color ice = 0x5af8ff, blue = 0x5798ff, iris = 0xa384ff, bloom = 0xff65dd,
                           lime = 0x57ffc9, lemon = 0xffda58, snow = 0xf7fbff, night = 0x111333,
                           lilac = 0xd6d2ff;
    Batch back, lights, deck, targets, bars, front, glow, text, overlay, topText, eyeLetters, road, accents;
    // Both obstacle passes are composited before the artist. Even the
    // additive light and passage fragments must respect the silhouette.
    Batch walls, wallLights;
    bool wide = false;
    float beat = 0, pulse = 0, lift = 0;
    Reaction fx;
    bool prismActive = false;
    static constexpr Color rose = 0xff387b, aqua = 0x12eaff;
    Color routeColor(Color neutral, int i = 0) const {
        if (fx.route < 0)
            return i % 2 ? 0xff9e99 : rose;
        if (fx.route > 0)
            return i % 2 ? 0x4581ff : aqua;
        return neutral;
    }
    Color jewel(Color c, int i) const {
        constexpr Color facets[] = {rose, 0xffa53f, 0xfff491, lime, ice, 0x7290ff, iris, bloom};
        if (!prismActive)
            return c;
        int j = i + int(beat);
        auto tint = mix(rgba(facets[j & 7]), rgba(facets[(j + 1) & 7]), fract(beat)) * 255.f;
        return (Color(tint.r) << 16) | (Color(tint.g) << 8) | Color(tint.b);
    }
    float half() const { return wide ? 120.96f : 34.02f; }
    static vec3 radial(float theta) { return {cosf(theta), sinf(theta), 0}; }
    static vec3 heartEdge(float a) {
        float s = sinf(a);
        return {s * s * s, (13 * cosf(a) - 5 * cosf(2 * a) - 2 * cosf(3 * a) - cosf(4 * a) + 2) / 16, 0};
    }
    // Convex facets meet on a raised spine. A light edge on one side
    // keeps both silhouettes legible against the animated backdrop.
    static void emblem(Batch& out, vec3 p, float size, bool love, float opacity) {
        constexpr vec3 bolt[] = {{-.13f, 1, 0},  {.65f, 1, 0},      {.13f, .22f, 0},  {.76f, .22f, 0},
                                 {-.41f, -1, 0}, {-.15f, -.13f, 0}, {-.75f, -.13f, 0}};
        const int n = love ? 36 : 7;
        auto vertex = [&](int i) { return p + (love ? heartEdge(circleRad * i / n) : bolt[i % n]) * size; };
        auto top = p + Z * (size * .36f);
        for (int i = 0; i < n; i++) {
            vec3 a = vertex(i), b = vertex(i + 1);
            float l = clamp(.34f + dot((a + b) * .5f - p, vec3(-.38f, .36f, 0)) / size, 0.f, 1.f);
            auto tint = mix(rgba(love ? 0xee1153 : 0x1466fa), rgba(love ? 0xffb4ec : 0x78fff9), l);
            out.tri(top, a, b, vec4(vec3(tint), opacity));
            out.line(a, b, size * .078f, rgba(snow, opacity * (.55f + l * .45f)));
        }
    }
    static void sparkle(Batch& b, vec3 p, float r, Color c, float a = 1) {
        for (int i = 0; i < 4; i++) {
            vec3 u = radial(1.57079633f * i) * r, v = vec3(-u.y, u.x, 0);
            b.tri(p + u, p + v * .145f, p - v * .145f, rgba(c, a));
        }
    }
    static void diamond(Batch& b, vec3 p, float r, float h, float w, vec4 tint) {
        vec3 points[] = {X * r, Y * h, -X * r, -Y * h};
        for (int k = 0; k < 4; k++) {
            auto a = points[k], v = points[(k + 1) % 4];
            b.quad(p + a, p + v, p + v * (1 - w), p + a * (1 - w), tint);
        }
    }
    static void segment(Batch& b, vec3 c, float radius, float width, float start, float extent, vec4 color,
                        float tilt = 1, int steps = 32) {
        auto at = [&](int i, float r) {
            return c + radial(start + extent * i / steps) * vec3(1, tilt, 1) * r;
        };
        for (int i = 0; i < steps; i++)
            b.quad(at(i, radius), at(i + 1, radius), at(i + 1, radius - width), at(i, radius - width), color);
    }

    // Reserve space for both eyes (up to 64 mm off centre at 350 mm)
    // and the same 25-degree lower boundary used by the vertex shader.
    vec2 room(vec3 p) const {
        float z = std::max(0.f, p.z);
        return {half() - std::abs(p.x) - (half() + 64) * z / 350.f, p.y + 68.04f - z / .46631f};
    }
    void halo(Batch& batch, vec3 p, float w, float h, Color c, float opacity) {
        auto space = room(p);
        if (space.x > 0 && space.y > 0)
            batch.halo(p, std::min(w, space.x), std::min(h, space.y), c, opacity);
    }
    // Each flourish moves from behind the stage to the front of the glass.
    // Keep the middle clear for the singer and the approaching notes.
    void flourish(float time, float power) {
        if (power <= 0)
            return;
        for (int side : {-1, 1}) {
            for (int i = 0; i < 5; ++i) {
                float u = fract(.25f * time + i * .2f + .09f * side);
                float a = circleRad * u;
                float fade = std::sin(a * .5f) * power;
                float x = wide ? 28 + 12 * u : 19 + 4 * u;
                float y = wide ? -13 + 58 * u : -12 + 53 * u;
                vec3 p(side * (x + 2 * sinf(a * 1.5f)), y, -19 + 41 * u);
                float scale = (wide ? 1.38f : .98f) * (.8f + .38f * u);
                auto hue = jewel(routeColor(i % 2 ? gold : (i + side > 1 ? pink : ice), i), i);
                auto tint = rgba(hue, fade);
                halo(lights, p, scale * 8, scale * 8, hue, .48f * fade);
                if (i % 2) {
                    auto ray = [&](int k) {
                        return radial(.628319f * k + side * a) * scale * (k % 2 ? 1.33f : 2.78f);
                    };
                    for (int k = 0; k < 10; k++) {
                        auto b = ray(k), c = ray(k + 1);
                        lights.quad(p + b, p + c, p + .62f * c, p + .62f * b, tint);
                    }
                } else {
                    auto v = radial(1.37f + .44f * cosf(a)) * scale;
                    auto h = vec3(v.y, -v.x, 0);
                    auto head = p - v * 1.5f - h;
                    auto stem = p + v * 2.34f;
                    lights.ring(head, 1.39f * scale, 1.39f * scale, tint, 18, 0, .79f);
                    lights.line(head + h, stem, .58f * scale, tint);
                    lights.quad(stem + v * .36f, stem + h * 1.72f - v * .43f, stem + h * 2.14f - v * 2.f,
                                stem - v * .85f, tint);
                }
                sparkle(lights, p + vec3(side * 1.4f, 3.2f, 2), .78f * scale, snow, fade);
            }
        }
    }

    // The two routes have different light sculptures, with their own
    // silhouette, depth and motion. Both sit behind the performer.
    void marquee(vec3 hub, float radius) {
        const bool love = fx.route < 0;
        Color hue = routeColor(iris);
        lights.halo(hub, radius * 2, radius * 1.7f, love ? 0xc70d6b : 0x046be0, .46f);
        float kick = pulse * pulse * .68f + .44f * fx.perfect;
        if (love) {
            // Two nested neon hearts tipped forward at the upper lobes.
            // Tiny chasing bulbs cross the rails at different speeds.
            for (int layer : {0, 1}) {
                auto at = [&](float u) {
                    auto e = heartEdge(circleRad * u);
                    float r = radius * (.86f + layer * .14f + .035f * kick);
                    return hub + e * r + Z * (e.y * 13.f - layer * 14.f);
                };
                for (int i = 0; i < 96; ++i) {
                    auto a = at(i / 96.f), b = at((i + 1) / 96.f);
                    auto c = jewel(layer ? bloom : rose, i / 12);
                    lights.line(a, b, layer ? .44f : 1.7f, rgba(c, layer ? .65f : .42f));
                    if (!layer)
                        lights.line(a, b, .38f, rgba(0xffdac6, .94f));
                    if (i % 4 == 0)
                        lights.halo(a, 7, 7, c, .29f);
                }
                for (int j = 0; j < 6; ++j) {
                    auto p = at(j / 6.f + beat * (layer ? -.023f : .042f));
                    sparkle(lights, p, 1.32f + kick, snow, .9f);
                    lights.halo(p, 6, 6, 0xff7770, .75f);
                }
            }
        } else {
            // Segmented turbine, a rotating inner edge and radial meters.
            for (int i = 0; i < 24; i++) {
                float a = (i + beat * .55f) * circleRad / 24;
                auto c = jewel(i % 3 ? aqua : blue, i / 3);
                float width = i % 3 ? .47f : 1.9f;
                segment(lights, hub + Z * 8.f, radius * .81f, width, a, .225f, rgba(c, .78f), 1, 5);
                segment(lights, hub - Z * 9.f, radius, .52f, -a, .205f, rgba(c, .7f), 1, 5);
                for (int j = 0; j < 3; ++j) {
                    auto ray = radial(a + j * .082f);
                    auto inner = hub + ray * (radius * .845f);
                    float h = 1.6f + (2.5f + 5.f * kick) * (.5f + .5f * sinf(i * 2 + j + beat * 2));
                    lights.line(inner, inner + ray * h, j ? .54f : 1.06f, rgba(c, .47f));
                }
            }
        }
        // Floating lights on either side fill the PC view while the
        // portrait display keeps the central sculpture.
        if (!wide)
            return;
        for (int s : {-1, 1})
            for (int i = 0; i < 3; ++i) {
                vec3 p(s * (54 + 34 * i), 22.f + 16 * sinf(i * 4.1f + beat * .33f), -63.f + 15 * i);
                float r = 12 + i * 2 + kick;
                auto c = jewel(hue, i + 2);
                lights.halo(p, 2.3f * r, 2.2f * r, hue, .34f);
                emblem(back, p, r, love, .36f);
                for (int k = 0; k < 6; ++k)
                    segment(lights, p - Z * 6.f, r * 1.45f, .48f, k * circleRad / 6 + beat * s * .16f, .8f,
                            rgba(c, .5f), 1, 8);
            }
    }

    // Unlockable garland of turning, double-ended crystal pendants.
    // Their bright folds are closer than the colored outer facets.
    void prismLights() {
        for (int s : {-1, 1}) {
            for (int i = 0; i < 8; ++i) {
                float f = fract(.096f * beat + i / 8.f);
                float a = circleRad * f + .37f * s;
                vec3 p(s * (wide ? 68 + 31 * cosf(a) : 23 + 3 * cosf(a)), 45 - f * 53, -24 + 39 * f);
                float power = sinf(f * 3.14159f);
                auto h = Y * (2.38f + pulse + 1.4f * power);
                auto w = vec3(1.91f * cosf(a * 3), .24f, 1.75f * sinf(a * 3));
                auto tint = jewel(snow, i);
                auto center = p + Z * 2.13f;
                auto& out = p.z > 0 ? accents : lights;
                out.tri(center, p + h, p + w, rgba(tint, .93f * power));
                out.tri(center, p + h, p - w, rgba(snow, .67f * power));
                out.tri(center, p - h, p + w, rgba(jewel(snow, i + 2), .5f * power));
                out.tri(center, p - h, p - w, rgba(tint, .86f * power));
                out.line(p - h, p + w, .23f, rgba(snow, power));
                halo(out, p, 7.f, 8.f, tint, .56f * power);
                sparkle(out, p + h, 1.54f, white, power);
            }
        }
    }

    // Floating LED panels, each at a different depth, with a mirrored
    // equalizer on the glass floor. No backdrop is a flat video plate.
    void auditorium(Color accent, bool playing) {
        auto wash = [&](float y1, float y2, Color a, Color b) {
            back.fade({-216, y1, -118}, {216, y1, -118}, {216, y2, -118}, {-216, y2, -118}, rgba(a), rgba(b));
        };
        const bool love = fx.route < 0;
        if (love) {
            wash(-110, -15, 0x660e44, 0x220d2c);
            wash(-15, 50, 0x471137, 0x270c36);
            wash(50, 110, 0x270c36, 0x100727);
        } else if (fx.route > 0) {
            wash(-110, -15, 0x063c61, 0x031126);
            wash(-15, 50, 0x052957, 0x061134);
            wash(50, 110, 0x061134, 0x050921);
        } else {
            wash(-110, -15, 0x251349, 0x100f2c);
            wash(-15, 50, 0x22205c, 0x0d1741);
            wash(50, 110, 0x0d1741, 0x050c23);
        }
        const float span = wide ? 151.f : 55.f;
        lights.halo({0, 17, -89}, 106, 82, fx.route ? (love ? 0xa60a55 : 0x0428b7) : 0x4521bf, .55f);
        for (int s : {-1, 1}) {
            Color side = fx.route ? routeColor(accent, s < 0) : s < 0 ? 0x359fff : 0xee43db;
            float x = s * span;
            lights.halo({x * .82f, -60, -73}, span * .77f, 76, side, .52f);
            lights.halo({x * .72f, -7, -81}, span * .9f, 32, side, .20f);
            for (int i = 0; i < 3; i++) {
                float drift = sinf(beat * .34f + i * 2.1f + s);
                vec3 source(x * (.39f + i * .28f), -12, -76);
                vec3 flare = source + vec3(-s * (22 + i * 23) + 36 * drift, 126, -2);
                lights.fade(source - X * 1.2f, source + X * 1.2f, flare + X * 13.f, flare - X * 13.f,
                            rgba(i == 1 ? routeColor(accent) : side, .21f + .13f * pulse), rgba(side, 0));
                lights.halo(source, 8, 6, side, .56f);
            }
            for (int i = 0; i < 35; i++) {
                float dx = (i + .5f) * span / 35;
                float z = -85 + 44 * dx / span;
                float base = -11 - 6 * dx / span;
                float height = 4 + 5 * (1 + cosf(dx * .13f + beat * .62f)) +
                               5 * (1 + sinf(i * .47f - beat * .83f)) + pulse * 5 + 3 * sinf(i * 2.24f);
                for (int j = 0; j < height / 1.78f; j++) {
                    auto col = mix(rgba(love ? 0xcb398e : 0x415bdb), rgba(side), .5f + .5f * cosf(i * .18f));
                    col.a = (.20f + .3f * j / 16.f);
                    back.box({dx * s, base + j * 1.78f, z}, span / 43, 1.23f, col);
                    col.a *= .27f * (1 - j / 18.f);
                    back.box({dx * s, base - (j + 2) * 2.17f, z}, span / 43, 1.47f, col);
                }
            }
            if (wide && !fx.route) {
                for (int k = 0; k < 3; k++) {
                    float phase = s * .7f + k * 1.9f;
                    vec3 c(s * (50.f + 30 * k), 33 + 13 * cosf(phase) + 2.5f * sinf(beat * .32f + phase),
                           -73 + 13 * k);
                    float r = 21 - 4 * k;
                    auto u = X * r + Y * (s * (k - 1) * 1.2f) + Z * float(s * 3);
                    auto v = Y * r * .54f;
                    auto box = [&](vec3 p, float a, float h, vec4 col) {
                        back.quad(p - u * a - v * h, p + u * a - v * h, p + u * a + v * h, p - u * a + v * h,
                                  col);
                    };
                    box(c, 1, 1, rgba(side, .32f));
                    box(c, .986f, .974f, rgba(0x181b4c, .93f));
                    box(c + v * .88f, .99f, .10f, rgba(side, .18f));
                    for (int j = 0; j < 3; j++)
                        back.ring(c + v * .87f + u * (j * .08f - .9f), .36f, .36f, rgba(side, .85f), 8);
                    if (k == 0) {
                        for (int j = 0; j < 22; j++) {
                            float height =
                                .06f + .51f * std::abs(sinf(j * .75f + beat) * sinf(j * .35f + beat * .88f));
                            box(c + u * ((j - 10.5f) * .08f), .022f, height, rgba(side, .35f));
                        }
                    } else {
                        for (int j = 0; j < 3; j++) {
                            vec3 p = c + u * ((j - 1) * .42f);
                            back.line(p - u * .12f + v * .45f, p + u * .14f, 1.32f, rgba(side, .26f));
                            back.line(p + u * .14f, p - u * .12f - v * .45f, 1.32f, rgba(side, .26f));
                        }
                    }
                }
            }
            for (int j = 0; j < 4; j++) {
                float x = s * (27 + 26 * j);
                lights.line({x, -11, -48}, {x * 2, -91, -15}, .24f, rgba(side, .22f));
            }
        }
        for (int i = 0; i < 136; i++) {
            float y = fmodf(157 + i * 27.87f + beat * (.62f + (i % 5) * .41f), 152.f) - 60;
            float x = span * (2 * fmodf(i * .618034f, 1.f) - 1);
            float a = .25f + .4f * (.5f + .5f * sinf(i * 6.92f + beat * 1.3f));
            vec3 p(x, y, -98 + (i * 19) % 75);
            auto c = routeColor(i % 2 ? ice : bloom, i);
            if (i % 8 == 1) {
                auto r = radial(.37f * beat + i);
                auto d = r * float(1 + i % 3), t = vec3(-d.y, d.x, 0);
                back.tri(p + d, p - d * .6f + t * .8f, p - d * .6f - t * .8f, rgba(c, a * .55f));
            } else if (i % 4 == 0) {
                sparkle(lights, p, 1.3f, c, a);
                lights.halo(p, 3.8f, 3.8f, c, a * .38f);
            } else
                back.box(p, .42f, .42f, rgba(snow, a));
        }
        // Concentric animated arcs behind the performer.
        vec3 hub(0, playing ? (wide ? 30 : 24) : 13, -39);
        float r = playing ? 34.f : 39.f;
        if (prismActive)
            prismLights();
        if (fx.route) {
            marquee(hub, r);
            return;
        }
        lights.halo(hub, 2.1f * r, 1.85f * r, 0x495cfd, .56f);
        lights.halo(hub - X * 13.f, 31, 41, 0x02dffc, .44f);
        lights.halo(hub + X * 14.f, 33, 44, 0xff2ad5, .42f);
        for (int i = 0; i < 12; i++) {
            float a = i * circleRad / 12 + beat * .075f;
            Color tint = i % 2 ? 0x6e97ff : 0xe387ff;
            segment(lights, hub, r, .38f, a, .48f, rgba(tint, .63f), 1, 12);
            segment(lights, hub, r + 1.6f, 1.1f, -a, .25f, rgba(tint, .46f), 1, 8);
            if (i % 3 == 0) {
                vec3 p = hub + radial(a) * r;
                sparkle(lights, p, 1.8f, snow);
                lights.halo(p, 7, 7, tint, .88f);
            }
        }
        for (int j = 0; j < 96; j++) {
            vec3 v = radial(j * circleRad / 96);
            float h = (j % 4 == 0 ? 1.3f : .55f) + .7f * pulse;
            lights.line(hub + v * (r + 3), hub + v * (r + 3 + h), .26f, rgba(ice, .48f));
        }
    }

    static constexpr vec3 standUp{0, .90631f, .42262f}, along{0, -.42262f, .90631f};
    void podium(const Avatar& dancer, Placement place, bool playing, vec3 floorShift, vec3 singerShift) {
        float radius = playing ? (wide ? 21.f : 16.7f) : 22.f;
        vec3 center = vec3(0, place.y() - .4f, place.z()) + floorShift;
        // The near lip must stay behind the vertical plane at the panel's
        // lower edge, even as the platform slides closer to the audience.
        float reach = std::min(radius, dot(-center - Y * 68.04f, along) - .45f);
        auto at = [&](int i, float r, float h) {
            auto d = radial(circleRad * i / 80);
            return center + X * (d.x * r) + along * (d.y * r * reach / radius) + standUp * h;
        };
        for (int i = 0; i < 80; i++) {
            auto strip = [&](float r, float w, float h, float drop, vec4 c) {
                if (playing)
                    c.a *= w > 5 ? .14f : .63f;
                deck.quad(at(i, r, h), at(i + 1, r, h), at(i + 1, r - w, h - drop), at(i, r - w, h - drop),
                          c);
            };
            strip(radius, 0, 0, 3.55f, rgba(0x17153c, playing ? .66f : 1.f));
            strip(radius, 0, -2.6f, .45f, rgba(routeColor(i / 4 % 2 ? 0x477af7 : 0x6350cd, i / 4)));
            strip(radius, radius, 0, 0, rgba(0x393475));
            strip(radius - 1.15f, radius - 1.15f, 0, 0, rgba(0x202047));
            strip(radius, .46f, 0, 0, rgba(i % 5 ? jewel(routeColor(ice), i / 10) : white));
            strip(radius - 1.7f, .21f, 0, 0, rgba(0xb6c7ff));
            if (i % 4 != 0)
                strip(radius - 3, .46f, 0, 0, rgba(routeColor(i / 4 % 2 ? iris : 0x5581ff, i / 4)));
            halo(accents, at(i, radius, 0), 4.4f, 2.1f, routeColor(ice), .14f);
        }
        for (auto ankle : dancer.ankles) {
            vec3 q = ankle + singerShift - center;
            auto p = center + X * q.x + along * (dot(q, along) + 1);
            deck.halo(p, 7.8, 3.1, 0x090924, .86f / (1 + std::max(0.f, dot(q, standUp) - 3) * .25f));
        }
    }
};

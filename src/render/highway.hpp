#pragma once
#include "concert.hpp"

enum class Controls { Keyboard, XInput, DualSense, Auto, Tilt };

struct Highway : Concert {
    Controls controls = Controls::Keyboard;
    bool phoneControls() const { return controls == Controls::Auto || controls == Controls::Tilt; }
    bool pad() const { return controls == Controls::XInput || controls == Controls::DualSense; }
    bool ps5() const { return controls == Controls::DualSense; }
    // Match the physical order of the four face buttons. The same geometry
    // is used for menu prompts, the help card and the tilted 3D keys.
    static constexpr Color symbols[4] = {0xff99e9, 0x83ceff, 0x71ffca, 0xff858d};
    void symbol(int lane, vec3 p, float size, Color color) {
        float r = size * .5f, w = size * .155f;
        vec4 c = rgba(color);
        if (lane == 0) {
            for (int side : {-1, 1}) {
                front.box(p + side * (r - w * .5f) * X, w, size, c);
                front.box(p + side * (r - w * .5f) * Y, size, w, c);
            }
        } else if (lane == 1) {
            for (int side : {-1, 1}) {
                auto arm = vec3(r, r * side, 0) * .88f;
                front.line(p - arm, p + arm, w * 1.24f, c);
            }
        } else if (lane == 2) {
            vec3 corners[] = {{0, r * 1.12f, 0}, {-r * 1.24f, -r, 0}, {r * 1.24f, -r, 0}};
            auto inner = [&](vec3 a) { return a * .59f - Y * (r * .12f); };
            for (int i = 0; i < 3; ++i) {
                vec3 a = corners[i], b = corners[(i + 1) % 3];
                front.quad(p + a, p + b, p + inner(b), p + inner(a), c);
            }
        } else
            front.ring(p, r * 1.09f, w, c, 32);
    }
    void legend(int lane, vec3 p, float size, bool light) {
        if (ps5())
            symbol(lane, p, size, light ? night : symbols[lane]);
        else
            text.label(std::string(1, (phoneControls() ? "1234"
                                       : pad()         ? "XAYB"
                                                       : "DFJK")[lane]),
                       p.x, p.y, size, light ? night : snow, p.z);
    }
    const Color lanes[4] = {0x65eaff, 0xa1adff, 0xf993ff, 0x7affda};
    vec3 point(float lane, float t) const {
        return {(lane - 1.5f) * Flight::spread(t, wide), Flight::y(t, wide), Flight::z(t, wide)};
    }
    void track() {
        auto left = [&](float t) { return point(-.5f, t); };
        auto right = [&](float t) { return point(3.5f, t); };
        // Past the timing line the deck rolls away below the keyboard.
        float bottom = 1 + 28.f / (Flight::y(0, wide) - Flight::keyboardY);
        auto end = [&](float lane) { return point(lane, bottom); };
        road.fade(left(0), right(0), right(1), left(1), rgba(0x100f26, .82f), rgba(0x23184a, .92f));
        road.fade(left(1), right(1), end(3.5f), end(-.5f), rgba(0x21173f), rgba(0x37306a, .2f));
        for (int i = 0; i <= 12; i++) {
            bool edge = i == 0 || i == 12;
            float lane = -.5f + i / 3.f;
            float w = edge ? .32f : i % 3 ? .12f : .22f;
            auto color = rgba(edge ? routeColor(0x9dddfc) : 0xd4cdff, edge ? .76f : i % 3 ? .115f : .34f);
            road.line(point(lane, 0), point(lane, 1), w, color);
            road.line(point(lane, 1), end(lane), w, color);
        }
        for (int i = 0; i < 7; i++) {
            float t = (i + fract(beat)) / 7;
            road.line(left(t), right(t), .15f, rgba(0xbdcdff, .14f));
        }
        float dh = wide ? .045f : .056f;
        for (int i = 0; i < 4; i++) {
            vec3 a = point(i - .5f, 1 - dh), b = point(i + .5f, 1 - dh);
            vec3 c = point(i + .5f, 1 + dh), d = point(i - .5f, 1 + dh);
            a.z = b.z = c.z = d.z = Flight::keyboardZ;
            road.quad(a, b, c, d, rgba(0x120f31, .95f));
            road.line(a, b, .62f, rgba(jewel(routeColor(0xcc75ff), i * 2)));
            road.line(c, d, .44f, rgba(routeColor(0x8e68ff, 1)));
            road.line(a, d, .28f, rgba(0xb197ff));
            if (i == 3)
                road.line(b, c, .43f, rgba(0xff96ff));
            auto p = point(i, 1);
            halo(accents, p, Flight::spread(1, wide) * 1.22f, 7.5f, routeColor(0xb535ff), .31f);
        }
    }

    void switchKey(int lane, const Game& game) {
        auto p = point(lane, 1);
        auto h = game.hits[lane];
        bool held = game.holding(lane);
        float t = float(game.seconds(beat - h.beat));
        bool active = t < .16f || held;
        auto hue = held ? lemon : (active && h.grade == 3 ? pink : lanes[lane]);
        // Tilt each cap, including the legend, around its own centre. This
        // keeps its bottom edge inside the 25-degree clipping plane.
        vec3 q(p.x, Flight::capY(wide), Flight::capZ);
        auto tilt = [&](Batch& batch, size_t first, float centerY) {
            for (size_t i = first; i < batch.vertices.size(); ++i) {
                auto& v = batch.vertices[i].p;
                v.z += (v.y - centerY) * Flight::capTilt;
            }
        };
        float width = wide || phoneControls() ? 13.6f : 9.f;
        size_t base = front.vertices.size();
        front.pill(q - Y * .64f - Z * .70f, width, wide ? 8.7f : 6.1f, rgba(hue, .85f), 1.3f);
        tilt(front, base, q.y - .64f);
        if (active) {
            q.y -= .52f;
            q.z -= Flight::pressDepth;
        }
        size_t face = front.vertices.size(), firstLetter = text.vertices.size();
        front.pill(q, width, wide ? 8.7f : 6.1f, rgba(active ? hue : 0x242345), 1.3f);
        front.pill(q, width - .43f, wide ? 8.22f : 5.68f, rgba(active ? white : 0x242345), 1.15f);
        front.pill(q + Y * (wide ? 3.5f : 2.54f), width - .9f, .21f, rgba(hue));
        legend(lane, q, wide ? 4.8f : 3.8f, active);
        tilt(front, face, q.y);
        tilt(text, firstLetter, q.y);
        if (active) {
            halo(glow, q, width * 1.5f, 9, hue, .42f);
            halo(glow, p, Flight::spread(1, wide), 8, hue, .29f);
        }
        // The timing markers are at the exact depth of the note head.
        float gap = wide ? 4.f : 2.1f;
        for (int side : {-1, 1}) {
            auto c = p + X * (side * gap);
            diamond(targets, c, wide ? 1.7f : 1.12f, wide ? 1.05f : .88f, .35f, rgba(hue, .62f));
        }
        diamond(targets, p, wide ? 1.95f : 1.33f, wide ? 1.23f : 1.f, 1, rgba(hue, .45f));
    }

    void ribbon(const Note& n) {
        float a = clamp(Flight::fraction(beat, n.end()), 0.f, 1.f);
        float b = n.holding ? 1.f : clamp(Flight::fraction(beat, n.beat), 0.f, 1.f);
        if (b <= a)
            return;
        auto p = [&](float s, float t) { return point(n.lane + s * .483f, t); };
        float brightness = n.holding ? .88f : .55f;
        auto warm = n.holding ? 0xffe035 : 0xffbc24;
        bars.fade(p(-1, a), p(1, a), p(1, b), p(-1, b), rgba(0xfff8ac, .26f), rgba(warm, brightness));
        bars.fade(p(-.58f, a), p(.58f, a), p(.58f, b), p(-.58f, b), rgba(lemon, .14f), rgba(0xfffbc7, .42f));
        for (int side : {-1, 1})
            bars.line(p(side, a), p(side, b), .29f, rgba(0xfff3a3, .92f));
        for (int j = 0; j < 4; j++) {
            float t = mix(a, b, (j + fract(beat * 2)) / 4);
            for (int s : {-1, 1})
                bars.line(p(s * .2f, t), p(0, t) + Y * .74f, .21f, rgba(snow, .72f));
        }
        if (n.holding) {
            auto pos = point(n.lane, 1.f);
            halo(glow, pos, Flight::spread(1, wide) * .84f, 14, lemon, .45f);
            for (int i = 0; i < 14; i++) {
                float t = fract(beat * .59f + .618f * i);
                vec3 q = pos + vec3((wide ? 16.f : 6.f) * cosf(i * 5.21f) * (.64f + t), t * 19, 6 * t);
                float r = std::min(.5f + 1.25f * (1 - t), room(q).x);
                if (r > 0)
                    sparkle(glow, q, r, lemon, 1 - t);
            }
        }
    }
    void bar(int lane, float t, bool hold, bool chord, bool tail = false) {
        float width = Flight::spread(t, wide);
        float h = (wide ? 1.02f : 1.f) + (wide ? 1.56f : 1.02f) * t;
        float halfW = width * .475f;
        vec3 center = point(lane, t);
        auto cap = hold ? 0xffaf14 : chord ? 0x3dffc2 : 0x9076ff;
        auto rim = hold ? 0xfff547 : chord ? 0x5ffff2 : 0x60eaff;
        auto col = hold ? 0xffef9b : chord ? 0x94ffe1 : 0xc8ddff;
        // Match the trapezoid to the lane edges. The face is flat in Z so
        // the full centreline reaches the matching key at exactly t = 1.
        auto at = [&](float x, float y) {
            float row = t - h * y / (Flight::y(0, wide) - Flight::keyboardY);
            return vec3((lane - 1.5f + x * .475f) * Flight::spread(row, wide), center.y + h * y, center.z);
        };
        auto fill = [&](float w, float bottom, float top, vec4 c, vec4 d) {
            bars.fade(at(-w, bottom), at(w, bottom), at(w, top), at(-w, top), c, d);
        };
        fill(1.02f, -1.31f, 1.06f, rgba(0x090723), rgba(0x180f46));
        fill(1, -1.13f, 1, rgba(rim), rgba(cap));
        fill(.97f, -.76f, .79f, rgba(col), rgba(white));
        fill(.96f, .55f, .76f, rgba(white, .47f), rgba(white));
        for (int s : {-1, 1}) {
            float x = s * .902f;
            bars.quad(at(x - .041f, -.5f), at(x + .041f, -.5f), at(x + .041f, .39f), at(x - .041f, .39f),
                      rgba(cap));
        }
        if (hold && !tail)
            for (float k : {-.12f, 0.f, .12f})
                diamond(bars, at(k, 0), halfW * .047f, h * .45f, 1, rgba(0xe69a00));
        halo(accents, center, width * 1.2f, h * 3.4f, hold ? 0xffad1d : 0x6764ff, hold ? .57f : .36f);
    }
    // BEAT splits the struck bar along the stroke. The two cut faces
    // hinge towards the viewer behind the next playable note head.
    void slice(int lane, float age, bool perfect) {
        const float t = age / (perfect ? .34f : .27f);
        if (t >= 1)
            return;
        vec3 p = point(lane, 1);
        float sign = lane < 2 ? 1.f : -1.f;
        float power = perfect ? 1.f : .7f;
        float rise = 1.f - (1.f - t) * (1.f - t);
        float alpha = (1.f - smoothstep(.19f, 1.f, t)) * power;
        float w = .46f * Flight::spread(1, wide), h = wide ? 2.55f : 1.98f;
        for (int side : {-1, 1}) {
            float turn = side * rise * (wide ? .29f : .54f);
            auto vertex = [&](float x, float y) {
                // x=0 is the exposed diagonal edge, x=1 the original end.
                float u = mix(sign * y * h * .56f, side * w, x);
                float v = h * y;
                float scale = 1 - .68f * rise;
                vec3 q = p + vec3((u * cosf(turn) - v * sinf(turn)) * scale,
                                  (u * sinf(turn) + v * cosf(turn)) * scale, 0);
                q.x += side * (wide ? 12.f : 3.9f) * rise;
                q.y += (side * sign < 0 ? 6.f : 10.f) * rise;
                q.z += (6.f - x * 4.f) * rise;
                q.z = std::min(q.z, .46631f * (q.y + 67.f));
                return q;
            };
            auto a = vertex(0, -1), b = vertex(1, -1), c = vertex(1, 1), d = vertex(0, 1);
            vec3 depth = vec3(0, -.9f, -1.25f);
            targets.quad(a, b, b + depth, a + depth, rgba(0x2835ae, alpha));
            targets.fade(a, b, c, d, rgba(0x2335be, alpha), rgba(0x11eaff, alpha));
            targets.tri(a, d, c, rgba(0xfaffff, .77f * alpha));
            targets.line(b, c, .4f, rgba(snow, alpha));
            glow.line(a, d, 1.4f, rgba(aqua, alpha));
            glow.line(a, d, .68f, rgba(snow, alpha));
            halo(glow, d, 6, 5, aqua, .71f * alpha);
        }
        // A tapered cyan blade with two thinner afterimages. The low
        // endpoint recedes so it stays above the tilted display boundary.
        vec3 blade(sign * (wide ? 24.f : 12.f), (wide ? 25.f : 19.f) * power, 8.f * power);
        vec3 start = p - vec3(sign * (wide ? 6.f : 3.8f), 4.5f, 1.f);
        for (int i = 0; i < (perfect ? 3 : 1); ++i) {
            float fade = alpha * (i ? .49f : 1.f);
            auto a = start + X * (sign * i * .86f) + blade * (t * t * .56f);
            auto b = start + blade * (.66f + .34f * rise - .07f * i) - X * (sign * i * 2.1f);
            auto mid = mix(a, b, .38f);
            auto edge = vec3(1, -sign * .56f, 0) * (i ? .44f : 1.27f) * power;
            if (!i)
                front.quad(a, mid + edge * 1.4f, b, mid - edge * 1.4f, rgba(0x0b225c, .88f * fade));
            glow.quad(a, mid + edge, b, mid - edge, rgba(aqua, fade));
            glow.line(a, b, i ? .24f : .6f, rgba(white, fade));
            halo(glow, b, 6, 5, ice, .55f * fade);
            if (!i)
                sparkle(glow, b, 2.32f, white, fade);
        }
    }
    void fireworks(const Game& g) {
        float f = float(g.beat - g.fever);
        if (f < 2) {
            for (int i = 0; i < 40; i++) {
                vec3 origin(0, wide ? 23.f : 17.f, -21.f);
                float a = circleRad * i / 40;
                auto axis = radial(a + f * .05f), v = vec3(-axis.y, axis.x, 0);
                auto hue = jewel(routeColor(lanes[i % 4], i), i / 5);
                lights.tri(origin + axis * 14.f, origin + axis * 117.f + v * 5.f,
                           origin + axis * 117.f - v * 5.f, rgba(hue, .2f * expf(-f * 2)));
                float u = (f + i * .014f) / 2.5f;
                auto p = origin + axis * (14.f + (wide ? 103 : 55) * u) + Z * (u * 40);
                if (std::abs(p.x) > 17 && p.y > -26 && p.y < 46 && room(p).x > 2) {
                    diamond(glow, p, 1.6f, 1.9f, .48f, rgba(hue, 1 - u));
                    halo(glow, p, 6, 6, hue, .63f * (1 - u));
                }
            }
        }
        for (int i = 0; i < 4; i++) {
            auto hit = g.hits[i];
            float age = float(g.seconds(g.beat - hit.beat));
            const bool holding = g.holding(i);
            if (holding)
                age = fmodf(age, .38f);
            float t = age / .56f;
            if (t >= 1 || t < 0)
                continue;
            vec3 p = point(i, 1);
            float size = wide ? 1.f : .61f, energy = 1 - t;
            float w = Flight::spread(1, wide);
            Color hue = hit.grade == 3   ? 0xff3c6d
                        : holding        ? lemon
                        : hit.grade == 0 ? routeColor(ice)
                        : hit.grade == 1 ? mint
                                         : iris;
            bool cut = fx.route > 0 && !holding && hit.grade != 3;
            float mult = (hit.grade == 0 ? 1 : .7f) * (cut ? .42f : 1.f);
            halo(glow, p, w * 1.15f, 17, hue, .55f * energy * mult);
            halo(glow, p, w * .51f, 5, white, .67f * energy * mult);
            halo(glow, p, w * 1.41f, 1.19f, hue, .7f * energy);
            if (hit.grade == 3)
                continue;
            if (cut)
                slice(i, age, hit.grade == 0);
            auto top = p + vec3(0, 34, 9);
            float beam = std::min(w * .76f, room(top).x);
            glow.fade(p - X * w * .48f, p + X * w * .48f, top + X * beam, top - X * beam,
                      rgba(hue, .47f * energy * mult), rgba(hue, 0));
            for (int k = 0; k < 3; k++) {
                float r = (4 + 14 * t + k * 2.7f) * size;
                auto center = p + vec3(0, 1 + 8 * t, 1 + 3 * t);
                auto space = room(center);
                auto c = rgba(jewel(hue, k * 2), energy * .87f);
                float radius = std::min(r, space.x), h = std::min(r * .55f, space.y);
                if (fx.route > 0 && !hit.grade)
                    glow.ring(center, radius, .38f, c, 36, 0, h / radius);
                else
                    diamond(glow, center, radius, h, .045f, c);
            }
            for (int k = 0; k < (hit.grade == 0 ? 22 : 13); k++) {
                float a = 3.14159f * (k * .618034f - floorf(k * .618034f));
                float d = (6 + t * (14 + (k * 7) % 28)) * size;
                vec3 q = p + vec3(cosf(a) * d, sinf(a) * d * 1.26f - 11 * t * t, (3 + float(k % 13)) * t);
                auto col = k % 3 == 1 ? snow : jewel(hue, k);
                auto space = room(q);
                float visible = clamp(std::min(space.x, space.y) / 3.f, 0.f, 1.f);
                if (visible <= 0)
                    continue;
                float fade = energy * visible, scale = size * visible;
                if (cut && k % 3 == 1) {
                    auto dir = radial(a) * scale;
                    vec3 edge(-dir.y * .7f, dir.x * .7f, 0);
                    glow.tri(q + dir * 2.6f, q - dir + edge, q - dir - edge, rgba(col, fade));
                } else if (fx.route < 0 && !hit.grade && !holding && k % 7 == 2)
                    emblem(glow, q, 2.17f * scale, true, fade);
                else if (k % 3 == 0)
                    sparkle(glow, q, (2.4f - 1.5f * t) * scale, col, fade);
                else
                    diamond(glow, q, (.7f + .5f * sinf(k * 9)) * scale, 1.3f * scale, .96f, rgba(col, fade));
                halo(glow, q, 3, 3, col, .73f * fade);
            }
        }
    }
    void highway(const Game& game) {
        track();
        for (int i = 0; i < 4; i++)
            switchKey(i, game);
        for (auto& n : game.notes)
            if (!n.done && n.duration > 0)
                ribbon(n);
        for (int j = int(game.notes.size()) - 1; j >= 0; j--) {
            auto& n = game.notes[j];
            if (n.done)
                continue;
            float t = Flight::fraction(game.beat, n.beat);
            if (t < 0)
                continue;
            bool pair = j > 0 && game.notes[j - 1].beat == n.beat;
            bool chord = pair || (j + 1 < int(game.notes.size()) && game.notes[j + 1].beat == n.beat);
            if (pair && !game.notes[j - 1].done)
                bars.line(point(n.lane, t), point(game.notes[j - 1].lane, t), .53f, rgba(lime));
            if (n.duration > 0) {
                float tail = Flight::fraction(game.beat, n.end());
                if (tail >= 0)
                    bar(n.lane, tail, true, false, true);
            }
            float head = n.holding ? 1.f : n.duration > 0 ? std::min(t, 1.f) : t;
            bar(n.lane, head, n.duration > 0, chord);
        }
        fireworks(game);
    }
};

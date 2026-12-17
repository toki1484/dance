#pragma once
#include "concert.hpp"

struct Highway : Concert {
    const Color lanes[4] = {0x65eaff, 0xa1adff, 0xf993ff, 0x7affda};
    vec3 point(float lane, float t) const {
        return {(lane - 1.5f) * Flight::spread(t, wide), Flight::y(t, wide), Flight::z(t)};
    }
    void track() {
        auto left = [&](float t) { return point(-.5f, t); };
        auto right = [&](float t) { return point(3.5f, t); };
        // Past the timing line the deck rolls away below the keyboard.
        auto end = [&](float lane) { return vec3(point(lane, 1).x * 1.28f, -76, -5.f); };
        road.fade(left(0), right(0), right(1), left(1), rgba(0x100f26, .82f), rgba(0x23184a, .92f));
        road.fade(left(1), right(1), end(3.5f), end(-.5f), rgba(0x21173f), rgba(0x37306a, .2f));
        for (int i = 0; i <= 12; i++) {
            bool edge = i == 0 || i == 12;
            float lane = -.5f + i / 3.f;
            float w = edge ? .32f : i % 3 ? .12f : .22f;
            auto color = rgba(edge ? 0x9dddfc : 0xd4cdff, edge ? .76f : i % 3 ? .115f : .34f);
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
            c.z = d.z = 4.12f;
            road.quad(a, b, c, d, rgba(0x120f31, .95f));
            road.line(a, b, .62f, rgba(0xcc75ff));
            road.line(c, d, .44f, rgba(0x8e68ff));
            road.line(a, d, .28f, rgba(0xb197ff));
            if (i == 3)
                road.line(b, c, .43f, rgba(0xff96ff));
            auto p = point(i, 1);
            accents.halo(p, Flight::spread(1, wide) * 1.22f, 7.5f, 0xb535ff, .31f);
        }
    }

    void switchKey(int lane, char letter, const Game& game) {
        auto p = point(lane, 1);
        auto h = game.hits[lane];
        bool held = game.holding(lane);
        float t = float(game.seconds(beat - h.beat));
        bool active = t < .16f || held;
        auto hue = held ? lemon : (active && h.grade == 3 ? pink : lanes[lane]);
        // The label sits just in front of the judging line, remaining visible
        // while the head of a long note is parked on the receptor.
        auto q = p - Y * (wide ? 9.6f : 8.2f);
        q.z = 1.9f;
        float width = wide ? 13.6f : 9.f;
        front.pill(q - Y * .64f, width, wide ? 8.7f : 6.1f, rgba(hue, .85f), 1.3f);
        if (active)
            q.y -= .52f;
        front.pill(q, width, wide ? 8.7f : 6.1f, rgba(active ? hue : 0x242345), 1.3f);
        front.pill(q, width - .43f, wide ? 8.22f : 5.68f, rgba(active ? white : 0x242345), 1.15f);
        front.pill(q + Y * (wide ? 3.5f : 2.54f), width - .9f, .21f, rgba(hue));
        text.label(std::string(1, letter), q.x, q.y, wide ? 4.8f : 3.8f, active ? night : snow, q.z);
        if (active) {
            glow.halo(q, width * 1.5f, 9, hue, .42f);
            glow.halo(p, Flight::spread(1, wide), 8, hue, .29f);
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
        float b = clamp(Flight::fraction(beat, n.beat), 0.f, 1.f);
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
            glow.halo(pos, Flight::spread(1, wide) * .84f, 14, lemon, .45f);
            for (int i = 0; i < 14; i++) {
                float t = fract(beat * .59f + .618f * i);
                vec3 q = pos + vec3((wide ? 16.f : 6.f) * cosf(i * 5.21f) * (.64f + t), t * 19, 6 * t);
                sparkle(glow, q, .5f + 1.25f * (1 - t), lemon, 1 - t);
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
            float slope = (wide ? 26.5f : 9.f) / (Flight::y(0, wide) - Flight::keyboardY);
            float shiftX = -slope * h * y * (lane - 1.5f + x * .475f);
            return center + vec3(x * halfW + shiftX, h * y, 0);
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
        accents.halo(center, width * 1.2f, h * 3.4f, hold ? 0xffad1d : 0x6764ff, hold ? .57f : .36f);
    }
    void fireworks(const Game& g) {
        float f = float(g.beat - g.fever);
        if (f < 2) {
            for (int i = 0; i < 40; i++) {
                vec3 origin(0, wide ? 23.f : 17.f, -21.f);
                float a = circleRad * i / 40;
                auto axis = radial(a + f * .05f), v = vec3(-axis.y, axis.x, 0);
                auto hue = lanes[i % 4];
                lights.tri(origin + axis * 14.f, origin + axis * 117.f + v * 5.f,
                           origin + axis * 117.f - v * 5.f, rgba(hue, .2f * expf(-f * 2)));
                float u = (f + i * .014f) / 2.5f;
                auto p = origin + axis * (14.f + (wide ? 103 : 55) * u) + Z * (u * 40);
                if (std::abs(p.x) > 17 && p.y > -26) {
                    diamond(glow, p, 1.6f, 1.9f, .48f, rgba(hue, 1 - u));
                    glow.halo(p, 6, 6, hue, .63f * (1 - u));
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
                        : hit.grade == 0 ? ice
                        : hit.grade == 1 ? mint
                                         : iris;
            float mult = hit.grade == 0 ? 1 : .7f;
            glow.halo(p, w * 1.15f, 17, hue, .55f * energy * mult);
            glow.halo(p, w * .51f, 5, white, .67f * energy);
            glow.halo(p, w * 1.41f, 1.19f, hue, .7f * energy);
            if (hit.grade == 3)
                continue;
            glow.fade(p - X * w * .48f, p + X * w * .48f, p + vec3(w * .76f, 34, 9),
                      p + vec3(-w * .76f, 34, 9), rgba(hue, .67f * energy * mult), rgba(hue, 0));
            for (int k = 0; k < 3; k++) {
                float r = (4 + 14 * t + k * 2.7f) * size;
                diamond(glow, p + vec3(0, 1 + 5 * t, 2 + 6 * t), r, r * .55f, .045f,
                        rgba(hue, energy * .87f));
            }
            for (int k = 0; k < (hit.grade == 0 ? 22 : 13); k++) {
                float a = 3.14159f * (k * .618034f - floorf(k * .618034f));
                float d = (6 + t * (14 + (k * 7) % 28)) * size;
                vec3 q = p + vec3(cosf(a) * d, sinf(a) * d * 1.26f - 11 * t * t, (3 + float(k % 13)) * t);
                auto col = k % 3 == 1 ? snow : hue;
                if (k % 3 == 0)
                    sparkle(glow, q, (2.4f - 1.5f * t) * size, col, energy);
                else
                    diamond(glow, q, (.7f + .5f * sinf(k * 9)) * size, 1.3f * size, .96f, rgba(col, energy));
                glow.halo(q, 3, 3, col, .73f * energy);
            }
        }
    }
    void highway(const Game& game, bool pad) {
        track();
        for (int i = 0; i < 4; i++)
            switchKey(i, (pad ? "XAYB" : "DFJK")[i], game);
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
            bar(n.lane, n.holding ? 1 : t, n.duration > 0, chord);
        }
        fireworks(game);
    }
};

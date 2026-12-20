#pragma once
#include "concert.hpp"
#include "game/game.hpp"

// The wall and its markings share one trajectory in physical panel space.
// The player's marker stays at the near end of the flight.
struct Dodge {
    Concert& c;
    float nearZ;
    static constexpr Color red = 0xff2449, mint = 0x37ffcb, ink = 0x0a1232;
    float span() const { return c.wide ? 1.58f : 1.f; }
    float x(float mm) const { return .8f * span() * mm; }
    float z(float t) const { return mix(-65.f, nearZ, t); }

    void wall(float left, float right, float t, float visibility) {
        auto& b = c.front;
        float scale = .36f + .64f * t * t;
        float w = (right - left) * scale * .5f;
        float h = (c.wide ? 12.4f : 11.f) * scale;
        vec3 p((left + right) * (.40f + .10f * scale), 9.f - 2.f * t, z(t));
        auto at = [&](int i) {
            float r = 1.55f * scale;
            vec2 edge[] = {{-w + r, -h}, {w - r, -h}, {w, -h + r}, {w, h - r},
                           {w - r, h},   {-w + r, h}, {-w, h - r}, {-w, -h + r}};
            return p + vec3(edge[i % 8], 0);
        };
        auto tint = [&](Color color, float alpha = 1) { return rgba(color, alpha * visibility); };
        auto back = [&](vec3 v) { return vec3(v.x * .83f, mix(10.f, v.y, .83f), v.z - 15.f); };
        for (int i = 0; i < 8; ++i) {
            auto a = at(i), d = at(i + 1);
            b.line(back(a), back(d), .5f * scale, tint(red, .74f));
            b.fade(a, d, back(d), back(a), tint(0xe10840, .61f), tint(0xff4268, .15f));
            b.line(a, back(a), .42f * scale, tint(0xff8297));
        }
        for (int i = 0; i < 8; ++i)
            b.tri(p, at(i), at(i + 1), tint(i == 4 ? 0xf80934 : 0xbe002f, .48f));
        // Alternating hazard stripes, with bright, chamfered outer edges.
        for (int side : {-1, 1}) {
            auto corner = p + side * (h - 2.3f * scale) * Y - (w - 1.45f * scale) * X;
            int count = std::max(1, int((right - left) / 3.28f));
            auto step = X * ((2 * w - 2.9f * scale) / count);
            for (int i = 0; i < count; ++i) {
                auto a = corner + step * float(i) - Y * scale;
                auto d = a + step * .39f + 2 * scale * Y;
                b.quad(a, a + step * .57f, d + step * .57f, d, tint(0xffcb9d, .84f));
            }
        }
        for (int i = 0; i < 8; ++i) {
            auto a = at(i), d = at(i + 1);
            b.line(a, d, 1.46f * scale, tint(red));
            b.line(a, d, .50f * scale, tint(0xffebe0));
            c.glow.line(a, d, 2.5f * scale, tint(red, .33f));
        }
        float r = 4.3f * scale;
        b.ring(p, r, r, tint(0x620b2a, .94f));
        b.ring(p, r, .47f * scale, tint(0xff6d7b));
        for (int i : {-1, 1}) {
            auto v = vec3(1, i, 0) * r * .45f;
            b.line(p - v, p + v, 1.28f * scale, tint(white));
        }
    }

    void opening(int side, bool selected) {
        auto& b = c.front;
        vec3 p(x(25.f * side), 6.9f, nearZ);
        float r = side ? 5.6f : x(Game::homeMM);
        b.pill(p, 2 * r, 16.5f, rgba(0x022d3b, .74f), 2);
        for (int i : {-1, 1}) {
            auto a = p + X * (i * (r - .21f));
            b.line(a - Y * 6.f, a + Y * 6.f, .46f, rgba(mint));
            c.halo(c.glow, a, 1.42f, 8.f, mint, .48f);
        }
        c.halo(c.glow, p, 6.f, 11.f, mint, selected ? .54f : .2f);
        if (selected) {
            auto elbow = p + vec3(-.8f, -2, 0);
            b.line(p - X * 3.f, elbow, 1.35f, rgba(white));
            b.line(elbow, p + vec3(3, 2.55f, 0), 1.35f, rgba(white));
        } else {
            for (int i : {-1, 1}) {
                float dir = side ? side : -i;
                float dx = side ? i * 1.68f : i * 3.14f;
                auto tip = p + X * (dx + dir * (1.03f + .46f * c.pulse));
                for (int j : {-1, 1})
                    b.line(tip, tip + vec3(-dir * 2.25f, j * 2.58f, 0), 1.36f,
                           rgba(i == side || !side ? mint : white));
            }
        }
    }

    void player(float mm, bool safe, bool home) {
        auto& b = c.front;
        float y = -4.8f;
        auto point = [&](float v) { return vec3(x(v), y, nearZ); };
        b.line(point(-31), point(31), 1.9f, rgba(ink));
        for (int i : {-1, 1}) {
            auto a = point(i * (home ? Game::homeMM : Game::sideMM));
            b.line(point(0), a, .89f, rgba(home ? mint : red));
            b.line(a, point(i * 31), .89f, rgba(home ? red : mint));
            b.line(a - Y, a + Y, .45f, rgba(white));
        }
        auto p = point(clamp(mm, -26.f, 26.f));
        auto color = safe ? mint : 0xff6072;
        b.ring(p, 3.86f, 3.86f, rgba(ink));
        b.ring(p, 3.62f, 3.62f, rgba(white));
        b.pill(p, 6.05f, 4.32f, rgba(ink));
        for (int i : {-1, 1}) {
            b.pill(p + X * (i * 1.16f), .95f, 2.f, rgba(color));
            b.pill(p + X * (i * 3.5f), 1.25f, 2.85f, rgba(color));
        }
    }

    void approach(bool home, float remaining, bool invite, int selected, float lean) {
        const float t = clamp(1 - remaining * .25f, 0.f, 1.f);
        const float opacity = invite ? .33f : 1.f;
        if (home) {
            wall(-25.5f * span(), -x(Game::homeMM), t, opacity);
            wall(x(Game::homeMM), 25.5f * span(), t, opacity);
        } else
            wall(-x(Game::sideMM), x(Game::sideMM), t, opacity);
        // The optional high five has its own cursor. Keep the oncoming
        // walls visible behind the hand, without competing instructions.
        if (invite)
            return;
        if (home)
            opening(0, selected != 0);
        else
            for (int i : {-1, 1})
                opening(i, selected == i);
        player(std::isfinite(lean) ? lean : 0, selected != 0, home);
    }

    void passage(bool home, bool fail, float age) {
        float u = clamp(age / .72f, 0.f, 1.f);
        for (int i = 0; i < 28; ++i) {
            float y = -3.f + fract(i * .618f) * 20.f;
            int sign = i % 2 ? 1 : -1;
            float x0 = (home ? 16.f : 6.f) + 4.f * sinf(i * 32.f);
            vec3 p(sign * mix(x0, 25.f, u) * span(), y + u * 3 * sinf(i * 4.f), nearZ - 6 + u * 7);
            auto axis = Concert::radial(i * 3.7f + u * 5);
            auto cross = vec3(-axis.y, axis.x, 0) * .88f;
            auto color = fail ? red : i % 3 ? mint : white;
            c.front.tri(p + axis * 1.7f, p - axis + cross, p - axis - cross, rgba(color, 1 - u));
            c.halo(c.glow, p, 2.7f, 2.7f, color, .6f * (1 - u));
        }
    }
};

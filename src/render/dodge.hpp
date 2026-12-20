#pragma once
#include "concert.hpp"
#include "game/game.hpp"

// The wall and its markings share one trajectory in physical panel space.
// The player's marker stays at the near end of the flight.
struct Dodge {
    Concert& c;
    static constexpr float nearZ = -7.f;
    static constexpr Color red = 0xff2449, mint = 0x37ffcb, ink = 0x0a1232;
    float span() const { return c.wide ? 1.95f : 1.f; }
    float x(float mm) const { return .8f * span() * mm; }
    float z(float t) const { return mix(-76.f, nearZ, t); }

    void wall(float left, float right, float y, float halfHeight, float t, float visibility) {
        auto& b = c.walls;
        float scale = .44f + .56f * t * t;
        if (left > right)
            std::swap(left, right);
        float w = (right - left) * scale * .5f;
        float h = halfHeight * scale;
        vec3 p((left + right) * (.40f + .10f * scale), y, z(t));
        auto at = [&](int i) {
            float r = 1.55f * scale;
            vec2 edge[] = {{-w + r, -h}, {w - r, -h}, {w, -h + r}, {w, h - r},
                           {w - r, h},   {-w + r, h}, {-w, h - r}, {-w, -h + r}};
            return p + vec3(edge[i % 8], 0);
        };
        auto tint = [&](Color color, float alpha = 1) { return rgba(color, alpha * visibility); };
        auto back = [&](vec3 v) { return vec3(v.x * .83f, mix(p.y, v.y, .79f), v.z - 15.f); };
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
            c.wallLights.line(a, d, 2.5f * scale, tint(red, .33f));
        }
        float r = std::min(4.3f, halfHeight - 2.6f) * scale;
        const float dx = p.x == 0 ? 14.4f * span() * scale : 0;
        for (int k = 0; k < (dx ? 2 : 1); ++k) {
            const vec3 center = p + X * (k ? -dx : dx);
            b.ring(center, r, r, tint(0x620b2a, .94f));
            b.ring(center, r, .47f * scale, tint(0xff6d7b));
            for (int i : {-1, 1}) {
                auto v = vec3(1, i, 0) * r * .45f;
                b.line(center - v, center + v, 1.02f * scale, tint(white));
            }
        }
    }

    void face(Batch& b, vec3 p, float size, bool safe) {
        auto color = safe ? mint : 0xff6072;
        b.ring(p, 3.86f * size, 3.86f * size, rgba(ink));
        b.ring(p, 3.62f * size, 3.62f * size, rgba(white));
        b.pill(p, 6.05f * size, 4.32f * size, rgba(ink));
        for (int i : {-1, 1}) {
            b.pill(p + X * (i * 1.16f * size), .95f * size, 2.f * size, rgba(color));
            b.pill(p + X * (i * 3.5f * size), 1.25f * size, 2.85f * size, rgba(color));
        }
    }

    // Repeat the instruction on both wings. A dancing arm can hide one
    // arrow, never the fixed head indicator in the HUD.
    void arrow(vec3 p, vec3 direction, bool safe) {
        auto& b = c.walls;
        b.pill(p, 10.4f, 11.4f, rgba(ink, .96f), 2.8f);
        b.ring(p, 4.78f, .33f, rgba(mint));
        c.halo(c.wallLights, p, 7, 7, mint, safe ? .46f : .21f);
        if (safe) {
            auto elbow = p + vec3(-.68f, -2, 0);
            b.line(p - X * 3.f, elbow, 1.33f, rgba(mint));
            b.line(elbow, p + vec3(2.8f, 2.3f, 0), 1.33f, rgba(mint));
            return;
        }
        const vec3 transverse(-direction.y, direction.x, 0);
        for (int i : {-1, 1}) {
            auto tip = p + direction * (.83f + 1.49f * i + .42f * c.pulse);
            for (int j : {-1, 1})
                b.line(tip, tip - direction * 2.11f + transverse * (j * 2.24f), 1.17f,
                       rgba(i < 0 ? white : mint));
        }
    }
    void player(float mm, bool safe, bool home, float y, float scale) {
        auto& b = c.wide ? c.walls : c.front;
        auto point = [&](float v) { return vec3(v * .78f * scale, y, 0); };
        b.pill({0, y, 0}, 56 * scale, 5.5f * scale, rgba(ink, .95f));
        for (int i : {-1, 1}) {
            auto a = point(i * (home ? Game::homeMM : Game::sideMM));
            b.line(point(0), a, 1.08f * scale, rgba(home ? mint : red));
            b.line(a, point(i * 31), 1.08f * scale, rgba(home ? red : mint));
            b.line(a - Y * scale, a + Y * scale, .45f * scale, rgba(white));
        }
        face(b, point(clamp(mm, -26.f, 26.f)), .81f * scale, safe);
    }

    void heightMarker(float downMM, bool duck, bool safe) {
        for (int side : {-1, 1}) {
            vec3 top(side * 30.4f * span(), c.wide ? 36.f : 32.f, nearZ);
            auto at = [&](float mm) { return top - Y * (mm * (c.wide ? .68f : .8f)); };
            auto edge = at(duck ? Game::duckMM : Game::uprightMM);
            c.walls.line(top, at(25), 1.82f, rgba(ink));
            c.walls.line(top, edge, .86f, rgba(duck ? red : mint));
            c.walls.line(edge, at(25), .86f, rgba(duck ? mint : red));
            c.walls.line(edge - X, edge + X, .42f, rgba(white));
            face(c.walls, at(clamp(downMM, 0.f, 25.f)), .62f, safe);
        }
    }

    // One tall wall, one half-height wall. The only open corner matches
    // the green square on the head display, in the viewer's coordinates.
    void weave(const Game::Weave& cue, float t, bool safe, float lean, float drop) {
        const float wing = cue.side * span();
        const float mid = c.wide ? 26.f : 21.f;
        const float dy = cue.low() ? -1.f : 1.f;
        wall(-10.f * wing, -29.f * wing, mid, 17.7f, t, 1.f);
        wall(10.f * wing, 29.f * wing, mid - dy * mix(19.f, 9.5f, t), 8.2f, t, 1.f);

        // Show the axis that still needs to change. If both are wrong,
        // use a diagonal so a missed beat never hides the next move.
        const bool across = lean * cue.side >= Game::sideMM;
        const bool level = cue.low() ? drop >= Game::duckMM : drop <= Game::uprightMM;
        vec3 dir(cue.side, 0, 0);
        if (!level)
            dir = normalize(vec3(across ? 0 : cue.side, dy, 0));
        arrow({26.2f * wing, mid + dy * 9.5f, nearZ}, dir, safe);
    }

    // A fixed map remains readable even when a raised hand passes the
    // opening. The face tracks both axes continuously between the corners.
    void weaveMap(const Game::Weave& cue, vec3 p, float scale, bool safe, float lean, float drop) {
        auto& b = c.front;
        auto point = [&](float x, float y) { return p + vec3(x * 6.4f, y * 2.27f, 0) * scale; };
        for (int x : {-1, 1})
            for (int y : {-1, 1}) {
                const bool target = x == cue.side && (y < 0) == cue.low();
                b.pill(point(x, y), 8.f * scale, 3.96f * scale, rgba(target ? mint : 0x593353), 1.1f * scale);
            }
        auto cursor = point(clamp(lean / 22.f, -1.f, 1.f), 1 - 2 * clamp(drop / 25.f, 0.f, 1.f));
        face(b, cursor, .55f * scale, safe);
    }

    void approach(Game::Wall kind, float t, bool invite, int selected) {
        const float opacity = invite ? .28f : 1.f;
        for (int side : {-1, 1}) {
            const float wing = side * span();
            float y = c.wide ? 24.f : 15.f;
            vec3 dir = X * float(side);
            bool safe = selected != 0;
            if (kind == Game::Wall::Duck || kind == Game::Wall::Rise) {
                bool down = kind == Game::Wall::Duck;
                // The overhead halves descend from the top corners. The
                // lower pair rises only to waist level for the return.
                float height = down ? mix(48.f, 30.f, t) : mix(6.f, 16.f, t);
                if (c.wide)
                    height = down ? mix(46.f, 34.f, t) : mix(14.f, 21.f, t);
                // A red trail shows the direction of travel even before
                // the moving face has grown to its full size.
                const float edge = height + (down ? 1 : -1) * (2.9f + 3.7f * t * t);
                auto trail = [&](float dx, float dy, float dz) {
                    return vec3((18.5f + dx) * wing, edge + dy, z(t) + dz);
                };
                float tailY = (down ? 1 : -1) * (5 + 6 * t);
                c.wallLights.fade(trail(-6, 0, 0), trail(6, 0, 0), trail(4, tailY, -22),
                                  trail(-4, tailY, -22), rgba(red, .54f), rgba(red, 0));
                wall(10.f * wing, 27.f * wing, height, 6.7f, t, opacity);
                dir = down ? -Y : Y;
                y = down ? (c.wide ? 19.f : 12.f) : (c.wide ? 36.f : 32.f);
            } else if (kind == Game::Wall::Center) {
                wall(14.f * wing, 30.f * wing, c.wide ? 34.f : 26.f, 10.f, t, opacity);
                dir = -dir;
                y = c.wide ? 17.f : 8.f;
            } else {
                if (side < 0)
                    wall(-19.f * span(), 19.f * span(), c.wide ? 28.f : 16.f, 10.6f, t, opacity);
                safe = selected == side;
            }
            if (!invite)
                arrow({(dir.y ? 22.35f : 25.6f) * wing, y, nearZ}, dir, safe);
        }
    }

    void passage(bool home, bool fail, float age) {
        float u = clamp(age / .72f, 0.f, 1.f);
        for (int i = 0; i < 28; ++i) {
            float y = (c.wide ? 16.f : 3.f) + fract(i * .618f) * 26.f;
            int sign = i % 2 ? 1 : -1;
            float x0 = (home ? 21.f : 15.f) + 4.f * sinf(i * 32.f);
            vec3 p(sign * mix(x0, 25.f, u) * span(), y + u * 3 * sinf(i * 4.f), nearZ - 6 + u * 7);
            auto axis = Concert::radial(i * 3.7f + u * 5);
            auto cross = vec3(-axis.y, axis.x, 0) * .88f;
            auto color = fail ? red : i % 3 ? mint : white;
            c.walls.tri(p + axis * 1.7f, p - axis + cross, p - axis - cross, rgba(color, 1 - u));
            c.halo(c.wallLights, p, 2.7f, 2.7f, color, .6f * (1 - u));
        }
    }
};

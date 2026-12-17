#pragma once
#include "render.hpp"
#include <array>
#include <cmath>

// Append an opaque wireless mic in the same model space as the hand.
// Dimensions are fractions of the singer's height, supplied in panel mm.
inline void drawMicrophone(Batch& solid, vec3 grip, vec3 tip, float size, Color accent) {
    const float reach = distance(grip, tip);
    if (!(size > .001f && reach > .001f) || !std::isfinite(size + reach))
        return;
    const vec3 axis = (tip - grip) / reach;
    const vec3 right = normalize(cross(axis, std::abs(axis.z) < .999f ? Z : Y));
    const vec3 forward = cross(right, axis);
    constexpr int count = 32;
    std::array<vec3, count> spoke;
    for (int i = 0; i < count; ++i) {
        float a = i * circleRad / count;
        spoke[i] = right * cosf(a) + forward * sinf(a);
    }
    auto quad = [&](Vertex a, Vertex b, Vertex c, Vertex d) {
        solid.vertices.insert(solid.vertices.end(), {a, d, c, c, b, a});
    };
    // The reflected strip lights run along the barrel. Keep the metal
    // normals intact for the stage shader's directional light and rim.
    const vec3 key = normalize(forward - .56f * right);
    auto metal = [&](vec3 normal, Color color) {
        float glint = powf(std::max(0.f, dot(normal, key)), 48.f);
        float fill = powf(std::max(0.f, dot(normal, right)), 9.f);
        return rgba(color) + vec4(.42f, .51f, .63f, 0) * (glint + .37f * fill);
    };
    auto band = [&](float from, float to, float r1, float r2, Color color) {
        auto at = [&](int i, float y, float r) {
            vec3 v = spoke[i % count];
            vec3 n = normalize(v * (to - from) + axis * (r1 - r2));
            return Vertex{tip + size * (axis * y + v * r), n, {}, metal(n, color)};
        };
        for (int i = 0; i < count; ++i)
            quad(at(i, from, r1), at(i + 1, from, r1), at(i + 1, to, r2), at(i, to, r2));
    };
    const float end = -reach / size - .065f;
    band(end, end, 0, .0085f, 0x181d34);
    band(end, end + .003f, .0085f, .0103f, 0x434c70);
    band(end + .003f, end + .012f, .0103f, .0106f, 0x111427);
    band(end + .012f, end + .014f, .0106f, .0107f, accent);
    band(end + .014f, -.034f, .0107f, .013f, 0x151b32);
    band(-.034f, -.032f, .013f, .0138f, 0x9baace);
    band(-.032f, -.029f, .0138f, .0138f, 0x080e22);
    band(-.029f, -.023f, .0138f, .0141f, accent);
    band(-.023f, -.021f, .0141f, .0141f, 0xe7f6ff);
    band(-.021f, -.0169f, .0141f, .0174f, 0x26304a);

    // Stagger alternate rings by half a cell. Each diamond has a recessed
    // dark centre and four silver wire facets, all in the same depth pass.
    auto mesh = [&](int row, int i) {
        float a = row * circleRad / 32;
        vec3 n = row == 8 ? axis : axis * sinf(a) + spoke[(i + count) % count] * cosf(a);
        float light = .5f + .5f * dot(n, vec3(-.48f, .76f, .43f));
        vec4 tint = mix(rgba(0x41506c), rgba(0xeffbff), light);
        tint += vec4(.52f, .63f, .7f, 0) * powf(light, 32.f);
        return Vertex{tip + n * (.024f * size), n, {}, tint};
    };
    for (int row = -4; row < 8; ++row) {
        for (int i = (row + 4) % 2; i < count; i += 2) {
            Vertex rim[] = {mesh(row - 1, i), mesh(row, i + 1), mesh(row + 1, i), mesh(row, i - 1)};
            Vertex inner[4];
            auto center = mesh(row, i);
            for (int j = 0; j < 4; ++j) {
                auto p = mix(rim[j].p, center.p, .32f) - center.n * (.0006f * size);
                inner[j] = {p, center.n, {}, rgba(0x131a2d)};
            }
            for (int j = 0; j < 4; ++j) {
                int k = (j + 1) % 4;
                quad(rim[j], rim[k], inner[k], inner[j]);
            }
            quad(inner[0], inner[1], inner[2], inner[3]);
        }
    }
    band(-.0027f, -.0017f, .0238f, .0245f, 0x92a9c5);
    band(-.0017f, .0017f, .0245f, .0245f, 0x202a42);
    band(.0017f, .0027f, .0245f, .0238f, 0xcadcf6);
}

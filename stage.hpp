#pragma once
#include "avatar.hpp"
enum Mode { Menu, Playing, Result };
struct Stage {
    Batch back, front, text, overlay, topText, lights, glow;
    Renderer renderer;
    Game game;
    Mode mode = Menu;
    bool pad = false, diagnostic = false;
    bool paused = false, help = false, tracked = false;
    int model = 0, offset = 0;
    std::array<int, 10> records{};
    float lean = 0;
    const Color lanes[4] = {mint, gold, pink, 0xad8aff};
    Stage() {
        auto file = readFile("assets/type.png");
        text.upload(file.data(), int(file.size()), true);
        topText.texture = text.texture;
    }
    void sparkle(Batch& b, vec3 p, float size, Color color) {
        for (float x : {-1.f, 1.f})
            for (float y : {-1.f, 1.f}) {
                b.quad(p, p + X * x * size, p + (X * x + Y * y) * size * .24f, p + Y * y * 1.32f * size,
                       rgba(color));
            }
    }
    void ribbon(float y, float w, float h, Color c, float tilt = .18) {
        vec3 p(0, y, 0), r(w / 2, 0, 0), t(h * tilt, h / 2, 0);
        front.quad(p - r - t, p + r - t, p + r + t, p - r + t, rgba(c));
    }
    void make(Avatar& dancer, float time) {
        auto& g = game;
        auto& song = songs[g.id];
        Color accent = song.accent;
        float beat = mode == Playing ? float(g.beat) : time * song.bpm / 60;
        float pulse = .5f + .5f * cosf(beat * circleRad);
        dancer.pose(beat, g.id);
        back.vertices.clear();
        front.vertices.clear();
        text.vertices.clear();
        overlay.vertices.clear();
        topText.vertices.clear();
        lights.vertices.clear();
        glow.vertices.clear();
        if (diagnostic) {
            text.label("DEPTH CHECK", 0, 51, 4);
            text.label("F1  /  RETURN", 0, -55, 2.2);
            int i = -1;
            for (auto c : {mint, white, pink}) {
                back.ring({0, i * 23, i * 6}, 8, 1, rgba(c));
                text.label((i == 1 ? "+" : "") + std::to_string(i * 6) + " MM", 0, i * 23, 2, c, i * 6);
                i++;
            }
            return;
        }
        if (help) {
            instructions();
            return;
        }
        back.box({0, 0, -54}, 100, 180, rgba(0x170e40));
        for (int k = 0; k < 8; k++)
            back.ring({0, 11, -46}, 45 - k * 3, 45 - k * 3, rgba(0x983cf8, .115));
        for (int s : {-1, 1}) {
            for (int k = 0; k < 4; k++) {
                vec3 p(s * (15 + 6 * k), -19, -27), q(s * (k * 14 - 20), 76, -34);
                back.quad(p - X, p + X, q + X * 4.f, q - X * 4.f, rgba(k % 2 ? mint : pink, .1));
            }
        }
        for (int k = 0; k < 78; k++) {
            vec3 p((k * 23 % 79) - 39, fmodf(k * 33 + time * 2, 146) - 72, -31 + k % 11);
            sparkle(back, p, k % 7 == 0 ? 1.f : .34f, k % 3 ? white : accent);
        }
        for (int k = 0; k < 3; k++)
            back.ring({0, 11, -25}, 24 + k * 2 + pulse, .4f + k * .15f, rgba(k == 1 ? mint : pink, .8));
        for (int k = 0; k < 36; k++) {
            float a = k * circleRad / 36 + time * .18f;
            vec3 p = vec3(0, 11, -23) + vec3(cosf(a), sinf(a), 0) * (30 + pulse);
            back.ring(p, 1, 1, rgba(k % 2 ? white : accent), 4, a);
        }
        for (int k = -21; k <= 21; k++) {
            float h = 4 + std::abs(k) * .44f + 5 * sinf(beat * 3 + k * 5);
            for (int j = 0; j < h; j++)
                back.box({k * 1.95f, -20 + j * 1.2f, -21}, 1.4, .85, rgba(j > 10 ? pink : mint, .58));
        }
        back.box({0, -46, -33}, 100, 54, rgba(0x251447));
        for (int i = -9; i < 10; i++) {
            vec3 p(i * 4, -19, -32), q(i * 13, -73, 0);
            back.quad(p, p + .14f * X, q + .14f * X, q, rgba(0x754bbf));
        }
        for (int i = 0; i < 10; i++)
            back.box({0, -20.f - i * i * .8f, -19.f + i * 2}, 86, .16, rgba(0x754bbf));
        // Circular podium in the stand's horizontal plane.
        for (int j = 0; j <= 4; j++) {
            float radius = 24 - j * 1.6f;
            auto at = [&](int k, float r) {
                float a = circleRad * k / 80;
                return vec3(r * cosf(a), footY - .6f - .423f * r * sinf(a), footZ + .906f * r * sinf(a));
            };
            for (int k = 0; k < 80; k++) {
                float inner = j ? radius - .46f : 0;
                back.quad(at(k, radius), at(k + 1, radius), at(k + 1, inner), at(k, inner),
                          rgba(!j       ? 0x40217c
                               : j == 1 ? mint
                               : j == 2 ? accent
                                        : 0x9563ed));
            }
        }
        back.ring({0, footY, footZ + .5f}, 10, 10, rgba(dark, .7), 36, 0, .23);
        if (mode == Menu) {
            text.label("M N 1   /   R H Y T H M", 0, 63, 1.65, mint);
            text.label("ORBIT", 0, 54, 9, pink, 0, .24);
            text.label("ORBIT", 0, 55, 9, white, 0, .24);
            ribbon(45, 23, 6, pink);
            text.label("P O P", 0, 45, 3.8, white, 0, .18);
            ribbon(-36, 61, 18, 0x100c30, .07);
            text.label("TRACK " + std::to_string(g.id + 1) + " / 10", 0, -31, 1.9, accent);
            text.label(song.title, 0, -36, 3.6, white);
            text.label(std::to_string(song.bpm) + " BPM", -12, -41.5f, 1.85, mint);
            text.label("BEST " + std::to_string(records[g.id]), 10, -41.5f, 1.85, gold);
            for (int i : {-1, 1})
                text.label(i < 0 ? "<" : ">", i * 26, -36, 4, accent);
            for (int i = 0; i < 10; i++)
                front.box({(i - 4.5f) * 4, -47, 0}, 3, i == g.id ? 1.3f : .55f,
                          rgba(i == g.id ? accent : 0x9978bc));
            ribbon(-54, 44, 7.5, mint);
            text.label(pad ? "A   PLAY" : "ENTER   PLAY", 0, -54, 2.9, dark, 0, .14);
            text.label(std::string(pad ? "Y" : "V") + "  /  " +
                           (model ? "VRM " + std::to_string(model) : "LUMI"),
                       -13, -62, 1.95, white);
            text.label(pad ? "X  /  HELP" : "F2  /  HELP", 12, -62, 1.95, white);
        } else if (mode == Result) {
            ribbon(-37, 62, 27, dark, .06);
            text.label(g.hp ? "STAGE CLEAR" : "STAGE FAILED", 0, -28, 3.9, g.hp ? mint : pink);
            text.label(std::to_string(g.score) + " PTS", 0, -35, 4, gold);
            text.label("BEST " + std::to_string(g.best) + "   LEAN " + std::to_string(g.bonus), 0, -41, 1.9);
            const char* names[] = {"PERFECT", "GREAT", "GOOD", "FAIL"};
            for (int i = 0; i < 4; i++)
                text.label(std::string(names[i]) + " " + std::to_string(g.counts[i]), (i - 1.5f) * 15, -46,
                           1.55, lanes[i]);
            ribbon(-57, 48, 8, pink);
            text.label(pad ? "A  /  TRACKS" : "ENTER  /  TRACKS", 0, -57, 2.4);
        } else {
            play();
            if (paused) {
                overlay.box({0, 0, 0}, 70, 140, rgba(0x100b2d, .79));
                topText.label("PAUSED", 0, 10, 6, gold);
                topText.label(pad ? "START   RESUME" : "P   RESUME", 0, 0, 2.8);
                topText.label(pad ? "BACK   TRACKS" : "ESC   TRACKS", 0, -7, 2.4, mint);
            }
        }
    }
    void instructions() {
        back.box({0, 0, -10}, 74, 142, rgba(0x1c103c));
        text.label("HOW TO PLAY", 0, 58, 4.4, mint, 0, .16);
        text.label("HIT ON THE KEYS", 0, 48, 2.25);
        for (int i = 0; i < 4; i++) {
            float x = (i - 1.5f) * 14;
            front.box({x, 39, 1}, 11, 10, rgba(lanes[i]));
            text.label(std::string(1, (pad ? "XAYB" : "DFJK")[i]), x, 39, 4, dark, 1);
        }
        text.label("PERFECT   45 MS   1000", 0, 26, 2.45, gold);
        text.label("GREAT     90 MS    600", 0, 20, 2.45, mint);
        text.label("GOOD     130 MS    300", 0, 14, 2.45);
        text.label("FAIL     -10 HP", 0, 7, 2.45, pink);
        front.box({0, 0, 0}, 48, .25, rgba(0x70548c));
        text.label("LEAN LEFT OR RIGHT", 0, -7, 2.6, gold);
        text.label("MOVE 18 MM ON CUE", 0, -13, 2.15);
        text.label(pad ? "OR HOLD LB / RB" : "OR HOLD Q / E", 0, -18, 2.15);
        text.label(pad ? "START   PAUSE" : "P   PAUSE", 0, -26, 2.2, mint);
        text.label("TIMING OFFSET", 0, -36, 2.35);
        text.label("<   " + std::to_string(offset) + " MS   >", 0, -43, 3, mint);
        text.label("LATE? INCREASE OFFSET", 0, -49, 1.8);
        ribbon(-59, 39, 7, pink);
        text.label(pad ? "A  /  BACK" : "ENTER  /  BACK", 0, -59, 2.5);
    }
    // Lanes converge behind the podium. The note and the corresponding key
    // share the exact same XYZ anchor when its scheduled beat arrives.
    static vec3 path(int i, float t) { return {Flight::x(i, t), Flight::y(t), Flight::z(t)}; }
    void rail(int i, float beat) {
        vec3 a = path(i, 1), b = path(i, 0);
        auto hue = lanes[i];
        front.quad(a - X * 6.f, a + X * 6.f, b + X * 2.8f, b - X * 2.8f, rgba(0x120936, .72));
        for (float s : {-1.f, 1.f}) {
            front.quad(a + X * 6.f * s, a + X * 6.23f * s, b + X * 2.95f * s, b + X * 2.8f * s,
                       rgba(hue, .67));
        }
        for (int k = 0; k < 3; k++) {
            float t = (k + beat - floorf(beat)) / 3;
            front.box(path(i, t), 5 + 7 * t, .22, rgba(hue, .52));
        }
    }
    void keycap(int i, char key, bool covered) {
        auto hit = game.hits[i];
        float down = std::max(0.f, 1.f - float(game.seconds(game.beat - hit.beat)) / .135f);
        vec3 p = path(i, 1) - vec3(0, 1.75f, 2.4f) * down;
        auto hue = lanes[i];
        // Eight bevel faces, a lit top and a recessed front wall.
        const vec2 outline[] = {{-5, -5.8f}, {5, -5.8f}, {6.4f, -4.4f}, {6.4f, 4.4f},
                                {5, 5.8f},   {-5, 5.8f}, {-6.4f, 4.4f}, {-6.4f, -4.4f}};
        auto point = [&](int j, float scale, bool base = false) {
            vec2 q = outline[j % 8] * scale;
            vec3 local(q.x, q.y, -q.y * .105f);
            return base ? path(i, 1) + local - vec3(0, 2.6f, 3) : p + local;
        };
        vec4 cap = mix(rgba(0x201535), rgba(hit.grade == 3 ? 0xff366b : hue), down * .78f);
        for (int k = 0; k < 8; k++) {
            front.quad(point(k, 1.09, true), point(k + 1, 1.09, true), point(k + 1, 1), point(k, 1),
                       mix(rgba(dark), rgba(hue), k == 0 ? .56f : .34f));
        }
        for (int k = 0; k < 8; k++) {
            front.tri(p, point(k, 1), point(k + 1, 1), rgba(hue));
            front.tri(p, point(k, .88), point(k + 1, .88), cap);
        }
        front.box(p - Y * 4.1f + Z * .5f, 3, .37, rgba(hue, .94));
        if (!covered)
            text.label(std::string(1, key), p.x, p.y + .24f, 4.45, down > .4 ? white : hue, p.z + .12f);
    }
    void note(int i, char key, float t) {
        vec3 p = path(i, t);
        float r = 1.97f + 2.9f * t;
        auto hue = lanes[i];
        vec3 q = path(i, std::max(0.f, t - .18f));
        front.quad(q - X * r * .4f, q + X * r * .4f, p + X * r * .85f, p - X * r * .85f, rgba(hue, .35));
        front.ring(p, r * 1.14f, r * .26f, rgba(hue, .22));
        front.ring(p - Y * .54f - Z * .85f, r, r, rgba(dark));
        front.ring(p, r, r, rgba(hue));
        front.ring(p, r, .39, rgba(white));
        text.label(std::string(1, key), p.x, p.y, r * .85f, dark, p.z + .06f);
    }
    void star(Batch& batch, vec3 p, float size, float a, Color color) {
        auto at = [&](int j, float r) {
            float angle = a + circleRad * j / 10;
            return p + r * vec3(cosf(angle), sinf(angle), .4f * cosf(angle));
        };
        for (int j = 0; j < 10; j++) {
            auto b = at(j, (j % 2 ? .43f : 1) * size);
            auto c = at(j + 1, (j % 2 ? 1 : .43f) * size);
            batch.tri(p + Z * size * .4f, b, c, j % 2 ? rgba(color) : mix(rgba(color), rgba(white), .42f));
        }
    }
    void fireworks() {
        float beat = float(game.beat);
        float age = beat - float(std::max(game.flash, game.fever));
        bool festival = age < 4;
        // A spinning star tunnel recedes behind the idol on combo milestones.
        if (festival) {
            float t = age / 4, end = std::min(1.f, 4 * (1 - t));
            for (int j = 0; j < 32; j++) {
                vec3 p(0, 9, -22);
                float a = j * circleRad / 32 + .52f * age;
                vec3 axis(cosf(a), sinf(a), 0);
                vec3 width(-sinf(a), cosf(a), 0);
                auto c = lanes[j % 4];
                lights.tri(p + axis * 8.f, p + axis * 54.f + width * 3.f, p + axis * 54.f - width * 3.f,
                           rgba(c, .54f * end));
                float r = 7 + 35 * fmodf(t * 2 + j * .618f, 1.f);
                lights.ring(p + axis * r, 2, .47f, rgba(c, end), 4, -a);
            }
            for (int j = 0; j < 4; j++) {
                float f = fmodf(t * 2 + j * .25f, 1.f);
                vec3 p(0, 9, -28 + 16 * f);
                lights.ring(p, 6 + 32 * f, .55f, rgba(lanes[j], (1 - f) * end), 64);
            }
            // Two ribbons cross the front of the podium. Only the sides
            // carry confetti, keeping the dancer's face and note lane clear.
            for (int side : {-1, 1}) {
                for (int j = 0; j < 28; j++) {
                    float f = fmodf(t + j * .618f, 1.f);
                    float angle = j * 7.33f + age * 3;
                    float x = side * (20 + 10 * sinf(angle * .5f) * sinf(angle * .5f));
                    vec3 pos(x, 44 - 76 * f, -19 + 43 * f);
                    auto c = lanes[j % 4];
                    if (j % 3 == 0) {
                        star(front, pos, 2.4f * end, angle, c);
                        glow.ring(pos, 3.2f * end, 3.2f * end, rgba(c, .24f), 8);
                    } else {
                        vec3 a(1.16f * cosf(angle), 1.16f * sinf(angle), .7f);
                        vec3 b(-.55f * sinf(angle), .55f * cosf(angle), -.5f);
                        front.quad(pos - a * end, pos + b * end, pos + a * end, pos - b * end, rgba(c, end));
                    }
                }
                auto orbit = [&](float a) {
                    return vec3(27 * cosf(a), -15 + 6 * sinf(2 * a + age * 3), -4 + 23 * sinf(a));
                };
                for (int j = 0; j < 55; j++) {
                    float a = side * circleRad / 4 + age * 2.3f - j * .036f;
                    auto& batch = sinf(a) > .2 ? glow : lights;
                    float r = (1 - j / 55.f) * 1.5f * end;
                    auto p = orbit(a), q = orbit(a - .037f);
                    if (j == 0)
                        sparkle(batch, p, 3 * end, white);
                    batch.quad(p - Y * r, q - Y * r, q + Y * r, p + Y * r,
                               rgba(side > 0 ? mint : pink, end * .86f));
                }
            }
        }
        for (int i = 0; i < 4; i++) {
            auto hit = game.hits[i];
            if (hit.grade != 0)
                continue;
            float t = float(game.seconds(beat - hit.beat)) / .64f;
            if (t >= 1)
                continue;
            // Parabolic sparks and a pair of luminous shockwaves spread
            // behind the dancer for each Perfect.
            vec3 center(i < 2 ? -19 : 19, 13 + i % 2 * 10, -29);
            Color c = lanes[i];
            for (int j = 0; j < 22; j++) {
                float a = j * circleRad / 22 + float(hit.beat);
                vec3 v(cosf(a), sinf(a), .37f);
                auto p = center + v * ((j % 2 ? 25 : 17) * t) - Y * (6 * t * t);
                vec3 width = vec3(-sinf(a), cosf(a), 0) * .8f * (1 - t);
                lights.tri(p - width, p + width, p - v * (7 * (1 - t)), rgba(c, .92f - t * .8f));
                if (j % 2 == 0)
                    sparkle(lights, p, 1.4f * (1 - t), white);
            }
            lights.ring(center, 20 * t, 1.4f * (1 - t), rgba(c, 1 - t));
            lights.ring(center, 22 * t, .4f * (1 - t), rgba(white, 1 - t));
        }
    }
    void burst(int i) {
        auto hit = game.hits[i];
        float t = game.seconds(game.beat - hit.beat) * 1.8f;
        if (t >= 1 || hit.grade == 3)
            return;
        vec3 p = path(i, 1);
        auto c = lanes[i];
        bool perfect = hit.grade == 0;
        front.ring(p + Z * 3.f * t, 6 + 6 * t, 1.1f - t, rgba(c, 1 - t), 8);
        if (perfect) {
            for (int j = 0; j < 3; j++) {
                float r = 6 + t * (8 + j * 4);
                glow.ring(p + Z * 2.f * t, r, .65f, rgba(c, .85f * (1 - t)), 48, 0, .78f);
                glow.ring(p + Z * 2.f * t, r, 2, rgba(white, .14f * (1 - t)), 48, 0, .78f);
            }
            for (int j = 0; j < 9; j++) {
                float a = .29f + 2.56f * j / 8;
                vec3 d(cosf(a), sinf(a), sinf(a) * .55f);
                float r = 7 + 21 * t;
                vec3 offset = vec3(-sinf(a), cosf(a), 0) * 1.25f * (1 - t);
                glow.tri(p + d * 4.f - offset, p + d * 4.f + offset, p + d * r, rgba(c, (1 - t) * .62f));
            }
        }
        // Accelerate out from the keyboard towards the viewer, with the
        // fastest sparks rising furthest to stay inside the front clip plane.
        for (int k = 0; k < 18 - hit.grade * 4; k++) {
            float a = k * 2.4f;
            float h = perfect ? 26 + 22 * sinf(a) : 20 + 16 * sinf(a);
            vec3 d(cosf(a) * 14 - i * 4 + 6, h, 1 + h * .48f);
            vec3 pos = p + d * t - Y * 7.f * t * t;
            auto color = k % 3 ? c : white;
            vec3 tail = pos - d * .09f;
            front.tri(pos + X * .32f, pos - X * .32f, tail, rgba(color, .8f - t * .75f));
            sparkle(front, pos, (perfect ? 2.1f : 1.55f) * (1 - t), color);
            glow.ring(pos, 3.f * (1 - t), 3.f * (1 - t), rgba(c, .24), 10);
            if (perfect && k % 3 == 0)
                star(front, pos, 2.4f * (1 - t), a + t * 5, gold);
        }
    }
    void play() {
        auto& g = game;
        fireworks();
        front.box({0, 58, 0}, 70, 20, rgba(dark, .96));
        text.label(songs[g.id].title, -14, 62, 2.4);
        text.label(std::to_string(g.score), 18, 62, 3.7, gold);
        text.label("HP", -28, 55, 2, mint);
        for (int k = 0; k < 20; k++)
            front.box({-23 + 2.7f * k, 55, 0}, 2.25, 2.6,
                      rgba(k * 5 < g.hp ? (g.hp <= 30 ? pink : mint) : 0x554375));
        float w = 65 * g.beat / endBeat;
        front.box({w / 2 - 32.5f, 49, 0}, w, .52, rgba(pink));
        if (g.beat - g.flash < 1.8) {
            text.label("LEAN +1500", 0, 44, 3, gold);
            for (int k = 0; k < 14; k++) {
                float t = (g.beat - g.flash) / 1.8f, a = k * 2.4f;
                sparkle(front, {(20 + 10 * t) * cosf(a), 9 + (19 + 8 * t) * sinf(a), -6 + 31 * t},
                        2 * (1 - t), gold);
            }
        } else if (g.beat < 3.8) {
            text.label("READY  " + std::to_string(4 - int(g.beat)), 0, 44, 3.5, mint);
        } else {
            if (g.combo)
                text.label(std::to_string(g.combo) + " COMBO", 15, 44, 2.6, white);
            if (g.grade >= 0 && g.seconds(g.beat - g.last) < .48) {
                const char* name[] = {"PERFECT", "GREAT", "GOOD", "FAIL"};
                Color c = g.grade == 3 ? pink : g.grade == 0 ? gold : mint;
                text.label(name[g.grade], -14, 44, 3.45, c, 0, .15);
            }
        }
        const char* keys = pad ? "XAYB" : "DFJK";
        bool covered[4]{};
        for (auto& n : g.notes)
            if (!n.done && Flight::fraction(g.beat, n.beat) > .827f)
                covered[n.lane] = true;
        for (int i = 0; i < 4; i++)
            rail(i, float(g.beat));
        front.box({0, -53, -2}, 64, 16, rgba(0x100a26));
        for (int i = 0; i < 4; i++)
            keycap(i, keys[i], covered[i]);
        for (auto it = g.notes.rbegin(); it != g.notes.rend(); ++it) {
            float t = Flight::fraction(g.beat, it->beat);
            if (t >= 0 && !it->done)
                note(it->lane, keys[it->lane], t);
        }
        for (int i = 0; i < 4; i++)
            burst(i);
        if (g.gate < 100 && g.gate - g.beat < 3.5) {
            bool left = g.side < 0;
            float x = left ? -17 : 17;
            front.box({x, -63.8f, 0}, 28, 5, rgba(gold));
            text.label(left ? "< LEAN LEFT" : "LEAN RIGHT >", x, -63.8f, 2.3, dark);
            front.box({-x, -64, 0}, 24, .6, rgba(white));
            front.box({-x + g.side * 9, -64, 0}, 4, 3, rgba(gold));
            front.ring({-x + std::clamp(lean * .5f, -10.f, 10.f), -64, 0}, 1.5, 1.5, rgba(mint));
        } else
            text.label(tracked ? "MN1   /   HEAD TRACKING"
                       : pad   ? "LB / RB   LEAN"
                               : "Q / E   LEAN",
                       0, -64, 1.85);
    }
    void render(Avatar& dancer, mat4 panel) {
        renderer.begin(panel);
        renderer.draw(back);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE);
        renderer.draw(lights);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        if (!diagnostic && !help) {
            glEnable(GL_DEPTH_TEST);
            for (auto& p : dancer.parts)
                renderer.draw(p.batch);
            glDisable(GL_DEPTH_TEST);
        }
        renderer.draw(front);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE);
        renderer.draw(glow);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        renderer.draw(text);
        renderer.draw(overlay);
        renderer.draw(topText);
        glDisable(GL_CLIP_DISTANCE0);
        glDisable(GL_CLIP_DISTANCE1);
    }
};

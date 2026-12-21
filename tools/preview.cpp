// Optional headless EGL integration test, plus deterministic gameplay capture.
// The game executable has no auto-play path.
#include "render/stage.hpp"
#include "avatar/performance.hpp"
#include "avatar/footwork.hpp"
#include "avatar/wall_dance.hpp"
#include "audio/synth.hpp"
#include <mn1/target.hpp>
#include <EGL/egl.h>
#include <iostream>
#include <cstdio>
#include <cstdlib>

constexpr int width = 540, height = 1080;
using Pixels = std::vector<unsigned char>;
static void check(bool ok, const char* message) {
    if (!ok)
        throw std::runtime_error(message);
}
void init(int w = width, int h = height) {
    auto d = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    check(eglInitialize(d, nullptr, nullptr), "EGL initialization failed");
    eglBindAPI(EGL_OPENGL_API);
    EGLConfig config;
    int count;
    int opts[] = {EGL_SURFACE_TYPE, EGL_PBUFFER_BIT, EGL_RENDERABLE_TYPE, EGL_OPENGL_BIT, EGL_DEPTH_SIZE, 24,
                  EGL_NONE};
    check(eglChooseConfig(d, opts, &config, 1, &count) && count > 0, "No EGL config");
    int size[] = {EGL_WIDTH, w, EGL_HEIGHT, h, EGL_NONE};
    auto surf = eglCreatePbufferSurface(d, config, size);
    auto ctx = eglCreateContext(d, config, EGL_NO_CONTEXT, nullptr);
    check(eglMakeCurrent(d, surf, surf, ctx) && gladLoadGL(eglGetProcAddress), "No GL context");
}
mat4 projection(float x, float y = 0, float distance = 400, bool wide = false) {
    float radius = wide ? 120.96f : 34.02f;
    float k = 2.f / distance;
    return frustum((-radius - x) * k, (radius - x) * k, (-68.04f - y) * k, (68.04f - y) * k, 2.f, 34020.f) *
           shift({-x, -y, -distance});
}
Pixels pixels(int w = width, int h = height) {
    Pixels rgb(w * h * 3);
    glReadPixels(0, 0, w, h, GL_RGB, GL_UNSIGNED_BYTE, rgb.data());
    check(glGetError() == GL_NO_ERROR, "OpenGL error");
    return rgb;
}
using Eyes = std::array<vec3, 2>;
Pixels renderPair(mn1::Target& target, GLuint array, Stage& stage, Avatar& dancer, const Eyes& views) {
    for (int i = 0; i < 2; i++) {
        auto v = views[i];
        mn1::Eye eye{array, i, width, height, {}, {v.x, v.y, v.z}, true, true};
        auto panel = projection(v.x, v.y, v.z);
        std::copy_n(value_ptr(panel), 16, eye.panelMM.begin());
        // Catch accidental reliance on the GL defaults after a runtime call.
        glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
        glDepthMask(GL_FALSE);
        glDepthFunc(GL_NEVER);
        glEnable(GL_FRAMEBUFFER_SRGB);
        glEnable(GL_CULL_FACE);
        glCullFace(GL_FRONT_AND_BACK);
        target.render(eye, [&] { stage.render(dancer, make_mat4(eye.panelMM.data()), eye.index); });
    }
    Pixels both(width * height * 6);
    glBindTexture(GL_TEXTURE_2D_ARRAY, array);
    glGetTexImage(GL_TEXTURE_2D_ARRAY, 0, GL_RGB, GL_UNSIGNED_BYTE, both.data());
    check(!glGetError(), "Stereo readback");
    return both;
}

// Isolate the pixels affected by a single gameplay element. Both passes use
// exactly the same scene time, art, shaders and render order. No color key.
float changedX(const Pixels& a, const Pixels& b, int layer, vec2 center, vec2 radius) {
    constexpr float pitch = 68.04f / width;
    int count = 0;
    double sum = 0;
    for (int y = 0; y < height; ++y) {
        if (std::abs((y + .5f - height / 2) * pitch - center.y) > radius.y)
            continue;
        for (int x = 0; x < width; ++x) {
            float mm = (x + .5f - width / 2) * pitch;
            if (std::abs(mm - center.x) > radius.x)
                continue;
            size_t index = ((layer * height + y) * width + x) * 3;
            for (int c = 0; c < 3; ++c) {
                if (std::abs(a[index + c] - b[index + c]) > 8) {
                    sum += mm;
                    ++count;
                    break;
                }
            }
        }
    }
    check(count > 100, "Missing gameplay element");
    return float(sum / count);
}

void gameplayStereo(mn1::Target& target, GLuint array, Stage& stage, Avatar& dancer, const Eyes& eyes) {
    auto capture = [&](Avatar& model) { return renderPair(target, array, stage, model, eyes); };
    auto& g = stage.game;
    stage.mode = Playing;
    Avatar empty;
    for (float beat : {4.f, 7.5f}) {
        g.start(0);
        g.tick(beat, 0);
        stage.make(dancer, beat);
        auto scene = capture(dancer), noAvatar = capture(empty);
        auto disparity = [&](float y) {
            auto x = [&](int layer) { return changedX(scene, noAvatar, layer, {0, y}, {25, 3}); };
            return x(0) - x(1);
        };
        float row = stage.singerShift.y + stage.placement.y() - footY;
        float head = disparity(30 + row), legs = disparity(-13 + row);
        std::cerr << "Dancer at beat " << beat << ", head / legs L-R mm: " << head << ", " << legs << '\n';
        // At 520 mm the same physical depth produces less disparity than at 385 mm.
        float depth = (eyes[1].x - eyes[0].x) * 10.f / (eyes[0].z - 10.f);
        check(head > depth && head - legs > 1.8f, "Insufficient dancer depth in the eye images");
    }
    constexpr int lane = 1;
    auto measure = [&](const char* label, const Pixels& a, const Pixels& b, vec3 point, vec2 radius) {
        float observed[2], expected[2];
        for (int i = 0; i < 2; i++) {
            // Intersect viewer-to-object ray with the glass independently of GL.
            auto eye = eyes[i];
            vec2 uv = vec2(point) + vec2(point - eye) * (point.z / (eye.z - point.z));
            observed[i] = changedX(a, b, i, uv, radius);
            expected[i] = uv.x;
            check(std::abs(expected[i] - observed[i]) < .7f, "Element not at its projected position");
        }
        float measured = observed[0] - observed[1], wanted = expected[0] - expected[1];
        std::cerr << label << " L-R mm: " << measured << " (expected " << wanted << ")\n";
        check(std::abs(measured - wanted) < .18f, "Incorrect gameplay stereo disparity");
        return measured;
    };
    float flight[2];
    for (int i = 0; i < 2; ++i) {
        g.start(0);
        g.notes = {{4, lane}};
        float t = i ? 1.f : .25f;
        g.tick(4 - (1 - t) * Flight::flightBeats, 0);
        stage.make(dancer, 0);
        auto scene = capture(dancer);
        // Keep the bloom identical so only the solid note contributes.
        stage.bars.vertices.clear();
        auto noNote = capture(dancer);
        vec3 p(Flight::x(lane, t), Flight::y(t), Flight::z(t));
        flight[i] = measure(i ? "Note on key" : "Incoming note", scene, noNote, p, {7, 1});
        if (i) {
            // Remove the receptor diamonds but keep the identical highway and controls.
            stage.targets.vertices.clear();
            auto bare = capture(dancer);
            float key = measure("Timing marker", noNote, bare, p, {4.2f, 2});
            check(std::abs(key - flight[1]) < .2f, "Note and key do not meet at the same depth");
            // Check both the physical cap and ink, independently of the diamonds.
            stage.text.vertices.clear();
            auto noLegend = capture(dancer);
            // The dark key face and the deck have similar colors. Invert
            // the cap's albedo to recover its silhouette in both eyes.
            for (auto& v : stage.front.vertices)
                v.color = vec4(1.f - vec3(v.color), v.color.a);
            auto inverted = capture(dancer);
            vec3 q(p.x, Flight::capY(false), Flight::capZ);
            float cap = measure("Keycap", noLegend, inverted, q, {5.5f, 4.2f});
            float label = measure("Legend", bare, noLegend, q, {3, 3});
            check(cap > 0 && key > cap && std::abs(cap - label) < .2f, "Key label depth mismatch");
        }
    }
    check(flight[0] < 0 && flight[1] > 0, "Note did not travel through the panel");
    // Follow an overhead bar through both off-axis projections. It
    // approaches, but even its front edge must stay behind the artist.
    for (int i = 0; i < 2; ++i) {
        g.start(0, 0);
        g.notes = {{40, 0}};
        g.gate = 28;
        const float t = i ? .96875f : .25f;
        g.tick(18 + 4 * t, 0);
        stage.make(dancer, 0);
        float scale = .44f + .56f * t * t;
        vec3 p(18.5f * (.8f + .2f * scale), 48.f - 18.f * t, mix(-76.f, -7.f, t));
        auto scene = capture(empty);
        for (auto& v : stage.walls.vertices)
            if (std::abs(v.p.z - p.z) < .001f)
                v.color = vec4(1.f - vec3(v.color), v.color.a);
        auto inverted = capture(empty);
        const float delta =
            measure(i ? "Low overhead bar" : "Distant overhead bar", scene, inverted, p, {3, 2});
        check(i ? (delta < 0 && delta > -2.f) : delta < -5.f, "Overhead bar lost its approach");
        check(stage.bounds.front + stage.singerShift.z >= 19.f, "Performer did not come forward");
    }
    // Where the centre wall and singer project onto the same pixel, the
    // singer must hide the wall. Exercise both actual eye images.
    for (bool crossing : {false, true}) {
        g.start(0, crossing ? 2 : 0);
        g.notes = {{40, 0}};
        if (crossing) {
            g.tick(12, -20);
            g.tick(16, 0);
            g.tick(18, -20);
            g.tick(20, -20, true, 0, 20);
            g.tick(21.9, 20, true, 0, 20);
            check(g.weave() && g.weave()->step == 3, "Missing cross under wall");
        } else
            g.tick(11.9, 0);
        stage.make(dancer, 0);
        if (crossing)
            check(stage.fx.weave.low > .9f && stage.fx.weave.side > .6f &&
                      stage.bounds.front + stage.singerShift.z >= 19.f,
                  "Dancer behind the mixed wall");
        auto artistWall = capture(dancer), wallOnly = capture(empty);
        stage.walls.vertices.clear();
        stage.wallLights.vertices.clear();
        auto artist = capture(dancer), neither = capture(empty);
        for (int eye = 0; eye < 2; ++eye) {
            int overlap = 0, clear = 0;
            for (int i = eye * width * height * 3; i < (eye + 1) * width * height * 3; i += 3) {
                auto distance = [&](const Pixels& a, const Pixels& b) {
                    int d = 0;
                    for (int k = 0; k < 3; ++k)
                        d += std::abs(a[i + k] - b[i + k]);
                    return d;
                };
                if (distance(wallOnly, neither) > 45 && distance(artist, neither) > 45) {
                    ++overlap;
                    clear += distance(artist, artistWall) < 9;
                }
            }
            std::cerr << "Artist clear of walls: " << clear << "/" << overlap << " pixels\n";
            check(overlap > 500 && clear > .92f * overlap, "Wall painted over singer");
        }
    }
    g.start(0);
}

// Sweep the outer lanes at the fastest supported tempo. Exercise held
// heads, the end of the late window and the full lifetime of a hit.
void highwayBounds() {
    for (bool wide : {false, true})
        for (int lane : {0, 3})
            for (int ms = -130; ms < 560; ms += 10) {
                Highway h;
                h.wide = wide;
                Game g;
                g.localBpm = 185;
                g.beat = 4 + std::max(ms, 0) * .001 * g.tempo() / 60;
                h.beat = float(g.beat);
                if (ms < 0)
                    g.notes = {{4 + ms * .001 * g.tempo() / 60, lane}};
                else {
                    g.notes = {{4, lane, false, 2, true, 0}};
                    g.hits[lane] = {4, 0};
                }
                h.controls = lane == 3 ? Controls::DualSense : Controls::Keyboard;
                h.highway(g);
                for (const auto* b : {&h.road, &h.targets, &h.bars, &h.front, &h.text, &h.glow, &h.accents})
                    for (const auto& v : b->vertices) {
                        auto p = v.p;
                        if (p.z <= 0)
                            continue;
                        float x = (350 * std::abs(p.x) + 64 * p.z) / (350 - p.z);
                        check(x <= h.half() + .001f, "Highway crosses stereo side window");
                        check(p.z <= (p.y + 68.04f) * .46631f + .001f, "Highway clipped by stand");
                    }
            }
}

// Include the walls' back edges: an off-centre eye projects negative
// depths in the opposite direction from the near cursor.
void dodgeBounds() {
    for (bool wide : {false, true})
        for (auto kind :
             {Game::Wall::Side, Game::Wall::Center, Game::Wall::Duck, Game::Wall::Rise, Game::Wall::Weave})
            for (int i = 0; i <= 64; ++i) {
                Concert c;
                c.wide = wide;
                c.pulse = i % 2;
                Dodge d{c};
                if (kind == Game::Wall::Weave) {
                    for (int sign : {-1, 1})
                        for (int step : {1, 2, 3, 4})
                            d.weave({16 + step * 2, sign, step}, i / 64.f, i % 2, 0, 0);
                } else
                    d.approach(kind, i / 64.f, false, i % 3 - 1);
                d.heightMarker(i * .4f, kind == Game::Wall::Duck, i % 2);
                d.passage(kind != Game::Wall::Side, i % 2, .72f * i / 64);
                for (const auto* b : {&c.walls, &c.wallLights})
                    for (const auto& v : b->vertices) {
                        auto p = v.p;
                        float x = (350 * std::abs(p.x) + 64 * std::abs(p.z)) / (350 - p.z);
                        check(x <= c.half() + .001f, "Wall crosses stereo side window");
                        check(p.z < 0, "Wall crossed in front of glass");
                        check(p.z <= (p.y + 68.04f) * .46631f, "Wall clipped by stand");
                    }
            }
}

// Inject allocation failures by substituting individual GL entry points.
// This exercises rollback on a real context without exhausting GPU memory.
void avatarGpuTest(Stage& stage, Avatar& dancer, mn1::Target& target, GLuint array, const Eyes& eyes) {
    auto reject = [&](auto& proc, auto fail) {
        auto original = proc;
        proc = fail;
        bool rejected = false;
        try {
            dancer.load("assets/Seren.vrm");
        } catch (const std::runtime_error&) {
            rejected = true;
        }
        proc = original;
        check(rejected && dancer.melo, "GPU failure replaced the previous avatar");
    };
    static auto get = glad_glGetIntegerv;
    reject(glad_glGetIntegerv, [](GLenum key, GLint* value) {
        if (key == GL_MAX_TEXTURE_SIZE)
            *value = 1;
        else
            get(key, value);
    });
    reject(glad_glGenerateMipmap, [](GLenum) {});
    static auto allocate = glad_glBufferData;
    reject(glad_glBufferData, [](GLenum target, GLsizeiptr size, const void* bytes, GLenum usage) {
        if (target != GL_ELEMENT_ARRAY_BUFFER)
            allocate(target, size, bytes, usage);
    });

    // One pose upload, no index updates across left, right and PC draws.
    static auto transfer = glad_glBufferSubData;
    static size_t vertices, indices;
    glad_glBufferSubData = [](GLenum target, GLintptr start, GLsizeiptr size, const void* bytes) {
        (target == GL_ARRAY_BUFFER ? vertices : indices) += size;
        transfer(target, start, size, bytes);
    };
    Avatar other;
    other.load("assets/Lumi.vrm");
    auto size = [](const Avatar& singer) {
        std::array<size_t, 2> bytes{};
        for (const auto& part : singer.parts) {
            bytes[0] += part.batch.vertices.size() * sizeof(Vertex);
            bytes[1] += part.batch.indices.size() * sizeof(unsigned);
        }
        return bytes;
    };
    check(indices == size(other)[1], "Static index upload mismatch");
    for (auto model : {&dancer, &other}) {
        auto bytes = size(*model);
        vertices = indices = 0;
        stage.make(*model, .7f);
        renderPair(target, array, stage, *model, eyes);
        stage.render(*model, projection(0));
        check(vertices == bytes[0] && indices == 0, "Avatar uploaded more than once per frame");
        std::cerr << "Pose bytes for three views: " << vertices << ", static index bytes: " << bytes[1]
                  << '\n';
    }
    glad_glBufferSubData = transfer;
}

void stereoTest(Stage& stage, Avatar& dancer) {
    highwayBounds();
    dodgeBounds();
    mn1::Target target;
    GLuint array;
    glGenTextures(1, &array);
    glBindTexture(GL_TEXTURE_2D_ARRAY, array);
    glTexImage3D(GL_TEXTURE_2D_ARRAY, 0, GL_RGBA8, width, height, 2, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    // Opening gesture and F9 use the same pose. Test both the lifted ankle
    // and the expression atlas, so a plain T-pose or an unbound face fails.
    check(dancer.melo, "Expected Melo as the initial singer");
    for (float b : {.7f, 16.7f}) {
        dancer.pose(b, 0);
        check(dancer.ankles[1].y - dancer.ankles[0].y > 8.f, "Missing back kick");
        bool wink = false;
        for (auto& part : dancer.parts)
            if (!part.expressionUV.empty()) {
                auto delta = part.batch.vertices.front().uv - part.expressionUV.front();
                wink = length(delta - vec2(.5f)) < .0001f;
            }
        check(wink, "Wink did not select the final expression tile");
    }
    Avatar lumi, seren;
    seren.load("assets/Seren.vrm");
    lumi.load("assets/Lumi.vrm");
    // Sample both phrase orders over a complete song, including the
    // midpoint of the extended-arm transition into Melo's signature pose.
    for (auto singer : {&dancer, &seren, &lumi}) {
        for (int size : {0, 1, 2}) {
            int samples = singer->melo ? 8 : 4;
            for (int i = 0; i < 2 * samples * endBeat; i++) {
                int song = i / (samples * endBeat);
                float b = (i % (samples * endBeat) + .5f) / samples;
                // Interleave all three depth settings across both beat orders.
                Placement preset{i % 3, size};
                singer->pose(b, song, preset);
                stage.measure(*singer);
                stage.travel(preset);
                vec3 lo(1000), hi(-1000);
                for (auto& part : singer->parts)
                    for (auto& v : part.batch.vertices) {
                        vec3 p = v.p + stage.singerShift;
                        lo = glm::min(lo, p);
                        hi = glm::max(hi, p);
                        float x = (385 * std::abs(p.x) + 64 * std::abs(p.z)) / (385 - p.z);
                        check(x < 34.02f, "Dancer clipped by the side of one eye");
                        check(p.z < .46631f * (p.y + 68.04f), "Dancer clipped by stand");
                    }
                check(lo.z < 0 && hi.z > 5 && hi.z < preset.frontLimit(), "Character depth or clipping");
                check(lo.x < 0 && hi.x > 0, "Character outside panel");
            }
        }
    }
    const Eyes centered = {vec3(-32, 0, 400), vec3(32, 0, 400)};
    avatarGpuTest(stage, dancer, target, array, centered);
    stage.diagnostic = true;
    stage.make(dancer, 0);
    auto both = renderPair(target, array, stage, dancer, centered);
    // F1 draws one eye identifier at y=45 mm, visible only in its own slice.
    for (int layer : {0, 1}) {
        for (int side : {0, 1}) {
            int cx = int(width * (.5 + (side ? 23 : -23) / 68.04));
            int cy = int(height * (.5 + 45 / 136.08));
            int ink = 0;
            for (int y = cy - 24; y <= cy + 24; ++y)
                for (int x = cx - 24; x <= cx + 24; ++x) {
                    auto c = &both[((layer * height + y) * width + x) * 3];
                    if (std::max({c[0], c[1], c[2]}) > 160)
                        ++ink;
                }
            check(side == layer ? ink > 60 : ink == 0, "Wrong F1 eye identifier in stereo array");
        }
    }
    // Measure the horizontal centroid of each diagnostic in the actual layers.
    for (int z : {6, 0, -6}) {
        auto center = [&](int layer) {
            int count = 0;
            double sum = 0;
            int row = int(height * (.5 + z / 6 * 23 / 136.08));
            for (int y = row - 77; y <= row + 77; y++)
                for (int x = width / 4; x < 3 * width / 4; x++) {
                    auto c = &both[((layer * height + y) * width + x) * 3];
                    if (std::max({c[0], c[1], c[2]}) > 160) {
                        count++;
                        sum += x + .5;
                    }
                }
            check(count > 1000, "Missing diagnostic ring");
            return sum / count;
        };
        double mm = (center(0) - center(1)) * 68.04 / width;
        std::cerr << "z=" << z << " mm: left - right = " << mm << " mm\n";
        check(std::abs(mm - 64. * z / (400 - z)) < .065, "Wrong stereo disparity");
    }
    stage.diagnostic = false;
    stage.studio = true;
    float previous = 0;
    for (int depth : {0, 1, 2}) {
        stage.placement = {depth, 0};
        stage.make(dancer, 0);
        auto pair = renderPair(target, array, stage, dancer, centered);
        for (const auto& v : stage.deck.vertices)
            check(v.p.z < .46631f * (v.p.y + 68.04f), "Studio podium clipped by stand");
        stage.make(dancer, 4.95f);
        check(pair == renderPair(target, array, stage, dancer, centered), "Studio pose drifting");
        Avatar empty;
        auto background = renderPair(target, array, stage, empty, centered);
        auto x = [&](int i) {
            float row = 30 + stage.placement.y() - footY;
            return changedX(pair, background, i, {0, row}, {30, 4});
        };
        float delta = x(0) - x(1);
        std::cerr << "Studio depth " << depth << ", head region L-R mm: " << delta << '\n';
        check(delta > previous + .35f, "Studio disparity did not increase");
        if (depth == 1)
            check(delta > 2.f, "Default face must project well in front of the panel");
        previous = delta;
    }
    stage.studio = false;
    stage.placement = {};
    // The moving menu must present the same real depth as the F9 pose.
    stage.make(dancer, float(.7 * 60 / stage.tempo()));
    {
        Avatar empty;
        auto pair = renderPair(target, array, stage, dancer, centered);
        auto bare = renderPair(target, array, stage, empty, centered);
        auto x = [&](int eye) {
            float row = 30 + stage.singerShift.y + stage.placement.y() - footY;
            return changedX(pair, bare, eye, {0, row}, {30, 4});
        };
        float delta = x(0) - x(1);
        std::cerr << "Menu head L-R mm: " << delta << '\n';
        check(delta > 2.f, "Insufficient menu face depth");
    }
    // The Kit prefers an sRGB swapchain and also accepts RGBA8. Vary head
    // position and distance, with a slight yaw for asymmetric projections.
    std::cerr << "RGBA8, viewer right of center\n";
    gameplayStereo(target, array, stage, dancer, {vec3(-9, 9, 385), vec3(54, 9, 393)});
    glBindTexture(GL_TEXTURE_2D_ARRAY, array);
    glTexImage3D(GL_TEXTURE_2D_ARRAY, 0, GL_SRGB8_ALPHA8, width, height, 2, 0, GL_RGBA, GL_UNSIGNED_BYTE,
                 nullptr);
    std::cerr << "SRGB8_ALPHA8, viewer left of center\n";
    gameplayStereo(target, array, stage, dancer, {vec3(-62, -18, 520), vec3(3, -18, 510)});
    glDeleteTextures(1, &array);
    for (int i = 0; i < 9; i++) {
        stage.mode = i < 2 || i > 5 ? Menu : i == 5 ? Result : Playing;
        stage.studio = i >= 6;
        stage.placement.depth = i < 6 ? 1 : i - 6;
        stage.placement.size = i == 8 ? 1 : 0;
        stage.help = i == 1;
        stage.paused = i == 4;
        if (i == 2)
            stage.game.start(0);
        if (i == 3) {
            for (int n = 0; n < 8; n++) {
                auto note = stage.game.notes[n];
                stage.game.tick(note.beat, 0);
                stage.game.press(note.lane);
            }
            stage.game.tick(stage.game.beat + .22, 0);
        }
        stage.make(dancer, .37f);
        stage.render(dancer, projection(0));
        auto pic = pixels();
        check(std::count_if(pic.begin(), pic.end(), [](int b) { return b > 180; }) > 10000, "Blank screen");
        if (std::getenv("ORBIT_STILLS")) {
            std::ofstream f("screen" + std::to_string(i) + ".ppm", std::ios::binary);
            f << "P6\n" << width << " " << height << "\n255\n";
            f.write((char*)pic.data(), pic.size());
        }
    }
}
// The simulated player reaches the opening before the beat even at 30 Hz.
float demoWeaveX(const Game& g, double beat) {
    for (const auto& cue : g.weaves) {
        if (cue.step != 1)
            continue;
        const float t = float(beat - cue.beat);
        if (t >= -1 && t < 8)
            return 23.f * cue.side * smoothstep(-.86f, -.14f, t) * (1 - 2 * smoothstep(3.06f, 3.84f, t)) *
                   (1 - smoothstep(6.55f, 7.68f, t));
    }
    return 0;
}
float demoDrop(const Game& g, double beat) {
    for (const auto& cue : g.weaves) {
        if (cue.step != 2)
            continue;
        const float t = float(beat - cue.beat);
        if (t >= -1 && t < 4)
            return 25.f * smoothstep(-.86f, -.14f, t) * (1 - smoothstep(3.14f, 3.86f, t));
    }
    for (int at : g.ducks) {
        float dt = float(beat - at);
        if (dt >= -1.05f && dt <= 1.8f)
            return 25.f * smoothstep(-1.05f, -.35f, dt) * (1 - smoothstep(.8f, 1.8f, dt));
    }
    return 0;
}
void demo(Stage& stage, Avatar& dancer, const char* audio, int id, bool wide, bool clip) {
    const int fps = clip ? 30 : 60;
    int w = wide ? 1600 : width, h = wide ? 900 : height;
    auto& game = stage.game;
    int difficulty = std::getenv("ORBIT_HARD") ? 2 : 1;
    std::ofstream out(audio, std::ios::binary);
    const char* source = std::getenv("ORBIT_MUSIC");
    if (source) {
        auto& lib = stage.library;
        lib.select(lib.add(source));
        check(lib.active, "Unsupported music file");
        lib.track = std::make_unique<localmusic::Track>(localmusic::decode(source));
        game.difficulty = difficulty;
        lib.track->start(game);
        const auto& pcm = *lib.track->audio;
        out.write(reinterpret_cast<const char*>(pcm.data()), 2 * pcm.size());
        std::cerr << "BPM " << game.tempo() << " duration " << lib.track->duration << " notes "
                  << game.notes.size() << "\n";
    } else {
        game.start(id, difficulty);
        auto samples = compose(id, difficulty);
        out.write(reinterpret_cast<const char*>(samples.data()),
                  2 * std::lround(game.seconds(endBeat) * rate));
    }
    check(bool(out), "Cannot write PCM");
    size_t next = 0;
    const int firstGate = game.gate;
    double runtime = clip && !source ? 20 : game.seconds(game.finishBeat) + 4;
    for (int frame = 0; frame < fps * runtime; frame++) {
        float time = float(frame) / fps;
        double beat = (frame / double(fps) - 2) * game.tempo() / 60;
        // Simulate leaning to the side, then returning to the centre.
        double gate = firstGate + 16 * std::round((beat - firstGate) / 16.);
        double back = std::min(gate + 4, std::floor(game.musicEnd - .5));
        float x = 0;
        if (gate >= firstGate && gate < game.musicEnd) {
            float enter = smoothstep(-1.75f, -.4f, float(beat - gate));
            float leave = back > gate ? smoothstep(-1.5f, -.35f, float(beat - back)) : 0;
            x = ((int(gate) - firstGate) % 32 ? 24.f : -24.f) * enter * (1 - leave);
        }
        x += demoWeaveX(game, beat);
        stage.lean = x;
        stage.downMM = demoDrop(game, beat);
        stage.tracked = true;
        if (beat >= 0) {
            stage.mode = beat < game.finishBeat ? Playing : Result;
            while (next < game.notes.size() && game.notes[next].beat <= beat) {
                auto& n = game.notes[next++];
                game.advance(n.beat);
                game.press(n.lane);
            }
            game.tick(beat, x, true, 0, stage.downMM);
        }
        stage.make(dancer, time);
        if (wide)
            stage.layout(dancer, true);
        stage.render(dancer, projection(x, 0, 400, wide));
        auto rgb = pixels(w, h);
        check(std::fwrite(rgb.data(), 1, rgb.size(), stdout) == rgb.size(), "Stream closed");
    }
    std::cerr << "HEAD " << game.bonus << " BACK " << game.returns << " HP " << game.hp << "\n";
    check(game.hp == 100 &&
              game.counts[0] == int(next) - int(std::count_if(game.notes.begin(), game.notes.end(),
                                                              [](const auto& n) { return n.holding; })),
          "Demo timing failed");
}
// Render the same timestamp through both viewport layouts. All controls
// and charts belong to the game. Only this test harness simulates presses.
// Play one continuous Peach Radio chart through the last chord. Both
// presentation tests and release stills use this same sequence of inputs.
void heartChain(Stage& st, Avatar& singer, bool save) {
    auto& g = st.game;
    g.start(2, 2);
    st.mode = Playing;
    st.paused = false;
    st.tracked = true;
    st.controls = Controls::Keyboard;
    auto lean = [&](double b) {
        if (b == 90)
            return -17.f;
        if (b >= 98.5 && b < 99.5)
            return 17.f;
        if (b >= 102)
            return -17.f; // Receive the gift opposite the last high five.
        if (b >= 100 || std::fmod(b, 16.) < 12)
            return demoWeaveX(g, b);
        return b >= 92 ? -19.f : 19.f;
    };
    int next = 0, frame = 62;
    double tick = 0;
    float previous = 0;
    vec3 released{};
    for (double b : {78., 79., 90., 91., 99., 99.49, 100.65, 101.65, 102.75, 103.2, 103.94}) {
        while (tick <= b) {
            g.tick(tick, lean(tick), true, 0, demoDrop(g, tick));
            while (next < int(g.notes.size()) && g.notes[next].beat == tick)
                g.press(g.notes[next++].lane);
            tick += .5;
        }
        st.lean = lean(b);
        st.downMM = demoDrop(g, b);
        g.tick(b, st.lean, true, 0, st.downMM);
        st.make(singer, float(g.seconds(b)));
        if (b == 78 || b == 90 || b == 99) {
            int taps = b == 78 ? 1 : b == 90 ? 2 : 3;
            check(g.palm.count == taps && g.palm.streak == taps, "Missed heart chain");
            // Both hands are offered on Peach Radio. Switching sides must
            // still bring the next palm closer than either previous palm.
            float right = st.palms[0].z + st.singerShift.z;
            float left = st.palms[1].z + st.singerShift.z;
            check(std::min(right, left) > previous + .6f, "Reach did not advance in depth");
            check(st.tapOrigin.z == (st.lean > 0 ? right : left), "Wrong high-five origin");
            std::cerr << "Reach " << taps << " depth " << st.tapOrigin.z << " mm\n";
            previous = std::max(right, left);
        }
        if (b == 101.65) {
            check(g.palm.catchSide == -1 && !g.palm.caught() && !st.fx.catchWink,
                  "Unexpected catch before arrival");
            released = st.heartOrigin;
            check(st.fx.heartAge == Game::PalmTap::release && st.fx.palmJoy == 1 && singer.micSize == 0,
                  "Missing two-handed release");
            check(distance(released, (st.palms[0] + st.palms[1]) * .5f + st.singerShift) < 1.2f,
                  "Detached heart");
        }
        if (b == 102.75 || b == 103.2)
            check(g.palm.caught() && g.palm.catches == 1 && st.fx.catchWink == 1, "Missing catch or wink");
        if (b > 101.65)
            check(st.heartOrigin == released && st.fx.palmJoy == 1, "Heart followed the opened arms");
        if (save) {
            glViewport(0, 0, width, height);
            st.render(singer, projection(0, 0, 400));
            auto pic = pixels(width, height);
            std::ofstream out("vr" + std::to_string(frame++) + ".ppm", std::ios::binary);
            out << "P6\n" << width << " " << height << "\n255\n";
            out.write((char*)pic.data(), pic.size());
            if (b == 102.75) {
                glViewport(0, 0, 1600, 900);
                st.layout(singer, true);
                st.render(singer, projection(0, 0, 400, true));
                auto wide = pixels(1600, 900);
                std::ofstream pc("pc70.ppm", std::ios::binary);
                pc << "P6\n1600 900\n255\n";
                pc.write((char*)wide.data(), wide.size());
            }
        }
    }
    check(g.palm.finales == 1 && g.palm.catches == 1 && g.weavesCleared == 12 && g.headCounts[0] == 24 &&
              g.combo == int(g.notes.size()) + 24,
          "Chain disturbed a scored cue");
}
// Check turns on the solved VRM, including avatars with nonstandard
// ankle positions. Compare in the plane of the moving stage.
void wallDances(Stage& st, Avatar& dancer, bool save) {
    constexpr double highlights[] = {18.55, 18.5, 19.5, 19.92, 19.27, 18.86, 18.52, 19.55, 20.38, 21.52};
    static_assert(std::size(highlights) == std::size(songs));
    for (int id = 0; id < int(std::size(songs)); ++id) {
        auto& g = st.game;
        g.start(id, 2);
        st.mode = Playing;
        st.tracked = true;
        for (int bar : {16, 32, 48}) {
            vec3 anchor{};
            bool planted = false;
            for (int i = 8; i < 64; ++i) {
                g.beat = bar + i / 8.;
                auto frame = st.duet.sample(g, 0, 0, true, false, false);
                WallDance move(id, frame.weave);
                if (move.plant < 1)
                    continue;
                dancer.pose(float(g.beat), id, st.placement, 0, 0, frame);
                vec3 foot = dancer.ankles[move.support < 0];
                if (!planted)
                    anchor = foot;
                check(length(foot - anchor) < .05f, "Supporting ankle drifted during turn");
                planted = true;
            }
            check(planted == bool(WallDance::phrases[id][bar / 16 - 1].pivot), "Missing turn");
        }
    }

    // Compare the same passage with one miss and a complete streak.
    // Use actual head and key input, including the first pair of gates.
    auto& g = st.game;
    auto capture = [&](int id, double beat, bool miss, std::string name) {
        g.start(id, 2);
        auto lean = [&](double b) {
            if (miss && std::fmod(b, 16.) >= 6 && std::fmod(b, 16.) < 7)
                return 0.f;
            return std::fmod(b, 16.) >= 12 ? -23.f : demoWeaveX(g, b);
        };
        size_t next = 0;
        for (double tick = 0; tick <= beat; tick += .5) {
            g.tick(tick, lean(tick), true, 0, demoDrop(g, tick));
            while (next < g.notes.size() && g.notes[next].beat == tick)
                g.press(g.notes[next++].lane);
        }
        st.lean = lean(beat);
        st.downMM = demoDrop(g, beat);
        g.tick(beat, st.lean, true, 0, st.downMM);
        st.make(dancer, float(g.seconds(beat)));
        if (save && !name.empty()) {
            glViewport(0, 0, width, height);
            st.render(dancer, projection(st.lean, st.downMM));
            auto pic = pixels();
            std::ofstream out(name + ".ppm", std::ios::binary);
            out << "P6\n" << width << " " << height << "\n255\n";
            out.write((char*)pic.data(), pic.size());
            check(bool(out), "Could not save dance preview");
        }
        return st.bounds.front + st.singerShift.z;
    };
    if (save)
        for (int id = 0; id < int(std::size(songs)); ++id)
            capture(id, highlights[id], false, "dance" + std::to_string(id));
    const double accents[] = {19.5, 36., 51.55};
    for (int i = 0; i < 3; ++i) {
        if (save)
            capture(2, accents[i], false, "step" + std::to_string(i));
        const double peak = 25.2 + 16 * i;
        float missed = capture(2, peak, true, "");
        check(st.fx.weave.streak == 1 && !st.fx.weave.finish, "Unexpected missed-wall finale");
        float hit = capture(2, peak, false, "pose" + std::to_string(i));
        check(st.fx.weave.streak == 4 && st.fx.weave.finish == 1 && st.fx.solo.pose == 1 &&
                  g.weavesCleared == 4 * (i + 1),
              "Missing four-wall pose");
        check(hit > missed + 5 && hit < st.placement.frontLimit(), "Wall pose outside depth reserve");
    }
}
void samples(Stage& st, Avatar& a, bool save) {
    // Frames 38–47 capture the ten signature poses in song order.
    const float t[] = {0,      2.25f,  4.1f,   8.16f,  9.32f,  14.12f, 17.2f, 0,     104,   17.48f, 19.48f,
                       21.48f, 23.48f, 0,      0,      21.89f, 0,      0,     0,     23,    104,    4.2f,
                       16.45f, 11.55f, 15.45f, 16.34f, 30.18f, 30.58f, 0,     104,   34.2f, 6.35f,  8.54f,
                       13.34f, 29.32f, 11.90f, 31.33f, 19.25f, 74,     78,    70,    74,    74,     94,
                       70,     78,     78,     78,     12.4f,  12.5f,  68.8f, 72.6f, 74.f,  80.5f,  86.f,
                       85.34f, 87.15f, 74.55f, 75.09f, 78.88f, 74.93f, 77.41f};
    for (int j = 0; j < int(std::size(t)); j++) {
        auto& g = st.game;
        bool easy = j == 13 || (j >= 17 && j <= 21);
        int id = (j >= 9 && j <= 12) || j == 15 || j == 59 || j == 61 ? 2
                 : j == 60                                            ? 8
                 : j >= 38 && j < 48                                  ? j - 38
                 : j >= 9                                             ? 7
                                                                      : 0;
        g.start(id, easy ? 0 : j >= 9 ? 2 : 1);
        st.help = j == 16 || j == 18;
        bool menu = st.help || j == 0 || j == 7 || j == 13 || j == 14 || j == 17;
        st.albumOpen = j == 28;
        st.tracked = j >= 23 || (j >= 9 && j <= 12) || j == 15;
        st.mode = menu || st.albumOpen ? Menu : (j == 8 || j == 20 || j == 29) ? Result : Playing;
        if (st.albumOpen) {
            st.albumIndex = 7;
            st.album.earn(7, {}, loveMedal);
            st.album.earn(0, {}, loveMedal | beatMedal | starMedal);
        }
        auto lean = [&](double b) {
            if (!st.tracked)
                return 0.f;
            if (j >= 57 && j <= 60 && b >= (j == 59 ? 78 : 74))
                return j >= 59 ? 17.f : -17.f;
            if (j == 61 && b > 77)
                return 0.f;
            if (j == 35 && b > 11)
                return -23.f;
            if (j == 49 || b < 12 || std::fmod(b, 16.) < 12)
                return demoWeaveX(g, b);
            if (j >= 38 && j < 48)
                return j % 2 ? 23.f : -23.f;
            return b < 16 ? -23.f : 23.f;
        };
        st.controls = j >= 17 ? Controls::DualSense : j == 13 ? Controls::XInput : Controls::Keyboard;
        st.paused = j == 21;
        st.studio = j == 7;
        for (auto& n : g.notes) {
            if (n.beat > t[j] || j == 19 || j == 20)
                break;
            g.tick(n.beat, lean(n.beat), true, 0, demoDrop(g, n.beat));
            g.press(n.lane);
            if (j >= 57 && j <= 60 && n.beat == (j == 59 ? 78 : 74)) {
                st.lean = lean(n.beat);
                st.make(a, .12f);
                check(g.palm.count == 1 && g.palm.side == (j >= 59 ? 1 : -1), "Wrong palm selected");
            }
        }
        st.lean = lean(t[j]);
        st.downMM = demoDrop(g, t[j]);
        g.tick(t[j], st.lean, true, 0, st.downMM);
        if ((j >= 9 && j <= 12) || j == 15) {
            const int step = j == 15 ? 3 : j - 8;
            check(g.weave() && g.weave()->step == step, "Wrong mixed dodge prompt");
            check(bool(g.dodgeRoute(st.lean, true, 0, st.downMM)) == (j == 15),
                  "Wrong mixed dodge safety indication");
        }
        if (j == 29) {
            st.addedMedals = st.recordFinale();
            check(st.addedMedals == (beatMedal | starMedal) && st.recordFinale() == 0,
                  "Album award mismatch");
        }
        if (j == 19 || j == 20)
            check(!g.hp && !g.failed() && g.over() == (j == 20), "EASY did not play to completion");
        st.make(a, .37f);
        for (bool wide : {false, true}) {
            int w = wide ? 1600 : width, h = wide ? 900 : height;
            glViewport(0, 0, w, h);
            if (wide)
                st.layout(a, true);
            if (j >= 23 && st.mode == Playing) {
                if (j == 23 || j == 24 || j == 35) {
                    check(g.dodgeBeat() == (j == 24 ? 16 : 12), "Missing wall");
                    check(g.dodgeRoute(st.lean, st.tracked, 0) == (j == 35 ? -1 : 0), "Wrong opening");
                }
                check(j != 24 || st.fx.route == -1, "Missing LOVE");
                check(j != 25 || st.fx.highFive > .9f, "Missing high five");
                check(j >= 38 || t[j] < 28 || st.fx.route == 1, "Missing BEAT");
                if (j >= 38 && j != 48 && j != 49) {
                    check(st.fx.chorus == 1 && st.chorus == 1, "Missing chorus");
                    if (j < 48)
                        check(st.fx.solo.style == j - 38 && st.fx.solo.pose == 1, "Missing song signature");
                    check(j == 50 ? st.jump > .98f : st.jump == 0, "Unexpected jump in chorus");
                    check(j != 52 || st.fx.solo.reach == 1, "Missing invitation");
                    check(j != 53 || st.fx.highFive > .9f, "Chorus interrupted high five");
                    check(j < 54 || j >= 57 || st.fx.solo.turn == 1, "Missing pivot");
                    if (j >= 57 && j <= 60)
                        check(g.palm.count == 1 && st.fx.palmJoy == 1, "Missing smile or duplicate tap");
                    if (j == 52 || j == 61)
                        check(!g.palm.count && g.palmCue().reach > 0, "Missing palm cue");
                }
                if (j == 48 || j == 49)
                    check(g.headGrade == (j == 48 ? 0 : 3), "Unexpected head grade");
                if (j >= 31 && j < 38) {
                    bool singing = j == 31 || j == 32 || j == 35;
                    check((a.micSize > 0) == singing && st.microphone.vertices.empty() != singing,
                          "Mic cue missed");
                    if (singing) {
                        float reach = length(a.micTip - a.hands[1]) / a.micSize;
                        check(reach > .068f && reach < .109f, "Mic detached from grip");
                        for (auto& v : st.microphone.vertices) {
                            vec3 q = v.p + st.singerShift;
                            check(q.z < st.placement.frontLimit() && q.z < .46631f * (q.y + 68.04f),
                                  "Mic depth clipped");
                            if (!wide)
                                check((385 * std::abs(q.x) + 64 * std::abs(q.z)) / (385 - q.z) < 34.02f,
                                      "Mic outside panel");
                        }
                    }
                }
                check(j != 30 || st.prismActive, "Missing PRISM");
                for (int lane = 0; lane < 4; ++lane) {
                    auto palm = st.palms[lane < 2 ? 1 : 0] + st.singerShift;
                    auto start = st.trajectory(lane, palm, 0.f);
                    auto mid = st.trajectory(lane, palm, .5f);
                    auto end = st.trajectory(lane, palm, 1.f);
                    check(length(start - st.point(lane, 1)) < .01f && start.y < mid.y && mid.y < end.y &&
                              length(end - palm) < .01f,
                          "Note did not rise from key to palm");
                }
            }
            st.render(a, projection(0, 0, 400, wide));
            auto pic = pixels(w, h);
            check(std::count_if(pic.begin(), pic.end(), [](int c) { return c > 180; }) > 10000,
                  "Blank layout");
            if (j == 3) {
                // The first gold ribbon is held from beat 8 to beat 10.
                check(g.holding(0), "Expected a held D during capture");
                float u = Flight::fraction(g.beat, 9);
                auto p = st.point(0, u);
                float scale = h / 136.08f * 400 / (400 - p.z);
                int x = int(w * .5f + scale * p.x), y = int(h * .5f + scale * p.y);
                int goldPixels = 0;
                for (int i = -4; i <= 4; i++)
                    for (int k = -4; k <= 4; k++) {
                        auto rgb = &pic[((y + i) * w + x + k) * 3];
                        goldPixels += rgb[0] > 145 && rgb[1] > 110 && rgb[0] > rgb[2] + 25;
                    }
                check(goldPixels > 25, "Missing gold hold ribbon");
            }
            if (!save)
                continue;
            std::ofstream out(std::string(wide ? "pc" : "vr") + std::to_string(j) + ".ppm", std::ios::binary);
            out << "P6\n" << w << " " << h << "\n255\n";
            out.write((char*)pic.data(), pic.size());
        }
    }
}
// Check the moving model rather than estimating parallax from the stage.
// Both captures retain the same HUD, lighting, platform and contact shadows.
void liveTest(Stage& st, Avatar& dancer) {
    // Verify each four-beat change including the wrap into a new phrase.
    for (int route : {-1, 0, 1}) {
        Reaction r;
        r.route = route;
        for (int k = 0; k <= endBeat * 16; ++k) {
            float b = k / 16.f;
            Performance m(b, 0, r);
            check(std::abs(m.sing + m.cute + m.cool - 1) < 1e-5f, "Invalid choreography blend");
            if (b == 6 || b == 21)
                check(m.sing == 1, "Missing vocal line");
            if (b == 14 && route)
                check((route < 0 ? m.cute : m.cool) == 1, "Wrong dance choice");
            auto left = footwork(b, 1, m.sing, m.cute, m.cool);
            auto right = footwork(b, -1, m.sing, m.cute, m.cool);
            check(left.offset.y >= 0 && right.offset.y >= 0 && std::min(left.offset.y, right.offset.y) == 0,
                  "Both feet lifted in a grounded step");
            if (k % 64 == 0)
                check(length(left.offset - vec3(.073f, 0, 0)) < 1e-5f &&
                          length(right.offset + vec3(.073f, 0, 0)) < 1e-5f,
                      "Uneven four-beat footwork transition");
        }
    }
    mn1::Target target;
    GLuint array;
    glGenTextures(1, &array);
    glBindTexture(GL_TEXTURE_2D_ARRAY, array);
    glTexImage3D(GL_TEXTURE_2D_ARRAY, 0, GL_RGBA8, width, height, 2, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    const Eyes eyes = {vec3(-32, 0, 400), vec3(32, 0, 400)};
    Avatar empty;
    st.mode = Playing;
    auto& g = st.game;
    g.start(7, 2);
    // Baseline travel is measured without the high-five overlay on beat 16.
    g.gate = 28;
    g.weaves.clear(); // isolate free travel from the four dodge poses
    for (auto& n : g.notes) {
        if (n.beat > 16.5)
            break;
        g.tick(n.beat, 0);
        g.press(n.lane);
    }
    check(g.live.level == 4 && g.live.percent() == 100, "Maximum live level not reached");
    float peak = 0, back = 0, leap = 0, landing = 0, palm = 0;
    for (float b : {16.5f, 18.5f, 20.5f, 22.5f, 68.8f, 70.5f, 72.6f, 74.f, 85.f, 86.f, 87.f}) {
        g.beat = b;
        if (b >= 68)
            g.gate = b >= 76 ? 92 : 76;
        st.make(dancer, 0);
        auto full = renderPair(target, array, st, dancer, eyes);
        auto bare = renderPair(target, array, st, empty, eyes);
        auto center = [&](int i) { return changedX(full, bare, i, {0, 20}, {34, 38}); };
        float disparity = center(0) - center(1);
        std::cerr << "Live beat " << b << " x/y/z " << st.singerShift.x << "/" << st.singerShift.y << "/"
                  << st.singerShift.z << " air " << st.singerShift.y - st.floorShift.y << " front "
                  << st.bounds.front << " L-R " << disparity << " mm\n";
        if (b == 16.5f) {
            peak = disparity;
            auto lift = st.singerShift - st.floorShift;
            check(st.jump > .98f && st.energy == 1 && length(lift - Concert::standUp * 10.f) < .01f,
                  "Missing vertical jump above the tilted podium");
            st.paused = true;
            st.make(dancer, 100.f);
            auto paused = renderPair(target, array, st, dancer, eyes);
            st.make(dancer, 102.f);
            check(paused == renderPair(target, array, st, dancer, eyes), "Paused live show moved");
            st.paused = false;
        }
        if (b == 20.5f)
            back = disparity;
        if (b == 70.5f) {
            landing = disparity;
            check(st.jump == 0, "Missing landing after chorus jump");
        } else if (b == 68.8f) {
            leap = disparity;
            auto lift = st.singerShift - st.floorShift;
            check(st.jump > .98f && length(lift - Concert::standUp * 13.3f) < .01f,
                  "Missing enlarged chorus jump");
        }
        if (b == 72.6f || b == 74.f) {
            float z = st.singerShift.z + st.palms[st.solo.hand > 0 ? 0 : 1].z;
            if (b == 72.6f)
                palm = z;
            else {
                std::cerr << "Hand comes forward from " << palm << " to " << z << " mm\n";
                check(z > 22.f && z - palm > 12.f && z < st.placement.frontLimit(), "Missing forward reach");
            }
        }
        if (b >= 85) {
            auto planted = dancer.ankles[st.solo.hand > 0 ? 0 : 1];
            check(st.jump == 0 && st.solo.turn == 1 && std::abs(planted.x) < .01f, "Turn lost its pivot");
        }
        if (b == 18.5f || b == 22.5f) {
            int side = b == 18.5f ? 1 : -1;
            check(side * st.singerShift.x > 2, "Missing portrait travel");
            st.layout(dancer, true);
            check(side * st.singerShift.x > 30, "Missing landscape travel");
        }
    }
    check(peak > 2.f && peak - back > 2.4f, "Insufficient depth change on the jump");
    check(leap > 2.f && leap - landing > 2.4f, "Insufficient chorus depth on the jump");
    // The hand in Star Relay is on screen left. A paused or stale head
    // sample cannot trigger the animation. Repeating a layout cannot replay it.
    g.beat = 74;
    g.gate = 76;
    st.lean = -17;
    st.make(dancer, 0);
    check(!g.palm.count, "Untracked contact");
    st.tracked = st.paused = true;
    st.make(dancer, 1);
    check(!g.palm.count, "Paused contact");
    st.paused = false;
    st.make(dancer, 2);
    check(g.palm.count == 1 && g.palm.side == -1 &&
              length(st.tapOrigin - st.singerShift - st.palms[1]) < .001f,
          "Contact did not start on the offered palm");
    st.layout(dancer, true);
    g.beat = 75.25;
    st.make(dancer, 3);
    check(g.palm.count == 1 && st.fx.palmJoy == 1, "Missing palm feedback");
    auto hearts = renderPair(target, array, st, dancer, eyes);
    st.paused = true;
    st.make(dancer, 4);
    auto frozen = renderPair(target, array, st, dancer, eyes);
    st.make(dancer, 10);
    check(frozen == renderPair(target, array, st, dancer, eyes), "Paused hearts moved");
    st.paused = false;
    // Remove only the burst. Count pixels on the performer side, away from
    // the score and the hint, so the resulting disparity belongs to hearts.
    g.palm.count = 0;
    st.layout(dancer, false);
    auto plain = renderPair(target, array, st, dancer, eyes);
    float left = changedX(hearts, plain, 0, {-17, 23}, {17, 22});
    float right = changedX(hearts, plain, 1, {-17, 23}, {17, 22});
    std::cerr << "Palm hearts L-R " << left - right << " mm\n";
    check(left - right > 2.1f, "Hearts did not fly out in front of the panel");
    Game baseline = g;
    heartChain(st, dancer, false);
    // The gift's jewel and streamers should project in front of the
    // glass. Remove only that batch from the same pose for comparison.
    g.beat = 102.75;
    st.make(dancer, 12);
    auto gift = renderPair(target, array, st, dancer, eyes);
    st.paused = true;
    st.make(dancer, 14);
    auto pausedGift = renderPair(target, array, st, dancer, eyes);
    st.make(dancer, 24);
    check(pausedGift == renderPair(target, array, st, dancer, eyes), "Paused finale moved");
    st.paused = false;
    g.palm.duration = 0;
    st.layout(dancer, false);
    auto bare = renderPair(target, array, st, dancer, eyes);
    auto center = [&](int eye) { return changedX(gift, bare, eye, {0, 21}, {33, 21}); };
    float depth = center(0) - center(1);
    std::cerr << "Final heart L-R " << depth << " mm\n";
    check(depth > 2.f, "Final heart lacked stereo separation");
    // Verify both mirrored sequences on the actual posed mesh. Measure
    // the head relative to the planted foot so the tilted deck and
    // platform travel cannot produce a false positive for a crouch.
    for (int id : {2, 3}) {
        g.start(id, 2);
        g.notes = {{25, 1}};
        g.gate = 28;
        float standing = 0;
        for (int i = 0; i < 4; ++i) {
            auto cue = g.weaves[i];
            g.beat = cue.beat - .08;
            st.lean = demoWeaveX(g, g.beat);
            st.downMM = demoDrop(g, g.beat);
            st.make(dancer, float(g.seconds(g.beat)));
            auto y = [&](const char* name) { return dancer.nodes[dancer.bones.at(name)].world[3].y; };
            float height = (y("head") - std::min(y("leftFoot"), y("rightFoot"))) / dancer.height;
            if (!i)
                standing = height;
            check(cue.low() ? height < standing - .06f : height > standing - .055f,
                  "Crouch height did not match wall");
            check(st.fx.weave.side * cue.side > .6f && !st.jump, "Weight transfer lost its direction");
            if (i >= 2)
                check(dancer.micSize > 0 && !st.microphone.vertices.empty(), "Vocal interrupted by wall");
            check(st.bounds.front + st.singerShift.z >= 19.f && !st.walls.vertices.empty(), "Dodge depth");
            // Missing the last route choice of a short import leaves
            // no further side gates. Keep the footer for the four cues.
            if (!i) {
                auto footerSize = [&] {
                    return std::count_if(st.text.vertices.begin(), st.text.vertices.end(),
                                         [](const auto& v) { return v.p.y < -61; });
                };
                const auto normal = footerSize();
                g.musicEnd = 26;
                st.layout(dancer, false);
                check(normal > 0 && footerSize() == normal, "Difficulty covered the dodge hint");
            }
            g.tick(cue.beat, st.lean, true, 0, st.downMM);
        }
        check(g.weavesCleared == 4 && g.headCounts[0] == 4, "Mixed phrase incomplete");
        // The old wall override planted both feet through the middle of
        // the phrase. Check alternating shoe lifts in the stand's frame.
        float minLift = 0, maxLift = 0;
        for (int sample = 0; sample <= 32; ++sample) {
            g.beat = 18 + sample / 8.;
            auto response = st.duet.sample(g, 0, 0, true, false, false);
            dancer.pose(float(g.beat), id, st.placement, 0, 0, response);
            const auto dy = dot(Concert::standUp, dancer.ankles[0] - dancer.ankles[1]);
            minLift = std::min(minLift, dy);
            maxLift = std::max(maxLift, dy);
        }
        check(minLift < -1 && maxLift > 1, "Dance footwork frozen between walls");
    }
    g = std::move(baseline);
    glDeleteTextures(1, &array);
    g.prepareGates();

    for (int size : {0, 1, 2}) {
        float x = 0, top = 0, front = 0, clearance = 100;
        for (int i = 0; i < 256; i++) {
            float b = 16.f + i / 16.f;
            g.beat = b;
            st.beat = b;
            st.rehearse(g, true);
            Placement place{i % 3, size};
            st.showReaction(st.duet.sample(g, b, 0, true, false, false), false);
            dancer.pose(b, g.id, place, st.energy, st.jump, st.fx);
            st.measure(dancer);
            st.wide = false;
            st.lift = 10.7f - (size == 1 ? 5.75f : 0);
            // Interleave free dance with the closer position used during
            // dodges, at every depth and size including custom avatars.
            st.travel(place, i % 2 ? 1.f : 0.f);
            for (auto& part : dancer.parts)
                for (auto& v : part.batch.vertices) {
                    vec3 a = v.p + st.singerShift;
                    x = std::max(x, (385 * std::abs(a.x) + 64 * std::abs(a.z)) / (385 - a.z));
                    top = std::max(top, (385 * a.y + 24 * std::abs(a.z)) / (385 - a.z));
                    front = std::max(front, a.z);
                    check(a.z < place.frontLimit(), "Live gesture clipped at the front");
                    clearance = std::min(clearance, (a.y + 68.04f) * .46631f - a.z);
                }
        }
        std::cerr << "Active bounds " << size << " x/y/z " << x << "/" << top << "/" << front
                  << " floor clearance " << clearance << '\n';
        check(x < 34.02 && top < 68.04 && clearance >= 0, "Live gesture clipped");
    }
}

int main(int argc, char** argv) {
    bool live = argc == 2 && std::string(argv[1]) == "--show";
    bool save = argc == 2 && std::string(argv[1]) == "--shots";
    bool shots = save || (argc == 2 && std::string(argv[1]) == "--layouts");
    bool wide = argc == 4 && std::string(argv[3]) == "--wide";
    init(wide || shots ? 1600 : width, wide ? 900 : height);
    Avatar a;
    Stage st;
    const char* external = std::getenv("ORBIT_XYNA");
    if (external && (shots || live || argc >= 3)) {
        a.load(external);
        st.xyna = true;
        st.model = 3;
    } else
        a.load("assets/Melo.vrm");
    if (live)
        liveTest(st, a);
    else if (shots) {
        samples(st, a, save);
        heartChain(st, a, save);
        wallDances(st, a, save);
    } else if (argc >= 3)
        demo(st, a, argv[1], std::clamp(std::atoi(argv[2]), 0, 9), wide, argc == 4);
    else
        stereoTest(st, a);
}

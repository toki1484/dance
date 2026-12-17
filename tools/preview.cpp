// Optional headless EGL integration test, plus deterministic gameplay capture.
// The game executable has no auto-play path.
#include "stage.hpp"
#include "synth.hpp"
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
        float head = disparity(30 + stage.lift), legs = disparity(-13 + stage.lift);
        std::cerr << "Dancer at beat " << beat << ", head / legs L-R mm: " << head << ", " << legs << '\n';
        check(head > .6f && legs < -.15f, "Dancer does not straddle the panel in the eye images");
    }
    constexpr int lane = 1;
    auto measure = [&](const char* label, const Pixels& a, const Pixels& b, float t, vec2 radius) {
        vec3 point(Flight::x(lane, t), Flight::y(t), Flight::z(t));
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
        g.notes[0].done = true;
        stage.make(dancer, 0);
        auto noNote = capture(dancer);
        flight[i] = measure(i ? "Note on key" : "Incoming note", scene, noNote, t, {7, 1});
        if (i) {
            // Remove the receptor diamonds but keep the identical highway and controls.
            stage.targets.vertices.clear();
            auto bare = capture(dancer);
            float key = measure("Key", noNote, bare, 1, {4.2f, 2});
            check(std::abs(key - flight[1]) < .2f, "Note and key do not meet at the same depth");
        }
    }
    check(flight[0] < 0 && flight[1] > 0, "Note did not travel through the panel");
    g.start(0);
}

void stereoTest(Stage& stage, Avatar& dancer) {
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
                singer->pose(b, song, Placement{1, size});
                vec3 lo(1000), hi(-1000);
                for (auto& part : singer->parts)
                    for (auto& v : part.batch.vertices) {
                        lo = glm::min(lo, v.p);
                        hi = glm::max(hi, v.p);
                        if (singer->melo) {
                            // Project into both eyes at the edge of a head movement.
                            // F5 is a rigid change in depth. Test both extremes.
                            for (float slide : {Placement{0, size}.slide(), Placement{2, size}.slide()}) {
                                float z = v.p.z + slide;
                                float x = (385 * std::abs(v.p.x) + 64 * std::abs(z)) / (385 - z);
                                check(x < 34.02f, "Melo clipped by the side of one eye");
                            }
                        }
                    }
                for (int depth : {0, 1, 2}) {
                    Placement preset{depth, size};
                    check(lo.z + preset.slide() < 0 && hi.z + preset.slide() > 5 &&
                              hi.z + preset.slide() < preset.frontLimit(),
                          "Character depth or clipping");
                }
                check(lo.x > -34 && hi.x < 34 && lo.x < 0 && hi.x > 0, "Character outside panel");
            }
        }
    }
    stage.diagnostic = true;
    stage.make(dancer, 0);
    const Eyes centered = {vec3(-32, 0, 400), vec3(32, 0, 400)};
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
        check(delta > previous + .2f, "Studio disparity did not increase");
        previous = delta;
    }
    stage.studio = false;
    stage.placement = {};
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
void demo(Stage& stage, Avatar& dancer, const char* audio, int id, bool wide, bool clip) {
    const int fps = clip ? 30 : 60;
    int w = wide ? 1600 : width, h = wide ? 900 : height;
    auto& game = stage.game;
    game.start(id);
    auto samples = compose(id);
    std::ofstream out(audio, std::ios::binary);
    out.write((char*)samples.data(), 2 * std::lround(game.seconds(endBeat) * rate));
    check(bool(out), "Cannot write PCM");
    size_t next = 0;
    for (int frame = 0; frame < fps * (clip ? 20 : game.seconds(endBeat) + 4); frame++) {
        float time = float(frame) / fps;
        double beat = (frame / double(fps) - 2) * songs[id].bpm / 60;
        // One moving camera approximates the motion parallax on a flat video.
        float x = -28 * sinf((beat - 4) * circleRad / 32);
        stage.lean = x;
        stage.tracked = true;
        if (beat >= 0) {
            stage.mode = beat < endBeat ? Playing : Result;
            while (next < game.notes.size() && game.notes[next].beat <= beat) {
                auto& n = game.notes[next++];
                game.tick(n.beat, x);
                game.press(n.lane);
            }
            game.tick(beat, x);
        }
        stage.make(dancer, time);
        if (wide)
            stage.layout(dancer, true);
        stage.render(dancer, projection(x, 0, 400, wide));
        auto rgb = pixels(w, h);
        check(std::fwrite(rgb.data(), 1, rgb.size(), stdout) == rgb.size(), "Stream closed");
    }
    check(game.hp == 100 &&
              game.counts[0] == int(next) - int(std::count_if(game.notes.begin(), game.notes.end(),
                                                              [](const auto& n) { return n.holding; })),
          "Demo timing failed");
}
// Render the same timestamp through both viewport layouts. All controls
// and charts belong to the game. Only this test harness simulates presses.
void samples(Stage& st, Avatar& a, bool save) {
    for (int j = 0; j <= 8; j++) {
        auto& g = st.game;
        g.start(0);
        st.mode = j == 0 || j == 7 ? Menu : j == 8 ? Result : Playing;
        st.studio = j == 7;
        float t[] = {0, 2.25f, 4.1f, 8.16f, 9.32f, 14.12f, 17.2f, 0, 0};
        for (auto& n : g.notes) {
            if (n.beat > t[j])
                break;
            g.tick(n.beat, 0);
            g.press(n.lane);
        }
        g.tick(t[j], 0);
        st.make(a, .37f);
        for (bool wide : {false, true}) {
            int w = wide ? 1600 : width, h = wide ? 900 : height;
            glViewport(0, 0, w, h);
            if (wide)
                st.layout(a, true);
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
int main(int argc, char** argv) {
    bool save = argc == 2 && std::string(argv[1]) == "--shots";
    bool shots = save || (argc == 2 && std::string(argv[1]) == "--layouts");
    bool wide = argc == 4 && std::string(argv[3]) == "--wide";
    init(wide || shots ? 1600 : width, wide ? 900 : height);
    Avatar a;
    a.load("assets/Melo.vrm");
    Stage st;
    if (shots)
        samples(st, a, save);
    else if (argc >= 3)
        demo(st, a, argv[1], std::clamp(std::atoi(argv[2]), 0, 9), wide, argc == 4);
    else
        stereoTest(st, a);
}

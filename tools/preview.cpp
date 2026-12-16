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
void init() {
    auto d = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    check(eglInitialize(d, nullptr, nullptr), "EGL initialization failed");
    eglBindAPI(EGL_OPENGL_API);
    EGLConfig config;
    int count;
    int opts[] = {EGL_SURFACE_TYPE, EGL_PBUFFER_BIT, EGL_RENDERABLE_TYPE, EGL_OPENGL_BIT, EGL_DEPTH_SIZE, 24,
                  EGL_NONE};
    check(eglChooseConfig(d, opts, &config, 1, &count) && count > 0, "No EGL config");
    int size[] = {EGL_WIDTH, width, EGL_HEIGHT, height, EGL_NONE};
    auto surf = eglCreatePbufferSurface(d, config, size);
    auto ctx = eglCreateContext(d, config, EGL_NO_CONTEXT, nullptr);
    check(eglMakeCurrent(d, surf, surf, ctx) && gladLoadGL(eglGetProcAddress), "No GL context");
}
mat4 projection(float x) {
    float k = 2.f / 400;
    return frustum((-34.02f - x) * k, (34.02f - x) * k, -68.04f * k, 68.04f * k, 2.f, 34020.f) *
           shift({-x, 0, -400});
}
Pixels pixels() {
    Pixels rgb(width * height * 3);
    glReadPixels(0, 0, width, height, GL_RGB, GL_UNSIGNED_BYTE, rgb.data());
    check(glGetError() == GL_NO_ERROR, "OpenGL error");
    return rgb;
}
void stereoTest(Stage& stage, Avatar& dancer) {
    mn1::Target target;
    GLuint array;
    glGenTextures(1, &array);
    glBindTexture(GL_TEXTURE_2D_ARRAY, array);
    glTexImage3D(GL_TEXTURE_2D_ARRAY, 0, GL_RGBA8, width, height, 2, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    // The bundled character should straddle the glass, in all phrases.
    for (int i = 0; i < 160; i++) {
        dancer.pose(.25f * i, 0);
        vec3 lo(1000), hi(-1000);
        for (auto& part : dancer.parts)
            for (auto& v : part.batch.vertices) {
                lo = glm::min(lo, v.p);
                hi = glm::max(hi, v.p);
            }
        check(lo.z < 0 && hi.z > 10 && hi.z < 27, "Character depth or clipping");
        check(lo.x > -34 && hi.x < 34 && lo.x < 0 && hi.x > 0, "Character outside panel");
    }
    stage.diagnostic = true;
    stage.make(dancer, 0);
    for (int i = 0; i < 2; i++) {
        mn1::Eye eye{array, i, width, height};
        target.render(eye, [&] { stage.render(dancer, projection(i ? 32 : -32)); });
    }
    Pixels both(width * height * 6);
    glBindTexture(GL_TEXTURE_2D_ARRAY, array);
    glGetTexImage(GL_TEXTURE_2D_ARRAY, 0, GL_RGB, GL_UNSIGNED_BYTE, both.data());
    check(!glGetError(), "Stereo readback");
    glDeleteTextures(1, &array);
    // Measure the horizontal centroid of each diagnostic in the actual layers.
    for (int z : {6, 0, -6}) {
        auto center = [&](int layer) {
            int count = 0;
            double sum = 0;
            int row = int(height * (.5 + z / 6 * 23 / 136.08));
            for (int y = row - 77; y <= row + 77; y++)
                for (int x = 0; x < width; x++) {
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
    for (int i = 0; i < 6; i++) {
        stage.mode = i < 2 ? Menu : i == 5 ? Result : Playing;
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
void demo(Stage& stage, Avatar& dancer, const char* audio, int id) {
    constexpr int fps = 60;
    auto& game = stage.game;
    game.start(id);
    auto samples = compose(id);
    std::ofstream out(audio, std::ios::binary);
    out.write((char*)samples.data(), 2 * std::lround(game.seconds(endBeat) * rate));
    check(bool(out), "Cannot write PCM");
    size_t next = 0;
    for (int frame = 0; frame < fps * (game.seconds(endBeat) + 4); frame++) {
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
        stage.render(dancer, projection(x));
        auto rgb = pixels();
        check(std::fwrite(rgb.data(), 1, rgb.size(), stdout) == rgb.size(), "Stream closed");
    }
    check(game.hp == 100 && game.counts[0] == int(game.notes.size()), "Demo timing failed");
}
int main(int argc, char** argv) {
    init();
    Avatar a;
    a.load("assets/Lumi.vrm");
    Stage st;
    if (argc == 3)
        demo(st, a, argv[1], std::clamp(std::atoi(argv[2]), 0, 9));
    else
        stereoTest(st, a);
}

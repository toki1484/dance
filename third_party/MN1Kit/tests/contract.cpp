// Uses the in-process OpenXR double. No loader, GL context or hardware required.
#include "display.hpp"
#include "mn1.hpp"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <sstream>

extern "C" {
void mock_select(const char*, const char*, int, bool, bool, bool);
void mock_verify_selection(int);
void mock_active_area(int, int, int, bool, bool, XrResult, bool);
void mock_sony_mn1(bool, bool);
void mock_block_frame(bool);
void mock_wait_timeout();
void mock_stalled_image();
void mock_verify_stall();
void mock_inverted_start();
void mock_viewer(float, float, float);
void mock_paint(unsigned, int, int, int, int);
bool mock_complete();
}

namespace {
using namespace hi;
// Keep every check (including step calls) active under NDEBUG.
#define REQUIRE(expr) do { if (!(expr)) { \
    std::fprintf(stderr, "%s:%d: failed: %s\n", __FILE__, __LINE__, #expr); \
    std::exit(EXIT_FAILURE); } } while (false)

void openArray(Display& display) {
    display.useArray();
    display.signalHeight = 2160;
    display.outputMonitor = [] { return mn1::Model::MN1; };
    display.open(nullptr, XR_MAKE_VERSION(3,3,0), false, Graphics::GL, {1});
    REQUIRE(display.layered() && !display.dual() && !display.usingD3D());
}

// A Windows MN1 cannot override a conflicting explicit OpenXR model.
void wrongTarget() {
    mock_select("ELF-SR2", nullptr, 0, false, false, false);
    std::ostringstream log;
    try {
        Display display(log);
        openArray(display);
        REQUIRE(false);
    } catch (const mn1::WrongTarget& error) {
        REQUIRE(error.detected == mn1::Model::SR2);
    }
    mock_verify_selection(0);
}

void noArray() {
    mock_active_area(2160, 2160, 1080, true, true, XR_SUCCESS, false);
    mock_sony_mn1(false, false);
    std::ostringstream log;
    try {
        Display display(log);
        openArray(display);
        REQUIRE(false); // Never fall back silently to side-by-side.
    } catch (const XrFailure& error) {
        REQUIRE(error.code == XR_ERROR_FEATURE_UNSUPPORTED);
    }
}

void stalledImage() {
    mock_active_area(2160, 2160, 1080, true, false, XR_SUCCESS, false);
    mock_sony_mn1(false, false);
    mock_stalled_image();
    std::ostringstream log;
    try {
        Display display(log);
        openArray(display);
        display.step({}, [](const Eye&) { REQUIRE(false); });
        REQUIRE(false);
    } catch (const XrFailure& error) {
        REQUIRE(error.code == XR_TIMEOUT_EXPIRED);
    }
    mock_verify_stall();
}

enum class Start { Normal, Reversed, RejectedLayer };

void session(int height, int maxWidth, Start start) {
    const int width = height / 2;
    const bool reversed = start == Start::Reversed;
    const bool rejected = start == Start::RejectedLayer;
    mock_active_area(2160, height, maxWidth, true, false,
                     rejected ? XR_ERROR_LAYER_INVALID : XR_SUCCESS, false);
    mock_sony_mn1(false, false); // Sony runtime, unnamed system, sole Windows MN1.
    if (reversed) mock_inverted_start();
    mock_wait_timeout(); // An acquired image isn't writable until wait succeeds.
    std::ostringstream log;
    {
        Display display(log);
        openArray(display);
        REQUIRE(display.eyeWidth() == width && display.eyeHeight() == height);
        int draws = 0;
        float headX = 0;
        auto draw = [&](const Eye& eye) {
            const int side = draws % 2;
            REQUIRE(eye.calibrated && display.positionTracked());
            REQUIRE(eye.viewIndex == side && eye.layer == side && eye.x == 0);
            REQUIRE(eye.width == width && eye.viewWidth == width);
            REQUIRE(eye.height == height && eye.viewHeight == height);
            // Intersect a ray from each simulated eye with the LCD plane.
            // Positive depth must move right in L, left in R. Glass stays put.
            const float x = headX + (side ? 32.f : -32.f);
            for (float z : {6.f, 0.f, -6.f}) {
                const auto p = eye.panelMM * glm::vec4(0, 0, z, 1);
                REQUIRE(p.w > 0);
                REQUIRE(std::abs(34.02f * p.x / p.w + x * z / (400.f - z)) < .01f);
                REQUIRE(std::abs(68.04f * p.y / p.w) < .01f);
            }
            // The mock checks these viewports against the actual submitted
            // subimages and checks both poses and FOVs against xrLocateViews.
            mock_paint(eye.texture, eye.layer, eye.x, eye.viewWidth, eye.viewHeight);
            ++draws;
        };
        if (start == Start::Normal) {
            mock_block_frame(true);
            REQUIRE(display.step({}, draw) && display.waitPending() && !draws);
            REQUIRE(display.step({}, draw) && display.waitPending() && !draws);
            mock_block_frame(false);
        }
        try {
            do {
                REQUIRE(display.step({}, draw));
            } while (display.waitPending());
            REQUIRE(!rejected && display.reversedPair == reversed);
        } catch (const XrFailure& error) {
            REQUIRE(rejected && error.code == XR_ERROR_LAYER_INVALID);
        }
        REQUIRE(draws == (reversed ? 0 : 2));
        REQUIRE(display.step({}, draw)); // shouldRender == false
        REQUIRE(!display.tracking && draws == (reversed ? 0 : 2));
        headX = 20.f;
        mock_viewer(headX, 0, 400);
        REQUIRE(display.step({}, draw));
        REQUIRE(!display.reversedPair && display.tracking && draws == (reversed ? 2 : 4));
        REQUIRE(!display.step({}, draw) && !display.live());
    }
    REQUIRE(mock_complete());
}
}

int main() {
    wrongTarget();
    noArray();
    stalledImage(); // Exercise teardown and reopening a healthy session.
    session(2160, 1080, Start::Normal);
    session(1440, 4096, Start::Normal); // 4K signal, different recommendation.
    session(2160, 1080, Start::Reversed);
    session(2160, 1080, Start::RejectedLayer);
    std::puts("MN1 OpenXR array contract passed");
}

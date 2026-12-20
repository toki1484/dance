#pragma once
#include "runtime.hpp"
#include "state.hpp"
#include "render/stage.hpp"
#include <mn1/session.hpp>
#include <mn1/target.hpp>
#include <chrono>

// Compare the positions from the actual per-eye transforms against the
// rendered rings, in panel mm. Positive left-minus-right means in front.
struct ProjectionCheck {
    static constexpr int depths[3] = {6, 0, -6};
    struct Sample {
        float projected = 0;
        std::optional<float> measured;
    };
    Sample marks[2][3]{};
    int width[2]{}, height[2]{};

    void sample(const mn1::Eye& eye, const glm::mat4& panel, bool readRings) {
        const int index = eye.index, w = eye.width, h = eye.height;
        width[index] = w;
        height[index] = h;
        // A signed OpenXR FOV can reverse GL storage. Express both logged
        // values in physical panel X without changing either rendered eye.
        const float signX = panel[0][0] < 0 ? -1.f : 1.f;
        // Read the attached layer before Target detaches it. Only the first
        // diagnostic frame needs a readback. Never read a released XR image.
        if (readRings) {
            for (GLenum name : {GL_PIXEL_PACK_BUFFER_BINDING, GL_PACK_ROW_LENGTH, GL_PACK_SKIP_PIXELS,
                                GL_PACK_SKIP_ROWS, GL_PACK_ALIGNMENT}) {
                GLint value = 0;
                glGetIntegerv(name, &value);
                if (name == GL_PACK_ALIGNMENT ? value > 4 : value != 0)
                    readRings = false;
            }
        }
        const int radius = h / 68, rows = radius * 2 + 1;
        std::vector<unsigned char> pixels(readRings ? w * rows * 4 : 0);
        for (int i = 0; i < 3; ++i) {
            auto& m = marks[index][i];
            glm::vec4 p = panel * glm::vec4(0, (1 - i) * 23, depths[i], 1);
            m.projected = signX * 34.02f * p.x / p.w;
            if (!readRings)
                continue;
            int y = int((.5f + .5f * p.y / p.w) * h);
            if (y < radius || y + radius >= h)
                continue;
            std::fill(pixels.begin(), pixels.end(), 0);
            glReadPixels(0, y - radius, w, rows, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
            // Average over a 4 mm band to reduce pixel quantization. Only
            // outer edges count; the label inside the ring isn't symmetric.
            float sum = 0;
            int count = 0;
            for (int row = 0; row < rows; ++row) {
                int first = w, last = -1;
                for (int x = w / 4; x < 3 * w / 4; ++x) {
                    auto c = pixels.data() + (row * w + x) * 4;
                    if (std::max({c[0], c[1], c[2]}) > 160) {
                        first = std::min(first, x);
                        last = x;
                    }
                }
                float diameter = (last + 1 - first) * 68.04f / w;
                if (diameter > 14.f && diameter < 18.f) {
                    sum += (first + last + 1 - w) * 34.02f / w;
                    ++count;
                }
            }
            if (count > rows / 2)
                m.measured = signX * sum / count;
        }
    }

    // A pass here describes the pair of render targets only. The optics
    // and the runtime's final scan-out cannot be verified by this app.
    const char* layerStatus() const {
        for (int i = 0; i < 3; ++i) {
            auto& l = marks[0][i];
            auto& r = marks[1][i];
            if (!l.measured || !r.measured)
                return "PIXELS  N/A";
            float delta = *l.measured - *r.measured;
            if (!std::isfinite(delta) || std::abs(delta - (l.projected - r.projected)) > .24f ||
                (i == 0 && delta <= .1f) || (i == 1 && std::abs(delta) > .15f) || (i == 2 && delta >= -.1f))
                return "CHECK L/R";
        }
        return "L/R  OK";
    }
    void report(std::ostream& log, bool tracked, bool readRings) const {
        log << "MN1 submitted: layer 0 L " << width[0] << 'x' << height[0] << ", layer 1 R " << width[1]
            << 'x' << height[1] << ", position tracking=" << tracked << '\n';
        for (int i = 0; i < 3; ++i) {
            auto& l = marks[0][i];
            auto& r = marks[1][i];
            log << "  z=" << depths[i] << " mm, projected x (L,R,L-R) mm: " << l.projected << ", "
                << r.projected << ", " << l.projected - r.projected;
            if (readRings) {
                if (l.measured && r.measured)
                    log << "; F1 readback x (L,R,L-R) mm: " << *l.measured << ", " << *r.measured << ", "
                        << *l.measured - *r.measured;
                else
                    log << "; F1 ring readback unavailable";
            }
            log << '\n';
        }
        log.flush();
    }
};

class Stereo {
    std::ostream& log;
    mn1::Target target;
    std::unique_ptr<mn1::Session> session;
    bool loggedPair = false, loggedTracking = false, loggedRings = false;
    Launch options;
    bool configured = false, reconnect = false;
    mn1::Backend active = mn1::Backend::D3D11;
    using Clock = std::chrono::steady_clock;
    XrState state;
    void status(const char* code, const wchar_t* message) {
        if (badge != code)
            log << "Display: " << code << std::endl;
        badge = code;
        if (badge != "MN1 LIVE" && badge != "MN1 TRACKED")
            layers.clear();
        detail = message;
    }
    void fallback(const std::exception& e, Clock::time_point failureStart) {
        log << "PC fallback: " << e.what() << std::endl;
        state.disconnected(failureStart);
        session.reset();
        // Use the exceptions from the bundled Kit instead of matching localized
        // messages or assuming every OpenXR failure means the runtime is absent.
        if (auto* failure = dynamic_cast<const hi::XrFailure*>(&e)) {
            if (failure->code == XR_TIMEOUT_EXPIRED)
                return status("XR ERROR", L"PC表示｜XR 画像の待機時間超過 [R] 再接続");
            if (failure->code == XR_ERROR_RUNTIME_UNAVAILABLE)
                return status("NO RUNTIME", L"PC表示｜Sony OpenXR ランタイムを確認 → R");
            if (failure->code == XR_ERROR_FORM_FACTOR_UNAVAILABLE ||
                failure->code == XR_ERROR_FORM_FACTOR_UNSUPPORTED)
                return status("NO MN1", L"PC表示｜MN1 接続・機種選択を確認 → R");
            if (failure->code == XR_ERROR_EXTENSION_NOT_PRESENT)
                return status("XR ERROR", L"PC表示｜OpenXR の描画方式を確認 [F10]");
        }
        if (dynamic_cast<const hi::mn1::WrongTarget*>(&e))
            return status("NO MN1", L"PC表示｜Sony ランタイム・MN1 選択を確認 → R");
        status("XR ERROR", L"PC表示｜XR エラー [F10] ログ [R] 再接続");
    }

  public:
    const Lean& head = state.head;
    bool stalled() const { return state.stalled(Clock::now()); }
    bool freshTracking() { return state.freshTracking(Clock::now()); }
    std::uint64_t trackingGeneration() const { return state.trackingGeneration(); }
    std::string badge = "PC ONLY", layers;
    std::wstring detail = L"PC表示のみ [R] MN1 に接続";
    explicit Stereo(std::ostream& out, Launch config) : log(out), options(config) {}
    void connect() {
        if (session && session->waitPending()) {
            reconnect = true;
            status("XR WAIT", L"PC表示｜OpenXR 応答後に再接続");
            return;
        }
        reconnect = false;
        state.disconnected(Clock::now());
        session.reset();
        loggedPair = loggedTracking = loggedRings = false;
        try {
            if (!configured) {
                preferSonyRuntime(log, options.system);
                configured = true;
            }
            session = openStereo(log, "Orbit Pop", options.preferred, active);
            state.opened(Clock::now());
            status("XR WAIT", L"PC表示｜OpenXR 開始待ち");
        } catch (const std::exception& e) {
            fallback(e, Clock::now());
        }
    }
    void switchBinding() {
        options.preferred = alternate(session ? active : options.preferred);
        connect();
    }
    std::string binding() const { return session ? backendName(active) : ""; }
    void resetTracking() { state.resetTracking(); }
    void center() {
        state.resetTracking();
        loggedPair = loggedTracking = loggedRings = false;
        if (session)
            session->recenter();
    }
    bool draw(Stage& stage, Avatar& dancer, bool changed) {
        const auto begin = Clock::now();
        try {
            if (reconnect || (changed && (!session || session->routesChanged())))
                connect();
            if (!session)
                return false;
            if (!stage.diagnostic)
                loggedRings = false;
            const bool readRings = stage.diagnostic && !loggedRings;
            ProjectionCheck check;
            // Simulation and vertex updates are complete before frame(). Only
            // the projection matrix and the framebuffer change between eyes.
            XrState::Eye eyes[2]{};
            bool valid[2]{};
            auto result = session->frame([&](const mn1::Eye& eye) {
                auto panel = glm::make_mat4(eye.panelMM.data());
                target.render(eye, [&] {
                    stage.render(dancer, panel, eye.index);
                    if (!loggedPair || !loggedTracking || readRings)
                        check.sample(eye, panel, readRings);
                });
                eyes[eye.index] = eye.viewerMM;
                valid[eye.index] = eye.calibrated && eye.positionTracked;
            });
            bool submitted = result == mn1::Frame::submitted;
            const auto now = Clock::now();
            if (result == mn1::Frame::closed) {
                state.disconnected(begin);
                session.reset();
                status("PC ONLY", L"PC表示｜XR 接続終了 [R] 再接続");
            } else if (!submitted) {
                state.waiting(begin);
                const bool held = result == mn1::Frame::held;
                if (state.timedOut(now) && !session->waitPending())
                    throw std::runtime_error(held ? "OpenXR held stereo output too long"
                                                  : "Timed out waiting for OpenXR READY");
                loggedRings = false;
                if (reconnect)
                    return false;
                if (session->waitPending())
                    status("XR WAIT", L"PC表示｜OpenXR 応答待ち");
                else if (held)
                    status("XR HELD", L"PC表示｜立体描画保留、顔位置・機種を確認");
                else
                    status("XR WAIT", L"PC表示｜OpenXR 開始待ち");
            } else {
                state.submitted(begin, now, valid[0] && valid[1], eyes[0], eyes[1]);
                const bool tracked = state.head.ready;
                if (tracked)
                    status("MN1 TRACKED", L"MN1 立体送信中・位置追跡中");
                else
                    status("MN1 LIVE", L"MN1 立体送信中・位置追跡待ち");
                detail += active == mn1::Backend::D3D11 ? L"｜D3D11" : L"｜OpenGL";
                if (!loggedPair || (tracked && !loggedTracking) || readRings) {
                    check.report(log, tracked, readRings);
                    if (readRings)
                        layers = binding() + "    " + check.layerStatus();
                    loggedPair = true;
                    loggedTracking |= tracked;
                    loggedRings |= readRings;
                }
            }
            return submitted;
        } catch (const std::exception& e) {
            fallback(e, begin);
            return false;
        }
    }
};

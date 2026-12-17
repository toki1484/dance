#pragma once
#include <array>
#include <functional>
#include <iosfwd>
#include <memory>
#include <string>

namespace mn1 {
// The GL texture is borrowed ONLY during this callback. Its name can change
// each frame. No Windows, GL loader, GLM or OpenXR headers in the public ABI.
struct Eye {
    unsigned texture;
    int index;                         // 0 left, 1 right = GL array layer
    int width, height;                 // viewport at (0,0) in this layer
    std::array<float,16> panelMM;      // column-major panel mm -> OpenGL clip
    std::array<float,3> viewerMM;      // this eye in panel mm
    bool calibrated, positionTracked;  // nominal startup projection is possible
};

// Prefer a non-SR monitor for the PC window. Cast the result to HMONITOR.
void* previewMonitor();

enum class Frame { idle, held, submitted, closed };
// The optional D3D11 backend changes the OpenXR binding only. Both paths
// give the application a two-layer GL texture and identical panel matrices.
enum class Backend { OpenGL, D3D11 };

class Session final {
    struct Impl;
    std::unique_ptr<Impl> impl;
public:
    // Windows x64. Keep log and the current WGL context alive until destruction.
    // Use the same render thread throughout. On exception discard the session.
    explicit Session(std::ostream& log, const std::string& appName="MN1 Sample",
                     Backend backend=Backend::OpenGL);
    ~Session();
    Session(const Session&)=delete;
    Session& operator=(const Session&)=delete;

    // Pumps XR events. Render both eyes from ONE snapshot; do not update the
    // scene in draw. Do not change the WGL context or present the XR texture.
    Frame frame(const std::function<void(const Eye&)>& draw);
    // Call between frames after WM_DISPLAYCHANGE. Reopen if routes changed.
    // While a wait is outstanding, continue pumping frame() before reconnecting.
    bool waitPending() const;
    bool routesChanged();
    void recenter();
};
}

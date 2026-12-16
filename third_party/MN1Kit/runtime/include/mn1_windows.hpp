#pragma once
#include "mn1.hpp"
#include <windows.h>
#include <string>
#include <vector>

namespace hi::mn1 {
// A Windows desktop source can feed multiple physical targets in clone mode.
// A GDI name is only a join key within this scan, never a model identifier.
struct ScreenMap {
    static ScreenMap active();
    static Model combine(Model a, Model b);
    void add(const std::wstring& source, Model model);
    Model lookup(const wchar_t* source) const;
    bool sameRoutes(const ScreenMap& other) const;
    Inventory inventory{};
private:
    struct Target {std::wstring source; Model model;};
    std::vector<Target> targets;
};

struct Fit {
    enum State { Missing, Ambiguous, Full, Aperture, Observed, Adjusted, Pending, Failed } state=Missing;
    RECT before{},after{},target{};
    static bool isAperture(const RECT& signal,const RECT& client);
};

class Screens {
    struct Surface {HMONITOR monitor; RECT bounds; Model model;};
    ScreenMap routes;
    std::vector<Surface> surfaces;
    std::vector<HWND> existing;
    HWND preview=nullptr;
    static BOOL CALLBACK enumerate(HMONITOR,HDC,LPRECT,LPARAM);
    static BOOL CALLBACK inspect(HWND,LPARAM);
public:
    Inventory inventory{};
    // Snapshot before opening XR. Exclude all pre-existing windows.
    void scan(HWND previewWindow=nullptr, const ScreenMap& map=ScreenMap::active());
    // Keep the pre-session HWND exclusions. Rebind only for changed SR routes.
    bool refresh(const ScreenMap& map=ScreenMap::active());
    HMONITOR previewMonitor() const;
    Model output() const;
    int scalePercent() const;
    SIZE miniSize() const;
    // Observe the runtime surface by default. Only a manual request may resize it.
    Fit fitOutput(bool namedMini,bool manual=false) const;
};
}

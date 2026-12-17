#pragma once
#include <mn1/session.hpp>
#include <string_view>

// Both backends submit a two-layer swapchain. On some MN1 installations
// OpenGL initializes successfully even when the optical output looks flat.
struct Launch {
    bool pc = false, system = false, diagnostic = false;
    mn1::Backend preferred = mn1::Backend::D3D11;

    void option(std::wstring_view arg) {
        if (arg == L"--pc")
            pc = true;
        else if (arg == L"--system-runtime")
            system = true;
        else if (arg == L"--check-3d")
            diagnostic = true;
        else if (arg == L"--d3d11")
            preferred = mn1::Backend::D3D11;
        else if (arg == L"--opengl")
            preferred = mn1::Backend::OpenGL;
    }
};

inline mn1::Backend alternate(mn1::Backend api) {
    return api == mn1::Backend::D3D11 ? mn1::Backend::OpenGL : mn1::Backend::D3D11;
}

inline const char* backendName(mn1::Backend api) {
    return api == mn1::Backend::D3D11 ? "D3D11" : "OpenGL";
}

#pragma once
#include <d3d11.h>
#include <wrl/client.h>
#define XR_USE_GRAPHICS_API_D3D11
#include "display.hpp"
#include "transfer.hpp"
#include <array>

namespace hi {
// Optional Orbit Pop implementation of the Kit's XrD3D hook.
// The XR runtime owns the images and the Kit owns acquire/wait/release.
class XrD3D final {
    XrGraphicsBindingOpenGLWin32KHR gl;
    XrGraphicsBindingD3D11KHR xr{XR_TYPE_GRAPHICS_BINDING_D3D11_KHR};
    Microsoft::WRL::ComPtr<ID3D11Device> device;
    Microsoft::WRL::ComPtr<ID3D11DeviceContext> commands;
    std::vector<XrSwapchainImageD3D11KHR> surfaces;
    orbit::StereoTransfer staging;
    bool bgra = false;
    bool makeCurrent() const noexcept;

  public:
    XrD3D(XrInstance, XrSystemId, std::ostream&, const XrGraphicsBindingOpenGLWin32KHR&);
    ~XrD3D();
    const void* binding() const { return &xr; }
    static constexpr std::array<int64_t, 4> formats() {
        return {DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, DXGI_FORMAT_B8G8R8A8_UNORM_SRGB,
                DXGI_FORMAT_R8G8B8A8_UNORM, DXGI_FORMAT_B8G8R8A8_UNORM};
    }
    uint32_t init(XrSwapchain, int width, int height, int64_t format);
    unsigned texture() const { return staging.texture(); }
    void submit(uint32_t acquired);
};
}

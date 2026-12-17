#include "xrd3d.hpp"
#include <dxgi1_4.h>
#include <iterator>
#include <sstream>

namespace hi {
namespace {
void requireXR(XrResult result, const char* action) {
    if (XR_FAILED(result)) throw XrFailure(result, action);
}
void requireDX(HRESULT result, const char* action) {
    if (FAILED(result)) {
        std::ostringstream error;
        error << action << " failed (HRESULT 0x" << std::hex << unsigned(result) << ')';
        throw std::runtime_error(error.str());
    }
}
}

XrD3D::XrD3D(XrInstance instance, XrSystemId system, std::ostream& log,
             const XrGraphicsBindingOpenGLWin32KHR& source) : gl(source) {
    if (gl.type != XR_TYPE_GRAPHICS_BINDING_OPENGL_WIN32_KHR || !gl.hDC || !gl.hGLRC)
        throw std::runtime_error("D3D11 transfer requires a valid WGL source");

    PFN_xrVoidFunction address = nullptr;
    requireXR(xrGetInstanceProcAddr(instance, "xrGetD3D11GraphicsRequirementsKHR", &address),
              "Querying D3D11 requirements function");
    if (!address) throw std::runtime_error("Missing D3D11 requirements function");
    auto requirements = reinterpret_cast<PFN_xrGetD3D11GraphicsRequirementsKHR>(address);
    XrGraphicsRequirementsD3D11KHR spec{XR_TYPE_GRAPHICS_REQUIREMENTS_D3D11_KHR};
    requireXR(requirements(instance, system, &spec), "D3D11 runtime requirements");

    // On multi-GPU hosts the WGL adapter and OpenXR adapter can differ.
    // Select the device required by the runtime, never the desktop default.
    Microsoft::WRL::ComPtr<IDXGIFactory4> factory;
    Microsoft::WRL::ComPtr<IDXGIAdapter> adapter;
    requireDX(CreateDXGIFactory1(IID_PPV_ARGS(factory.GetAddressOf())), "DXGI factory");
    requireDX(factory->EnumAdapterByLuid(spec.adapterLuid, IID_PPV_ARGS(adapter.GetAddressOf())),
              "OpenXR adapter lookup");
    constexpr D3D_FEATURE_LEVEL supported[] = {
        D3D_FEATURE_LEVEL_12_1, D3D_FEATURE_LEVEL_12_0, D3D_FEATURE_LEVEL_11_1,
        D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_1, D3D_FEATURE_LEVEL_10_0};
    D3D_FEATURE_LEVEL chosen{};
    requireDX(D3D11CreateDevice(adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr,
                                D3D11_CREATE_DEVICE_BGRA_SUPPORT, supported, UINT(std::size(supported)),
                                D3D11_SDK_VERSION, device.GetAddressOf(), &chosen, commands.GetAddressOf()),
              "Creating device on OpenXR adapter");
    if (chosen < spec.minFeatureLevel)
        throw std::runtime_error("D3D feature level below the OpenXR minimum");
    xr.device = device.Get();
    log << "D3D11 adapter " << spec.adapterLuid.HighPart << ':' << spec.adapterLuid.LowPart
        << " feature level " << unsigned(chosen) << std::endl;
}

bool XrD3D::makeCurrent() const noexcept {
    return (wglGetCurrentContext() == gl.hGLRC && wglGetCurrentDC() == gl.hDC)
           || wglMakeCurrent(gl.hDC, gl.hGLRC);
}

XrD3D::~XrD3D() {
    if (staging.texture() && makeCurrent()) staging.destroy();
}

uint32_t XrD3D::init(XrSwapchain chain, int width, int height, int64_t format) {
    uint32_t count = 0;
    requireXR(xrEnumerateSwapchainImages(chain, 0, &count, nullptr), "D3D11 surface count");
    if (!count) throw std::runtime_error("No D3D11 surfaces");
    surfaces.resize(count, {XR_TYPE_SWAPCHAIN_IMAGE_D3D11_KHR});
    auto base = reinterpret_cast<XrSwapchainImageBaseHeader*>(surfaces.data());
    requireXR(xrEnumerateSwapchainImages(chain, count, &count, base), "D3D11 surface list");
    if (count != surfaces.size()) throw std::runtime_error("Inconsistent D3D11 surface count");
    bgra = format == DXGI_FORMAT_B8G8R8A8_UNORM || format == DXGI_FORMAT_B8G8R8A8_UNORM_SRGB;
    const auto typeless = bgra ? DXGI_FORMAT_B8G8R8A8_TYPELESS : DXGI_FORMAT_R8G8B8A8_TYPELESS;
    for (const auto& surface : surfaces) {
        if (!surface.texture) throw std::runtime_error("Null OpenXR D3D11 surface");
        D3D11_TEXTURE2D_DESC desc{};
        surface.texture->GetDesc(&desc);
        if (desc.Width != UINT(width) || desc.Height != UINT(height) || desc.ArraySize != 2 ||
            desc.MipLevels != 1 || desc.SampleDesc.Count != 1 || desc.Usage != D3D11_USAGE_DEFAULT ||
            (desc.Format != typeless && desc.Format != format))
            throw std::runtime_error("Incompatible D3D11 stereo surface");
    }
    if (!makeCurrent()) throw std::runtime_error("WGL unavailable for D3D11 staging");
    staging.allocate(width, height);
    return count;
}

void XrD3D::submit(uint32_t acquired) {
    auto* target = surfaces.at(acquired).texture;
    if (!makeCurrent()) throw std::runtime_error("WGL unavailable for stereo transfer");
    // Read both eyes before touching the acquired image. An error leaves
    // release + zero-layer frame termination to Display::step.
    staging.read(bgra);
    for (UINT eye = 0; eye < 2; ++eye) {
        const UINT subresource = D3D11CalcSubresource(0, eye, 1);
        commands->UpdateSubresource(target, subresource, nullptr, staging.data(eye), staging.rowBytes(), 0);
    }
    commands->Flush();
    requireDX(device->GetDeviceRemovedReason(), "D3D11 stereo transfer");
}
}

#include "xr/launch.hpp"
#include <cassert>

int main() {
    using mn1::Backend;
    Launch normal;
    assert(normal.preferred == Backend::D3D11 && !normal.diagnostic && !normal.pc);
    Launch array;
    array.option(L"--check-3d");
    array.option(L"--d3d11");
    assert(array.diagnostic && array.preferred == normal.preferred);
    Launch comparison;
    comparison.option(L"--check-3d");
    comparison.option(L"--opengl");
    assert(comparison.preferred == Backend::OpenGL && comparison.diagnostic);
    assert(alternate(comparison.preferred) == normal.preferred);
    assert(alternate(normal.preferred) == comparison.preferred);
    comparison.option(L"--d3d11");
    assert(comparison.preferred == Backend::D3D11);
    normal.option(L"--system-runtime");
    normal.option(L"--pc");
    assert(normal.system && normal.pc && normal.preferred == Backend::D3D11);
}

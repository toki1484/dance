# Third-party components

In an exported copy, the following paths are relative to `runtime/`. In Hiyori, they are relative to the repository root. Keep the corresponding notices with redistributed components.

| Component | Location | License |
|---|---|---|
| [OpenXR headers and Win64 loader 1.1.46](https://github.com/KhronosGroup/OpenXR-SDK-Source/releases/tag/release-1.1.46), The Khronos Group Inc. | `vendor/openxr` | `licenses/OpenXR-Apache2.txt` |
| [GLM 1.0.1](https://github.com/g-truc/glm/releases/tag/1.0.1) | `vendor/glm` | `licenses/glm-COPYING.txt` |
| [glad 2.0.8](https://github.com/Dav1dde/glad), OpenGL core 3.3 loader for the sample | `vendor/glad` | `licenses/glad.txt` |
| MinGW-w64 and GCC runtime for the prebuilt Windows sample | `bin/MN1Check.exe` in a binary bundle | `licenses/mingw.txt`, [GCC Runtime Library Exception](https://www.gnu.org/licenses/gcc-exception-3.1.html) |

The OpenXR loader DLL comes from `openxr_loader_windows-1.1.46.zip` (x64). SHA-256 `a231a20944153cfda9551af135a3e58519f77007f28afc76d3c5d23763be8bde`. The Sony runtime is installed separately. This kit is an independent implementation for use with ELF-MN1.

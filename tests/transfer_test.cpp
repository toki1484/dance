// Linux EGL regression test for the actual GL-to-CPU stage. No DX device needed.
#include "xr/transfer.hpp"
#include <EGL/egl.h>
#include <array>
#include <iostream>

namespace {
void check(bool ok, const char* reason) {
    if (!ok) throw std::runtime_error(reason);
}

GLint state(GLenum key) {
    GLint result;
    glGetIntegerv(key, &result);
    return result;
}

void exercise() {
    constexpr int w = 7, h = 5; // intentionally odd row size at pack alignment 8
    GLuint fbo[2], buffer, texture, rb;
    glGenFramebuffers(2, fbo);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, fbo[0]);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, fbo[1]);
    glGenRenderbuffers(1, &rb);
    glBindRenderbuffer(GL_RENDERBUFFER, rb);
    glGenTextures(1, &texture);
    glBindTexture(GL_TEXTURE_2D_ARRAY, texture);
    glGenBuffers(1, &buffer);
    glBindBuffer(GL_PIXEL_PACK_BUFFER, buffer);
    glBindBuffer(GL_PIXEL_UNPACK_BUFFER, buffer);
    glPixelStorei(GL_PACK_ALIGNMENT, 8);
    glPixelStorei(GL_PACK_SKIP_ROWS, 3);
    glPixelStorei(GL_PACK_SKIP_PIXELS, 2);
    glPixelStorei(GL_PACK_ROW_LENGTH, 17);
    glEnable(GL_SCISSOR_TEST);
    glScissor(0, 0, 0, 0);
    glEnable(GL_FRAMEBUFFER_SRGB);
    auto verify = [&] {
        check(state(GL_READ_FRAMEBUFFER_BINDING) == GLint(fbo[0]) &&
              state(GL_DRAW_FRAMEBUFFER_BINDING) == GLint(fbo[1]) &&
              state(GL_RENDERBUFFER_BINDING) == GLint(rb) &&
              state(GL_TEXTURE_BINDING_2D_ARRAY) == GLint(texture), "Changed GL targets");
        check(state(GL_PIXEL_PACK_BUFFER_BINDING) == GLint(buffer) &&
              state(GL_PIXEL_UNPACK_BUFFER_BINDING) == GLint(buffer) &&
              state(GL_PACK_ALIGNMENT) == 8 && state(GL_PACK_ROW_LENGTH) == 17 &&
              state(GL_PACK_SKIP_ROWS) == 3 && state(GL_PACK_SKIP_PIXELS) == 2, "Changed GL packing");
        check(glIsEnabled(GL_SCISSOR_TEST) && glIsEnabled(GL_FRAMEBUFFER_SRGB), "Changed GL pipeline");
        check(glGetError() == GL_NO_ERROR, "GL error");
    };

    orbit::StereoTransfer transfer;
    transfer.allocate(w, h);
    verify();
    check(transfer.rowBytes() == w * 4, "Unexpected transfer pitch");
    for (bool bgra : {false, true}) {
        // Distinct eyes, rows, columns and channels also catch stale data.
        std::array<std::uint8_t, 2 * w * h * 4> rgba{};
        for (size_t i = 0; i < rgba.size(); i++)
            rgba[i] = std::uint8_t(i * 31 + (bgra ? 61 : 3));
        glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
        glBindTexture(GL_TEXTURE_2D_ARRAY, transfer.texture());
        glTexSubImage3D(GL_TEXTURE_2D_ARRAY, 0, 0, 0, 0, w, h, 2, GL_RGBA, GL_UNSIGNED_BYTE, rgba.data());
        glBindTexture(GL_TEXTURE_2D_ARRAY, texture);
        glBindBuffer(GL_PIXEL_UNPACK_BUFFER, buffer);
        transfer.read(bgra);
        verify();
        for (int eye = 0; eye < 2; ++eye) {
            auto out = static_cast<const std::uint8_t*>(transfer.data(eye));
            for (int y = 0; y < h; ++y)
                for (int x = 0; x < w; ++x)
                    for (int c = 0; c < 4; ++c) {
                        int src = ((eye * h + h - 1 - y) * w + x) * 4;
                        int channel = bgra && c != 3 ? 2 - c : c;
                        check(out[(y * w + x) * 4 + c] == rgba[src + channel], "Incorrect eye, row or color");
                    }
        }
    }
    transfer.destroy();
    verify();
    glDeleteBuffers(1, &buffer);
    glDeleteTextures(1, &texture);
    glDeleteRenderbuffers(1, &rb);
    glDeleteFramebuffers(2, fbo);
}
}

int main() {
    auto display = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    check(eglInitialize(display, nullptr, nullptr) && eglBindAPI(EGL_OPENGL_API), "EGL initialization");
    EGLConfig config;
    EGLint count;
    const EGLint attrs[] = {EGL_SURFACE_TYPE, EGL_PBUFFER_BIT, EGL_RENDERABLE_TYPE, EGL_OPENGL_BIT, EGL_NONE};
    check(eglChooseConfig(display, attrs, &config, 1, &count) && count == 1, "No GL pbuffer configuration");
    const EGLint size[] = {EGL_WIDTH, 8, EGL_HEIGHT, 8, EGL_NONE};
    auto surface = eglCreatePbufferSurface(display, config, size);
    auto context = eglCreateContext(display, config, EGL_NO_CONTEXT, nullptr);
    check(eglMakeCurrent(display, surface, surface, context) && gladLoadGL(eglGetProcAddress), "GL context");
    exercise();
    eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
    eglDestroyContext(display, context);
    eglDestroySurface(display, surface);
    eglTerminate(display);
    std::cout << "Stereo readback passed for both layers, flipped rows, RGBA/BGRA and saved GL state.\n";
}

#pragma once
// Orbit Pop's GL readback path. Used with the D3D11 OpenXR binding only.
#include <glad/gl.h>
#include <algorithm>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <vector>

namespace orbit {
class StereoTransfer final {
    GLuint slices = 0, scratch = 0;
    GLuint fbo[2]{}; // source slice, vertically flipped image
    int w = 0, h = 0;
    std::vector<std::uint8_t> pixels;

    static GLint get(GLenum key) {
        GLint result;
        glGetIntegerv(key, &result);
        return result;
    }
    static void check(const char* where) {
        GLenum error = glGetError();
        if (error != GL_NO_ERROR)
            throw std::runtime_error(std::string(where) + ": GL error " + std::to_string(error));
    }
    static void complete(GLenum target) {
        if (glCheckFramebufferStatus(target) != GL_FRAMEBUFFER_COMPLETE)
            throw std::runtime_error("Incomplete GL transfer framebuffer");
    }

    struct Bindings {
        GLint read = get(GL_READ_FRAMEBUFFER_BINDING), draw = get(GL_DRAW_FRAMEBUFFER_BINDING);
        GLint renderbuffer = get(GL_RENDERBUFFER_BINDING), array = get(GL_TEXTURE_BINDING_2D_ARRAY);
        GLint pack = get(GL_PIXEL_PACK_BUFFER_BINDING), unpack = get(GL_PIXEL_UNPACK_BUFFER_BINDING);
        GLint align = get(GL_PACK_ALIGNMENT), row = get(GL_PACK_ROW_LENGTH);
        GLint skipX = get(GL_PACK_SKIP_PIXELS), skipY = get(GL_PACK_SKIP_ROWS);
        GLboolean srgb = glIsEnabled(GL_FRAMEBUFFER_SRGB), scissor = glIsEnabled(GL_SCISSOR_TEST);
        ~Bindings() {
            glBindFramebuffer(GL_READ_FRAMEBUFFER, read);
            glBindFramebuffer(GL_DRAW_FRAMEBUFFER, draw);
            glBindRenderbuffer(GL_RENDERBUFFER, renderbuffer);
            glBindTexture(GL_TEXTURE_2D_ARRAY, array);
            glBindBuffer(GL_PIXEL_PACK_BUFFER, pack);
            glBindBuffer(GL_PIXEL_UNPACK_BUFFER, unpack);
            glPixelStorei(GL_PACK_ALIGNMENT, align);
            glPixelStorei(GL_PACK_ROW_LENGTH, row);
            glPixelStorei(GL_PACK_SKIP_PIXELS, skipX);
            glPixelStorei(GL_PACK_SKIP_ROWS, skipY);
            if (srgb) glEnable(GL_FRAMEBUFFER_SRGB);
            if (scissor) glEnable(GL_SCISSOR_TEST);
        }
    };

  public:
    StereoTransfer() = default;
    StereoTransfer(const StereoTransfer&) = delete;
    StereoTransfer& operator=(const StereoTransfer&) = delete;

    // The owner must call destroy() with the original GL context current.
    void destroy() noexcept {
        if (fbo[0]) glDeleteFramebuffers(2, fbo);
        if (scratch) glDeleteRenderbuffers(1, &scratch);
        if (slices) glDeleteTextures(1, &slices);
        fbo[0] = fbo[1] = scratch = slices = 0;
    }
    GLuint texture() const { return slices; }
    unsigned rowBytes() const { return unsigned(w) * 4; }
    const void* data(unsigned eye) const { return pixels.data() + size_t(eye) * h * rowBytes(); }

    void allocate(int width, int height) {
        if (!GLAD_GL_VERSION_3_3) throw std::runtime_error("D3D11 transfer requires initialized GL 3.3");
        check("Before GL transfer allocation");
        const int limit = std::min(get(GL_MAX_TEXTURE_SIZE), get(GL_MAX_RENDERBUFFER_SIZE));
        if (slices || width <= 0 || height <= 0 || width > limit || height > limit)
            throw std::runtime_error("Unsupported GL transfer dimensions");
        Bindings restore;
        w = width;
        h = height;
        pixels.resize(size_t(h) * rowBytes() * 2);
        glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
        glGenTextures(1, &slices);
        glBindTexture(GL_TEXTURE_2D_ARRAY, slices);
        glTexImage3D(GL_TEXTURE_2D_ARRAY, 0, GL_RGBA8, w, h, 2, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glGenRenderbuffers(1, &scratch);
        glBindRenderbuffer(GL_RENDERBUFFER, scratch);
        glRenderbufferStorage(GL_RENDERBUFFER, GL_RGBA8, w, h);
        glGenFramebuffers(2, fbo);
        glBindFramebuffer(GL_FRAMEBUFFER, fbo[1]);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, scratch);
        check("Allocating GL transfer storage");
        complete(GL_FRAMEBUFFER);
    }

    void read(bool bgra) {
        check("Before stereo readback");
        Bindings restore;
        // Shaders already output display-encoded bytes. The blit only changes
        // row order, with a single scratch surface shared between the eyes.
        glDisable(GL_FRAMEBUFFER_SRGB);
        glDisable(GL_SCISSOR_TEST);
        glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
        glPixelStorei(GL_PACK_ALIGNMENT, 1);
        glPixelStorei(GL_PACK_ROW_LENGTH, 0);
        glPixelStorei(GL_PACK_SKIP_PIXELS, 0);
        glPixelStorei(GL_PACK_SKIP_ROWS, 0);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, fbo[1]);
        for (int eye = 0; eye < 2; ++eye) {
            glBindFramebuffer(GL_READ_FRAMEBUFFER, fbo[0]);
            glFramebufferTextureLayer(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, slices, 0, eye);
            complete(GL_READ_FRAMEBUFFER);
            glBlitFramebuffer(0, 0, w, h, 0, h, w, 0, GL_COLOR_BUFFER_BIT, GL_NEAREST);
            glBindFramebuffer(GL_READ_FRAMEBUFFER, fbo[1]);
            glReadPixels(0, 0, w, h, bgra ? GL_BGRA : GL_RGBA, GL_UNSIGNED_BYTE,
                         pixels.data() + size_t(eye) * h * rowBytes());
            check("Reading GL eye layer");
        }
    }
};
}

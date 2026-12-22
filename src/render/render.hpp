#pragma once
#if !defined(ORBIT_GLES)
#include <glad/gl.h>
#elif defined(__APPLE__)
#include <OpenGLES/ES3/gl.h>
#else
#include <GLES3/gl3.h>
#endif
#include <glm/glm.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>
#include <stb_image.h>
#include <algorithm>
#include <memory>
#include <stdexcept>
#include "game/game.hpp"
#include "lettering.hpp"
#include <string_view>
using namespace glm;
using Color = unsigned;
constexpr Color white = 0xfffcff, dark = 0x52356e, pink = 0xff528f, mint = 0x45e6d1, gold = 0xffda62;
inline vec4 rgba(Color c, float a = 1) {
    return vec4(vec3(c >> 16, (c >> 8) & 255, c & 255) / 255.f, a);
}
inline mat4 shift(vec3 v) {
    return translate(mat4(1), v);
}
inline mat4 rot(float a, vec3 axis) {
    return rotate(mat4(1), a, axis);
}
const vec3 X(1, 0, 0), Y(0, 1, 0), Z(0, 0, 1);
struct Vertex {
    vec3 p, n;
    vec2 uv;
    vec4 color;
};
enum class Surface { Default, Face, Skin, Hair, Metal };
// The runtime shares this GL context. Do not attribute an earlier frame's
// errors to the asset being loaded, or loop forever on a lost context.
inline void beginAssetUpload() {
    for (int i = 0; i < 16; ++i)
        if (glGetError() == GL_NO_ERROR)
            return;
    throw std::runtime_error("OpenGL context unavailable for asset upload");
}
struct Batch {
    Surface surface = Surface::Default;
    GLuint texture = 0;
    std::vector<Vertex> vertices;
    std::vector<unsigned> indices;
    void upload(const unsigned char* data, int size, bool font = false) {
        beginAssetUpload();
        int w, h, channels;
        GLint limit = 0, previous = 0;
        glGetIntegerv(GL_MAX_TEXTURE_SIZE, &limit);
        if (!stbi_info_from_memory(data, size, &w, &h, &channels) || w > limit || h > limit)
            throw std::runtime_error("Invalid image or texture larger than the GPU supports");
        std::unique_ptr<stbi_uc, decltype(&stbi_image_free)> pixels(
            stbi_load_from_memory(data, size, &w, &h, nullptr, 4), stbi_image_free);
        if (!pixels)
            throw std::runtime_error("Invalid image");
        if (font)
            for (int i = 0; i < w * h; i++) {
                auto p = pixels.get() + i * 4;
                p[3] = p[0];
                p[0] = p[1] = p[2] = 255;
            }
        glGetIntegerv(GL_TEXTURE_BINDING_2D, &previous);
        GLuint candidate = 0;
        glGenTextures(1, &candidate);
        if (!candidate)
            throw std::runtime_error("GPU texture allocation failed");
        glBindTexture(GL_TEXTURE_2D, candidate);
        GLint mip = 0;
        for (int extent = std::max(w, h); extent > 1; extent /= 2)
            ++mip;
#ifdef ORBIT_GLES
        // GLES 3.0 has no glGetTexLevelParameteriv. Allocate and verify
        // the entire immutable chain, then populate its first level.
        glTexStorage2D(GL_TEXTURE_2D, mip + 1, GL_RGBA8, w, h);
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, pixels.get());
#else
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels.get());
#endif
        glGenerateMipmap(GL_TEXTURE_2D);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
#ifdef ORBIT_GLES
        GLint levels = 0;
        glGetTexParameteriv(GL_TEXTURE_2D, GL_TEXTURE_IMMUTABLE_LEVELS, &levels);
        const bool allocated = levels == mip + 1;
#else
        GLint base = 0, last = 0;
        glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_WIDTH, &base);
        glGetTexLevelParameteriv(GL_TEXTURE_2D, mip, GL_TEXTURE_WIDTH, &last);
        const bool allocated = base == w && last == 1;
#endif
        glBindTexture(GL_TEXTURE_2D, previous);
        if (glGetError() != GL_NO_ERROR || !allocated) {
            glDeleteTextures(1, &candidate);
            throw std::runtime_error("GPU texture or mipmap upload failed");
        }
        texture = candidate;
    }
    void fade(vec3 a, vec3 b, vec3 c, vec3 d, vec4 start, vec4 end) {
        for (auto v : {Vertex{a, {}, {}, start}, Vertex{b, {}, {}, start}, Vertex{c, {}, {}, end},
                       Vertex{c, {}, {}, end}, Vertex{d, {}, {}, end}, Vertex{a, {}, {}, start}})
            vertices.push_back(v);
    }
    void line(vec3 a, vec3 b, float width, vec4 color) {
        vec3 edge(a.y - b.y, b.x - a.x, 0);
        if (dot(edge, edge) < .000001f)
            return;
        edge = normalize(edge) * (.5f * width);
        quad(a + edge, a - edge, b - edge, b + edge, color);
    }
    // An elliptical falloff in panel space with a soft centre. Use additive blending for bloom.
    void halo(vec3 p, float w, float h, Color hue, float opacity) {
        auto x = X * w, y = Y * h;
        for (auto q : {vec2(-1, -1), vec2(1, -1), vec2(1, 1), vec2(1, 1), vec2(-1, 1), vec2(-1, -1)})
            vertices.push_back({p + q.x * x + q.y * y, {}, q + vec2(4), rgba(hue, opacity)});
    }
    void tri(vec3 a, vec3 b, vec3 c, vec4 color) {
        for (auto p : {a, b, c})
            vertices.push_back({p, {}, {}, color});
    }
    void quad(vec3 a, vec3 b, vec3 c, vec3 d, vec4 color) {
        tri(a, b, c, color);
        tri(c, d, a, color);
    }
    void box(vec3 p, float w, float h, vec4 c) {
        auto x = X * w * .5f, y = Y * h * .5f;
        quad(p - x - y, p + x - y, p + x + y, p - x + y, c);
    }
    void ring(vec3 p, float r, float width, vec4 c, int count = 48, float angle = 0, float tilt = 1) {
        auto at = [&](int i, float radius) {
            float t = angle + circleRad * i / count;
            return p + vec3(cosf(t), sinf(t) * tilt, 0) * radius;
        };
        for (int i = 0; i < count; i++)
            quad(at(i, r), at(i + 1, r), at(i + 1, r - width), at(i, r - width), c);
    }
    void pill(vec3 p, float w, float h, vec4 fill, float r = 99.f) {
        if (w <= 0 || h <= 0)
            return;
        r = std::min({r, w * .5f, h * .5f});
        auto at = [&](int i) {
            float a = (i / 9 + (i % 9) / 8.f) * circleRad * .25f;
            float x = (i / 9 == 1 || i / 9 == 2 ? -1 : 1) * (w * .5f - r);
            float y = (i / 9 < 2 ? 1 : -1) * (h * .5f - r);
            return p + vec3(x + r * cosf(a), y + r * sinf(a), 0);
        };
        for (int i = 0; i < 36; i++)
            tri(p, at(i), at((i + 1) % 36), fill);
    }
    void heart(vec3 p, float size, Color c, float angle = 0) {
        auto at = [&](int i) {
            float a = i * circleRad / 36;
            float x = sinf(a) * sinf(a) * sinf(a);
            float y = (13 * cosf(a) - 5 * cosf(2 * a) - 2 * cosf(3 * a) - cosf(4 * a) + 2) / 16;
            return p + size * vec3(x * cosf(angle) - y * sinf(angle), x * sinf(angle) + y * cosf(angle), 0);
        };
        for (int j = 0; j < 36; j++)
            tri(p, at(j), at(j + 1), rgba(c));
    }
    void glyph(int code, vec3 p, float h, Color color, float slant = 0, float angle = 0) {
        vec2 uv(code % 16, code / 16);
        for (auto q : {vec2(0, 0), vec2(1, 0), vec2(1, 1), vec2(1, 1), vec2(0, 1), vec2(0, 0)}) {
            float x = (q.x - .5f + (.5f - q.y) * slant) * h * 1.78f;
            float y = (.5f - q.y) * h * 1.78f;
            auto pos = p + vec3(x * cosf(angle) - y * sinf(angle), x * sinf(angle) + y * cosf(angle), 0);
            vertices.push_back({pos, {}, (uv + q) / vec2(16, 32), rgba(color)});
        }
    }
    void label(const std::string& str, float x, float y, float h, Color color = white, float z = 0,
               float slant = 0) {
        auto width = [&](int c) { return (advances[c] + 1) * h / 36; };
        for (unsigned char c : str)
            x -= width(c) / 2;
        for (unsigned char c : str) {
            glyph(c, {x + width(c) / 2, y, z}, h, color, slant);
            x += width(c);
        }
    }
    void jp(std::u32string_view str, float x, float y, float h, Color c, float z = 0) {
        auto step = h * 1.14f;
        x -= step * (int(str.size()) - 1) / 2;
        for (auto code : str) {
            auto i = std::u32string_view(kana).find(code);
            glyph(code < 128 ? int(code) : i == str.npos ? '?' : 128 + int(i), {x, y, z}, h, c);
            x += step;
        }
    }
};
struct Renderer {
    GLuint program = glCreateProgram(), vao, vbo;
    void shader(GLenum kind, const char* code) {
        auto s = glCreateShader(kind);
#ifdef ORBIT_GLES
        const char* header = "#version 300 es\nprecision highp float;\nprecision highp int;\n";
#else
        const char* header = "#version 330 core\n";
#endif
        const char* source[] = {header, code};
        glShaderSource(s, 2, source, nullptr);
        glCompileShader(s);
        GLint ok;
        glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
        if (!ok) {
            char msg[2048];
            glGetShaderInfoLog(s, sizeof msg, nullptr, msg);
            glDeleteShader(s);
            throw std::runtime_error(msg);
        }
        glAttachShader(program, s);
        glDeleteShader(s);
    }
    Renderer() {
        shader(GL_VERTEX_SHADER, R"(
layout(location=0) in vec3 p;
layout(location=1) in vec3 n;
layout(location=2) in vec2 tex;
layout(location=3) in vec4 col;
uniform mat4 panel;
uniform vec3 offsetMM;
uniform bool singer;
uniform float frontLimit;
uniform bool ink;
out vec2 uv;
out vec4 color;
out vec3 normal;
#ifdef GL_ES
out vec2 margins;
#endif
void main(){
 vec3 world=p+offsetMM;
 vec3 pos=world;
 if(ink && length(n)>.01)pos+=vec3(normalize(n).xy*.145,-.57);
 gl_Position=panel*vec4(pos,1);
 // Use millimetres about the panel for the artist-only depth test. This
 // preserves projection X, Y and W while resolving very close costume layers.
 if(singer && panel[2][3]<-.5) gl_Position.z=-pos.z;
 vec2 clip=vec2(frontLimit,.46631*(world.y+68.04))-world.z;
#ifdef GL_ES
 margins=clip;
#else
 gl_ClipDistance[0]=clip.x;
 gl_ClipDistance[1]=clip.y;
#endif
 normal=n;uv=tex;color=col;
})");
        shader(GL_FRAGMENT_SHADER, R"(
in vec2 uv;
in vec4 color;
in vec3 normal;
uniform sampler2D imageTex;
uniform bool textured;
uniform int surface;
uniform bool emissive;
uniform bool ink;
out vec4 frag;
#ifdef GL_ES
in vec2 margins;
#endif
void main(){
#ifdef GL_ES
 // No user clipping planes on ES 3.0. Test the same distances per fragment.
 if(min(margins.x,margins.y)<0.)discard;
#endif
 frag=color;
 if(textured)frag*=texture(imageTex,uv);
 else if(uv.x>2.5){
   vec2 xy=uv-vec2(4);
   float rr=dot(xy,xy);
   frag.a*=max(0.,exp2(-5.8*rr)-.018);
 }
 if(frag.a<.002)discard;
 if(emissive){ frag.rgb *= frag.a; return; }
 if(ink){
   frag=vec4(mix(vec3(.26,.11,.32),color.rgb,.24),1.);
   return;
 }
 if(length(normal)>.01){
   vec3 n=normalize(normal);
   float diff=dot(n,normalize(vec3(-.45,.68,.63)));
   float rim=pow(max(0.,1.-abs(n.z)),3.);
   if(surface==1 || surface==2){
     // Keep painted lashes and irises dark, and skin warm in shadow.
     float light=smoothstep(-.45,.28,diff);
     vec3 tint=surface==1 ? vec3(.99,.88,.90) : vec3(.95,.71,.76);
     frag.rgb*=mix(tint,vec3(1.02,1.,1.),light);
     frag.rgb+=rim*vec3(.08,.04,.06);
   }else if(surface==3){
     float gloss=smoothstep(.85,.99,dot(n,normalize(vec3(-.20,.49,.85))));
     frag.rgb*=mix(vec3(.68,.57,.79),vec3(1.06,1.02,1.),smoothstep(-.2,.18,diff));
     frag.rgb+=vec3(.22,.18,.12)*gloss+rim*vec3(.22,.25,.28);
   }else{
     frag.rgb*=mix(vec3(.78,.69,.86),vec3(1.04,1.01,1.),smoothstep(-.42,.56,diff));
     frag.rgb+=rim*vec3(.29,.24,.27)+.07*smoothstep(.86,.97,diff);
     if(surface==4)frag.rgb+=vec3(.65,.56,.46)*pow(max(diff,0.),12.);
   }
 }
})");
        glLinkProgram(program);
        GLint ok;
        glGetProgramiv(program, GL_LINK_STATUS, &ok);
        if (!ok)
            throw std::runtime_error("Shader link failed");
        glGenVertexArrays(1, &vao);
        glGenBuffers(1, &vbo);
        glBindVertexArray(vao);
        glBindBuffer(GL_ARRAY_BUFFER, vbo);
        vertexLayout();
    }
    static void vertexLayout() {
        int i = 0;
        auto attr = [&](int size, size_t offset) {
            glEnableVertexAttribArray(i);
            glVertexAttribPointer(i++, size, GL_FLOAT, GL_FALSE, sizeof(Vertex), (void*)offset);
        };
        attr(3, offsetof(Vertex, p));
        attr(3, offsetof(Vertex, n));
        attr(2, offsetof(Vertex, uv));
        attr(4, offsetof(Vertex, color));
    }
    void offset(vec3 delta, bool singer = false) {
        glUniform1i(glGetUniformLocation(program, "singer"), singer);
        glUniform3fv(glGetUniformLocation(program, "offsetMM"), 1, value_ptr(delta));
    }
    void projection(const mat4& matrix) {
        glUniformMatrix4fv(glGetUniformLocation(program, "panel"), 1, GL_FALSE, value_ptr(matrix));
    }
    void begin(mat4 panel, float frontLimit) {
        glUseProgram(program);
        offset(vec3(0));
        glBindVertexArray(vao);
        glBindBuffer(GL_ARRAY_BUFFER, vbo);
        glUniformMatrix4fv(glGetUniformLocation(program, "panel"), 1, GL_FALSE, value_ptr(panel));
        glUniform1f(glGetUniformLocation(program, "frontLimit"), frontLimit);
        // A runtime may bind its own pipeline while it processes the last frame.
        glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
        glDisable(GL_CULL_FACE);
        glDisable(GL_SCISSOR_TEST);
        glDepthFunc(GL_LESS);
#ifdef ORBIT_GLES
        glClearDepthf(1);
#else
        glDisable(GL_FRAMEBUFFER_SRGB);
        glClearDepth(1);
        glEnable(GL_CLIP_DISTANCE0);
        glEnable(GL_CLIP_DISTANCE1);
#endif
        glBlendEquation(GL_FUNC_ADD);
        glEnable(GL_BLEND);
        glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ZERO, GL_ONE);
        glDisable(GL_DEPTH_TEST);
        glDepthMask(GL_TRUE);
        glClearColor(.013f, .018f, .06f, 1);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    }
    void material(const Batch& b, bool emissive) {
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, b.texture);
        glUniform1i(glGetUniformLocation(program, "textured"), b.texture != 0);
        glUniform1i(glGetUniformLocation(program, "surface"), int(b.surface));
        glUniform1i(glGetUniformLocation(program, "emissive"), emissive);
    }
    void draw(const Batch& b, bool emissive = false) {
        if (b.vertices.empty())
            return;
        material(b, emissive);
        glBufferData(GL_ARRAY_BUFFER, b.vertices.size() * sizeof(Vertex), b.vertices.data(), GL_STREAM_DRAW);
        glDrawArrays(GL_TRIANGLES, 0, b.vertices.size());
    }
    void drawMesh(const Batch& b, size_t index, bool outline) {
        material(b, false);
        auto draw = [&] {
            auto offset = reinterpret_cast<const void*>(index * sizeof(unsigned));
            glDrawElements(GL_TRIANGLES, GLsizei(b.indices.size()), GL_UNSIGNED_INT, offset);
        };
        if (outline) {
            glUniform1i(glGetUniformLocation(program, "ink"), 1);
            draw();
            glUniform1i(glGetUniformLocation(program, "ink"), 0);
        }
        draw();
    }
};

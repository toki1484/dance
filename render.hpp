#pragma once
#include <glad/gl.h>
#include <glm/glm.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>
#include <stb_image.h>
#include <stdexcept>
#include "game.hpp"
using namespace glm;
using Color = unsigned;
constexpr Color white = 0xfffaff, dark = 0x211644, pink = 0xff438d, mint = 0x48ffe3, gold = 0xffde56;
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
struct Batch {
    GLuint texture = 0;
    std::vector<Vertex> vertices;
    std::vector<unsigned> indices;
    void upload(const unsigned char* data, int size, bool font = false) {
        int w, h;
        auto pixels = stbi_load_from_memory(data, size, &w, &h, nullptr, 4);
        if (!pixels)
            throw std::runtime_error("Invalid image");
        if (font)
            for (int i = 0; i < w * h; i++) {
                auto p = pixels + i * 4;
                p[3] = p[0];
                p[0] = p[1] = p[2] = 255;
            }
        glGenTextures(1, &texture);
        glBindTexture(GL_TEXTURE_2D, texture);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels);
        glGenerateMipmap(GL_TEXTURE_2D);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
        stbi_image_free(pixels);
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
    void label(std::string str, float x, float y, float h, Color color = white, float z = 0,
               float slant = 0) {
        float step = h * .84f;
        x -= step * (int(str.size()) - 1) / 2;
        for (unsigned char ch : str) {
            vec2 uv(ch % 16, ch / 16);
            for (auto q : {vec2(0, 0), vec2(1, 0), vec2(1, 1), vec2(1, 1), vec2(0, 1), vec2(0, 0)})
                vertices.push_back(
                    {{x + (q.x - .5f + (.5f - q.y) * slant) * h * 1.62f, y + (.5f - q.y) * h * 1.74f, z},
                     {},
                     (uv + q) / vec2(16, 8),
                     rgba(color)});
            x += step;
        }
    }
};
struct Renderer {
    GLuint program = glCreateProgram(), vao, vbo, ibo;
    void shader(GLenum kind, const char* code) {
        auto s = glCreateShader(kind);
        glShaderSource(s, 1, &code, nullptr);
        glCompileShader(s);
        GLint ok;
        glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
        if (!ok) {
            char msg[2048];
            glGetShaderInfoLog(s, sizeof msg, nullptr, msg);
            throw std::runtime_error(msg);
        }
        glAttachShader(program, s);
        glDeleteShader(s);
    }
    Renderer() {
        shader(GL_VERTEX_SHADER, R"(#version 330 core
layout(location=0) in vec3 p;
layout(location=1) in vec3 n;
layout(location=2) in vec2 tex;
layout(location=3) in vec4 col;
uniform mat4 panel;
out vec2 uv;
out vec4 color;
out vec3 normal;
void main(){
 gl_Position=panel*vec4(p,1);
 gl_ClipDistance[0]=27.-p.z;
 gl_ClipDistance[1]=.46631*(p.y+68.04)-p.z;
 normal=n;uv=tex;color=col;
})");
        shader(GL_FRAGMENT_SHADER, R"(#version 330 core
in vec2 uv;
in vec4 color;
in vec3 normal;
uniform sampler2D imageTex;
uniform bool textured;
out vec4 frag;
void main(){
 frag=color;
 if(textured)frag*=texture(imageTex,uv);
 if(frag.a<.08)discard;
 if(length(normal)>.01){
   vec3 n=normalize(normal);
   float diff=dot(n,normalize(vec3(-.45,.68,.63)));
   float rim=pow(1.-abs(n.z),3.);
   frag.rgb*=mix(vec3(.63,.54,.79),vec3(1.06,1.04,1.),smoothstep(-.11,.21,diff));
   frag.rgb+=rim*vec3(.27,.32,.38)+.13*smoothstep(.87,.94,diff);
 }
})");
        glLinkProgram(program);
        GLint ok;
        glGetProgramiv(program, GL_LINK_STATUS, &ok);
        if (!ok)
            throw std::runtime_error("Shader link failed");
        glGenVertexArrays(1, &vao);
        glGenBuffers(1, &vbo);
        glGenBuffers(1, &ibo);
        glBindVertexArray(vao);
        glBindBuffer(GL_ARRAY_BUFFER, vbo);
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ibo);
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
    void begin(mat4 panel) {
        glUseProgram(program);
        glBindVertexArray(vao);
        glBindBuffer(GL_ARRAY_BUFFER, vbo);
        glUniformMatrix4fv(glGetUniformLocation(program, "panel"), 1, GL_FALSE, value_ptr(panel));
        glEnable(GL_BLEND);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        glEnable(GL_CLIP_DISTANCE0);
        glEnable(GL_CLIP_DISTANCE1);
        glDisable(GL_DEPTH_TEST);
        glDepthMask(GL_TRUE);
        glClearColor(.07, .04, .18, 1);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    }
    void draw(const Batch& b) {
        if (b.vertices.empty())
            return;
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, b.texture);
        glUniform1i(glGetUniformLocation(program, "textured"), b.texture != 0);
        glBufferData(GL_ARRAY_BUFFER, b.vertices.size() * sizeof(Vertex), b.vertices.data(), GL_STREAM_DRAW);
        if (b.indices.empty())
            glDrawArrays(GL_TRIANGLES, 0, b.vertices.size());
        else {
            glBufferData(GL_ELEMENT_ARRAY_BUFFER, b.indices.size() * 4, b.indices.data(), GL_STREAM_DRAW);
            glDrawElements(GL_TRIANGLES, b.indices.size(), GL_UNSIGNED_INT, nullptr);
        }
    }
};

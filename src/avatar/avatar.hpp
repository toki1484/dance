#pragma once
#include "game/reaction.hpp"
#include "render/render.hpp"
#include <filesystem>
#include <fstream>
#include <map>

inline std::vector<uint8_t> readFile(std::filesystem::path path) {
    std::ifstream f(path, std::ios::binary | std::ios::ate);
    if (!f || f.tellg() <= 0 || f.tellg() > 256 * 1024 * 1024)
        throw std::runtime_error("Missing or oversized asset");
    std::vector<uint8_t> bytes(size_t(f.tellg()));
    f.seekg(0);
    if (!f.read((char*)bytes.data(), bytes.size()))
        throw std::runtime_error("Asset read failed");
    return bytes;
}

struct Avatar {
    struct Joint {
        mat4 local{1}, world{1}, motion{1};
        mat4 basis{1}, inverseBasis{1};
        int parent = -1;
    };
    struct Skin {
        std::vector<int> nodes;
        std::vector<mat4> inverse, palette;
    };
    struct Point {
        vec3 p, n;
        ivec4 joint;
        vec4 weights;
    };
    struct Part {
        int node, skin;
        Batch batch;
        std::vector<Point> points;
        std::vector<vec2> expressionUV;
    };
    std::vector<Joint> nodes;
    std::vector<Skin> skins;
    std::vector<Part> parts;
    std::map<std::string, int> bones;
    bool legacy = false, melo = false;
    float height = 1;
    vec3 center{};
    std::array<vec3, 2> ankles{};
    // Model left, then model right (the high-five hand), before the stage offset.
    std::array<vec3, 2> hands{};

    vec3 micTip{};
    float micSize = 0;

    Avatar() = default;
    Avatar(const Avatar&) = delete;
    Avatar& operator=(const Avatar&) = delete;
    Avatar(Avatar&&) = default;
    Avatar& operator=(Avatar&&) = default;
    void load(std::filesystem::path path);
    void pose(float beat, int song, Placement placement = {}, float energy = 0.f, float jump = 0.f,
              const Reaction& reaction = {});
    void uploadPose() const;
    void draw(Renderer& renderer, bool outline) const;

  private:
    struct Geometry {
        GLuint vao = 0, vertices = 0, indices = 0;
        ~Geometry() {
            glDeleteVertexArrays(1, &vao);
            glDeleteBuffers(1, &vertices);
            glDeleteBuffers(1, &indices);
        }
    };
    std::unique_ptr<Geometry> geometry;
    void prepareGeometry();
    // Several materials can share one atlas. The map owns GL names, not batches.
    struct Image {
        GLuint name = 0;
        ~Image() {
            if (name)
                glDeleteTextures(1, &name);
        }
    };
    enum Expression { Blink, Left, Right, Happy, Aa, Ih, Ou, Ee, Oh, Smile, OpenSmile, Gentle, Focus, Count };
    struct Rest {
        unsigned part, vertex;
        vec3 p, n;
    };
    struct Delta {
        unsigned rest;
        vec3 p, n;
    };
    std::vector<Rest> restPoints;
    std::array<std::vector<Delta>, Count> morphs;
    std::array<bool, Count> binary{};
    void applyExpressions(float beat, float energy, float jump, const Reaction& reaction, float sing = 0.f,
                          float cute = 0.f, float cool = 0.f);

    std::map<int, Image> images;
    std::vector<size_t> order;
    mat4 facing{1};
    float ankleY = 0;
    void parse(std::filesystem::path path);
    void deform(const mat4& stage);
};

#include "avatar.hpp"
#include <nlohmann/json.hpp>
#include <cstring>
#include <utility>

using J = nlohmann::json;
namespace {
void check(bool ok) {
    if (!ok)
        throw std::runtime_error("Unsupported VRM data");
}
template <class T> T read(const uint8_t* p) {
    T v;
    std::memcpy(&v, p, sizeof v);
    return v;
}
struct Access {
    const uint8_t* p;
    size_t count, stride, bytes;
    int type, dim;
    bool normalized;
    float operator()(size_t i, int c = 0) const {
        check(i < count && c < dim);
        auto a = p + i * stride + c * bytes;
        if (type == 5126) {
            auto x = read<float>(a);
            check(std::isfinite(x));
            return x;
        }
        if (type == 5125)
            return float(read<uint32_t>(a));
        if (type == 5123)
            return read<uint16_t>(a) / (normalized ? 65535.f : 1.f);
        return *a / (normalized ? 255.f : 1.f);
    }
    vec3 xyz(size_t i) const { return {(*this)(i), (*this)(i, 1), (*this)(i, 2)}; }
};
} // namespace

void Avatar::load(std::filesystem::path path) {
    // Leave the current dancer intact on an unsupported or incomplete file.
    Avatar next;
    next.parse(path);
    *this = std::move(next);
}

void Avatar::parse(std::filesystem::path path) {
    auto data = readFile(path);
    auto u = [&](size_t offset) { return read<uint32_t>(&data.at(offset)); };
    check(data.size() > 28 && u(0) == 0x46546c67 && u(4) == 2 && u(8) == data.size() && u(16) == 0x4e4f534a);
    size_t start = 28ull + u(12);
    check(start <= data.size() && u(start - 4) == 0x004e4942 && u(start - 8) <= data.size() - start);
    J doc = J::parse(data.begin() + 20, data.begin() + start - 8, [](int depth, J::parse_event_t, J&) {
        check(depth < 128);
        return true;
    });
    auto view = [&](int id) {
        auto& v = doc.at("bufferViews").at(id);
        size_t off = v.value("byteOffset", 0u), len = v.at("byteLength").get<unsigned>();
        check(v.at("buffer") == 0 && off + len <= u(start - 8));
        return std::make_pair(data.data() + start + off, len);
    };
    auto access = [&](int id) {
        const auto& a = doc.at("accessors").at(id);
        int vi = a.at("bufferView"), t = a.at("componentType");
        auto [p, len] = view(vi);
        check(t == 5121 || t == 5123 || t == 5125 || t == 5126);
        static const std::map<std::string, int> dims{
            {"VEC2", 2}, {"VEC3", 3}, {"VEC4", 4}, {"SCALAR", 1}, {"MAT4", 16}};
        int dim = dims.at(a.at("type").get<std::string>());
        size_t bytes = t == 5121 ? 1 : t == 5123 ? 2 : 4, off = a.value("byteOffset", 0u);
        size_t count = a.at("count").get<unsigned>(),
               stride = doc.at("bufferViews").at(vi).value("byteStride", unsigned(bytes * dim));
        check(count > 0 && count <= 6000000 && stride >= bytes * dim &&
              off + (count - 1) * stride + dim * bytes <= len && !a.contains("sparse"));
        return Access{p + off, count, stride, bytes, t, dim, a.value("normalized", false)};
    };

    auto& ext = doc.at("extensions");
    legacy = !ext.contains("VRMC_vrm");
    auto& human = ext.at(legacy ? "VRM" : "VRMC_vrm").at("humanoid").at("humanBones");
    auto& list = doc.at("nodes");
    check(list.size() < 10000);
    nodes.resize(list.size());
    for (auto it = human.begin(); it != human.end(); ++it) {
        int joint = it->at("node");
        check(joint >= 0 && size_t(joint) < nodes.size());
        bones[legacy ? it->at("bone").get<std::string>() : it.key()] = joint;
    }
    for (auto name : {"hips", "head", "leftUpperArm", "rightUpperArm", "leftFoot", "rightFoot"})
        check(bones.count(name) != 0);
    for (size_t i = 0; i < list.size(); i++) {
        auto& n = list.at(i);
        auto& m = nodes[i].local;
        if (n.contains("matrix"))
            m = make_mat4(n.at("matrix").get<std::array<float, 16>>().data());
        else {
            auto t = n.value("translation", std::array<float, 3>{});
            auto r = n.value("rotation", std::array<float, 4>{0, 0, 0, 1});
            auto s = n.value("scale", std::array<float, 3>{1, 1, 1});
            m = scale(shift(make_vec3(t.data())) * mat4_cast(normalize(quat(r[3], r[0], r[1], r[2]))),
                      make_vec3(s.data()));
        }
        for (int child : n.value("children", std::vector<int>{})) {
            check(nodes.at(child).parent == -1);
            nodes.at(child).parent = int(i);
        }
    }
    // Visit each node only once per frame, including files whose node IDs are unordered.
    for (size_t i = 0; i < nodes.size(); i++)
        if (nodes[i].parent == -1)
            order.push_back(i);
    for (size_t k = 0; k < order.size(); k++) {
        size_t i = order[k];
        auto& n = nodes[i];
        n.world = n.parent < 0 ? n.local : nodes[n.parent].world * n.local;
        for (int child : list.at(i).value("children", std::vector<int>{}))
            order.push_back(child);
    }
    check(order.size() == nodes.size());
    auto origin = [&](const char* name) { return vec3(nodes[bones.at(name)].world[3]); };
    // 0.x normally looks down -Z and 1.0 down +Z. Derive heading from the rest
    // pose to also handle exporters that introduced a root rotation.
    vec3 right = origin("leftUpperArm") - origin("rightUpperArm");
    right.y = 0;
    check(length(right) > 1e-5f);
    facing = rot(atan2f(right.z, right.x), Y);
    for (auto& [name, id] : bones) {
        auto& n = nodes[id];
        n.basis = mat4(mat3(facing * n.world));
        check(std::isfinite(determinant(n.basis)) && determinant(n.basis) != 0);
        n.inverseBasis = inverse(n.basis);
    }
    ankleY = std::min(origin("leftFoot").y, origin("rightFoot").y);
    for (auto& s : doc.at("skins")) {
        Skin skin;
        skin.nodes = s.at("joints").get<std::vector<int>>();
        check(!skin.nodes.empty() && skin.nodes.size() <= nodes.size() && skins.size() < 256);
        for (int joint : skin.nodes)
            check(joint >= 0 && size_t(joint) < nodes.size());
        skin.inverse.resize(skin.nodes.size(), mat4(1));
        skin.palette.resize(skin.nodes.size());
        if (s.contains("inverseBindMatrices")) {
            auto a = access(s.at("inverseBindMatrices"));
            for (size_t j = 0; j < skin.nodes.size(); j++)
                for (int k = 0; k < 16; k++)
                    value_ptr(skin.inverse[j])[k] = a(j, k);
        }
        skins.push_back(std::move(skin));
    }

    size_t total = 0, indices = 0, texels = 0;
    for (size_t i = 0; i < list.size(); i++) {
        auto& n = list.at(i);
        if (!n.contains("mesh"))
            continue;
        for (auto& prim : doc.at("meshes").at(n.at("mesh").get<int>()).at("primitives")) {
            if (prim.value("mode", 4) != 4)
                continue;
            check(parts.size() < 2048);
            parts.emplace_back();
            auto& part = parts.back();
            part.node = int(i);
            part.skin = n.value("skin", -1);
            auto& b = part.batch;
            auto& a = prim.at("attributes");
            auto pos = access(a.at("POSITION"));
            check(pos.count <= 2000000);
            Access norm{}, uv{}, j{}, w{};
            if (a.contains("NORMAL"))
                norm = access(a.at("NORMAL"));
            if (a.contains("TEXCOORD_0"))
                uv = access(a.at("TEXCOORD_0"));
            if (part.skin >= 0) {
                j = access(a.at("JOINTS_0"));
                w = access(a.at("WEIGHTS_0"));
            }
            vec4 color(1);
            if (prim.contains("material")) {
                auto& material = doc.at("materials").at(prim.at("material").get<int>());
                auto m = material.value("pbrMetallicRoughness", J::object());
                color = make_vec4(m.value("baseColorFactor", std::array<float, 4>{1, 1, 1, 1}).data());
                if (m.contains("baseColorTexture")) {
                    int index = m.at("baseColorTexture").at("index");
                    int src = doc.at("textures").at(index).at("source");
                    auto& texture = images[src];
                    if (!texture.name) {
                        auto [ptr, len] = view(doc.at("images").at(src).at("bufferView"));
                        int width, height, channels;
                        check(stbi_info_from_memory(ptr, int(len), &width, &height, &channels));
                        texels += size_t(width) * height;
                        check(texels <= 64 * 1024 * 1024);
                        b.upload(ptr, int(len));
                        texture.name = b.texture;
                    }
                    b.texture = texture.name;
                }
            }
            // Common VRM exports share all vertex attributes across many
            // material primitives. Only skin vertices actually used by this one.
            std::vector<unsigned> remap(pos.count, ~0u);
            auto emit = [&](size_t k) {
                if (remap[k] != ~0u)
                    return remap[k];
                check(++total <= 2000000);
                Point p{};
                p.p = pos.xyz(k);
                p.n = norm.p ? norm.xyz(k) : vec3(0);
                if (part.skin >= 0) {
                    size_t count = skins.at(part.skin).nodes.size();
                    float sum = 0;
                    for (int c = 0; c < 4; c++) {
                        float joint = j(k, c);
                        p.weights[c] = w(k, c);
                        check(p.weights[c] >= 0);
                        if (p.weights[c] > 0) {
                            check(joint >= 0 && joint < float(count));
                            p.joint[c] = int(joint);
                        }
                        sum += p.weights[c];
                    }
                    check(sum > 0 && std::isfinite(sum));
                    p.weights /= sum;
                }
                remap[k] = unsigned(part.points.size());
                part.points.push_back(p);
                b.vertices.push_back({{}, {}, uv.p ? vec2(uv(k), uv(k, 1)) : vec2(0), color});
                return remap[k];
            };
            Access idx{};
            if (prim.contains("indices"))
                idx = access(prim.at("indices"));
            size_t count = idx.p ? idx.count : pos.count;
            indices += count;
            check(count % 3 == 0 && indices <= 6000000);
            b.indices.reserve(count);
            for (size_t k = 0; k < count; k++) {
                float val = idx.p ? idx(k) : float(k);
                check(val >= 0 && val < pos.count);
                b.indices.push_back(emit(size_t(val)));
            }
            if (!norm.p) {
                for (size_t k = 0; k < count; k += 3) {
                    auto& p = part.points[b.indices[k]];
                    auto& q = part.points[b.indices[k + 1]];
                    auto& r = part.points[b.indices[k + 2]];
                    vec3 face = cross(q.p - p.p, r.p - p.p);
                    p.n += face;
                    q.n += face;
                    r.n += face;
                }
                for (auto& p : part.points)
                    if (length(p.n) > 0)
                        p.n = normalize(p.n);
            }
        }
    }
    deform(mat4(1));
    vec3 lo(1e8), hi(-1e8);
    for (auto& part : parts)
        for (auto& vertex : part.batch.vertices) {
            lo = glm::min(lo, vertex.p);
            hi = glm::max(hi, vertex.p);
        }
    height = hi.y - lo.y;
    center = origin("hips");
    center.y = lo.y;
    check(std::isfinite(height) && height > .001f && height < 10000.f);
    pose(0, 0);
}

void Avatar::deform(const mat4& stage) {
    for (auto& skin : skins)
        for (size_t i = 0; i < skin.nodes.size(); i++)
            skin.palette[i] = stage * nodes[skin.nodes[i]].world * skin.inverse[i];
    for (auto& part : parts) {
        const mat4 rigid = stage * nodes[part.node].world;
        const mat4* palette = part.skin < 0 ? nullptr : skins[part.skin].palette.data();
        for (size_t i = 0; i < part.points.size(); i++) {
            const auto& p = part.points[i];
            auto& v = part.batch.vertices[i];
            mat4 m = rigid;
            if (palette) {
                m = palette[p.joint[0]] * p.weights[0];
                for (int j = 1; j < 4; j++)
                    if (p.weights[j] > 0)
                        m += palette[p.joint[j]] * p.weights[j];
            }
            v.p = m * vec4(p.p, 1);
            v.n = mat3(m) * p.n;
        }
    }
}

void Avatar::pose(float beat, int song) {
    float phase = beat * circleRad;
    float bounce = .5f - .5f * cosf(phase);
    float swing = sinf(.5f * phase), sway = sinf(.25f * phase);
    int phrase = int(beat / 8);
    int move = (phrase * (song % 2 ? 3 : 1) + song) % 5;
    int next = (move + (song % 2 ? 3 : 1)) % 5;
    float t = smoothstep(7.f, 8.f, beat - 8.f * phrase);
    auto set = [&](const std::string& name, const mat4& m) {
        auto it = bones.find(name);
        if (it == bones.end())
            return;
        auto& n = nodes[it->second];
        // Convert choreography from the stage's axes into this bone's bind axes.
        n.motion = n.inverseBasis * m * n.basis;
    };
    set("hips", rot(.19f * sway, Y) * rot(.065f * swing, Z));
    set("spine", rot(-.12f * swing, Z) * rot(.18f * cosf(phase / 2), Y) * rot(.08f * bounce, X));
    set("head", rot(-.22f + .1f * sinf(phase), X) * rot(-.16f * sway, Z) * rot(-.13f * sway, Y));
    for (int i : {-1, 1}) {
        std::string q = i == 1 ? "left" : "right";
        float s = float(i), step = std::max(0.f, s * swing);
        // Arm elevation, forward reach, elbow angle, forearm turn.
        auto arms = [&](int pattern) -> vec4 {
            switch (pattern) {
            case 0:
                return {-.51f + .76f * s * sway, .27f + .2f * bounce, .35f + .5f * step, .45f};
            case 1:
                return {.37f + .4f * bounce, .14f, .35f + .32f * s * swing, .15f};
            case 2:
                return {-.94f + .37f * bounce, .28f, .66f + .34f * s * sway, .98f};
            case 3:
                return {.83f * s * cosf(phase / 4), .34f, .19f + .3f * step, .36f};
            default:
                return {-.69f + .41f * step, .03f + .69f * step, .11f + .8f * step, .72f};
            }
        };
        auto arm = mix(arms(move), arms(next), t);
        set(q + "UpperArm", rot(s * arm.x, Z) * rot(-s * arm.y, Y));
        set(q + "LowerArm", rot(s * arm.z, Z) * rot(-s * arm.w, Y));
        set(q + "Hand", rot(s * .38f * cosf(phase), Z));
        float knee = .26f * bounce + .8f * step;
        set(q + "UpperLeg", rot(s * (.13f + .14f * step), Z) * rot(-.5f * knee - .2f * step, X));
        set(q + "LowerLeg", rot(knee, X));
        set(q + "Foot", rot(-.5f * knee + .32f * step, X));
    }
    for (size_t i : order) {
        auto& n = nodes[i];
        n.world = n.local * n.motion;
        if (n.parent >= 0)
            n.world = nodes[n.parent].world * n.world;
    }
    float support = std::min(nodes[bones.at("leftFoot")].world[3].y, nodes[bones.at("rightFoot")].world[3].y);
    vec3 base = center + Y * (support - ankleY);
    mat4 stage = shift({-1.85f * swing, footY, footZ}) * rot(radians(25.f), X) * facing *
                 scale(mat4(1), vec3(63.f / height)) * shift(-base);
    deform(stage);
}

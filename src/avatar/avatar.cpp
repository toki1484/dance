#include "avatar.hpp"
#include "costume.hpp"
#include "performance.hpp"
#include "choreography.hpp"
#include "solo.hpp"
#include "avatar_source.hpp"
#include <nlohmann/json.hpp>
#include <cstring>
#include <set>
#include <utility>

using J = nlohmann::json;
namespace {
void check(bool ok) {
    if (!ok)
        throw std::runtime_error("Unsupported VRM data");
}
// Validate optional accessor data before narrowing JSON numbers.
int natural(const J& v) {
    check(v.is_number() && v >= 0 && v <= INT32_MAX);
    int n = v.get<int>();
    check(v == n);
    return n;
}
size_t byteOffset(const J& v) {
    return v.contains("byteOffset") ? natural(v.at("byteOffset")) : 0;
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

// glTF sparse morphs may omit their base buffer, in which case all unspecified
// offsets are zero. A sparse entry overrides, rather than adds to, a base value.
template <class View, class Accessor>
void readOffsets(const J& doc, int id, std::vector<vec3>& dst, View view, Accessor access) {
    const auto& a = doc.at("accessors").at(id);
    check(a.at("count") == dst.size() && a.at("type") == "VEC3" && a.at("componentType") == 5126);
    if (a.contains("bufferView")) {
        auto base = access(id, true);
        for (size_t i = 0; i < dst.size(); ++i)
            dst[i] = base.xyz(i);
    }
    if (!a.contains("sparse"))
        return;
    const auto& sparse = a.at("sparse");
    size_t count = natural(sparse.at("count"));
    check(count && count <= dst.size());
    const auto& indices = sparse.at("indices");
    const auto& values = sparse.at("values");
    int type = natural(indices.at("componentType"));
    check(type == 5121 || type == 5123 || type == 5125);
    size_t width = type == 5121 ? 1 : type == 5123 ? 2 : 4;
    auto data = [&](const J& block, size_t stride) {
        auto [p, length] = view(natural(block.at("bufferView")));
        size_t offset = byteOffset(block);
        check(offset <= length && count * stride <= length - offset);
        return p + offset;
    };
    auto ix = data(indices, width);
    Access offsets{data(values, 12), count, 12, 4, 5126, 3, false};
    size_t prev = 0;
    for (size_t i = 0; i < count; ++i, ix += width) {
        size_t k = width == 1 ? *ix : width == 2 ? read<uint16_t>(ix) : read<uint32_t>(ix);
        check(k < dst.size() && (!i || k > prev));
        dst[k] = offsets.xyz(i);
        prev = k;
    }
}
} // namespace

void Avatar::load(std::filesystem::path path) {
    // Leave the current dancer intact on an unsupported or incomplete file.
    Avatar next;
    next.parse(path);
    // Untextured CPU-only rig tests have no OpenGL context.
    if (GLAD_GL_VERSION_3_3)
        next.prepareGeometry();
    *this = std::move(next);
}

// One VAO and two buffers per model. Indices stay local to each material
// primitive, so drawing a part only needs its vertex and index offsets.
void Avatar::prepareGeometry() {
    beginAssetUpload();
    geometry = std::make_unique<Geometry>();
    auto& g = *geometry;
    glGenVertexArrays(1, &g.vao);
    glGenBuffers(1, &g.vertices);
    glGenBuffers(1, &g.indices);
    if (!g.vao || !g.vertices || !g.indices)
        throw std::runtime_error("GPU mesh allocation failed");

    GLsizeiptr vertexBytes = 0, indexBytes = 0;
    for (const auto& part : parts) {
        vertexBytes += part.batch.vertices.size() * sizeof(Vertex);
        indexBytes += part.batch.indices.size() * sizeof(unsigned);
    }
    GLint vao, buffer, allocatedVertices = 0, allocatedIndices = 0;
    glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &vao);
    glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &buffer);
    glBindVertexArray(g.vao);
    glBindBuffer(GL_ARRAY_BUFFER, g.vertices);
    glBufferData(GL_ARRAY_BUFFER, vertexBytes, nullptr, GL_DYNAMIC_DRAW);
    glGetBufferParameteriv(GL_ARRAY_BUFFER, GL_BUFFER_SIZE, &allocatedVertices);
    Renderer::vertexLayout();
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, g.indices);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, indexBytes, nullptr, GL_STATIC_DRAW);
    glGetBufferParameteriv(GL_ELEMENT_ARRAY_BUFFER, GL_BUFFER_SIZE, &allocatedIndices);
    if (allocatedIndices == indexBytes) {
        GLintptr offset = 0;
        for (const auto& part : parts) {
            const auto& indices = part.batch.indices;
            auto bytes = indices.size() * sizeof(unsigned);
            glBufferSubData(GL_ELEMENT_ARRAY_BUFFER, offset, bytes, indices.data());
            offset += bytes;
        }
    }
    glBindVertexArray(vao);
    glBindBuffer(GL_ARRAY_BUFFER, buffer);
    if (allocatedVertices == vertexBytes)
        uploadPose();
    if (glGetError() != GL_NO_ERROR || allocatedVertices != vertexBytes || allocatedIndices != indexBytes)
        throw std::runtime_error("GPU mesh upload failed");
}

void Avatar::uploadPose() const {
    if (!geometry)
        return;
    GLint previous;
    glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &previous);
    glBindBuffer(GL_ARRAY_BUFFER, geometry->vertices);
    GLintptr offset = 0;
    for (const auto& part : parts) {
        const auto& vertices = part.batch.vertices;
        auto bytes = vertices.size() * sizeof(Vertex);
        glBufferSubData(GL_ARRAY_BUFFER, offset, bytes, vertices.data());
        offset += bytes;
    }
    glBindBuffer(GL_ARRAY_BUFFER, previous);
}

void Avatar::draw(Renderer& renderer, bool outline) const {
    if (!geometry)
        return;
    glBindVertexArray(geometry->vao);
    GLint vertex = 0;
    size_t index = 0;
    for (const auto& part : parts) {
        renderer.drawMesh(part.batch, vertex, index, outline);
        vertex += GLint(part.batch.vertices.size());
        index += part.batch.indices.size();
    }
    glBindVertexArray(renderer.vao);
}

void Avatar::parse(std::filesystem::path path) {
    auto data = readAvatarSource(path);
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
        size_t off = byteOffset(v), len = natural(v.at("byteLength"));
        check(v.at("buffer") == 0 && off + len <= u(start - 8));
        return std::make_pair(data.data() + start + off, len);
    };
    auto access = [&](int id, bool morph = false) {
        const auto& a = doc.at("accessors").at(id);
        int vi = natural(a.at("bufferView")), t = natural(a.at("componentType"));
        auto [p, len] = view(vi);
        check(t == 5121 || t == 5123 || t == 5125 || t == 5126);
        static const std::map<std::string, int> dims{
            {"VEC2", 2}, {"VEC3", 3}, {"VEC4", 4}, {"SCALAR", 1}, {"MAT4", 16}};
        int dim = dims.at(a.at("type").get<std::string>());
        size_t bytes = t == 5121 ? 1 : t == 5123 ? 2 : 4, off = byteOffset(a);
        const auto& v = doc.at("bufferViews").at(vi);
        size_t count = natural(a.at("count"));
        size_t stride = v.contains("byteStride") ? natural(v.at("byteStride")) : bytes * dim;
        check(count > 0 && count <= 6000000 && stride >= bytes * dim &&
              off + (count - 1) * stride + dim * bytes <= len && (morph || !a.contains("sparse")));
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
    for (auto name : {"hips", "head", "leftUpperArm", "rightUpperArm", "leftUpperLeg", "rightUpperLeg",
                      "leftLowerLeg", "rightLowerLeg", "leftFoot", "rightFoot"})
        check(bones.count(name) != 0);
    for (size_t i = 0; i < list.size(); i++) {
        auto& n = list.at(i);
        // Optional hair and costume joints outside the humanoid rig.
        auto name = n.value("name", std::string{});
        if (name == "Orbit.leftCurl" || name == "Orbit.rightCurl" || name == "Orbit.skirt" ||
            name == "skirtAll_jnt" ||
            (name.size() == 11 && name.rfind("skirt", 0) == 0 && name.substr(7) == "_jnt"))
            bones[name] = int(i);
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

    struct Bind {
        Expression channel;
        unsigned target;
        float weight;
    };
    std::map<unsigned, std::vector<Bind>> bindings;
    const auto& vrm = ext.at(legacy ? "VRM" : "VRMC_vrm");
    std::array<bool, Count> bound{};
    // VRM 0.x binds a mesh and uses percentages. VRM 1.0 binds an individual
    // node and uses fractions. Resolve either to the same deformation channels.
    auto bindPreset = [&](const J& e, Expression channel) {
        const char* key = legacy ? "binds" : "morphTargetBinds";
        const char* owner = legacy ? "mesh" : "node";
        const size_t limit = legacy ? doc.at("meshes").size() : nodes.size();
        const float full = legacy ? 100.f : 1.f;
        if (bound[channel] || !e.contains(key))
            return;
        const auto& binds = e.at(key);
        if (!binds.is_array() || binds.size() > 256)
            return;
        for (const auto& b : binds) {
            if (!b.contains(owner) || !b.at(owner).is_number_unsigned() || b.at(owner) >= limit ||
                !b.contains("index") || !b.at("index").is_number_unsigned() || b.at("index") >= 65536 ||
                !b.contains("weight") || !b.at("weight").is_number() || b.at("weight") <= 0 ||
                b.at("weight") > full)
                continue;
            bound[channel] = true;
            binary[channel] = e.contains("isBinary") && e.at("isBinary") == true;
            bindings[b.at(owner).get<unsigned>()].push_back(
                {channel, b.at("index").get<unsigned>(), b.at("weight").get<float>() / full});
        }
    };
    if (!legacy && vrm.contains("expressions") && vrm.at("expressions").contains("preset")) {
        const auto& presets = vrm.at("expressions").at("preset");
        auto preset = [&](const char* name, Expression channel) {
            if (presets.contains(name))
                bindPreset(presets.at(name), channel);
        };
        preset("blink", Blink);
        preset("blinkLeft", Left);
        preset("blinkRight", Right);
        preset("happy", Happy);
        preset("aa", Aa);
        preset("ih", Ih);
        preset("ou", Ou);
        preset("ee", Ee);
        preset("oh", Oh);
    } else if (legacy && vrm.contains("blendShapeMaster")) {
        const auto& master = vrm.at("blendShapeMaster");
        auto groups = master.find("blendShapeGroups");
        if (groups != master.end() && groups->is_array() && groups->size() <= 1024) {
            static const std::map<std::string, Expression> channels{
                {"blink", Blink}, {"blink_l", Left}, {"blink_r", Right}, {"joy", Happy}, {"a", Aa},
                {"i", Ih},        {"u", Ou},         {"e", Ee},          {"o", Oh}};
            for (const auto& group : *groups) {
                auto key = group.find("presetName");
                if (key == group.end() || !key->is_string())
                    continue;
                auto it = channels.find(key->get_ref<const std::string&>());
                if (it != channels.end())
                    bindPreset(group, it->second);
            }
        }
    }
    // Some VRM exporters leave presets empty but retain artist-assigned
    // blendshape names, optionally prefixed by the name of a deformer.
    std::set<unsigned> namedMeshes;
    size_t samples = 0, changes = 0;
    size_t total = 0, indices = 0, texels = 0;
    for (size_t i = 0; i < list.size(); i++) {
        auto& n = list.at(i);
        if (!n.contains("mesh"))
            continue;
        const auto meshIndex = unsigned(natural(n.at("mesh")));
        const auto& mesh = doc.at("meshes").at(meshIndex);
        auto& binds = bindings[legacy ? meshIndex : unsigned(i)];
        if (mesh.contains("extras") && mesh.at("extras").contains("targetNames") &&
            (!legacy || namedMeshes.insert(meshIndex).second)) {
            const auto& names = mesh.at("extras").at("targetNames");
            if (names.is_array() && names.size() <= 1024) {
                std::map<std::string, unsigned> targets;
                for (unsigned k = 0; k < names.size(); ++k) {
                    if (!names[k].is_string())
                        continue;
                    const auto& s = names[k].get_ref<const std::string&>();
                    if (s.size() <= 128)
                        targets.emplace(s.substr(s.rfind('.') + 1), k);
                }
                auto namedBind = [&](Expression channel, const char* key) {
                    if (bound[channel])
                        return true;
                    auto it = targets.find(key);
                    if (it != targets.end())
                        binds.push_back({channel, it->second, 1});
                    return it != targets.end();
                };
                namedBind(Blink, "E_Blink");
                if (!namedBind(Left, "E_Wink_L"))
                    namedBind(Left, "arkit_eyeBlinkLeft");
                if (!namedBind(Right, "E_Wink_R"))
                    namedBind(Right, "arkit_eyeBlinkRight");
                namedBind(Happy, "E_Smile");
                if (!bound[Happy])
                    namedBind(OpenSmile, "M_Happy");
                namedBind(Smile, "M_smile");
                namedBind(Gentle, "B_Gentle");
                namedBind(Focus, "B_Serious");
                if (!namedBind(Aa, "M_A"))
                    namedBind(Aa, "arkit_jawOpen");
                namedBind(Ih, "M_I");
                namedBind(Ou, "M_U");
                namedBind(Ee, "M_E");
                namedBind(Oh, "M_O");
            }
        }
        for (const auto& prim : mesh.at("primitives")) {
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
            bool expressions = false;
            if (prim.contains("material")) {
                auto& material = doc.at("materials").at(prim.at("material").get<int>());
                const auto name = material.value("name", std::string{});
                expressions = name == "Orbit.Lumi.Expressions" || name == "Orbit.Melo.Expressions";
                if (name == "Orbit.Melo.Expressions")
                    melo = true;
                if (expressions)
                    b.surface = Surface::Face;
                else if (name == "Orbit.Hair")
                    b.surface = Surface::Hair;
                else if (name == "Orbit.Skin")
                    b.surface = Surface::Skin;
                else if (name == "Orbit.Metal")
                    b.surface = Surface::Metal;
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
                if (expressions)
                    part.expressionUV.push_back(b.vertices.back().uv);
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
            if (binds.empty() || !prim.contains("targets") || !prim.at("targets").is_array())
                continue;
            // Keep just the referenced non-zero offsets on vertices actually
            // used by this primitive. Bound decompression and persistent storage.
            std::vector<unsigned> rest(part.points.size(), ~0u);
            for (const auto& bind : binds) {
                if (bind.target >= prim.at("targets").size() || samples + pos.count > 12000000 ||
                    changes + part.points.size() > 1000000)
                    continue;
                samples += pos.count;
                const auto& target = prim.at("targets")[bind.target];
                std::vector<vec3> dp(pos.count, vec3(0)), dn(pos.count, vec3(0));
                try {
                    readOffsets(doc, natural(target.at("POSITION")), dp, view, access);
                    if (norm.p && target.contains("NORMAL"))
                        readOffsets(doc, natural(target.at("NORMAL")), dn, view, access);
                } catch (const J::exception&) {
                    continue;
                } catch (const std::runtime_error&) {
                    continue;
                }
                for (size_t k = 0; k < pos.count; ++k) {
                    unsigned v = remap[k];
                    if (v == ~0u || (dp[k] == vec3(0) && dn[k] == vec3(0)))
                        continue;
                    // Extreme values could overflow when several expressions overlap.
                    if (!std::isfinite(dot(dp[k], dp[k])) || !std::isfinite(dot(dn[k], dn[k])))
                        continue;
                    if (rest[v] == ~0u) {
                        rest[v] = unsigned(restPoints.size());
                        restPoints.push_back(
                            {unsigned(parts.size() - 1), v, part.points[v].p, part.points[v].n});
                    }
                    morphs[bind.channel].push_back({rest[v], dp[k] * bind.weight, dn[k] * bind.weight});
                    ++changes;
                }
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

// Recompute directly from the bind pose. Both eyes and repeated paused frames
// must see identical expression weights, with no accumulated shape drift.
void Avatar::applyExpressions(float beat, float energy, float jump, const Reaction& reaction, float sing,
                              float cute, float cool) {
    if (restPoints.empty())
        return;
    float phrase = fmodf(beat, 32.f);
    auto pulse = [phrase](float t, float close, float hold, float open) {
        return smoothstep(t - close, t, phrase) * (1 - smoothstep(t + hold, t + hold + open, phrase));
    };
    float blink = 0;
    for (float t : {2.25f, 10.3f, 17.85f, 23.15f, 28.9f})
        blink += pulse(t, .13f, .06f, .21f);
    // Keep the eyes open during a stream of perfect hits. Carry those accents
    // on the smile and brows, saving a full happy face for the cadence.
    float wink = pulse(7.47f, .18f, .3f + .31f * cute, .21f) * (1 - .8f * cool);
    if (reaction.solo.style == 2)
        wink = std::max(wink, reaction.solo.pose * (1 - reaction.highFive));
    float other = cute * std::max(pulse(13.2f, .18f, .38f, .22f), pulse(25.5f, .2f, .4f, .23f));
    other *= 1 - wink;
    wink = std::max(wink, reaction.cheer * (1 - other)) * (1 - blink);
    float joy = std::max(pulse(15.4f, .28f, .28f, .26f), pulse(31.2f, .24f, .32f, .29f));
    joy = std::max({joy * (1 - .6f * cool), reaction.highFive, .7f * clamp(jump, 0.f, 1.f)});
    joy = std::max(joy, reaction.weave.amount * reaction.weave.rise);
    joy *= 1 - std::max({blink, wink, other});
    if (morphs[Happy].empty() && morphs[OpenSmile].empty())
        joy = 0;
    float weights[Count]{};
    weights[Blink] = blink;
    // A split pair of eyelids can substitute for a missing bilateral blink.
    if (morphs[Blink].empty() && !morphs[Left].empty() && !morphs[Right].empty())
        weights[Left] = weights[Right] = blink;
    weights[morphs[Left].empty() ? Right : Left] += wink;
    weights[morphs[Right].empty() ? Left : Right] += other;
    weights[Happy] = joy;
    weights[Gentle] = (.49f * cute + .28f * reaction.perfect + .23f * reaction.cheer) * (1 - cool);
    weights[Focus] = cool * (.48f + .19f * cosf(beat * circleRad * .5f));

    // A beat score, not speech recognition. Short pairs, tied vowels, held
    // notes and breath gaps all use absolute song time, including after seeks.
    struct Syllable {
        float at, duration;
        Expression vowel;
        float strength;
    };
    static constexpr Syllable line[] = {
        {0, .52f, Aa, .88f},    {.48f, .43f, Ih, .8f}, {1, .8f, Ee, .9f},     {1.8f, .39f, Ou, .8f},
        {2.12f, 1.3f, Oh, 1},   {4, .42f, Ih, .8f},    {4.4f, .5f, Aa, .87f}, {4.85f, .75f, Ou, .93f},
        {5.72f, .48f, Ee, .9f}, {6.18f, 1.2f, Aa, 1},  {8, .69f, Oh, .95f},   {8.61f, .36f, Ou, .8f},
        {9, .46f, Ee, .9f},     {9.5f, .4f, Ih, .82f}, {9.85f, 1.62f, Aa, 1}, {12, .35f, Ou, .8f},
        {12.36f, .7f, Ee, 1},   {13, .53f, Ih, .87f},  {13.54f, .55f, Oh, 1}, {14, 1.22f, Aa, 1}};
    float power = clamp(energy, 0.f, 1.f);
    float idle = smoothstep(.05f, .38f, fract(beat)) * (1 - smoothstep(.47f, .9f, fract(beat)));
    idle *= (.33f + .32f * power) * smoothstep(0.f, .25f, sinf(beat * circleRad / 8));
    Expression fallback = Aa;
    for (auto vowel : {Aa, Oh, Ee, Ih, Ou})
        if (!morphs[vowel].empty()) {
            fallback = vowel;
            break;
        }
    weights[fallback] = (1 - sing) * idle;
    float t = fmodf(phrase, 16.f);
    for (const auto& note : line) {
        float dt = t - note.at;
        float end = note.duration + .08f * cute - .04f * cool;
        if (dt <= 0 || dt >= end)
            continue;
        float gate = smoothstep(0.f, .12f, dt) * (1 - smoothstep(end - .15f, end, dt));
        auto vowel = morphs[note.vowel].empty() ? fallback : note.vowel;
        weights[vowel] += sing * gate * note.strength * (.78f + .22f * power);
    }
    // Keep adjacent syllables and mouth-only smiles inside one shape budget.
    float mouth = 0;
    for (int k = Aa; k <= Oh; ++k)
        mouth += weights[k];
    float gain = (1 - joy) / std::max(1.f, mouth);
    for (int k = Aa; k <= Oh; ++k)
        weights[k] *= gain;
    float smile = std::max({wink, other, reaction.perfect, cute, reaction.solo.reach});
    float rest = std::max(joy, 1 - mouth * gain);
    weights[OpenSmile] = joy + (morphs[OpenSmile].empty() ? 0 : .31f * smile * (rest - joy));
    weights[Smile] = (.42f + .55f * smile) * (1 - .66f * cool) * (rest - weights[OpenSmile]);

    // A palm contact can land midway through a blink, wink or sung vowel.
    // Crossfade the whole face so those shapes cannot mask the reward.
    const float caught = clamp(reaction.catchWink, 0.f, 1.f);
    const float delight = std::max(clamp(reaction.palmJoy, 0.f, 1.f), caught);
    const auto eyelid = morphs[Left].empty() ? Right : Left;
    const float single = morphs[eyelid].empty() ? 0.f : caught;
    if (delight > 0 &&
        (single > 0 || !morphs[Happy].empty() || !morphs[OpenSmile].empty() || !morphs[Smile].empty())) {
        for (float& weight : weights)
            weight *= 1 - delight;
        // Replace the smiling eyes with a single eyelid on a catch. Adding
        // the wink to a full happy preset would leave both eyes closed.
        weights[Happy] += delight - single;
        weights[eyelid] += single;
        if (!morphs[OpenSmile].empty()) {
            // XYNA has independent eyes, brows and mouth.
            weights[OpenSmile] += delight;
            weights[Gentle] += .8f * delight;
        } else if (!morphs[Smile].empty())
            weights[Smile] += morphs[Happy].empty() ? delight : single;
        else
            weights[Ee] += .46f * single;
    }
    for (const auto& r : restPoints) {
        auto& v = parts[r.part].points[r.vertex];
        v.p = r.p;
        v.n = r.n;
    }
    for (int k = 0; k < Count; ++k) {
        float w = binary[k] ? float(weights[k] > .5f) : weights[k];
        if (w > 0)
            for (const auto& d : morphs[k]) {
                const auto& r = restPoints[d.rest];
                auto& v = parts[r.part].points[r.vertex];
                v.p += w * d.p;
                v.n += w * d.n;
            }
    }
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

namespace {
// All targets are absolute beat functions. Rendering a paused frame, seeking
// the audio clock or requesting another eye cannot integrate motion twice.
struct Step {
    std::string side;
    vec3 thigh, shin, pivot, goal;
    float lift, crossStep;
};

mat4 aim(vec3 from, vec3 to) {
    const vec3 a = normalize(from), b = normalize(to);
    float w = 1.f + dot(a, b);
    return w < .00001f ? rot(circleRad / 2, X) : mat4_cast(normalize(quat(w, cross(a, b))));
}

// Reach the planted foot by swinging the thigh and bending the knee towards
// the audience. Align the ankle independently to keep the sole horizontal.
std::array<mat4, 2> solve(const Step& leg, vec3 offset) {
    vec3 d = leg.goal - leg.pivot - offset;
    float span = length(d), a = length(leg.thigh), b = length(leg.shin);
    if (span < .00001f || a < .00001f || b < .00001f)
        return {mat4(1), mat4(1)};
    vec3 axis = d / span;
    float u = clamp((a * a - b * b + span * span) / (2 * span), -a, a);
    vec3 forward = std::abs(axis.z) > .99f ? Y : Z;
    forward = mix(forward, vec3(1, 0, 1), leg.crossStep);
    vec3 bend = normalize(forward - dot(forward, axis) * axis);
    vec3 knee = axis * u + bend * sqrtf(std::max(0.f, a * a - u * u));
    return {aim(leg.thigh, knee), aim(leg.shin, d - knee)};
}

// A two-link reach in the moving shoulder frame. The pole stays outside the
// rib cage as the wrist crosses in front of it. Preserve the bind lengths.
struct Arm {
    mat4 upper{1}, lower{1};
    Arm(vec3 a, vec3 b, vec3 target, float side, float flare) {
        float u = length(a), v = length(b), d = length(target);
        if (std::min({u, v, d}) < .00001f)
            return;
        vec3 axis = target / d;
        d = clamp(d, std::abs(u - v) + .000001f, .9999f * (u + v));
        float reach = clamp((u * u - v * v + d * d) / (2 * d), -u, u);
        vec3 pole(side * flare, -1.f, -.55f);
        vec3 projected = pole - axis * dot(pole, axis);
        if (length(projected) < .00001f)
            return;
        vec3 elbow = axis * reach + normalize(projected) * sqrtf(std::max(0.f, u * u - reach * reach));
        upper = aim(a, elbow);
        lower = aim(b, axis * d - elbow);
    }
};
} // namespace

void Avatar::pose(float beat, int song, Placement placement, float energy, float jump,
                  const Reaction& reaction) {
    beat = std::max(0.f, beat);
    const Performance p(beat, song, reaction);
    const Choreography score(beat, song, reaction);
    const float chorus = score.chorus;
    const float phase = beat * circleRad;
    const float step = sinf(phase * .5f);
    const float air = smoothstep(0.f, 1.f, jump);
    const auto& weave = reaction.weave;
    const float dodge = weave.amount;
    const float five = reaction.highFive * (1 - dodge);
    float gaze = clamp(reaction.gaze, -1.f, 1.f);
    const SoloPose solo(reaction.solo, five, gaze);
    const float invite = reaction.choice;
    const float sing = p.sing, cute = p.cute, cool = p.cool;
    const float strength = clamp(energy, 0.f, 1.f);
    const float crowd = sing * p.hold(3.42f, 4.72f, .72f);
    const float listen = sing * p.hold(6.98f, 7.42f, .44f);
    const float cheek = cute * std::max(p.hold(.91f, 1.8f), p.hold(6.93f, 7.54f));
    const float heart = cute * p.hold(2.36f, 3.47f, .44f);
    // Two hands gather at the chest, push towards the audience together,
    // then sweep apart. All marks are absolute so both eyes see the same arc.
    // Keep the arms open through the wink, even on a last-moment catch.
    const float caught = clamp(reaction.catchWink, 0.f, 1.f);
    const float t = reaction.heartAge < 0 && caught > 0 ? 4.25f : reaction.heartAge;
    const float finale = std::max(caught, smoothstep(0.f, .82f, t) * (1 - smoothstep(3.28f, 4.25f, t)));
    const float send = smoothstep(1.65f, 2.15f, t);
    const float spread = smoothstep(2.15f, 3.04f, t);
    const float unfold = smoothstep(2.15f, 2.76f, t);
    const float snap = cool * p.accent;
    const float phrase = fmodf(beat, 16.f);
    // Retain the cover pose for Melo, including the depth comparison in F9.
    float cover = melo && !reaction.route
                      ? (1 - smoothstep(1.05f, 2.f, phrase) + smoothstep(15.25f, 16.f, phrase)) *
                            (1 - strength) * (1 - invite) * (1 - five) * (1 - chorus) * (1 - dodge)
                      : 0;
    auto blend = [](const mat4& a, const mat4& b, float w) {
        return mat4_cast(slerp(quat_cast(a), quat_cast(b), w));
    };
    auto set = [&](const std::string& name, const mat4& m) {
        auto it = bones.find(name);
        if (it == bones.end())
            return;
        auto& n = nodes[it->second];
        n.motion = n.inverseBasis * m * n.basis;
    };
    auto rest = [&](const std::string& name) {
        vec4 point(0, 0, 0, 1);
        for (int id = bones.at(name); id >= 0; id = nodes[id].parent)
            point = nodes[id].local * point;
        return mat3(facing) * (vec3(point) - center);
    };

    // Offset the hip, chest and head accents slightly in time. A held mark
    // stays alive through breathing, gaze and the follow-through of the hair.
    float roll = sinf(phase * .5f - .35f);
    float slow = sinf(phase * .125f - .9f);
    float tilt = melo ? mix(placement.percent() > 100 ? .145f : .226f, .048f, cover) : 0;
    float diagonal = cool * (p.hold(.98f, 1.55f, .5f) - p.hold(3.85f, 4.38f, .52f));
    float yaw = (.34f * sing + .37f * cute) * p.lean - .39f * snap + .17f * slow;
    float bank = .078f * roll - .079f * cute * p.lean + .095f * snap;
    float wind = cool * (.24f * sinf(phase * .25f - .4f) - .15f * p.accent);
    float dip = .044f * p.pulse + .14f * cool * p.pulse + .1f * cheek - .067f * crowd +
                .12f * cool * p.hold(4.92f, 5.45f);
    // Let the hips lead the new hand mark, then lean into it. Keep
    // shoulders square for takeoff, so the hands do not push the torso
    // backwards when enforcing the front clipping plane.
    float drive = (1 - air) * (1 - five);
    yaw += drive * (.105f * score.sync + .22f * chorus * score.sway);
    bank += drive * (.055f + .077f * chorus) * score.sway;
    wind += drive * (.10f * score.sway - .18f * chorus * score.sync);
    dip += .09f * drive * score.tilt;
    yaw *= 1 - .66f * air * chorus;
    wind *= 1 - .63f * air * chorus;
    dip *= 1 - .66f * air * chorus;
    // Settle onto a support leg. Pull the shoulder forward on a
    // reach and counter-rotate the chest during a pivot.
    const auto& mark = solo.mark;
    float lead = solo.side;
    // Face both palms towards the audience, even when the player switches sides.
    const float offerTwist = solo.both ? 0.f : lead;
    yaw = solo.mixMark(yaw, -.14f * lead, -.09f * solo.twist, -.16f * offerTwist);
    bank = solo.mixMark(bank, .36f * mark.bank * lead, .036f * lead, -.04f * offerTwist);
    wind = solo.mixMark(wind, .097f * lead, .22f * solo.twist, .067f * offerTwist);
    dip = solo.mixMark(dip, mark.lean + .01f * p.pulse, .015f, .192f + .014f * p.pulse);
    // Turn into the leading step, counter-rotate the chest and fold
    // forward under the bar. Let the planted knees absorb the downbeat.
    yaw = mix(yaw, .19f * weave.side, dodge);
    bank = mix(bank, -.055f * weave.side, dodge);
    wind = mix(wind, -.13f * weave.side, dodge);
    dip = mix(dip, .03f + .275f * weave.low + .035f * p.pulse, dodge);
    mat4 pelvis = rot(yaw * (1 - .73f * five), Y) * rot(bank - .105f * air * slow, Z);
    pelvis = blend(pelvis, rot(.32f, Y) * rot(-.223f, Z), cover);
    if (finale > 0)
        pelvis = blend(pelvis, rot(.085f - .14f * spread, Z), finale);
    set("hips", pelvis);
    float lean = -.17f * roll + .156f * sing * p.turn + .21f * cute * p.turn - .16f * snap + .24f * diagonal;
    lean = solo.mixMark(lean, .64f * mark.bank * lead, -.046f * lead, -.073f * offerTwist);
    lean = mix(lean, -(.13f + .035f * weave.low) * weave.side, dodge);
    mat4 spine = rot(lean, Z) * rot(tilt + dip + .074f * five, X) *
                 rot(wind - .125f * sing * p.turn * (1 - solo.amount) * (1 - dodge), Y);
    spine = blend(spine, rot(-.023f, Z) * rot(-.06f, Y) * rot(.01f + tilt, X), cover);
    if (finale > 0)
        spine = blend(spine, rot(-.085f + .24f * spread, Z) * rot(.045f + .049f * send, X), finale);
    set("spine", spine);
    // The face addresses the audience through a shoulder turn.
    float pitch = -.36f - tilt - .73f * dip + .052f * sinf(phase - .65f) + .036f * strength * p.pulse;
    float headTilt = -.33f * cute * p.turn - .24f * cheek - .19f * sing * slow + .17f * listen + .06f * snap -
                     .13f * diagonal;
    headTilt -= .105f * score.sway * drive;
    headTilt = solo.mixMark(headTilt, mark.tilt * lead, -.09f * lead, .201f * lead);
    pitch -= .09f * solo.reach;
    headTilt = mix(headTilt, .09f * weave.side - .06f * weave.lead, dodge);
    pitch = mix(pitch, -.36f - tilt - .92f * dip + .055f * p.pulse, dodge);
    mat4 head = rot(pitch - .092f * crowd - .072f * five, X) * rot(headTilt - .12f * reaction.cheer, Z) *
                rot(-.73f * (yaw + wind) + .14f * sing * p.turn, Y);
    head = blend(head, rot(-.49f - tilt, X) * rot(.49f, Z) * rot(-.18f, Y), cover);
    head = rot(.51f * solo.twist * solo.turn, Y) * head;
    gaze *= (1 - solo.turn) * (1 - .74f * dodge);
    head = rot(.16f * dodge * weave.lead, Y) * head;
    vec3 front = mat3(pelvis * spine * head) * Z;
    float look = .42f * gaze - .8f * std::abs(gaze) * atan2f(front.x, front.z);
    head = rot(clamp(look, -.6f, .6f), Y) * head;
    if (finale > 0)
        head =
            blend(head, rot(-.41f - .115f * send - tilt + .032f * p.pulse, X) * rot(-.21f + .41f * unfold, Z),
                  finale);
    if (caught > 0)
        head = blend(head, rot(-.49f - tilt, X) * rot(-.41f, Z) * rot(.08f, Y), caught);
    set("head", head);
    set("Orbit.skirt", rot(-.23f * p.turn - .19f * wind - .31f * solo.twist * solo.turn, Y) *
                           rot(.14f * roll - .09f * cover, Z) * rot(-.255f * cover - .14f * air, X));

    int frame = sing > .5f && fract(beat) > .82f ? 0 : 1;
    if (five > .4f || (cute > .5f && p.hold(3.1f, 3.7f) > .4f))
        frame = 2;
    else if (cover > .68f || cheek > .64f || reaction.cheer > .6f || listen > .52f)
        frame = 3;
    else if (cool > .55f && p.pulse > .32f)
        frame = 0;
    if (solo.style == 2 && solo.pose > .58f)
        frame = 3;
    if (reaction.palmJoy > .5f || dodge * weave.rise > .5f)
        frame = 2;
    if (caught > .5f)
        frame = 3;
    vec2 tile = vec2(frame % 2, frame / 2) * .5f;
    for (auto& part : parts)
        for (size_t k = 0; k < part.expressionUV.size(); ++k)
            part.batch.vertices[k].uv = part.expressionUV[k] + tile;
    applyExpressions(beat, energy, jump, reaction, sing, cute, cool);

    const vec3 hips = rest("hips");
    float x = height * (-step * (.035f * sing + .038f * cute + .05f * cool) +
                        .024f * cool * sinf((beat + .55f) * circleRad / 8.f));
    x += height * drive * (.013f * score.sync - .017f * chorus * score.sway);
    x = mix(x * (1 - air) * (1 - .68f * five), -.047f * height, cover);
    x = solo.mixMark(x, lead * mark.shift * height, .022f * lead * height, .057f * lead * height);
    x = mix(x, (.023f + .033f * spread) * height, finale);
    x = mix(x, (.047f + .034f * weave.low) * weave.side * height, dodge);
    vec3 travel(x, height, 0);
    std::array<Step, 2> legs;
    std::array<mat4, 2> shoes;
    for (int i : {0, 1}) {
        float s = i ? -1.f : 1.f;
        auto& leg = legs[i];
        const auto& q = leg.side = i ? "right" : "left";
        float flutter = .125f * sinf(.25f * phase - .88f) + .095f * s * (air + p.pulse) - .085f * wind;
        flutter += .24f * solo.twist * solo.turn;
        set("Orbit." + q + "Curl", rot(flutter, Z) * rot(.145f * sinf(phase - .76f) - .12f * air, X));
        vec3 upper = rest(q + "UpperLeg"), knee = rest(q + "LowerLeg"), foot = rest(q + "Foot");
        leg.pivot = hips + mat3(pelvis) * (upper - hips);
        leg.thigh = knee - upper;
        leg.shin = foot - knee;
        auto move = footwork(beat, s, sing, cute, cool);
        score.step(move, beat, s);
        solo.foot(move, s);
        // Push off the trailing foot, plant both sneakers for the low
        // weight transfer, then flick the free heel up on the last mark.
        float free = .5f * (1 - s * weave.side);
        float flick = free * weave.rise;
        move.offset = mix(move.offset, vec3(.12f * s, .14f * flick, -.13f * flick), dodge);
        move.lift = mix(move.lift, flick, dodge);
        move.toe = mix(move.toe, .64f * flick, dodge);
        move.swivel = mix(move.swivel, s * .23f, dodge);
        if (finale > 0) {
            float tuck = i ? unfold : 0;
            move.offset = mix(move.offset,
                              vec3(s * (.066f + .081f * tuck), .159f * tuck, .039f * s - .1f * tuck), finale);
            move.lift = mix(move.lift, tuck, finale);
            move.toe = mix(move.toe, .71f * tuck, finale);
            move.swivel = mix(move.swivel, .24f * s, finale);
        }
        float radius = length(leg.thigh) + length(leg.shin);
        // Change the trailing leg while grounded, halfway between leaps.
        int landing = int((beat + 1.5f) / 4.f);
        auto lead = [&](int k) { return float((s < 0) == ((k & 1) == 0)); };
        float folded = mix(lead(landing / 2), lead(landing), chorus);
        vec3 leap = mix(vec3(s * .19f, 0, .02f), vec3(s * .36f, .385f, -.23f), folded);
        leap += folded * chorus * vec3(s * (.064f + .065f * score.sway), .057f, -.035f);
        leap *= radius;
        vec3 offset = mix(move.offset * height, leap, air);
        vec3 kick = s < 0 ? vec3(-.203f, .199f, -.03f) : vec3(-.08f, 0, 0);
        leg.goal = Y * foot.y + mix(offset, kick * height, cover);
        leg.crossStep = mix(-.45f * s * air * folded, s < 0 ? 1.f : 0.f, cover);
        leg.crossStep = mix(leg.crossStep, s * .39f * weave.low, dodge);
        leg.lift = mix(mix(move.lift, folded, air), float(i), cover);
        mat4 shoe = rot(move.swivel, Y) * rot(move.toe, X);
        if (folded * air > 0)
            shoe = rot(.47f * s * air * folded, Z) * rot(-.57f * s * air * folded, Y) * shoe;
        mat4 boot = (i ? rot(-.95f, Z) * rot(1.35f, Y) : rot(.62f, Y)) * rot(.09f * s, Y) * rot(.24f * i, X);
        shoes[i] = blend(shoe, boot, cover);
        vec3 d = leg.goal - leg.pivot;
        float extension = sqrtf(std::max(0.f, radius * radius - (d.x - x) * (d.x - x) - d.z * d.z));
        travel.y = std::min(travel.y, d.y + extension);
    }
    float bend = .026f * drive * score.tilt + (.016f * sing + .034f * cute + .049f * cool) * p.pulse +
                 .009f * strength * (1 - air);
    bend = solo.mixMark(bend, solo.style == 8 ? .058f : .008f, .002f, .033f);
    bend = mix(bend, .007f + .132f * weave.low + .018f * p.pulse, dodge);
    travel.y -= height * (.007f + mix(bend, .033f - .027f * send + .005f * p.pulse, finale));
    for (int i : {0, 1}) {
        auto& leg = legs[i];
        auto [thigh, shin] = solve(leg, travel);
        set(leg.side + "UpperLeg", transpose(pelvis) * thigh);
        set(leg.side + "LowerLeg", transpose(thigh) * shin);
        set(leg.side + "Foot", transpose(shin) * shoes[i]);
    }
    // Reach in chest space so the wrist follows a turn of the shoulders.
    // Head-relative targets keep the mic off the eyes as the singer looks
    // across the room. All four lanes still return to the posed palm.
    vec3 shoulderCenter = .5f * (rest("leftUpperArm") + rest("rightUpperArm"));
    float lipOffset = bones.count("leftEye") ? .057f : melo ? .094f : .082f;
    vec3 lip(-.032f, -.032f, lipOffset + .023f);
    vec3 tip = (rest("head") - shoulderCenter) / height + mat3(head) * lip;
    float mic = sing * (1 - cover) * (1 - five) * (1 - solo.amount) * (1 - dodge);
    mic *= 1 - std::max(caught, smoothstep(0.f, .4f, t) * (1 - smoothstep(3.75f, 4.25f, t)));
    micSize = 0;
    for (int i : {0, 1}) {
        float s = i ? -1.f : 1.f;
        const std::string& q = legs[i].side;
        if (!bones.count(q + "LowerArm") || !bones.count(q + "Hand")) {
            set(q + "UpperArm", rot(s * (-.48f + .66f * p.turn), Z));
            continue;
        }
        vec3 shoulder = rest(q + "UpperArm"), elbow = rest(q + "LowerArm"), wrist = rest(q + "Hand");
        vec3 vocal = i ? tip + vec3(-.068f, -.063f, .037f) : p.call();
        if (i)
            vocal.x = -vocal.x;
        vec3 target = vocal * sing + p.idol(s) * cute + p.breakDance(s) * cool;
        // Under the vocal line only the free hand carries the motif.
        // Leave room for the cheek, heart and V sign in a LOVE phrase.
        float weight = score.amount * (.72f + .23f * chorus) * (1 - (i ? sing : 0));
        float featured = std::max({cheek, heart, listen, crowd});
        weight *= 1 - featured * (.82f - .42f * chorus);
        target = mix(target, vec3(score.hands[i]), weight);
        if (!i)
            target.x = mix(target.x, std::max(.025f, target.x), sing); // Clear the mic on a cross-body cut.
        target.x *= s;
        float free = i ? 1 - sing : 1.f;
        target.y -= free * .006f * reaction.cheer;
        float age = reaction.touch[i];
        float touch = smoothstep(.08f, .43f, age) * (1 - smoothstep(.58f, .88f, age));
        float cut = smoothstep(.3f, .76f, age);
        vec3 swing(s * (.177f + .025f * cut), .074f - .185f * cut, .149f);
        vec3 tap(.158f * s, -.047f, .168f);
        // An elbow accent punctuates the phrase without cancelling a held
        // pose or taking the microphone away during a rapid streak.
        float hit =
            touch * free * (1 - .38f * chorus) * (.29f + .245f * cool) * (1 - .85f * std::max(cheek, heart));
        float slash = mix(float(reaction.previousRoute > 0), float(reaction.route > 0), reaction.routeMix);
        target = mix(target, mix(tap, swing, slash), hit);
        target = mix(target, vec3(.183f * s, .016f + .042f * step * s, .117f), invite * .31f * free);
        // Open the free arm out to the side on takeoff. A forward reach
        // here would force the entire singer back behind the depth guard.
        vec3 reach(.192f * s, .118f + .042f * s, -.054f + .145f * s * (yaw + wind));
        // Differentiate airborne silhouettes while keeping palms swept
        // back and the face open to the audience.
        reach.y += chorus * clamp(score.hands[i].y * .95f, -.125f, .06f);
        reach.x -= s * chorus * score.hands[i].y * .26f;
        target = mix(target, reach, air * (1 - .76f * sing) * .96f * free);
        auto accent = solo.hand(s);
        target = target * (1 - solo.amount) + accent.wrist;
        vec3 clap = i ? vec3(-.126f, .043f, .209f) : vec3(.19f, -.122f, .053f);
        target = mix(target, clap, five);
        // Trace the opening with the leading arm. Sweep both hands
        // below the bar, then throw a diagonal V on the final rebound.
        float guiding = .5f * (1 + s * weave.lead);
        vec3 guard(.083f * s, -.04f + .03f * p.pulse, .119f);
        vec3 pointSide(.212f * s, .07f - .162f * weave.low, .089f);
        vec3 reachUp = mix(vec3(.16f * s, .076f, .11f), vec3(.13f * s, .18f, .065f), guiding);
        target = mix(target, mix(mix(guard, pointSide, guiding), reachUp, weave.rise), dodge);
        if (finale > 0) {
            // Compensate for the tilted stage as the wrists move forward.
            vec3 together(.053f * s, .009f + .055f * send, .15f + .088f * send);
            vec3 open(.25f * s, .083f + .043f * s, .049f);
            target = mix(target, mix(together, open, spread), finale);
        }
        target.x = clamp(target.x, -.266f, .266f);
        vec3 goal = shoulderCenter + height * target;
        float flare = mix(.44f + .34f * cool + .19f * heart, 1.17f - .67f * spread, finale);
        Arm arm(elbow - shoulder, wrist - elbow, goal - shoulder, s, flare);
        mat4 upper = arm.upper, lower = transpose(arm.upper) * arm.lower;
        vec4 greet = i ? vec4(-.754f, .04f, .21f, .12f) : vec4(1.23f, .08f, .07f, .02f);
        upper = blend(upper, rot(s * greet.x, Z) * rot(-s * greet.y, Y), cover);
        lower = blend(lower, rot(s * greet.z, Z) * rot(-s * greet.w, Y), cover);
        set(q + "UpperArm", upper);
        set(q + "LowerArm", lower);
        // Lead with the fingertips. Alternating open palms, curled paws,
        // a two-finger salute and a closed grip make the holds readable.
        float peace = cute * p.hold(6.92f, 7.56f) * (i ? 0 : 1);
        float paw = cute * p.hold(4.22f, 5.54f);
        float point = i ? 0.f : crowd;
        float gesture = score.hands[i].w * weight * (1 - five);
        if (song == 2)
            peace = std::max(peace, weight * smoothstep(.022f, .07f, score.hands[i].y) * (1 - five));
        point = std::max(point, std::max(gesture, 0.f));
        float fist = clamp(.86f * cool * (1 - weight) + .79f * paw + peace + point + std::max(0.f, -gesture) +
                               (i ? mic : 0),
                           0.f, 1.f);
        peace = peace * (1 - solo.amount) + solo.pose * (accent.shape == SoloPose::Peace);
        point = point * (1 - solo.amount) + solo.pose * (accent.shape == SoloPose::Point);
        fist = fist * (1 - solo.amount) + solo.pose * (accent.shape != SoloPose::Open);
        vec3 dir = normalize(arm.lower * vec4(s, 0, 0, 0));
        dir = mix(dir, vec3(-.26f * s, 1, .16f), std::max({cheek, point, peace}));
        dir = mix(dir, vec3(-.95f * s, .62f, 0), heart);
        dir = mix(dir, vec3(.25f * s, -.68f, .53f), paw);
        dir = mix(dir, vec3(-.17f, .89f, .2f), i ? mic : 0.f);
        dir = mix(dir, vec3(.17f * s, .97f, .25f), i ? five : 0.f);
        dir = dir * (1 - solo.amount) + accent.fingers;
        vec3 guide(s, .21f - .97f * weave.low, .13f);
        vec3 up(.28f * s, 1, .13f);
        dir = mix(dir, mix(mix(up, guide, guiding), up, weave.rise), dodge);
        peace = mix(peace, (1 - guiding) * weave.rise, dodge);
        point = mix(point, guiding * (1 - weave.rise), dodge);
        fist = mix(fist, mix(1.f, 1 - guiding, weave.rise), dodge);
        if (length(dir) < .01f)
            dir = Y;
        float roll = .2f * sinf(phase - .37f) + 1.27f * std::max({cheek, heart, i ? five : 0.f}) -
                     (i ? mic : 0) * .86f;
        roll = solo.mixMark(roll, accent.shape == SoloPose::Peace ? 1.36f : .48f, .15f, 1.43f);
        roll = mix(roll, .46f + .89f * weave.rise, dodge);
        mat4 hand = transpose(arm.lower) * aim(X * s, dir) * rot(roll, X);
        hand = blend(hand, rot(s * (i ? -.09f : -.3f), Z), cover);
        if (finale > 0) {
            // Roll the palms inward. The thumbs meet below the curled
            // fingertips and the wrists remain on their own sides.
            mat4 curve = rot(-.49f, X) * rot(2.21f * s, Z) * rot(3.3f, X);
            mat4 wave = rot(.63f * s, Z) * rot(1.33f, X);
            hand = blend(hand, transpose(arm.lower) * blend(curve, wave, unfold), finale);
        }
        set(q + "Hand", hand);
        float cup = finale * (1 - unfold);
        // VRM 0.x names the same two thumb joints one segment further along.
        set(q + (legacy ? "ThumbProximal" : "ThumbMetacarpal"), rot(-.58f * s * cup, Z) * rot(.8f * cup, X));
        set(q + (legacy ? "ThumbIntermediate" : "ThumbProximal"), rot(-.18f * s * cup, Z));
        for (const std::string finger : {"Index", "Middle", "Ring", "Little"}) {
            bool index = finger == "Index", middle = finger == "Middle";
            float curl = fist * (1 - (index ? std::max(peace, point) : middle ? peace : 0));
            float split = index ? -.27f : middle ? .27f : 0.f;
            float fan = index ? -.213f : middle ? -.051f : finger == "Ring" ? .07f : .218f;
            curl = mix(curl, .57f * (1 - unfold), finale);
            float fanAngle = mix(split * peace + solo.reach * fan, unfold * fan, finale);
            set(q + finger + "Proximal", rot(-s * (.05f + curl * .97f), Z) * rot(s * fanAngle, Y));
            set(q + finger + "Intermediate", rot(-s * (.06f + curl * 1.31f), Z));
            set(q + finger + "Distal", rot(-s * curl * .82f, Z));
        }
        if (i)
            micSize = smoothstep(.32f, .92f, mic) * placement.height();
    }
    poseCostume(*this);
    for (size_t i : order) {
        auto& n = nodes[i];
        n.world = n.local * n.motion;
        if (n.parent >= 0)
            n.world = nodes[n.parent].world * n.world;
    }
    float support = std::min(nodes[bones.at("leftFoot")].world[3].y, nodes[bones.at("rightFoot")].world[3].y);
    vec3 base = center + Y * (support - ankleY);
    const float scaleMM = placement.height() / height;
    // Spin the whole rig around its planted ankle in the plane of
    // the tilted stage. Skin, normals, note endpoints and shadows use
    // the same transform. Anchor to the solved foot for nonstandard VRMs.
    vec3 offset(x * scaleMM, 0, 0);
    if (solo.turn > 0) {
        auto foot = bones.at(lead > 0 ? "leftFoot" : "rightFoot");
        vec3 pivot = mat3(facing) * (vec3(nodes[foot].world[3]) - base);
        offset = mix(offset, -scaleMM * vec3(pivot.x, 0, pivot.z), solo.turn);
    }
    mat4 stage = shift({0, placement.y(), placement.z()}) * rot(radians(25.f), X) *
                 rot(reaction.solo.angle, Y) * shift(offset) * facing * scale(mat4(1), vec3(scaleMM)) *
                 shift(-base);
    ankles[0] = stage * nodes[bones.at("leftFoot")].world[3];
    ankles[1] = stage * nodes[bones.at("rightFoot")].world[3];
    for (int i : {0, 1}) {
        std::string side = i ? "right" : "left";
        auto wrist = bones.find(side + "Hand");
        if (wrist != bones.end()) {
            const auto& hand = nodes[wrist->second];
            hands[i] = stage * hand.world * hand.inverseBasis * vec4((i ? -.035f : .035f) * height, 0, 0, 1);
        } else {
            auto elbow = bones.find(side + "LowerArm");
            int id = elbow != bones.end() ? elbow->second : bones.at(side + "UpperArm");
            hands[i] = stage * nodes[id].world[3];
        }
    }
    if (micSize > 0) {
        const auto& skull = nodes[bones.at("head")];
        vec3 nearMouth = stage * skull.world * skull.inverseBasis * vec4(height * lip, 1);
        vec3 delta = nearMouth - hands[1];
        if (length(delta) > .001f)
            micTip = hands[1] +
                     normalize(delta) * micSize * clamp(length(delta) / placement.height(), .069f, .108f);
        else
            micSize = 0;
    }
    deform(stage);
}

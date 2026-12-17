#include "avatar.hpp"
#include "costume.hpp"
#include "avatar_source.hpp"
#include <nlohmann/json.hpp>
#include <cstring>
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
        binary[channel] = e.contains("isBinary") && e.at("isBinary") == true;
        for (const auto& b : binds) {
            if (!b.contains(owner) || !b.at(owner).is_number_unsigned() || b.at(owner) >= limit ||
                !b.contains("index") || !b.at("index").is_number_unsigned() || b.at("index") >= 65536 ||
                !b.contains("weight") || !b.at("weight").is_number() || b.at("weight") <= 0 ||
                b.at("weight") > full)
                continue;
            bound[channel] = true;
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
        preset("aa", Vowel);
    } else if (legacy && vrm.contains("blendShapeMaster")) {
        const auto& master = vrm.at("blendShapeMaster");
        auto groups = master.find("blendShapeGroups");
        if (groups != master.end() && groups->is_array() && groups->size() <= 1024) {
            static const std::map<std::string, Expression> channels{
                {"blink", Blink}, {"blink_l", Left}, {"blink_r", Right}, {"joy", Happy}, {"a", Vowel}};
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
    // Some VRM exporters leave all presets empty but retain artist-assigned
    // blendshape names, optionally prefixed by the name of a deformer.
    const bool named = !legacy && bindings.empty();
    size_t samples = 0, changes = 0;
    size_t total = 0, indices = 0, texels = 0;
    for (size_t i = 0; i < list.size(); i++) {
        auto& n = list.at(i);
        if (!n.contains("mesh"))
            continue;
        const auto meshIndex = unsigned(natural(n.at("mesh")));
        const auto& mesh = doc.at("meshes").at(meshIndex);
        auto& binds = bindings[legacy ? meshIndex : unsigned(i)];
        if (named && mesh.contains("extras") && mesh.at("extras").contains("targetNames")) {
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
                namedBind(Happy, "M_Happy");
                namedBind(Smile, "M_smile");
                if (!namedBind(Vowel, "M_A"))
                    namedBind(Vowel, "arkit_jawOpen");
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
void Avatar::applyExpressions(float beat, float energy, float jump, const Reaction& reaction) {
    if (restPoints.empty())
        return;
    float phrase = fmodf(beat, 32.f);
    auto pulse = [phrase](float t, float close, float hold, float open) {
        return smoothstep(t - close, t, phrase) * (1 - smoothstep(t + hold, t + hold + open, phrase));
    };
    float blink = 0;
    for (float t : {2.25f, 10.3f, 17.85f, 23.15f, 28.9f})
        blink += pulse(t, .13f, .06f, .21f);
    float wink = pulse(7.47f, .18f, .3f, .21f);
    float joy = std::max(pulse(15.4f, .28f, .28f, .26f), pulse(31.2f, .24f, .32f, .29f));
    wink = std::max(wink, reaction.cheer * (1 - blink));
    joy = std::max({joy, reaction.highFive, .68f * reaction.perfect});
    joy = std::max(joy, clamp(jump, 0.f, 1.f)) * (1 - std::max(blink, wink));
    float syllable = smoothstep(.05f, .38f, fract(beat)) * (1 - smoothstep(.47f, .9f, fract(beat)));
    float sing = (.33f + .32f * clamp(energy, 0.f, 1.f)) * syllable *
                 smoothstep(0.f, .25f, sinf(beat * circleRad / 8)) * (1 - joy);
    // A split pair of eyelids can substitute for a missing bilateral blink.
    float both = morphs[Blink].empty() && !morphs[Left].empty() && !morphs[Right].empty() ? blink : 0;
    float weights[Count]{
        blink, both + (morphs[Left].empty() ? 0 : wink),     both + (morphs[Left].empty() ? wink : 0), joy,
        sing,  (.42f + .55f * wink) * (1 - joy) * (1 - sing)};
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

// Alternate a diagonal reach and a two-arm star jump. Only the stage supplies
// elevation. The rig takes care of preparation, suspension and recovery.
struct Encore {
    float strength, air{}, side{}, bend{}, swivel{}, sweep{}, cheer{}, lead{}, bounce{};
    bool star{};

    Encore(float beat, float energy, float jump) {
        strength = std::max(clamp(energy, 0.f, 1.f), clamp(jump, 0.f, 1.f));
        if (strength == 0)
            return;
        // Jump already incorporates the energy envelope. Normalize it inside
        // the pose so blending with the ordinary choreography applies it once.
        air = smoothstep(0.f, 1.f, jump / strength);
        float t = std::fmod(beat + 1.4f, 8.f) - 1.4f;
        star = std::fmod(beat + 1.4f, 16.f) >= 8.f;
        side = star ? -1.f : 1.f;
        auto window = [t](float from, float peak, float to) {
            return smoothstep(from, peak, t) * (1 - smoothstep(peak, to, t));
        };
        bend = window(-.85f, -.24f, .21f) + window(.76f, 1.26f, 1.89f);
        lead = window(-.9f, .34f, 1.48f);
        // Turn from one shoulder to the other; the head counterturns to keep
        // eye contact. The side changes only while all directional cues rest.
        swivel = side * (window(1.32f, 2.32f, 3.15f) - window(2.48f, 3.39f, 4.43f));
        sweep = smoothstep(1.24f, 1.95f, t) * (1 - smoothstep(3.84f, 4.57f, t));
        cheer = smoothstep(4.f, 4.76f, t) * (1 - smoothstep(5.77f, 6.54f, t));
        bounce = sinf(beat * circleRad - .32f);
    }

    mat4 blend(const mat4& base, const mat4& target) const {
        return mat4_cast(slerp(quat_cast(base), quat_cast(target), strength));
    }

    vec4 arms(float s, float swing, bool large) const {
        // Rebound with bent elbows, then sweep both hands across the torso.
        float up = .5f + .5f * s * swing;
        vec4 arm(-.52f + .3f * up, .12f, 1.05f + .46f * bounce, .44f);
        arm = mix(arm, vec4(-.24f + .58f * s * swivel, .04f, .78f - .59f * s * swivel, .23f), sweep);
        arm = mix(arm, vec4(-.47f + 1.3f * up, .03f, 1.31f - 1.14f * up, .18f), cheer);
        arm = mix(arm, vec4(-.92f, .19f, .32f, .32f), bend);
        vec4 accent = star    ? vec4(.87f + s * .1f, -.08f, .14f, .09f)
                      : s > 0 ? vec4(.9f, .01f, .04f, .04f)
                              : vec4(-.37f, .06f, .16f, .15f);
        arm = mix(arm, accent, std::max(air, lead * .76f));
        arm.y -= (large ? .33f : .07f) + .49f * std::max(0.f, -s * swivel);
        return arm;
    }
};
} // namespace

void Avatar::pose(float beat, int song, Placement placement, float energy, float jump, const Reaction& reaction) {
    beat = std::max(0.f, beat);
    Encore encore(beat, energy, jump);
    const float power = encore.strength;
    const float phase = beat * circleRad;
    const float pulse = .5f - .5f * cosf(phase);
    const float swing = sinf(.5f * phase), sway = sinf(.25f * phase);
    const float opening = 1.f - smoothstep(1.f, 2.3f, beat);
    const float bar = std::fmod(beat, 4.f);
    // Four beats per bar, including the count-in and final cadence.
    enum Move { Wave, Reach, Pump, Fold, Sweep, Cheer, March, Spark };
    static constexpr Move sequence[] = {Wave,  Reach, Fold,  Pump,  Cheer, Sweep, Reach, March, Spark,
                                        Fold,  Wave,  March, Pump,  Sweep, Cheer, Fold,  Spark, Pump,
                                        Reach, March, Cheer, Sweep, Spark, Wave,  Pump,  Cheer};
    int measure = int(beat / 4) % 26;
    int stride = song % 2 ? 7 : 1;
    auto cue = [&](int n) { return sequence[(n * stride + song * 5) % 26]; };
    Move current = cue(measure), next = cue(measure + 1);
    float transition = smoothstep(3.1f, 4.f, bar);
    auto weight = [&](Move m) { return mix(float(current == m), float(next == m), transition); };
    float wave = weight(Wave);
    float drive = weight(Pump) + weight(March);
    float turn = weight(Sweep) + weight(Reach);
    float stepPulse = sinf(.5f * phase - .36f);
    float roll = mix(stepPulse, swing, opening);
    // The invitation covers the route change. Its release reveals the new
    // phrase, without resetting the beat or relying on a previous frame.
    const bool love = reaction.route < 0, dance = reaction.route != 0;
    const float invite = reaction.choice, five = reaction.highFive, encourage = reaction.cheer;
    const float present = std::max(invite, five);
    const float heart = love ? smoothstep(-.38f, .54f, cosf(phase * .25f - 1.95f)) : 0.f;
    const float rock = sinf(phase * .25f - .42f);
    const float chorus = .5f - .5f * cosf(phase * .125f);
    const float punch = 2.f * smoothstep(-.67f, .67f, cosf(phase * .5f + .32f)) - 1.f;
    const float beatHit = smoothstep(-.35f, .96f, cosf(phase));
    auto blend = [](const mat4& from, const mat4& to, float t) {
        return mat4_cast(slerp(quat_cast(from), quat_cast(to), t));
    };
    auto set = [&](const std::string& name, const mat4& m) {
        auto it = bones.find(name);
        if (it == bones.end())
            return;
        auto& n = nodes[it->second];
        n.motion = n.inverseBasis * m * n.basis;
    };
    // Keep the studio greeting and vary expression timing between phrases.
    // Melo greets the audience with an extended index finger and a back kick.
    // Enter and release on the beat, without freezing the secondary motion.
    float phrase = std::fmod(beat, 16.f);
    float pose = melo ? 1.f - smoothstep(1.05f, 2.f, phrase) + smoothstep(15.25f, 16.f, phrase) : 0.f;
    if (power > 0)
        pose *= 1.f - power;
    pose *= dance ? 0.f : 1.f - present;
    bool wink = pose > .68f || (bar > 3.28f && (measure & 1));
    bool happy = bar > 3.52f && bar < 3.92f && !(measure & 1);
    int frame = wink ? 3 : happy ? 2 : (measure & 1) || wave > .6f || pulse > .82f ? 1 : 0;
    if (power > .38f) {
        if (encore.air > .52f)
            frame = encore.star ? 2 : 3;
        else if (encore.cheer > .4f || encore.lead > .35f)
            frame = 1;
    }
    if (reaction.highFive > .48f || reaction.perfect > .7f)
        frame = 2;
    else if (reaction.cheer > .53f)
        frame = 3;
    else if (reaction.choice > .4f)
        frame = 1;
    vec2 tile = vec2(frame % 2, frame / 2) * .5f;
    for (auto& part : parts)
        for (size_t k = 0; k < part.expressionUV.size(); ++k)
            part.batch.vertices[k].uv = part.expressionUV[k] + tile;

    applyExpressions(beat, energy, jump, reaction);

    float accent = 1.f - opening;
    float twist = .27f * sway + accent * (.23f * turn * sway + .11f * roll);
    twist = mix(twist, .32f, pose);
    mat4 pelvis = rot(twist, Y) * rot(mix(.065f * roll, -.223f, pose), Z);
    if (power > 0) {
        float yaw = .58f * encore.swivel + .17f * encore.side * encore.lead + .11f * roll;
        float lean = -.13f * encore.side * encore.air + .082f * roll;
        pelvis = encore.blend(pelvis, rot(yaw, Y) * rot(lean, Z));
    }
    if (dance) {
        // LOVE rocks through four beats. BEAT leads each strike from the hip.
        float yaw = love ? .32f * rock * (1 - .8f * heart) : -.31f * punch;
        float lean = love ? -.12f * rock : .086f * punch;
        pelvis = blend(pelvis, rot(yaw, Y) * rot(lean, Z), 1 - .52f * encore.air);
    }
    if (present > 0)
        pelvis = blend(pelvis, rot(.14f * five, Y) * rot(.035f * roll, Z), present);
    set("hips", pelvis);
    // Pitch from the waist to bring the face ahead of the voluminous curls.
    // Counter-rotate the neck so that her eyes still meet the audience.
    float tilt = melo ? (placement.percent() > 100 ? .105f : .145f) * (1.f - .67f * pose) : 0.f;
    set("spine", rot(mix(-(.12f + .06f * turn) * roll, -.023f, pose), Z) *
                     rot(mix(.18f * cosf(phase / 2) - .19f * turn * sway, -.06f, pose), Y) *
                     rot(mix(.045f * pulse, .01f, pose) + tilt, X));
    set("head", rot(mix(-.29f + .085f * sinf(phase), -.49f, pose) - tilt, X) *
                    rot(mix(-.16f * sway + wave * .33f, .49f, pose), Z) *
                    rot(mix(-.13f * sway - .09f * turn * sway, -.18f, pose), Y));
    set("Orbit.skirt", rot(-.25f * sinf(.25f * phase - .65f) - .15f * turn * sway, Y) *
                           rot(mix(.09f * swing + .07f * drive * cosf(.5f * phase), -.09f, pose), Z) *
                           rot(-.255f * pose, X));

    auto accentJoint = [&](const std::string& name, const mat4& move) {
        auto it = bones.find(name);
        if (it == bones.end())
            return;
        const auto& n = nodes[it->second];
        set(name, encore.blend(n.basis * n.motion * n.inverseBasis, move));
    };
    if (power > 0) {
        float turn = encore.swivel;
        float lift = encore.air * encore.side;
        accentJoint("spine", rot(.17f * lift - .16f * roll, Z) * rot(.23f * turn, Y) *
                                 rot(.076f * encore.bend + tilt, X));
        accentJoint("head", rot(-.34f - tilt + .08f * encore.bounce, X) *
                                rot(.2f * lift + .1f * turn - .15f * sway, Z) * rot(-.43f * turn, Y));
        accentJoint("Orbit.skirt", rot(-.39f * turn - .18f * sway, Y) * rot(.14f * roll + .14f * lift, Z) *
                                       rot(-.16f * encore.air, X));
    }
    auto movement = [&](const std::string& name) {
        auto it = bones.find(name);
        if (it == bones.end())
            return mat4(1);
        const auto& n = nodes[it->second];
        return n.basis * n.motion * n.inverseBasis;
    };
    if (dance || present > 0 || reaction.gaze != 0 || reaction.perfect > 0 || encourage > 0) {
        mat4 spine = movement("spine"), head = movement("head");
        if (dance) {
            float lean = love ? .22f * rock : -.17f * punch;
            float pitch = love ? .032f * pulse : .135f * beatHit;
            spine = rot(lean, Z) * rot(pitch + tilt, X);
            head = rot(-.355f - tilt - pitch * .55f, X) * rot(love ? -.28f * rock : .12f * punch, Z) *
                   rot(love ? -.19f * rock : .24f * punch, Y);
        }
        if (present > 0) {
            spine = blend(spine, rot(tilt + .105f * five, X), present);
            head = blend(head, rot(-.39f - tilt - .08f * five, X) * rot(.14f * five, Z), present);
        }
        // Turn through the neck relative to the animated shoulders. Keep a
        // little of the dance tilt while looking towards the viewer.
        vec3 forward = mat3(pelvis * spine * head) * Z;
        float gaze = clamp(reaction.gaze, -1.f, 1.f);
        float yaw = .46f * gaze - std::abs(gaze) * .84f * atan2f(forward.x, forward.z);
        float nod = .11f * reaction.perfect + .12f * encourage;
        set("spine", spine);
        set("head", rot(clamp(yaw, -.65f, .65f), Y) * rot(nod, X) * rot(-.19f * encourage, Z) * head);
    }

    // Bind positions in common, forward-facing coordinates. This also works
    // when a 0.x avatar has a 180 degree root or rotated local joint axes.
    auto rest = [&](const std::string& name) {
        vec4 p(0, 0, 0, 1);
        for (int id = bones.at(name); id >= 0; id = nodes[id].parent)
            p = nodes[id].local * p;
        return mat3(facing) * (vec3(p) - center);
    };
    const vec3 hips = rest("hips");
    std::array<Step, 2> legs;
    float scaleMM = placement.height() / height;
    float x = mix(-height * (.055f * stepPulse + .022f * turn * sway), -1.85f * swing / scaleMM, opening);
    x = mix(x, -.047f * height, pose);
    // Leave room for the nearer eye when a straight arm reaches the edge.
    // The ankle goals stay on their original floor marks as the hips shift.
    if (melo)
        x *= mix(placement.percent() > 100 ? .25f : .72f, 1.f, pose);
    if (power > 0)
        x = mix(x, height * (.045f * encore.swivel - .042f * stepPulse * (1 - encore.air)), power);
    if (dance)
        x = height * (love ? .049f * rock : -.059f * punch) * (1.f - encore.air);
    if (present > 0)
        x = mix(x, -.009f * height * roll, present);
    vec3 travel(x, height, 0);
    for (int i : {-1, 1}) {
        std::string q = i == 1 ? "left" : "right";
        float s = float(i), step = std::max(0.f, s * swing);
        // Hair follows the change of direction a fraction of a beat late.
        float lag = sinf(.25f * phase - .8f);
        set("Orbit." + q + "Curl", rot(.13f * lag + .085f * s * pulse +
                                           accent * (.09f * turn * lag + .035f * stepPulse - .25f * wave),
                                       Z) *
                                       rot(.12f * sinf(phase - .55f) + .12f * drive * cosf(phase * .5f), X));
        if (power > 0) {
            float flutter = .11f * lag + .11f * (encore.air - encore.bend) * s;
            mat4 trail =
                rot(flutter - .1f * encore.swivel, Z) * rot(.16f * sinf(phase - .86f) - .11f * encore.air, X);
            accentJoint("Orbit." + q + "Curl", trail);
        }
        // Arm elevation, reach, flexion and forearm turn.
        auto arms = [&](Move pattern) -> vec4 {
            switch (pattern) {
            case Wave:
                if (s < 0)
                    return {-.33f + .15f * sway, .23f, 1.94f + .16f * sinf(phase), .22f};
                return {-.66f + .32f * sway, .28f, .22f + .24f * step, .40f};
            case Reach:
                return {.9f * s * cosf(phase / 4), .04f, .21f + .34f * step, .12f};
            case Pump:
                return {-.37f + .55f * step, .03f, 1.45f - .91f * step, .24f};
            case Fold:
                return {-1.05f + .12f * pulse, .34f, 2.34f + .16f * roll * s, .82f};
            case Sweep:
                return {-.55f + .52f * s * sway, .19f, .15f + .4f * step, .35f};
            case Cheer:
                return {.48f + .47f * pulse, -.12f, .33f + .2f * s * swing, .02f};
            case March:
                return {-.86f + .53f * step, .06f + .34f * step, .5f + .6f * step, .34f};
            case Spark:
                return {-.2f + .69f * s * sway, .03f, 1.1f + .74f * pulse, .17f};
            }
            return {};
        };
        auto arm = mix(arms(current), arms(next), transition);
        // Compensate for the torso twist on the near side of the turn.
        arm.y += accent * std::min(0.f, .65f * s * twist);
        arm = mix(arm, s > 0 ? vec4(1.23f, .08f, .07f, .02f) : vec4(-.754f, .04f, .21f, .12f), pose);
        if (placement.percent() > 100) {
            // Tuck wide reaches inside the panel, then lift the pointing hand
            // in front of the curl as the arm turns up for the greeting.
            float tuck = (.54f + .62f * pose * (1.f - pose)) * (1.f - smoothstep(.47f, 1.f, pose));
            arm.y -= melo ? tuck : .34f;
        }
        if (power > 0)
            arm = mix(arm, encore.arms(s, swing, placement.percent() > 100), power);
        if (love) {
            // Gather the sweeping arms into a heart in front of the chest.
            vec4 sweep(-.53f + .6f * s * rock + .42f * chorus, .18f, .63f + .43f * s * rock, .35f);
            arm = mix(sweep, vec4(-.53f + .1f * pulse, .75f, .59f, 1.98f), heart);
        } else if (dance) {
            // Alternate a tight elbow guard with a diagonal punch. Every
            // second pair reaches forward instead of straight out to the side.
            float strike = .5f + .5f * s * punch;
            float forward = .5f - .5f * cosf(phase * .25f);
            vec4 target(.68f - .68f * forward + .39f * chorus, .04f + .81f * forward, .22f - .15f * beatHit, .09f);
            arm = mix(vec4(-1.12f, .26f, 1.84f, .4f), target, strike);
        }
        if (dance && placement.percent() > 100)
            arm.y -= .3f * (1 - heart);
        if (dance && encore.air > 0)
            arm = mix(arm, encore.arms(s, swing, placement.percent() > 100), .78f * encore.air);
        arm.x += .13f * reaction.perfect;
        if (encourage > 0)
            arm = mix(arm, vec4(-.96f + .2f * pulse, .25f, 2.09f, .5f), .8f * encourage);
        // Follow the same beat clock as the rising note. Prepare outside the
        // face, touch at +.50 and recover before the next same-hand stroke.
        const float age = reaction.touch[i == 1 ? 0 : 1];
        const float touch = smoothstep(0.f, .39f, age) * (1.f - smoothstep(.66f, .93f, age));
        const bool slash = reaction.route > 0;
        const float cut = smoothstep(.4f, .68f, age);
        const float tap = smoothstep(.35f, .53f, age) * (1.f - smoothstep(.53f, .78f, age));
        if (touch > 0) {
            vec4 catchNote(-.16f - .32f * tap, .43f + .19f * tap, 1.05f, .26f);
            vec4 slice = mix(vec4(.48f, .23f, .56f, .27f), vec4(-.64f, .96f, .14f, .4f), cut);
            arm = mix(arm, slash ? slice : catchNote, touch);
        }
        if (invite > 0)
            arm = mix(arm, vec4(-.42f + .08f * pulse, .13f, .97f + .14f * s * reaction.gaze, .42f), invite);
        if (five > 0)
            arm = mix(arm, s < 0 ? vec4(.48f, .79f, .69f, .38f) : vec4(-.87f, .18f, .18f, .25f), five);
        mat4 upperArm = rot(s * arm.x, Z) * rot(-s * arm.y, Y);
        mat4 lowerArm = rot(s * arm.z, Z) * rot(-s * arm.w, Y);
        set(q + "UpperArm", upperArm);
        set(q + "LowerArm", lowerArm);
        set(q + "Hand", rot(s * mix(.38f * cosf(phase), (s > 0 ? -.3f : -.09f), pose), Z) *
                            rot(.32f * drive * sinf(phase) * (1.f - pose), X));

        if (power > 0) {
            float flick = .37f * cosf(phase + .46f) * (1 - encore.air);
            float wrist = mix(flick, s > 0 ? -.17f : .22f, encore.air);
            mat4 flourish = rot(s * wrist, Z) * rot(.39f * encore.bounce, X);
            accentJoint(q + "Hand", flourish);
        }
        if (dance || present > 0 || touch > 0) {
            mat4 hand = movement(q + "Hand");
            if (love) {
                mat4 inward = rot(s * .33f, Z) * rot(-s * .35f, Y);
                hand = blend(rot(.54f * s * cosf(.5f * phase), Z), inward, heart);
            } else if (dance)
                hand = rot(.12f * s * beatHit, Z) * rot(.45f * punch * s, X);
            // Imported rigs often rest palm-down. Infer the twist from
            // their finger knuckles when the optional bones are present.
            float wristRoll = 0;
            if ((touch > 0 || five > 0) && bones.count(q + "IndexProximal") && bones.count(q + "LittleProximal")) {
                vec3 span = rest(q + "IndexProximal") - rest(q + "LittleProximal");
                wristRoll = atan2f(span.z, span.y);
            }
            if (touch > 0) {
                mat4 open = rot(s * (.79f + .26f * tap), Z) * rot(s * .66f, Y) * rot(.69f - wristRoll, X);
                mat4 edge = rot(s * (.42f - .86f * cut), Z) * rot(s * .29f, Y);
                hand = blend(hand, slash ? edge : open, touch);
            }
            if (invite > 0)
                hand = blend(hand, rot(.34f * s, Z) * rot(-.37f, X), invite);
            if (five > 0 && s < 0) {
                // Melo's open right hand on screen left. Orient the fingers
                // upright and the palm towards the viewer on a 25° stand.
                mat4 palm = rot(-1.41f, Z) * rot(-.75f, Y) * rot(1.51f - wristRoll, X);
                hand = blend(hand, palm, five);
            }
            set(q + "Hand", hand);
        }
        Step& leg = legs[i == 1 ? 0 : 1];
        leg.side = q;
        leg.crossStep = s < 0 ? pose : 0.f;
        vec3 upper = rest(q + "UpperLeg"), knee = rest(q + "LowerLeg"), foot = rest(q + "Foot");
        leg.pivot = hips + mat3(pelvis) * (upper - hips);
        leg.thigh = knee - upper;
        leg.shin = foot - knee;
        // Only one shoe moves at a time. Between plants each foot travels a
        // smooth arc from its previous mark to the next, and stays there.
        float count = .5f * (beat + (i < 0 ? 1.f : 0.f));
        int number = int(count);
        float stepTime = std::min(1.f, 2.f * (count - number));
        float lift = sinf(.5f * stepTime * circleRad);
        leg.lift = lift * lift;
        auto mark = [&](int beatIndex) {
            static constexpr vec2 marks[] = {{.08f, 0},  {.115f, 0},     {.052f, -.025f}, {.09f, 0},
                                             {.054f, 0}, {.094f, .032f}, {.06f, 0},       {.13f, -.02f}};
            return marks[(beatIndex + (i < 0 ? 4 : 0) + song) % 8];
        };
        vec2 p = mix(mark(number), mark(number + 1), smoothstep(0.f, 1.f, stepTime));
        leg.goal =
            vec3(s * (p.x - .038f * turn * leg.lift) * height,
                 foot.y + height * leg.lift * (.054f + .062f * drive - .012f * turn),
                 height * (p.y + leg.lift * (-.038f - .062f * drive - .101f * turn - .098f * weight(Cheer))));
        vec3 kick = s < 0 ? vec3(-.203f, .199f, -.03f) : vec3(-.08f, 0, 0);
        leg.goal = mix(leg.goal, Y * foot.y + height * kick, pose);
        leg.lift = mix(leg.lift, s < 0 ? 1.f : 0.f, pose);
        if (power > 0) {
            // Hold the supporting ankle level for the external airborne
            // transform. The trailing heel folds up and out behind the skirt.
            float span = length(leg.thigh) + length(leg.shin);
            bool folded = s * encore.side < 0;
            float rise = folded ? .39f : 0.f;
            vec3 leap = Y * foot.y + span * vec3(s * (folded ? .38f : .2f), rise, folded ? -.23f : .02f);
            float tap = leg.lift * (1 - encore.bend);
            vec3 skip = Y * foot.y + vec3(s * (p.x + .026f * tap) * height, .19f * tap * span,
                                          p.y * height - .28f * tap * span);
            leg.goal = mix(leg.goal, mix(skip, leap, encore.air), power);
            leg.lift = mix(leg.lift, mix(tap, folded ? 1.f : 0.f, encore.air), power);
            leg.crossStep = mix(leg.crossStep, folded ? -.52f * s * encore.air : 0.f, power);
        }
        if (dance) {
            float lift = leg.lift;
            float width = love ? .069f - .055f * lift : .117f + .035f * lift;
            float rise = lift * (love ? .111f : .088f);
            float reach = lift * (love ? -.165f : -.115f);
            vec3 stepGoal = Y * foot.y + height * vec3(s * width, rise, reach);
            leg.goal = mix(stepGoal, leg.goal, std::max(encore.air, present));
        }
        float radius = length(leg.thigh) + length(leg.shin);
        vec3 d = leg.goal - leg.pivot;
        float extension = sqrtf(std::max(0.f, radius * radius - (d.x - x) * (d.x - x) - d.z * d.z));
        travel.y = std::min(travel.y, d.y + extension);
    }
    // Bend both knees into the downbeat and rise on the upbeat.
    travel.y -= (.005f + .028f * (1.f - pulse)) * height;
    if (dance)
        travel.y -= height * (1 - present) * (love ? .008f * (1 + rock) : .031f * beatHit);
    if (power > 0)
        travel.y -= power * height * (.024f * encore.bend + .005f * pulse * (1 - encore.air));
    for (auto& leg : legs) {
        float s = leg.side == "left" ? 1.f : -1.f;
        auto [thigh, shin] = solve(leg, travel);
        mat4 shoe = rot(.09f * s, Y) * rot(.24f * leg.lift, X);
        if (s < 0)
            shoe = rot(-.95f * pose, Z) * rot(1.35f * pose, Y) * shoe;
        else
            shoe = rot(.62f * pose, Y) * shoe;
        if (power > 0 && s * encore.side < 0)
            shoe = rot(.51f * s * encore.air * power, Z) * rot(-.62f * s * encore.air * power, Y) * shoe;
        set(leg.side + "UpperLeg", transpose(pelvis) * thigh);
        set(leg.side + "LowerLeg", transpose(thigh) * shin);
        set(leg.side + "Foot", transpose(shin) * shoe);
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
    mat4 stage = shift({x * scaleMM, placement.y(), placement.z()}) * rot(radians(25.f), X) * facing *
                 scale(mat4(1), vec3(scaleMM)) * shift(-base);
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
    deform(stage);
}

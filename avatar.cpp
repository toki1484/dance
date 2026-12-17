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
    for (auto name : {"hips", "head", "leftUpperArm", "rightUpperArm", "leftUpperLeg", "rightUpperLeg",
                      "leftLowerLeg", "rightLowerLeg", "leftFoot", "rightFoot"})
        check(bones.count(name) != 0);
    for (size_t i = 0; i < list.size(); i++) {
        auto& n = list.at(i);
        // Optional secondary joints on the bundled VRM, outside the humanoid rig.
        auto name = n.value("name", std::string{});
        if (name == "Orbit.leftCurl" || name == "Orbit.rightCurl" || name == "Orbit.skirt")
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
} // namespace

void Avatar::pose(float beat, int song, Placement placement) {
    beat = std::max(0.f, beat);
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
    bool wink = pose > .68f || (bar > 3.28f && (measure & 1));
    bool happy = bar > 3.52f && bar < 3.92f && !(measure & 1);
    int frame = wink ? 3 : happy ? 2 : (measure & 1) || wave > .6f || pulse > .82f ? 1 : 0;
    vec2 tile = vec2(frame % 2, frame / 2) * .5f;
    for (auto& part : parts)
        for (size_t k = 0; k < part.expressionUV.size(); ++k)
            part.batch.vertices[k].uv = part.expressionUV[k] + tile;

    float accent = 1.f - opening;
    float twist = .27f * sway + accent * (.23f * turn * sway + .11f * roll);
    twist = mix(twist, .32f, pose);
    mat4 pelvis = rot(twist, Y) * rot(mix(.065f * roll, -.223f, pose), Z);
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
        set(q + "UpperArm", rot(s * arm.x, Z) * rot(-s * arm.y, Y));
        set(q + "LowerArm", rot(s * arm.z, Z) * rot(-s * arm.w, Y));
        set(q + "Hand", rot(s * mix(.38f * cosf(phase), (s > 0 ? -.3f : -.09f), pose), Z) *
                            rot(.32f * drive * sinf(phase) * (1.f - pose), X));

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
        float radius = length(leg.thigh) + length(leg.shin);
        vec3 d = leg.goal - leg.pivot;
        float extension = sqrtf(std::max(0.f, radius * radius - (d.x - x) * (d.x - x) - d.z * d.z));
        travel.y = std::min(travel.y, d.y + extension);
    }
    // Bend both knees into the downbeat and rise on the upbeat.
    travel.y -= (.005f + .028f * (1.f - pulse)) * height;
    for (auto& leg : legs) {
        float s = leg.side == "left" ? 1.f : -1.f;
        auto [thigh, shin] = solve(leg, travel);
        mat4 shoe = rot(.09f * s, Y) * rot(.24f * leg.lift, X);
        if (s < 0)
            shoe = rot(-.95f * pose, Z) * rot(1.35f * pose, Y) * shoe;
        else
            shoe = rot(.62f * pose, Y) * shoe;
        set(leg.side + "UpperLeg", transpose(pelvis) * thigh);
        set(leg.side + "LowerLeg", transpose(thigh) * shin);
        set(leg.side + "Foot", transpose(shin) * shoe);
    }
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
    deform(stage);
}

#include "avatar/avatar.hpp"
#include <nlohmann/json.hpp>
#include <cassert>
#include <chrono>

using J = nlohmann::json;
namespace fs = std::filesystem;

// One untextured, skinned triangle. Mesh 0 lives on node 10, so interpreting a
// legacy mesh binding as a VRM 1.0 node binding cannot accidentally pass.
static J fixture() {
    auto doc = J::parse(R"({
        "asset":{"version":"2.0"},
        "nodes":[
            {"translation":[0,1,0],"children":[1,2,3,4,7]}, {"translation":[0,0.8,0]},
            {"translation":[-0.2,0.5,0]}, {"translation":[0.2,0.5,0]},
            {"translation":[-0.1,0,0],"children":[5]}, {"translation":[0,-0.5,0],"children":[6]},
            {"translation":[0,-0.4,0]},
            {"translation":[0.1,0,0],"children":[8]}, {"translation":[0,-0.5,0],"children":[9]},
            {"translation":[0,-0.4,0]}, {"mesh":0,"skin":0}
        ],
        "skins":[{"joints":[0]}],
        "buffers":[{"byteLength":132}],
        "bufferViews":[{"buffer":0,"byteLength":132}],
        "accessors":[
            {"bufferView":0,"componentType":5126,"count":3,"type":"VEC3"},
            {"bufferView":0,"byteOffset":36,"componentType":5126,"count":3,"type":"VEC3"},
            {"bufferView":0,"byteOffset":72,"componentType":5126,"count":3,"type":"VEC3"},
            {"bufferView":0,"byteOffset":108,"componentType":5121,"count":3,"type":"VEC4"},
            {"bufferView":0,"byteOffset":120,"componentType":5121,"count":3,"type":"VEC4","normalized":true}
        ],
        "meshes":[{"primitives":[{"attributes":{"POSITION":0,"JOINTS_0":3,"WEIGHTS_0":4},
                                   "targets":[{"POSITION":1},{"POSITION":2}]}]}],
        "extensions":{"VRM":{"blendShapeMaster":{"blendShapeGroups":[
            null, {"presetName":1}, {"presetName":"joy","binds":false},
            {"presetName":"blink","isBinary":true,"binds":[
                null, {"mesh":10,"index":0,"weight":100}, {"mesh":0,"index":0,"weight":200},
                {"mesh":0,"index":0,"weight":50}]},
            {"presetName":"blink_l","binds":[{"mesh":0,"index":0,"weight":30}]},
            {"presetName":"blink_r","binds":[{"mesh":0,"index":0,"weight":60}]},
            {"presetName":"joy","binds":[{"mesh":0,"index":0,"weight":75}]},
            {"presetName":"a","binds":[{"mesh":0,"index":1,"weight":100}]}
        ]}}}
    })");
    auto& bones = doc["extensions"]["VRM"]["humanoid"]["humanBones"];
    for (auto name : {"hips", "head", "leftUpperArm", "rightUpperArm", "leftUpperLeg", "leftLowerLeg",
                      "leftFoot", "rightUpperLeg", "rightLowerLeg", "rightFoot"})
        bones.push_back({{"bone", name}, {"node", bones.size()}});
    return doc;
}

static void writeModel(const fs::path& file, const J& doc) {
    const float vertices[][9] = {{-.2f, -1, 0, .2f, -1, 0, 0, 1, 0},
                                 {0, 0, 0, 0, 0, 0, .08f, 0, 0},
                                 {0, 0, 0, 0, 0, 0, 0, 0, .1f}};
    const uint8_t skin[24] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 255, 0, 0, 0, 255, 0, 0, 0, 255, 0, 0, 0};
    std::string json = doc.dump();
    while (json.size() % 4)
        json += ' ';
    uint32_t size = uint32_t(json.size());
    uint32_t header[] = {0x46546c67, 2, 28 + size + 132, size, 0x4e4f534a};
    uint32_t bin[] = {132, 0x004e4942};
    std::ofstream out(file, std::ios::binary);
    auto write = [&](const auto& a) { out.write(reinterpret_cast<const char*>(a), sizeof(a)); };
    write(header);
    out << json;
    write(bin);
    write(vertices);
    write(skin);
    out.close();
    assert(out);
}

int main() {
    auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    auto file = fs::temp_directory_path() / ("orbit-avatar-" + std::to_string(stamp) + ".vrm");
    auto doc = fixture();
    writeModel(file, doc);
    Avatar avatar;
    avatar.load(file);
    assert(avatar.legacy);
    auto face = [&](float beat, float joy = 0.f) {
        Reaction reaction;
        reaction.palmJoy = joy;
        avatar.pose(beat, 0, {}, 0, 0, reaction);
        return avatar.parts.at(0).points.at(2).p;
    };
    auto near = [](float a, float b) { return std::abs(a - b) < 1e-5f; };
    assert(near(face(2.15f).x, 0)); // binary blink still below threshold
    assert(near(face(2.25f).x, .04f));
    assert(near(face(7.5f).x, .024f));
    assert(near(face(15.4f).x, .06f));
    assert(near(face(.4f).z, .033f));
    assert(near(face(0).x, 0));

    // A high five overrides a blink or sung vowel, then gives the face back.
    assert(near(face(2.25f, 1).x, .06f));
    assert(near(face(.4f, 1).z, 0));
    assert(near(face(.4f, .5f).z, .0165f));
    assert(near(face(.4f).z, .033f));

    // A broken replacement must leave both the mesh and its bindings usable.
    doc["nodes"][10]["skin"] = 9;
    writeModel(file, doc);
    bool rejected = false;
    try {
        avatar.load(file);
    } catch (const std::exception&) {
        rejected = true;
    }
    assert(rejected && near(face(2.25f).x, .04f));

    // Without bilateral blink, both eyelid presets participate.
    doc["nodes"][10]["skin"] = 0;
    doc["extensions"]["VRM"]["blendShapeMaster"]["blendShapeGroups"][3]["binds"] = nullptr;
    writeModel(file, doc);
    avatar.load(file);
    assert(near(face(2.25f).x, .072f));

    // The same geometry in 1.0 uses node 10 and a fractional weight.
    auto& ext = doc["extensions"];
    auto& modern = ext["VRMC_vrm"];
    for (const auto& bone : ext["VRM"]["humanoid"]["humanBones"])
        modern["humanoid"]["humanBones"][bone.at("bone").get<std::string>()]["node"] = bone.at("node");
    ext.erase("VRM");
    modern["expressions"]["preset"]["blink"]["morphTargetBinds"] =
        J::parse(R"([{"node":10,"index":0,"weight":0.25}])");
    writeModel(file, doc);
    avatar.load(file);
    assert(!avatar.legacy && near(face(2.25f).x, .02f));
    assert(near(face(2.25f, 1).x, .02f)); // no smile available

    // An empty preset can still have named smiling eyes and mouth, as in XYNA.
    auto named = doc;
    named["extensions"]["VRMC_vrm"]["expressions"]["preset"]["happy"] = J::object();
    named["meshes"][0]["extras"]["targetNames"] = {"face.E_Smile", "face.M_Happy"};
    writeModel(file, named);
    avatar.load(file);
    auto smile = face(2.25f, 1);
    assert(near(smile.x, .08f) && near(smile.z, .1f));
    assert(near(face(2.25f).x, .02f));

    modern["expressions"]["preset"]["happy"]["morphTargetBinds"] =
        J::parse(R"([{"node":10,"index":0,"weight":0.75}])");
    writeModel(file, doc);
    avatar.load(file);
    assert(near(face(2.25f, 1).x, .06f));
    assert(near(face(2.25f, .5f).x, .04f));
    assert(near(face(2.25f).x, .02f));

    // Encode the vowels as distinct depths on the same mouth vertex. Doubling
    // each weight leaves room for dynamics without overlapping the ranges.
    struct Vowel {
        const char *legacy, *modern;
        float beat, weight;
    };
    constexpr Vowel vowels[] = {{"a", "aa", 6.6f, .05f}, {"i", "ih", 9.7f, .1f}, {"u", "ou", 5.2f, .2f},
                                {"e", "ee", 5.9f, .4f}, {"o", "oh", 8.3f, .8f}};
    auto legacy = fixture();
    auto& groups = legacy["extensions"]["VRM"]["blendShapeMaster"]["blendShapeGroups"];
    groups = J::array();
    for (const auto& v : vowels) {
        J group{{"presetName", v.legacy}};
        group["binds"].push_back({{"mesh", 0}, {"index", 1}, {"weight", v.weight * 100}});
        groups.push_back(group);
        modern["expressions"]["preset"][v.modern]["morphTargetBinds"].push_back(
            {{"node", 10}, {"index", 1}, {"weight", v.weight}});
    }
    for (const auto* model : {&legacy, &doc}) {
        writeModel(file, *model);
        avatar.load(file);
        for (const auto& v : vowels) {
            float z = face(v.beat).z;
            assert(z > .05f * v.weight && z <= .1f * v.weight);
            assert(near(face(v.beat).z, z)); // paused frame
            assert(near(face(7.8f).z, 0));   // breath between phrases
            assert(near(face(v.beat).z, z)); // seek back to the syllable
        }
    }
    fs::remove(file);
}

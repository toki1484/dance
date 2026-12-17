#pragma once
#include "avatar.hpp"

// XYNA's bell skirt has twelve radial chains, starting at the front and
// circling toward her left. Drive them from the solved thigh directions in
// pelvis space, so seeks and the two eye passes see the same fabric pose.
inline void poseCostume(Avatar& avatar) {
    auto& bones = avatar.bones;
    auto root = bones.find("skirtAll_jnt");
    if (root == bones.end() || avatar.nodes[root->second].parent != bones.at("hips"))
        return;

    std::array<std::array<int, 2>, 12> panels;
    std::string name = "skirtA1_jnt";
    for (int i = 0; i < 12; ++i) {
        name[5] = char('A' + i);
        int parent = root->second;
        for (int k = 0; k < 2; ++k) {
            name[6] = char('1' + k);
            auto joint = bones.find(name);
            if (joint == bones.end() || avatar.nodes[joint->second].parent != parent)
                return;
            panels[i][k] = parent = joint->second;
        }
    }
    auto thigh = [&](const char* leg) {
        const auto& n = avatar.nodes[bones.at(leg)];
        return mat3(n.basis * n.motion * n.inverseBasis) * -Y;
    };
    const vec3 left = thigh("leftUpperLeg"), right = thigh("rightUpperLeg");
    for (int i = 0; i < 12; ++i) {
        const float angle = i * circleRad / 12;
        vec3 radial(sinf(angle), 0, cosf(angle));
        auto projected = [&](vec3 v) { return atan2f(dot(radial, v), -v.y); };
        float bend = mix(projected(right), projected(left), smoothstep(-.75f, .75f, radial.x));
        if (i == 0 || i == 6)
            bend = std::max(projected(left), projected(right));
        // Keep the waistband close and let the hem follow the lifted knee.
        float flare = clamp(bend - .1f, 0.f, 1.3f);
        for (int k = 0; k < 2; ++k) {
            auto& joint = avatar.nodes[panels[i][k]];
            joint.motion =
                joint.inverseBasis * rot((k ? .75f : .25f) * flare, cross(radial, Y)) * joint.basis;
        }
    }
}

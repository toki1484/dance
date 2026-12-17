#pragma once
#include <glm/glm.hpp>
#include <cmath>

struct Footwork {
    glm::vec3 offset;
    float lift, toe, swivel;
};

// All styles share the same support leg. Left travels on counts 1 and 3,
// right on 2 and 4. Every bar ends in the same stance so a change of phrase
// (or a seek) needs no history and never blends two airborne feet.
inline Footwork footwork(float beat, float side, float sing, float cute, float cool) {
    const float phrase = glm::mod(beat, 16.f);
    const bool reverse = glm::mod(phrase, 8.f) >= 4.f;
    const bool answer = phrase >= 8.f;
    const bool outside = reverse ? side < 0 : side > 0;
    const float count = glm::mod(phrase, 4.f) - (side < 0 ? 1.f : 0.f);
    const bool home = count >= 2.f;
    const float t = home ? count - 2.f : count;
    // Floor marks store lateral distance, depth and turnout (radians)
    // in shoe-local coordinates. Mirror the result only once, at the end.
    const glm::vec3 rest(.073f, 0.f, .09f);
    Footwork result{{0.f, 0.f, 0.f}, 0.f, 0.f, 0.f};
    auto add = [&](float weight, glm::vec3 mark, float rise, float lift, float toe) {
        result.offset += weight * glm::vec3(side * mark.x, rise, mark.y);
        result.lift += weight * lift;
        result.toe += weight * toe;
        result.swivel += weight * side * mark.z;
    };
    auto arc = [&](float start, float peak, float end) {
        return glm::smoothstep(start, peak, t) * (1.f - glm::smoothstep(peak, end, t));
    };
    auto step = [&](float weight, glm::vec3 land, float start, float peak, float end, glm::vec3 sweep,
                    float height, float toe) {
        float progress = glm::smoothstep(start, end, t);
        auto mark = glm::mix(rest, land, home ? 1.f - progress : progress);
        float up = arc(start, peak, end);
        add(weight, mark + up * sweep, height * up, up, toe * up);
    };

    // Vocal line: open to one side, draw the other foot in for a soft touch,
    // then linger in the pose before unwinding. Answer with a diagonal reach.
    if (sing > 0.f) {
        glm::vec3 land = outside ? glm::vec3(.126f, answer ? .043f : .006f, .24f)
                                 : glm::vec3(.024f, answer ? -.031f : -.012f, .06f);
        bool hold = home && side > 0;
        step(sing, land, hold ? .29f : .04f, hold ? .59f : .44f, hold ? .96f : .85f,
             {outside ? .009f : -.006f, -.034f, .08f}, outside ? .043f : .056f, .26f);
    }

    if (cute > 0.f) {
        if (outside == answer) {
            // Rock up onto the ball of the shoe, turning the heel out.
            // Solve for the ankle around a stationary toe, not the reverse.
            float up = home ? arc(.04f, .43f, .88f) : .66f * arc(.01f, .24f, .45f) + arc(.48f, .70f, .96f);
            // Blend the angles before solving the pivot so even a partial
            // heel raise keeps the toe on the floor.
            float pitch = .45f * up * cute, yaw = rest.z - .32f * up * cute;
            constexpr float length = .09f, ankle = .04f;
            float reach = length * std::cos(pitch) - ankle * std::sin(pitch);
            float rise = length * std::sin(pitch) + ankle * (std::cos(pitch) - 1.f);
            add(cute, rest, 0.f, .38f * up, 0.f);
            result.offset += glm::vec3(side * (length * std::sin(rest.z) - reach * std::sin(yaw)), rise,
                                       length * std::cos(rest.z) - reach * std::cos(yaw));
            result.swivel += side * (yaw - rest.z);
            result.toe += pitch;
        } else {
            // Ribbon flick behind the skirt; land toe-in, then brush the
            // instep past the other ankle on the way back to neutral.
            bool flick = home == answer;
            glm::vec3 sweep = flick ? glm::vec3(.047f, -.167f, .38f) : glm::vec3(-.022f, -.072f, -.19f);
            step(cute, {.041f, .012f, -.16f}, .045f, flick ? .48f : .36f, .92f, sweep, flick ? .164f : .088f,
                 flick ? .71f : .42f);
        }
    }

    if (cool > 0.f) {
        // Plant the outside sneaker early and keep it fixed through the
        // lunge. The free foot marks two offbeat hits, then snaps forward.
        const glm::vec3 wide(.159f, answer ? -.031f : .032f, .34f);
        const glm::vec3 close(.053f, answer ? .036f : -.027f, .04f);
        if (outside) {
            step(cool, wide, home ? .17f : .01f, home ? .55f : .32f, home ? .91f : .69f,
                 {-.007f, -.078f, .15f}, .087f, .37f);
        } else if (home == answer) {
            const glm::vec3 tap(.104f, -.035f, .18f);
            bool second = t >= .5f;
            auto from = home ? close : rest, to = home ? rest : close;
            float start = second ? .52f : .015f, end = second ? .965f : .455f;
            float up = arc(start, .5f * (start + end), end);
            auto mark = glm::mix(second ? tap : from, second ? to : tap, glm::smoothstep(start, end, t));
            mark.y -= .031f * up;
            add(cool, mark, .043f * up, .56f * up, .21f * up);
        } else {
            step(cool, close, .085f, .57f, .945f, {.015f, .059f, -.17f}, .112f, -.23f);
        }
    }
    return result;
}

#pragma once
#include "highway.hpp"

// Motion in panel millimetres, shared by the two eyes. The dancer has a
// separate airborne offset while the moving platform keeps its contact plane.
struct Show : Highway {
    float energy = 0, jump = 0;
    vec3 floorShift{}, singerShift{};
    struct Bounds {
        float left = 0, right = 0, top = 0, front = -100, clearance = 100;
    } bounds;

    void rehearse(const Game& game, bool playing) {
        energy = playing ? game.live.power(beat) : 0.f;
        float t = (std::remainder(beat - .5f, 8.f)) / .73f;
        jump = smoothstep(.32f, 1.f, energy) * std::max(0.f, 1.f - t * t);
    }
    void measure(const Avatar& dancer) {
        bounds = {};
        // Preserve side clearance for both eyes at a 385 mm viewing distance,
        // including off-axis views. Reuse these limits in each layout.
        for (auto& part : dancer.parts)
            for (auto& v : part.batch.vertices) {
                auto p = v.p;
                float edge = std::max(.26f * p.z, -.08f * p.z);
                bounds.left = std::max(bounds.left, -p.x + edge);
                bounds.right = std::max(bounds.right, p.x + edge);
                bounds.top = std::max(bounds.top, p.y + .25f * std::max(0.f, p.z));
                bounds.front = std::max(bounds.front, p.z);
                bounds.clearance = std::min(bounds.clearance, .46631f * (p.y + 68.04f) - p.z);
            }
    }
    void travel(Placement placement) {
        const float theta = (beat - .5f) * circleRad / 8;
        float amount = energy * (placement.depth == 0 ? .56f : 1.f);
        // Carve a wide figure eight. Every other pass through the centre
        // rises from the back of the stage toward the viewer.
        float across = sinf(theta) * (.93f + .13f * cosf(theta));
        float wave = cosf(theta);
        float launch = std::max(0.f, wave);
        // Keep the far end of the orbit behind the panel even on the near
        // preset. Use the actual posed fingers, hair and shoes for both eyes.
        float retreat = .5f * (1.f - wave) * std::max(0.f, placement.slide());
        float forward = amount * (6.f * wave - 2.f + 5.f * launch * launch - retreat) +
                        (placement.depth == 0 ? 2.f : 5.2f) * jump;
        float room = std::min(placement.frontLimit() - bounds.front - .35f,
                              bounds.clearance + .46631f * (lift - 5.f * energy) - .35f);
        float z = std::min(forward, room);
        float margin = std::max(z * .26f, -z * .08f);
        float x = across * energy * (wide ? 46.f : 12.4f);
        if (!wide) {
            // An outstretched hand can be on either side of the moving body.
            // Project both edges, even on the way back to the centre.
            float low = bounds.left + margin - 33.45f;
            float high = 33.45f - bounds.right - margin;
            if (low <= high) {
                // Round the final few mm before the edge.
                float zone = std::min(2.5f, (high - low) * .25f);
                auto cushion = [zone](float d) {
                    if (zone < .001f)
                        return std::max(0.f, d);
                    if (d >= zone)
                        return d;
                    float v = std::max(0.f, d + zone);
                    return .25f * v * v / zone;
                };
                x = low + cushion(x - low);
                x = high - cushion(high - x);
            } else
                x = (low + high) * .5f;
        }
        float rise = energy * (2.2f * sinf(theta * 2.f) - 1.6f) - mix(.46631f, .24f, energy) * z;
        float ceiling = (wide ? 54.7f : 55.5f) - bounds.top - .25f * std::max(0.f, z);
        float air = jump * (placement.depth == 0 ? 7.f : wide ? 11.f : 10.f);
        float y = lift + rise + .52f * air;
        if (energy)
            y = clamp(y, lift - 5.f, std::max(lift - 5.f, ceiling));
        singerShift = vec3(x, y, z);
        // Lift perpendicular to the stand, keeping the shoe shadows on the
        // same patch of the moving deck through take-off and landing.
        floorShift = singerShift - standUp * air;
    }
    // Orbiting light trails wrap behind and in front of the skirt. The
    // camera and note timing never move with the performer.
    void lightShow(Placement place) {
        if (energy < .005f)
            return;
        const float orbit = smoothstep(.2f, .58f, energy);
        const float wings = smoothstep(.43f, .79f, energy);
        const float finale = smoothstep(.68f, 1.f, energy);
        const float scale = place.percent() * .01f;
        vec3 feet = floorShift + vec3(0, place.y(), place.z());
        vec3 hub = singerShift + vec3(0, place.y() + scale * 28, place.z() + 11);
        float cycle = circleRad * beat / 8;
        vec3 halo = hub - Z * 27.f;
        lights.halo(halo, 56, 57, 0x9040ff, energy * .6f);
        lights.halo(halo + Y * 9.f, 29, 32, 0xff8dcc, energy * .33f);
        // A pair of sweeping fans follow the moving stage, not the HUD.
        for (int side : {-1, 1}) {
            Color hue = side < 0 ? ice : bloom;
            vec3 base = feet + X * float(side * 9) - Z * 15.f;
            for (int k = 0; k < 5; k++) {
                float f = (k + 1) / 6.f;
                float angle = side * (.11f + 1.08f * f + .17f * cosf(cycle * 2 + f));
                vec3 axis(sinf(angle), cosf(angle), -.12f), right(axis.y, -axis.x, 0);
                auto tip = base + axis * 97.f;
                lights.fade(base - right * .8f, base + right * .8f, tip + right * 7.f, tip - right * 7.f,
                            rgba(hue, (.1f + .15f * pulse) * energy), rgba(hue, 0));
                lights.line(base, tip, .38f, rgba(k % 2 ? white : hue, .32f * energy));
            }
            if (orbit > 0) {
                // Each strand has a bright leader, a fine core and a tapering bloom.
                auto at = [&](float v) {
                    float a = beat * 1.55f + side * 1.57f - v * 2.92f;
                    float r = scale * (17.8f + 2.9f * v + 2.f * jump);
                    return hub + vec3(cosf(a) * r, -9.3f + side * 6.8f * cosf(a) + 4.8f * sinf(a) - v * 5.f,
                                      18.8f * sinf(a));
                };
                for (int i = 0; i < 44; i++) {
                    float u = i / 44.f;
                    vec3 a = at(u), b = at((i + 1) / 44.f);
                    Batch& out = a.z > hub.z + 5.f ? glow : accents;
                    float bright = orbit * (1.f - u);
                    out.line(a, b, 1.95f, rgba(hue, .42f * bright));
                    out.line(a, b, .46f + .4f * jump, rgba(snow, .91f * bright));
                    if (i % 3 == 0)
                        out.halo(a, 3.f, 3.f, hue, .24f * bright);
                }
                vec3 lead = at(0);
                auto& out = lead.z > hub.z + 5.f ? glow : accents;
                sparkle(out, lead, 2.6f * orbit, white, orbit);
                out.halo(lead, 6, 6, hue, .77f * orbit);
            }
            if (wings > 0) {
                // Faceted feathers open on the beat. Their edges fan back
                // in depth, while the actor stays crisp in front of them.
                for (int j = 0; j < 8; j++) {
                    float u = j / 7.f;
                    float a = 1.06f - 1.54f * u + .16f * pulse + .15f * sinf(beat * 1.57f);
                    vec3 dir(side * cosf(a), sinf(a), -.34f);
                    vec3 cross(-side * dir.y, side * dir.x, 0);
                    float size = (wide ? 35.f : 24.f) * (1.f - .4f * u) * (.84f + .20f * pulse + .26f * jump);
                    vec3 root = hub + vec3(5.f * side, 6.f - 7.f * u, -12);
                    vec3 tip = root + dir * size;
                    vec3 elbow = mix(root, tip, .52f);
                    vec3 l = elbow + cross * 1.84f, r = elbow - cross * 1.84f;
                    vec3 color = mix(vec3(rgba(hue)), vec3(rgba(gold)), u * .76f);
                    lights.tri(root, l, tip, vec4(color, .42f * wings));
                    lights.tri(root, r, tip, vec4(color, .18f * wings));
                    lights.line(l, tip, .35f, rgba(snow, .65f * wings));
                    lights.halo(tip, 4, 4, hue, .52f * wings);
                    sparkle(lights, tip, (j % 2 ? 1.25f : .75f), snow, wings);
                }
            }
        }
        if (finale <= 0)
            return;
        // Spinning confetti travels through the panel at the sides. Cut off
        // before the judgement line and leave a clear zone around the face.
        for (int i = 0; i < 96; i++) {
            float f = fract(beat * (.16f + .021f * (i % 5)) + .618034f * i);
            int s = i % 2 ? 1 : -1;
            float angle = i * 2.39996f + f * 2;
            float span = wide ? 72.f : 27.f;
            vec3 p = mix(hub, vec3(s * (span + 14.f * cosf(angle)), 16 + 27 * sinf(angle), 0), sqrtf(f));
            p.y += 11.f * sinf(3.14159f * f);
            p.z = -24.f + 49.f * f;
            float alpha =
                finale * std::min(1.f, 5 * f * (1 - f)) * smoothstep(11.f, 22.f, std::abs(p.x - hub.x));
            if (alpha < .01f || p.y < -10)
                continue;
            Color colors[] = {gold, ice, bloom, lime, snow};
            Color c = colors[i % 5];
            auto& out = p.z > hub.z ? glow : accents;
            if (i % 4 == 0) {
                sparkle(out, p, (.7f + 1.85f * f), c, alpha);
                out.halo(p, 5, 5, c, alpha * .57f);
            } else {
                vec3 a = radial(angle + 8 * f) * (.61f + 1.2f * f);
                vec3 b = vec3(-a.y, a.x, 0) * (.29f * cosf(angle * 3 + beat));
                out.quad(p - a - b, p + a - b, p + a + b, p - a + b, rgba(c, alpha));
            }
        }
        float t = std::fmod(beat, 8.f);
        if (t < 2.f) {
            float r = 9 + 34 * t;
            for (int k = 0; k < 18; k++) {
                float a = circleRad * k / 18 + t * .35f;
                float opacity = finale * (1 - .5f * t);
                auto q = halo + Z * (t * 17);
                Color c = k % 2 ? gold : ice;
                segment(lights, q, r, 1.4f, a, .29f, rgba(c, opacity * .74f), 1, 8);
                sparkle(lights, q + radial(a) * r, 2.1f, c, opacity);
            }
        }
    }
};

#pragma once
#include "show.hpp"

// A successful note returns from the keyboard to the performing hand.
// Project the same curve through both eyes. All positions are panel mm.
struct Volley : Show {
    vec3 trajectory(int lane, vec3 palm, float u) const {
        u = clamp(u, 0.f, 1.f);
        auto p = mix(point(lane, 1), palm, u);
        float arch = 4 * u * (1 - u);
        float side = lane < 2 ? -1.f : 1.f;
        p.x += side * (wide ? 13.f : 5.f) * arch;
        p.y += 5 * arch;
        p.z = std::min({p.z + 10 * arch, maxDepth, (p.y + 62.f) * .46631f});
        float limit = half() - 3.75f - (half() + 64) * std::max(0.f, p.z) / 350;
        p.x = clamp(p.x, -limit, limit);
        return mix(p, palm, smoothstep(.8f, 1.f, u));
    }

    // A tiny bevelled eighth note, lit on the leading edge.
    void flyingNote(vec3 p, float r, Color hue, float tilt, float opacity) {
        auto x = radial(tilt) * r, y = radial(tilt + circleRad * .25f) * r;
        auto foot = p - y * .56f - x * .30f;
        auto head = foot + x * .49f + y * 1.5f;
        front.ring(foot, r * .57f, r * .57f, rgba(hue, opacity), 20, tilt, .76f);
        front.ring(foot + Z * .12f, r * .39f, r * .39f, rgba(white, opacity), 20, tilt, .75f);
        front.line(foot + x * .4f, head, r * .24f, rgba(white, opacity));
        front.quad(head - x * .1f, head + x * .64f - y * .26f, head + x * .58f - y * .68f,
                   head - x * .1f - y * .37f, rgba(hue, opacity));
        front.line(head, head + x * .63f - y * .26f, .12f * r, rgba(white, opacity));
    }
    void returnNote(int lane, vec3 palm, float t, Color hue) {
        float fade = 1 - smoothstep(1.f, 1.32f, t);
        if (fade <= 0)
            return;
        auto q = trajectory(lane, palm, t);
        for (int i = 1; i <= 12; ++i) {
            float w = 1 - i / 13.f;
            auto tail = trajectory(lane, palm, t - i * .024f);
            glow.line(tail, q, 2.f * w, rgba(hue, .38f * w * fade));
            front.line(tail, q, .52f * w, rgba(snow, .84f * w * fade));
            q = tail;
        }
        if (t >= 1)
            return;
        auto p = trajectory(lane, palm, t);
        float size = (wide ? 3.25f : 2.45f) * (.75f + .25f * sinf(t * 3.14159f));
        float strength = smoothstep(5.f, 10.f, distance(face, vec2(p)));
        halo(glow, p, 3 * size, 3 * size, hue, .82f * strength);
        front.ring(p, size * 1.16f, size * 1.16f, rgba(0x1d1947, .81f * strength));
        front.ring(p, size * 1.19f, size * .1f, rgba(hue, strength));
        flyingNote(p, size, hue, (lane < 2 ? 1 : -1) * (.18f + .43f * sinf(t * circleRad)), strength);
    }
    void impact(vec3 palm, int hand, int route, float age, Color hue) {
        float t = clamp(age / .68f, 0.f, 1.f);
        float fade = (1 - smoothstep(.3f, 1.f, t)) * smoothstep(5.f, 10.f, distance(face, vec2(palm)));
        if (fade <= 0)
            return;
        float side = hand ? -1.f : 1.f;
        float spread = 1 - (1 - t) * (1 - t);
        halo(glow, palm, 7, 7, hue, .65f * fade);
        if (route > 0) {
            vec3 dir = normalize(vec3(side, -.85f, .34f));
            for (int i = 0; i < 2; ++i) {
                auto a = palm + dir * (i ? 1.f : -1.f);
                a.z = std::min(maxDepth, a.z);
                auto b = palm + dir * ((i ? 1 : -1) * (4.f + 8.f * spread));
                b.z = std::min(maxDepth, b.z);
                if (room(b).x < 1)
                    continue;
                glow.line(a, b, 2.2f * fade, rgba(ice, .76f * fade));
                front.line(a, b, .63f * fade, rgba(snow, fade));
            }
        }
        for (int i = 0; i < 9; i++) {
            float angle = circleRad * i / 9 + t * .64f;
            auto out = radial(angle);
            auto p = palm + out * (2.1f + spread * (5.f + (i % 3) * 2.f));
            p.z = std::min(maxDepth - .6f, p.z + spread * (3 + i));
            float a =
                fade * smoothstep(1.f, 3.9f, room(p).x) * smoothstep(6.f, 11.f, distance(face, vec2(p)));
            if (p.y > 47 || a <= .01f)
                continue;
            Color tint = jewel(i % 2 ? hue : snow, i);
            if (route < 0 && i % 2 == 0)
                emblem(front, p, 1.6f * (1 - t * .55f), true, a);
            else if (route > 0) {
                auto sideAxis = vec3(-out.y, out.x, 0);
                front.tri(p + out * 1.85f, p - out * 1.22f + sideAxis * .59f,
                          p - out * .88f - sideAxis * .48f, rgba(tint, a));
            } else
                sparkle(glow, p, 1.27f, tint, a);
        }
    }
    void volleys(const Game& g) {
        for (int hand = 0; hand < 2; ++hand) {
            const auto& stroke = g.strokes[hand];
            float age = fx.touch[hand];
            if (age < 0 || !stroke.lanes)
                continue;
            auto palm = palms[hand] + singerShift;
            palm.z = std::min(maxDepth - .15f, palm.z + .15f);
            Color hue = stroke.route < 0 ? 0xff65b2 : stroke.route > 0 ? ice : lemon;
            for (int lane = 0; lane < 4; ++lane)
                if (stroke.lanes & (1u << lane))
                    returnNote(lane, palm, age / float(Game::Stroke::contact), hue);
            bool offered = solo.reach >= .35f && solo.offers(hand ? -1 : 1);
            if (!offered && age >= Game::Stroke::contact)
                impact(palm, hand, stroke.route, age - float(Game::Stroke::contact), hue);
        }
    }
};

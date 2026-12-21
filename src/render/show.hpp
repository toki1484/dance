#pragma once
#include "highway.hpp"

// Motion in panel millimetres, shared by the two eyes. The dancer has a
// separate airborne offset while the moving platform keeps its contact plane.
struct Show : Highway {
    float energy = 0, jump = 0, chorus = 0;
    float steps = 0, spotlight = 0;
    ChorusMove solo;
    vec3 floorShift{}, singerShift{};
    std::array<vec3, 2> palms{};
    vec2 face{};
    float maxDepth = 26;
    void showReaction(const Reaction& reaction, bool prism) {
        fx = reaction;
        prismActive = prism;
        // Let the step flow into the next phrase without a second
        // automatic leap while the knees are straightening.
        jump *= 1 - smoothstep(0.f, .20f, std::max(fx.weave.amount, fx.weave.finish));
    }
    struct Bounds {
        float left = 0, right = 0, top = 0, front = -100, clearance = 100;
    } bounds;

    void rehearse(const Game& game, bool playing) {
        energy = playing ? game.live.power(beat) : 0.f;
        chorus = playing ? game.chorusAt(beat) : 0.f;
        solo = playing ? game.soloAt(beat) : ChorusMove{};
        steps = playing ? game.palm.steps(game.palmPoseBeat()) : 0;
        float age = playing ? game.palm.age(game.palmPoseBeat()) : -1;
        spotlight = smoothstep(0.f, .67f, age) * (1 - smoothstep(3.47f, 4.25f, age));
        float t = std::remainder(beat - .5f, 8.f) / .73f;
        float regular = smoothstep(.32f, 1.f, energy) * std::max(0.f, 1.f - t * t);
        jump = (regular * (1 - chorus) + (.77f + .23f * energy) * solo.jump) * (1 - spotlight);
    }
    void measure(const Avatar& dancer) {
        bounds = {};
        palms = dancer.hands;
        // Preserve side clearance for both eyes at a 385 mm viewing distance,
        // including off-axis views. Reuse these limits in each layout.
        auto include = [&](vec3 p) {
            float edge = std::max(.26f * p.z, -.08f * p.z);
            bounds.left = std::max(bounds.left, -p.x + edge);
            bounds.right = std::max(bounds.right, p.x + edge);
            bounds.top = std::max(bounds.top, p.y + .25f * std::max(0.f, p.z));
            bounds.front = std::max(bounds.front, p.z);
            bounds.clearance = std::min(bounds.clearance, .46631f * (p.y + 68.04f) - p.z);
        };
        for (const auto& part : dancer.parts)
            for (const auto& v : part.batch.vertices)
                include(v.p);
        // Include both ends of the mic in the per-eye safety envelope.
        if (dancer.micSize > 0) {
            vec3 delta = dancer.micTip - dancer.hands[1];
            if (length(delta) > .00001f) {
                vec3 base = dancer.hands[1] - .065f * dancer.micSize * normalize(delta);
                for (float side : {-1.f, 1.f}) {
                    vec3 extra(side, 1.f, 1.f);
                    include(dancer.micTip + extra * .025f * dancer.micSize);
                    include(base + extra * .014f * dancer.micSize);
                }
            }
        }
    }
    void travel(Placement placement, float wallFocus = 0) {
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
        // Back up before an invitation. The torso leads the hand by a
        // fraction of a beat, then stays close until the fingers withdraw.
        // Keep a spin near the centre and let its supporting foot pivot.
        const float drive = mix(energy, .72f + .28f * energy, chorus);
        const float scale = placement.depth == 0 ? .56f : 1.f;
        const float advance =
            24.f * solo.approach - 11.f * solo.retreat + 14.f * solo.pose + 25.f * solo.jump;
        float stageZ = mix(-11.f + 4.f * wave, -9.f, solo.turn);
        stageZ = mix(stageZ, -12.f, std::max(solo.approach, solo.pose));
        forward = mix(forward, scale * (.79f + .21f * energy) * (stageZ + advance), chorus);
        // The whole platform moves, including the contact shadows. Keep
        // the performer centred while her hands form the final heart.
        forward = mix(forward + scale * steps * 5.3f, scale * 14.f, spotlight);
        across *= (1 - spotlight) * (1 - .12f * steps);
        across *= 1 - std::max({solo.turn, solo.approach, .82f * solo.pose, .9f * solo.jump});
        float room = std::min(placement.frontLimit() - bounds.front - .35f,
                              bounds.clearance + .46631f * (lift - 5.f * drive) - .35f);
        // Reaches can already graze the front plane. Reserve some travel
        // on early offers. The reserve covers differences in arm poses
        // even when the far preset reduces the platform travel.
        room -= 2.f * std::max(0.f, 2.f - steps) * solo.approach;
        // The artist leads the incoming wall. Bring the actual posed mesh
        // forward, preserving the depth preset and both optical clearances.
        const float lead = placement.depth == 0 ? 13.f : placement.depth == 1 ? 21.f : 25.f;
        forward = mix(forward, std::max(forward, lead - bounds.front), wallFocus);
        across *= 1 - .68f * wallFocus * (1 - chorus);
        // Save the last stretch of depth for the fourth clear. Approach
        // the measured limit with both feet and the moving floor together.
        const auto& w = fx.weave;
        float hold = smoothstep(7.5f, 8.f, w.count) * (1 - smoothstep(9.7f, 10.85f, w.count));
        float reserve = 4.5f * smoothstep(8.f, 8.85f, w.count);
        forward = mix(forward, lead - bounds.front + scale * (2.5f * w.drive - reserve),
                      std::max(w.amount, hold * (1 - chorus)));
        forward = mix(forward, room, w.finish);
        float z = std::min(forward, room);
        float margin = std::max(z * .26f, -z * .08f);
        float x = across * drive * (wide ? 46.f + 10.f * chorus : 12.4f + 2.4f * chorus);
        // A little lateral travel on the beat. Most of the movement
        // comes from the dancer's feet and hips on the platform.
        x = mix(x, w.side * (wide ? 9.f : 2.f) * (1.f + .85f * w.drive), w.amount);
        x *= 1 - w.finish;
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
        float rise =
            drive * (2.2f * sinf(theta * 2.f) * (1 - solo.turn) - 1.6f) - mix(.46631f, .24f, drive) * z;
        float ceiling = (wide ? 54.7f : 55.5f) - bounds.top - .25f * std::max(0.f, z);
        float air = jump * (placement.depth == 0 ? 7.f : wide ? 11.f : 10.f) * (1.f + .33f * chorus);
        float y = lift + rise + .52f * air;
        if (drive)
            y = clamp(y, lift - 5.f * drive, std::max(lift - 5.f * drive, ceiling));
        singerShift = vec3(x, y, z);
        face = vec2(x, y + placement.y() + .8f * placement.height());
        maxDepth = placement.frontLimit() - .25f;
        // Lift perpendicular to the stand, keeping the shoe shadows on the
        // same patch of the moving deck through take-off and landing.
        floorShift = singerShift - standUp * air;
    }
    // A forward-moving shock wave starts at the skinned right palm.
    // The open middle leaves the hand visible even at peak brightness.
    void highFiveBurst(float age) {
        vec3 palm = singerShift + palms[1];
        palm.z = std::min(palm.z + .45f, maxDepth);
        float alpha = fx.highFive;
        Color hue = routeColor(ice);
        halo(glow, palm, 9.f, 9.f, hue, alpha * .57f);
        halo(glow, palm, 9.f, 1.2f, snow, .84f * alpha);
        float reach = 1 - expf(-3.2f * age);
        for (int i = 0; i < 24; ++i) {
            float a = (i + reach) * circleRad / 24;
            auto axis = radial(a);
            vec3 p = palm + axis * (4.f + 7.f * reach);
            p.z = std::min(maxDepth, p.z + 2.f * reach);
            auto color = jewel(i % 2 ? hue : gold, i / 3);
            if (room(p).x > 3.2f && room(p).y > 3.2f && p.y < 47)
                segment(glow, palm + Z * (p.z - palm.z), 4.f + 7.f * reach, .57f, a - .112f, .224f,
                        rgba(snow, alpha * smoothstep(8.f, 12.f, distance(face, vec2(p)))), 1, 3);
            vec3 star = palm + axis * (5.f + (8 + i % 5 * 2) * reach);
            star.z = std::min(maxDepth, p.z + 8.f * reach * sinf(3 * a));
            float fade = smoothstep(0.f, 3.f, std::min({room(star).x, room(star).y, 49.f - star.y}));
            fade *= smoothstep(9.f, 14.f, distance(face, vec2(star)));
            if (!fade)
                continue;
            sparkle(glow, star, fade * (i % 3 ? 1.28f : 2.52f), color, alpha * fade);
            halo(glow, star, 5, 5, color, .53f * alpha * fade);
        }
    }
    // LOVE petals turn on a raised centre fold. Two curved satin ribbons
    // swoop up from the sides of the deck, each carrying a train of hearts.
    void petals(float power) {
        for (int side : {-1, 1}) {
            auto at = [&](float t) {
                float a = 6.f * t + beat * .62f + side * .83f;
                return vec3(side * (wide ? 53 + 19 * sinf(a) : 23 + 4 * sinf(a)), -12 + 69 * t,
                            -27 + 19 * cosf(a));
            };
            auto edge = [&](float t) {
                float a = t * 10.f + beat * .71f;
                return at(t) + vec3(3.42f * cosf(a), -.94f, 4.84f * sinf(a));
            };
            for (int i = 0; i < 40; ++i) {
                float u = i / 40.f, v = (i + 1) / 40.f;
                float a = power * sinf(3.14159f * u);
                auto hue = jewel(rose, i / 5);
                lights.fade(at(u), at(v), edge(v), edge(u), rgba(hue, .72f * a), rgba(bloom, .18f * a));
                lights.line(at(u), at(v), .32f, rgba(0xffddbc, .86f * a));
            }
            for (int j = 0; j < 5; ++j) {
                float u = fract(.18f * beat + .2f * j);
                vec3 p = at(u);
                float a = power * sinf(3.14159f * u);
                emblem(lights, p, 1.45f + .3f * (j % 3), true, a);
                lights.halo(p, 7, 7, rose, .83f * a);
            }
        }
        for (int i = 0; i < 36; ++i) {
            float t = fract(i * .618034f + beat * (.088f + .013f * (i % 4)));
            float a = i * 2.4f + t * 9.f;
            int s = i % 2 ? 1 : -1;
            vec3 p(s * (wide ? 44 + 48 * sinf(a * .34f) : 22 + 5 * sinf(a)), 49 - 58 * t, -16 + t * 35);
            float fade = power * sinf(3.14159f * t) * smoothstep(0.f, 4.f, room(p).x);
            fade *= smoothstep(10.f, 21.f, std::abs(p.x - singerShift.x));
            if (fade <= .02f)
                continue;
            vec3 v = radial(a) * (1.31f + .18f * (i % 4));
            vec3 w = vec3(v.y, -v.x, 0) * (.45f * cosf(a * 1.45f)) + Z * .64f;
            auto& out = p.z > 3.f ? glow : lights;
            auto tint = jewel(i % 3 ? rose : 0xffac9e, i);
            out.tri(p - v, p + w, p + v, rgba(tint, fade));
            out.tri(p - v, p - w, p + v, rgba(0xffceda, .71f * fade));
        }
    }
    void lasers(float power) {
        // A second moving bank sweeps across the fixed bank on the offbeat.
        for (int side : {-1, 1}) {
            vec3 p(side * (wide ? 88 : 28), -19, -42);
            for (int i = 0; i < 7; ++i) {
                float phase = beat * 1.57f + .37f * i;
                float sweep = .59f + .27f * cosf(phase) + .13f * pulse;
                vec3 tip = p + vec3(-side * (wide ? 142 : 64) * sweep, 50 + i * 11, -36 + i * 7);
                auto c = jewel(i % 3 ? aqua : blue, i);
                float a = power * (.48f + .52f * pulse);
                lights.fade(p - X, p + X, tip + X * 3.f, tip - X * 3.f, rgba(c, .24f * a), rgba(c, 0));
                lights.line(p, tip, .22f, rgba(c, .63f * a));
            }
            for (int i = 0; i < 4; ++i) {
                float t = fract(.34f * beat + .25f * i);
                vec3 q(side * (wide ? 39 + t * 44 : 20 + t * 5), -3 + 53 * t, -25 + t * 27);
                float a = power * sinf(3.14159f * t);
                emblem(lights, q, 2.f + pulse, false, a);
                lights.halo(q, 6, 6, aqua, a * .65f);
            }
        }
    }
    void routeShow(const Game& game) {
        if (fx.route) {
            float power = .78f + .22f * fx.perfect;
            if (fx.route < 0)
                petals(power);
            else
                lasers(power);
        }
        if (fx.highFive > 0)
            highFiveBurst(std::max(0.f, beat - float(game.flash)));
        float age = beat - float(game.linkAt);
        if (age < 0 || age >= 2)
            return;
        // Two interlocked rings tilt from the back of the stage towards
        // the viewer, with opposing glints running round their rims.
        for (int side : {-1, 1}) {
            auto at = [&](float a) {
                float r = 8.f + 11.5f * (1.f - expf(-2.2f * age));
                return vec3(r * (cosf(a) + .47f * side), 18.f + sinf(a) * r * .78f,
                            -13 + age * 10.f + side * 11.f * sinf(a + .66f));
            };
            for (int k = 0; k < 64; ++k) {
                float a = circleRad * k / 64;
                vec3 p = at(a), q = at(a + circleRad / 64);
                auto& out = p.z > 0 && std::abs(p.x - singerShift.x) > 12 ? glow : lights;
                float alpha = 1 - smoothstep(.6f, 2.f, age);
                Color c = jewel(side < 0 ? gold : routeColor(aqua), k / 8);
                out.line(p, q, 1.19f, rgba(c, .68f * alpha));
                out.line(p, q, .31f, rgba(snow, alpha));
            }
            auto p = at(side * (age * 5.f + .33f));
            sparkle(glow, p, std::min(2.64f, room(p).x), snow, 1 - .5f * age);
            halo(glow, p, 7, 7, gold, 1 - .5f * age);
        }
    }
    // The risers launch a pair of gold pyrotechnic fans on every downbeat.
    // The moving sparks start behind the risers and clear the panel in front.
    // Keep the trails behind the performer and the tips outside the play field.
    void chorusFountains(float power) {
        const float phase = std::fmod(beat, 4.f);
        const float liftOff = smoothstep(0.f, .26f, phase) * (1.f - smoothstep(.34f, 1.58f, phase));
        for (int side : {-1, 1}) {
            const float span = wide ? 77.f : 22.f;
            vec3 source(side * span, -8.f, -42.f);
            if (liftOff > 0) {
                halo(lights, source, wide ? 18.f : 8.f, 22.f, lemon, liftOff * power);
                for (int lane = -2; lane <= 2; ++lane) {
                    vec3 end = source + vec3((wide ? 11.f : 2.75f) * lane, 54 - std::abs(lane) * 5.f, -17);
                    vec3 rim = X * (wide ? 2.5f : 1.25f);
                    lights.fade(source - X * .5f, source + X * .5f, end + rim, end - rim,
                                rgba(white, liftOff * power * .52f), rgba(gold, 0));
                }
            }
            for (int k = 0; k < 22; ++k) {
                float u = (phase - .073f * k) / 2.44f;
                if (u <= 0 || u >= 1)
                    continue;
                float amplitude = std::sin(u * 3.14159f);
                float drift = sinf(k * 7.1f);
                auto path = [&](float t) {
                    float arc = 4 * t * (1 - t);
                    return source + vec3(drift * (wide ? 15.f : 4.f) * arc,
                                         (34.f + 14.f * sinf(k * 1.11f)) * arc + 8 * t,
                                         (maxDepth + 39.f) * t);
                };
                vec3 p = path(u);
                float a = power * amplitude * (1 - .68f * fx.choice);
                float r = (.86f + .44f * (k % 3)) * amplitude;
                if (room(p).x < r + .45f || room(p).y < r + .45f)
                    continue;
                Color hue = jewel(k % 3 ? gold : routeColor(side > 0 ? ice : bloom), k);
                auto base = path(std::max(0.f, u - .084f));
                // A tapered streak follows the parabolic path. Once in front,
                // stay away from the singer and the head-position cue.
                auto& layer = p.z > 0 ? glow : lights;
                if (p.z > 0) {
                    a *= smoothstep(11.f, 17.f, std::abs(p.x - singerShift.x));
                    a *= smoothstep(11.f, 17.f, distance(vec2(p), face));
                }
                if (a < .01f)
                    continue;
                layer.tri(base, p - X * .31f, p + X * .31f, rgba(hue, .81f * a));
                sparkle(layer, p, r, snow, a);
                halo(layer, p, 3.5f * r, 3.5f * r, hue, .58f * a);
            }
        }
    }

    // Two ribbons follow the turn at waist height. Only the near tips
    // pass in front of the performer, below the shoulders.
    void turnRibbons(Placement place) {
        const vec3 waist = singerShift + vec3(0, place.y() + .45f * place.height(), place.z() + 11.f);
        for (int side : {-1, 1}) {
            Color tint = jewel(side > 0 ? gold : songs[solo.style].accent, side + 2);
            auto path = [&](float t) {
                float a = solo.angle + (side < 0 ? .5f * circleRad : 0) - solo.hand * t * 3.6f;
                return waist + vec3(18.f * sinf(a), 8.f - 13.f * t - 3.4f * cosf(a), 17.f * cosf(a));
            };
            vec3 p = path(0);
            for (int k = 1; k <= 32; ++k) {
                float t = k / 32.f;
                vec3 q = path(t);
                float alpha = solo.turn * (1 - t);
                bool inFront = p.z > waist.z + 1;
                if (room(p).x > 1.4f && room(q).x > 1.4f && p.z < maxDepth - 1 && q.z < maxDepth - 1) {
                    auto& ribbon = inFront ? glow : lights;
                    ribbon.line(p, q, .28f + 1.04f * alpha, rgba(tint, .51f * alpha));
                    ribbon.line(p, q, .23f, rgba(snow, .76f * alpha));
                    if (k == 1)
                        sparkle(ribbon, p, 1.36f, snow, solo.turn);
                }
                p = q;
            }
        }
    }

    // A small constellation opens around each offered palm, leaving the
    // fingers and the eyes clear. Do not draw a flat target over the model.
    void invitation() {
        float a = smoothstep(.45f, 1.f, solo.reach);
        for (int i : {0, 1}) {
            float s = i ? -1.f : 1.f;
            if (!solo.offers(i ? -1 : 1))
                continue;
            vec3 p = singerShift + palms[i];
            Color tint = jewel(songs[solo.style].accent, i);
            for (int k = 0; k < 6; ++k) {
                float r = (3.8f + .57f * (k % 3)) * (.68f + .32f * a);
                float phi = k * circleRad / 6 + s * beat * .95f;
                vec3 point = p + vec3(r * cosf(phi), r * sinf(phi), -1.85f + 1.4f * sinf(phi * 2));
                float size = .62f + .43f * cosf(beat * circleRad + k * 1.7f);
                auto space = room(point);
                if (std::min(space.x, space.y) < size || point.z > maxDepth || point.y > 48.f)
                    continue;
                sparkle(glow, point, size, k % 2 ? snow : gold, a * .93f);
                halo(glow, point, 2.8f * size, 2.8f * size, tint, a * .5f);
            }
        }
    }

    // One comet per clear on each wrist. On the last accent they fan
    // out to the sides and pass forward, away from the face and keys.
    void weaveLights(Placement place) {
        const auto& w = fx.weave;
        if (w.drive <= 0 && w.finish <= 0)
            return;
        const vec3 centre = singerShift + vec3(0, place.y() + .55f * place.height(), place.z());
        for (int side : {-1, 1}) {
            vec3 hand = singerShift + palms[side > 0 ? 0 : 1];
            for (int i = 0; i < 4; ++i) {
                float strength = std::max(clamp(3 * w.drive - i, 0.f, 1.f), w.finish);
                if (strength <= 0)
                    continue;
                Color tint = i >= 2 ? gold : (side < 0 ? ice : bloom);
                float phase = beat * 2.4f + i * circleRad / 3;
                auto path = [&](float t) {
                    float a = phase - t * 2.5f;
                    float r = 4.6f + t * 2.8f;
                    vec3 orbit = hand + vec3(side * (2 + r * cosf(a)), r * sinf(a), 3 * cosf(a) - 7 * t);
                    float spread = 1.06f - .5f * i;
                    float radius = (wide ? 32.f : 22.f) + 2 * pulse - 11 * t;
                    vec3 fan = centre + vec3(side * (7 + radius * cosf(spread)),
                                             4 + radius * sinf(spread) - 8 * t, 12 - 23 * t);
                    vec3 p = mix(orbit, fan, w.finish);
                    p.z = std::min({p.z, maxDepth - 1, .46631f * (p.y + 63)});
                    return p;
                };
                vec3 p = path(0);
                for (int j = 0; j < 12; ++j) {
                    vec3 q = path((j + 1) / 12.f);
                    float edge = std::min({room(p).x, room(q).x, 50 - p.y, p.y + 20});
                    float alpha = strength * (1 - j / 12.f) * smoothstep(0.f, 3.f, edge);
                    auto& batch = std::abs(p.x - face.x) > 14 ? glow : lights;
                    if (alpha > 0) {
                        batch.line(p, q, .34f + .66f * alpha, rgba(tint, .74f * alpha));
                        if (!j) {
                            float size = .96f + w.finish * .95f;
                            halo(batch, p, 3 * size, 3 * size, tint, .56f * alpha);
                            sparkle(batch, p, size, snow, alpha);
                        }
                    }
                    p = q;
                }
            }
        }
    }

    // Orbiting light trails wrap behind and in front of the skirt. The
    // camera and note timing never move with the performer.
    void lightShow(Placement place) {
        weaveLights(place);
        if (chorus > .005f) {
            if (solo.turn > .005f)
                turnRibbons(place);
            if (solo.reach > .45f)
                invitation();
            float power = 1 - .75f * std::max(solo.turn, solo.reach);
            chorusFountains(chorus * power * (.72f + .28f * energy));
        }
        if (energy < .005f)
            return;
        const float orbit = smoothstep(.2f, .58f, energy);
        const float wings = smoothstep(.43f, .79f, energy) * (fx.route && !prismActive ? .55f : 1.f);
        const float finale = smoothstep(.68f, 1.f, energy) * (fx.route ? .56f : 1.f);
        const float scale = place.percent() * .01f;
        vec3 feet = floorShift + vec3(0, place.y(), place.z());
        vec3 hub = singerShift + vec3(0, place.y() + scale * 28, place.z() + 11);
        float cycle = circleRad * beat / 8;
        vec3 rear = hub - Z * 32.f;
        lights.halo(rear, 56, 57, routeColor(0x9040ff, 1), energy * .38f);
        lights.halo(rear + Y * 9.f, 29, 32, routeColor(0xff8dcc), energy * .23f);
        // A pair of sweeping fans follow the moving stage, not the HUD.
        for (int side : {-1, 1}) {
            Color hue = routeColor(side < 0 ? ice : bloom, side > 0);
            vec3 base = feet + X * float(side * 9) - Z * 15.f;
            for (int k = 0; k < (fx.route ? 3 : 5); k++) {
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
                    vec3 p = hub + vec3(cosf(a) * r, -9.3f + side * 6.8f * cosf(a) + 4.8f * sinf(a) - v * 5.f,
                                        18.8f * sinf(a));
                    p.z = std::min({p.z, maxDepth, .46631f * (p.y + 65.f)});
                    return p;
                };
                for (int i = 0; i < 44; i++) {
                    float u = i / 44.f;
                    vec3 a = at(u), b = at((i + 1) / 44.f);
                    Batch& out = a.z > hub.z + 5.f ? glow : accents;
                    float space = std::min(room(a).x, room(b).x);
                    if (space < 1.f)
                        continue;
                    float bright = orbit * (1.f - u) * smoothstep(1.f, 3.f, space);
                    out.line(a, b, 1.95f, rgba(jewel(hue, i / 6), .54f * bright));
                    out.line(a, b, .46f + .4f * jump, rgba(snow, .91f * bright));
                    if (i % 3 == 0)
                        halo(out, a, 3.f, 3.f, hue, .24f * bright);
                }
                vec3 lead = at(0);
                auto& out = lead.z > hub.z + 5.f ? glow : accents;
                float size = std::min(2.6f * orbit, room(lead).x);
                if (size > 0)
                    sparkle(out, lead, size, white, orbit);
                halo(out, lead, 6, 6, hue, .77f * orbit);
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
                    vec3 root = hub + vec3(5.f * side, 6.f - 7.f * u, -24);
                    vec3 tip = root + dir * size;
                    vec3 elbow = mix(root, tip, .52f);
                    vec3 l = elbow + cross * 1.84f, r = elbow - cross * 1.84f;
                    Color facet = jewel(hue, j);
                    vec3 color = mix(vec3(rgba(facet)), vec3(rgba(gold)), u * .38f);
                    lights.tri(root, l, tip, vec4(color, .42f * wings));
                    lights.tri(root, r, tip, vec4(color, .18f * wings));
                    lights.line(l, tip, .35f, rgba(snow, .65f * wings));
                    lights.halo(tip, 4, 4, facet, .52f * wings);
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
            if (alpha < .01f || p.y < -10 || p.y > 46 || room(p).x < 2.6f)
                continue;
            Color colors[] = {gold, ice, bloom, lime, snow};
            Color c = jewel(routeColor(colors[i % 5], i), i);
            auto& out = p.z > hub.z ? glow : accents;
            if (i % 4 == 0) {
                sparkle(out, p, (.7f + 1.85f * f), c, alpha);
                halo(out, p, 5, 5, c, alpha * .57f);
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
                auto q = rear + Z * std::min(t * 17, -rear.z);
                Color c = jewel(routeColor(k % 2 ? gold : ice, k), k);
                segment(lights, q, r, 1.4f, a, .29f, rgba(c, opacity * .74f), 1, 8);
                sparkle(lights, q + radial(a) * r, 2.1f, c, opacity);
            }
        }
    }
};

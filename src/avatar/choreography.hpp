#pragma once
#include "footwork.hpp"
#include "performance.hpp"

// A paired wrist score in the moving shoulder frame. Marks are fractions
// of standing height and are mirrored for the second hand. Signed finger
// accents interpolate from a fist (-1) through an open hand to a point (+1).
struct Choreography {
    struct Mark {
        float x, y, z, fingers;
    };
    struct Count {
        Mark lead, answer;
    };
    struct Routine {
        float sweep, sway, heel;
        unsigned accents; // Offbeat hits during the chorus, from the first count.
        Count counts[8];
    };
    static constexpr Mark hip{.117f, -.16f, .056f, 0}, low{.20f, -.126f, .067f, 0},
        side{.252f, .0f, .046f, 0}, diagonal{.213f, .122f, .046f, 1}, high{.117f, .191f, .034f, 1},
        crown{.053f, .165f, .081f, 0}, cheek{.09f, .038f, .092f, 0}, ear{.128f, .064f, .043f, 0},
        chest{.045f, -.046f, .126f, 0}, offer{.13f, -.027f, .191f, 0}, crossUp{-.053f, .036f, .135f, 0},
        crossDown{-.042f, -.066f, .16f, 0}, pull{.15f, -.079f, .105f, -1}, jab{.099f, .003f, .206f, -1},
        up{.161f, .13f, .087f, -1}, square{.20f, .079f, .063f, -1}, box{.202f, -.073f, .068f, -1},
        wheel{.103f, .027f, .151f, -1}, down{.109f, -.095f, .151f, -1}, floor{.161f, -.179f, .083f, 1};
    static constexpr Routine routines[] = {
        // Lemon Orbit: trace a complete circle with both hands.
        {.95f,
         .75f,
         .10f,
         0x55,
         {{chest, chest},
          {low, low},
          {side, side},
          {diagonal, diagonal},
          {crown, crown},
          {ear, ear},
          {offer, offer},
          {hip, hip}}},
        // Poolside FM: send a wave from one shoulder to the other.
        {1.f,
         .96f,
         .065f,
         0x22,
         {{low, side},
          {side, diagonal},
          {ear, side},
          {chest, low},
          {side, hip},
          {diagonal, low},
          {side, ear},
          {low, chest}}},
        // Peach Radio: frame a wink, then open out like a flower.
        {.63f,
         .68f,
         .142f,
         0xaa,
         {{hip, cheek},
          {cheek, hip},
          {cheek, cheek},
          {chest, chest},
          {offer, offer},
          {ear, ear},
          {diagonal, hip},
          {cheek, chest}}},
        // Velvet Sky: sustain a long reach while the other hand rests on the heart.
        {1.f,
         .62f,
         .047f,
         0x44,
         {{low, chest},
          {side, chest},
          {diagonal, chest},
          {high, chest},
          {high, chest},
          {ear, offer},
          {chest, side},
          {hip, low}}},
        // Bubble Rush: pop alternating high and low targets.
        {.56f,
         .78f,
         .128f,
         0xff,
         {{jab, pull}, {pull, up}, {up, pull}, {pull, jab}, {up, up}, {pull, pull}, {jab, up}, {up, jab}}},
        // Moon Taxi: turn a wheel, brake and swing out to the left.
        {.77f,
         1.f,
         .081f,
         0x92,
         {{wheel, down},
          {down, wheel},
          {wheel, down},
          {wheel, wheel},
          {pull, pull},
          {offer, offer},
          {side, crossDown},
          {low, hip}}},
        // Pixel Picnic: lock the elbows into a sequence of right angles.
        {.44f,
         .58f,
         .094f,
         0x5a,
         {{square, box},
          {box, box},
          {box, square},
          {square, square},
          {wheel, down},
          {up, down},
          {down, up},
          {box, square}}},
        // Star Relay: pass the light across the chest, then throw it.
        {.69f,
         .92f,
         .152f,
         0x49,
         {{low, diagonal},
          {offer, ear},
          {chest, crossDown},
          {chest, chest},
          {ear, hip},
          {high, floor},
          {diagonal, low},
          {side, offer}}},
        // Neon Comet: diagonal cuts with a crossed guard on the backbeat.
        {.55f,
         .88f,
         .108f,
         0xaa,
         {{crossUp, crossDown},
          {diagonal, low},
          {low, diagonal},
          {pull, pull},
          {crossDown, crossUp},
          {floor, high},
          {high, floor},
          {side, low}}},
        // Supernova: compress at the sternum, burst outward, then overhead.
        {.53f,
         1.f,
         .16f,
         0x77,
         {{pull, pull},
          {chest, chest},
          {side, side},
          {up, up},
          {crossUp, crossDown},
          {low, low},
          {diagonal, diagonal},
          {high, high}}}};
    static_assert(std::size(routines) == std::size(songs));

    const Routine& routine;
    vec4 hands[2];
    unsigned accents;
    int pickup;
    float amount, chorus, sync, sway, tilt;
    Choreography(float beat, int song, const Reaction& r) : routine(routines[std::clamp(song, 0, 9)]) {
        chorus = clamp(r.chorus, 0.f, 1.f);
        amount = smoothstep(4.f, 4.9f, beat);
        int variation = r.variant;
        accents = routine.accents ^ ((variation & 8) ? 0xffu : 0u);
        pickup = 2 * (variation & 3);
        // Mirror successive eights. Evaluate the next count with its own
        // handedness so the last sweep connects directly into the repeat.
        float time = std::max(0.f, beat - 4.f) + .5f + pickup;
        int n = int(time);
        float t = time - n;
        auto flipped = [&](int k) { return ((k / 8) ^ (variation >> 2)) & 1; };
        auto mark = [&](int k, int hand) {
            auto& pair = routine.counts[k % 8];
            Mark m = hand == flipped(k) ? pair.lead : pair.answer;
            return vec4(m.x, m.y, m.z, m.fingers);
        };
        float move = smoothstep(1.f - routine.sweep, 1.f, t);
        float attack = smoothstep(.14f, .94f, t);
        float hit = chorus * ((accents >> (n % 8)) & 1);
        float rebound = 4.f * attack * (1 - attack) * hit;
        for (int i : {0, 1}) {
            auto a = mark(n, i), b = mark(n + 1, i);
            auto target = mix(a, b, mix(move, attack, chorus * .65f));
            // A quick pickup brings the hands toward the ribs before the
            // following extension. Keep the lifted wrist out of the face.
            target = mix(target, vec4(.135f, -.05f, .138f, -1), .41f * rebound);
            target.z += .014f * 4 * move * (1 - move);
            hands[i] = target;
        }
        float phase = beat * circleRad;
        sync = amount * (sinf(.5f * phase - .62f) + .5f * rebound) * routine.sway;
        sway = amount * clamp((hands[0].y - hands[1].y) * 4.f, -1.f, 1.f);
        tilt = amount * (.28f + chorus * .72f) * (.5f - .5f * cosf(2 * phase - .1f));
    }

    // Foot accents only affect the unweighted shoe between two floor marks.
    // Some tracks pick up the heel twice, others kick through the same count.
    void step(Footwork& shoe, float beat, float s) const {
        float count = mod(beat + (s < 0 ? 1.f : 0.f), 2.f);
        if (count >= 1.f || amount == 0)
            return;
        float up = sin(circleRad * .5f * count);
        up *= up;
        int bit = (int(beat) + 4 + pickup) % 8;
        bool quick = (accents >> bit) & 1;
        float doubleStep = sin(circleRad * count);
        float pulse = quick ? doubleStep * doubleStep : up;
        float weight = amount * (.24f + .59f * chorus);
        float raise = routine.heel * (1 + .2f * chorus);
        shoe.offset.y = mix(shoe.offset.y, raise * pulse, weight);
        shoe.offset.x += s * (routine.sway - .62f) * .10f * up * weight;
        shoe.offset.z += weight * (-raise * .91f * pulse - up * shoe.offset.z);
        shoe.toe = mix(shoe.toe, (.3f + raise * 2) * pulse, weight);
        shoe.lift = mix(shoe.lift, pulse, weight);
        shoe.swivel += s * .24f * weight * up * doubleStep;
    }
};

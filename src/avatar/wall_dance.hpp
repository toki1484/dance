#pragma once
#include "footwork.hpp"
#include "game/reaction.hpp"
#include <algorithm>
#include <iterator>

// Eight counts of footwork woven into the song's existing wrist score.
// The pickup is count zero. No input, hit or miss restarts a movement.
struct WallDance {
    enum Step { Glide, Cross, Flick, Kick, Tap, Knee, Lock, Sweep };
    enum Gesture { Base, Halo, Wave, Cheek, Bloom, Sky, Punch, Wheel, Square, Gather, Slash, Burst };
    struct Phrase {
        Step steps[8];
        int pivot;      // Count of the plant, zero for travelling steps.
        float rotation; // Revolutions. Fractions turn out and come back.
        Gesture entry, finish;
    };
    // Each row has an opening, an answer and a finale. The first pass
    // keeps the song's signature; the next two move the accents to other
    // counts, with new preparations, arm paths and exits from the turn.
    static constexpr int variations = 3;
    static constexpr Phrase phrases[][variations] = {
        // Lemon Orbit
        {{{Sweep, Flick, Cross, Sweep, Glide, Cross, Sweep, Flick}, 2, 1, Base, Base},
         {{Glide, Cross, Flick, Sweep, Knee, Tap, Glide, Cross}, 4, .23f, Wave, Halo},
         {{Knee, Cross, Flick, Sweep, Kick, Cross, Flick, Sweep}, 3, -1, Halo, Burst}},
        // Poolside FM
        {{{Glide, Cross, Glide, Sweep, Glide, Cross, Glide, Sweep}, 0, 0, Base, Base},
         {{Tap, Sweep, Glide, Cross, Flick, Sweep, Tap, Glide}, 3, -.18f, Wave, Bloom},
         {{Cross, Glide, Sweep, Knee, Glide, Flick, Cross, Kick}, 4, 1, Bloom, Wave}},
        // Peach Radio
        {{{Flick, Cross, Flick, Tap, Cross, Flick, Cross, Flick}, 0, 0, Base, Base},
         {{Tap, Cross, Glide, Flick, Sweep, Glide, Kick, Tap}, 3, .24f, Cheek, Wave},
         {{Sweep, Flick, Knee, Cross, Glide, Flick, Tap, Cross}, 2, 1, Halo, Bloom}},
        // Velvet Sky
        {{{Sweep, Glide, Sweep, Glide, Cross, Glide, Sweep, Glide}, 3, -.21f, Base, Base},
         {{Cross, Glide, Flick, Sweep, Cross, Glide, Flick, Cross}, 0, 0, Gather, Sky},
         {{Glide, Sweep, Flick, Glide, Knee, Cross, Sweep, Flick}, 3, -1, Sky, Bloom}},
        // Bubble Rush
        {{{Tap, Knee, Tap, Knee, Tap, Tap, Knee, Kick}, 0, 0, Base, Base},
         {{Knee, Flick, Kick, Tap, Lock, Knee, Tap, Flick}, 2, .22f, Punch, Square},
         {{Tap, Lock, Tap, Flick, Sweep, Knee, Kick, Tap}, 4, -1, Square, Punch}},
        // Moon Taxi
        {{{Cross, Glide, Sweep, Cross, Kick, Glide, Cross, Sweep}, 2, .16f, Base, Base},
         {{Glide, Kick, Cross, Sweep, Knee, Flick, Tap, Cross}, 4, 1, Wheel, Wave},
         {{Tap, Sweep, Cross, Knee, Glide, Kick, Lock, Sweep}, 3, -.24f, Gather, Wheel}},
        // Pixel Picnic
        {{{Lock, Tap, Lock, Cross, Lock, Lock, Tap, Lock}, 0, 0, Base, Base},
         {{Cross, Lock, Glide, Tap, Lock, Knee, Tap, Kick}, 2, .25f, Square, Punch},
         {{Tap, Lock, Kick, Lock, Tap, Cross, Knee, Lock}, 0, 0, Punch, Square}},
        // Star Relay
        {{{Knee, Flick, Knee, Flick, Cross, Knee, Kick, Flick}, 0, 0, Base, Base},
         {{Sweep, Knee, Flick, Cross, Kick, Tap, Knee, Sweep}, 2, 1, Gather, Sky},
         {{Flick, Kick, Knee, Glide, Sweep, Cross, Flick, Kick}, 4, -.23f, Sky, Burst}},
        // Neon Comet
        {{{Cross, Kick, Sweep, Kick, Cross, Knee, Glide, Sweep}, 5, -1, Base, Base},
         {{Sweep, Lock, Cross, Knee, Kick, Lock, Sweep, Kick}, 0, 0, Slash, Punch},
         {{Kick, Cross, Knee, Flick, Lock, Kick, Cross, Sweep}, 3, 1, Gather, Slash}},
        // Supernova
        {{{Knee, Kick, Cross, Knee, Flick, Sweep, Knee, Kick}, 4, 1, Base, Base},
         {{Sweep, Knee, Glide, Cross, Lock, Tap, Kick, Flick}, 3, .22f, Burst, Gather},
         {{Kick, Knee, Flick, Sweep, Kick, Knee, Flick, Lock}, 2, -1, Gather, Burst}},
    };

    const Phrase& phrase;
    int style;
    float count, amount, lead, drive;
    float plant = 0, anchor = 0, support = 0, angle = 0, lift = 0, wind = 0;
    float moving = 0, accent = 0;
    Step step = Glide;

    WallDance(int song, const Reaction::Weave& w)
        : phrase(
              phrases[std::clamp(song, 0, int(std::size(phrases)) - 1)][std::max(0, w.phrase) % variations]),
          style(song), count(w.count), amount(w.amount), lead(w.lead), drive(glm::clamp(w.drive, 0.f, 1.f)) {
        if (!amount)
            return;
        int index = int(count);
        if (index >= 1 && index <= 8) {
            moving = index % 2 ? -1.f : 1.f;
            step = phrase.steps[index - 1];
            float t = count - index;
            if (step == Tap)
                t = t * 2 - std::floor(t * 2);
            float attack = step == Lock ? .24f : step == Kick ? .38f : .5f;
            float release = step == Lock ? .72f : attack;
            accent = amount * glm::smoothstep(0.f, attack, t) * (1 - glm::smoothstep(release, 1.f, t));
        }
        if (!phrase.pivot)
            return;
        // Each new cycle on a longer recording starts on the opposite
        // side. Put the turn on the other ankle one beat earlier/later.
        int start = phrase.pivot;
        if (w.phrase / variations % 2)
            start += start == 5 ? -1 : 1;
        support = start % 2 ? 1.f : -1.f;
        float t = count - start;
        float set = amount * glm::smoothstep(-.93f, 0.f, t);
        plant = set * (1 - glm::smoothstep(2.f, 2.94f, t));
        // The support foot leaves one count after the body opens.
        // Keep it planted until its next unweighted step.
        anchor = set * (1 - glm::smoothstep(3.f, 3.94f, t));
        if (!plant)
            return;
        lift = glm::smoothstep(0.f, .42f, t) * (1 - glm::smoothstep(1.58f, 2.f, t));
        float direction = -lead * phrase.rotation;
        bool circle = std::abs(direction) == 1;
        float u = circle ? glm::smoothstep(.14f, 1.86f, t)
                         : glm::smoothstep(.1f, .95f, t) - glm::smoothstep(1.03f, 1.9f, t);
        angle = 6.28318530718f * direction * u;
        wind = (direction > 0 ? 1.f : -1.f) * (circle ? std::sin(3.14159265f * u) : u);
    }

    // Change the path between footfalls, leaving each floor mark and
    // support ankle intact. Units are fractions of the standing height.
    void foot(Footwork& shoe, float side) const {
        if (!amount)
            return;
        auto blend = [&](float weight, glm::vec3 mark, float toe, float swivel) {
            // Extend just the travelling shoe as the streak builds.
            // The ankle on the floor and the tap landing never move.
            if (mark.y > 0.f) {
                mark.y *= .74f + .26f * drive;
                mark.z *= .76f + .24f * drive;
                mark.x = glm::mix(.073f, mark.x, .81f + .19f * drive);
            }
            mark.x *= side;
            shoe.offset = glm::mix(shoe.offset, mark, weight);
            shoe.toe = glm::mix(shoe.toe, toe, weight);
            shoe.swivel = glm::mix(shoe.swivel, side * swivel, weight);
            shoe.lift = glm::mix(shoe.lift, glm::smoothstep(0.f, .1f, mark.y), weight);
        };
        if (moving == side) {
            switch (step) {
            case Glide:
                blend(accent, {.185f, .033f, -.065f}, .19f, .32f);
                break;
            case Cross:
                blend(accent, {-.045f, .084f, .115f}, .33f, -.29f);
                break;
            case Flick:
                blend(accent, {.111f, .195f, -.178f}, .81f, .31f);
                break;
            case Kick:
                blend(accent, {.09f, .119f, .216f}, -.29f, .045f);
                break;
            case Tap:
                // Touch down between the two offbeats, even when the
                // underlying song would hold the heel in the air.
                blend(amount * (1 - glm::smoothstep(0.f, .25f, std::abs(count - std::floor(count) - .5f))),
                      {.101f, 0, .018f}, 0, .13f);
                blend(accent, {.129f, .065f, -.05f}, .46f, .37f);
                break;
            case Knee:
                blend(accent, {.07f, .182f, .056f}, .64f, .13f);
                break;
            case Lock:
                blend(accent, {.146f, .104f, .083f}, -.2f, -.19f);
                break;
            case Sweep:
                blend(accent, {.18f, .087f, .107f * moving}, .33f, .43f);
                break;
            }
        }
        if (!anchor)
            return;
        if (support == side)
            blend(anchor, {.043f, 0, 0}, 0, .08f);
        else {
            // Gather the free leg during rotation, then land in the
            // normal step before the supporting foot releases.
            bool high = style == 0 || style == 9;
            blend(lift, {.067f, high ? .175f : .098f, high ? -.132f : -.092f}, .61f, .25f);
        }
    }

    // Timed arcs in the moving shoulder frame. The original song motif
    // stays visible between the accents and in the hand holding the mic.
    void arm(glm::vec3& wrist, float side, float free) const {
        if (!amount || !free)
            return;
        auto reach = [&](float weight, glm::vec3 mark) {
            mark.x *= side;
            wrist = glm::mix(wrist, mark, weight * free * amount);
        };
        auto arc = [&](float start, float peak, float end) {
            return glm::smoothstep(start, peak, count) * (1 - glm::smoothstep(peak, end, count));
        };
        const float beat = moving == side ? accent : 0.f;
        switch (style) {
        case 0: // Halo
            reach(plant, {.073f, .171f, .074f});
            break;
        case 1: // Shoulder wave
            wrist.y += free * amount * .069f * std::sin(count * 1.57079633f - side * 1.12f);
            break;
        case 2: // Frame one cheek on a heel flick, then bloom.
            if (step == Flick)
                reach(.85f * beat, {.09f, .036f, .088f});
            reach(.75f * arc(3.8f, 4.85f, 6.f), {.214f, .086f, .065f});
            break;
        case 3:
            reach(.91f * plant, side > 0 ? glm::vec3(.143f, .166f, .05f) : glm::vec3(.048f, -.04f, .129f));
            break;
        case 4:
            if (step == Knee)
                reach(.85f * (accent - beat), {.104f, .126f, .141f});
            break;
        case 5:
            reach(.83f * plant, {.097f, side * wind * .072f - .024f, .158f});
            break;
        case 6:
            if (step == Lock)
                reach(.92f * accent, {.185f, moving * side * .09f, .067f});
            break;
        case 7:
            reach(.7f * arc(2.6f, 4.1f, 5.3f), {.032f, -.052f, .154f});
            reach(.92f * arc(5.15f, 6.42f, 7.3f), {.162f, .142f, .085f});
            break;
        case 8: // Coil, then sweep across the audience on the landing.
            reach(.94f * plant, {.04f, -.022f, .134f});
            reach(.95f * arc(6.95f, 7.87f, 8.87f), {.25f, .058f, .08f});
            break;
        case 9:
            reach(plant, {.065f, -.046f, .134f});
            reach(.9f * arc(6.01f, 7.13f, 8.55f), {.178f, .143f, .032f});
            break;
        }

        // Carry each phrase through the free hand. A soft curve in
        // shoulder space connects the preparation to the next arm mark.
        auto gesture = [&](Gesture cue, float weight) {
            glm::vec3 mark;
            switch (cue) {
            case Halo:
                mark = {.069f, .174f, .066f};
                break;
            case Wave:
                mark = {.222f, .12f * std::sin(count * 1.57f - side), .051f};
                break;
            case Cheek:
                mark = {.09f, .048f, .085f};
                break;
            case Bloom:
                mark = {.218f, .104f, .067f};
                break;
            case Sky:
                mark = side > 0 ? glm::vec3(.107f, .18f, .076f) : glm::vec3(.057f, -.041f, .112f);
                break;
            case Punch:
                mark = {.132f, .028f + side * .113f * std::sin(count * 3.14159265f), .156f};
                break;
            case Wheel:
                mark = {.126f, -.024f + side * .07f * std::sin(count * 3.14f), .167f};
                break;
            case Square:
                mark = {.178f, side * .097f, .062f};
                break;
            case Gather:
                mark = {.05f, -.044f, .135f};
                break;
            case Slash:
                mark = {.222f, side * (.16f - .27f * glm::smoothstep(0.f, 1.f, weight)), .084f};
                break;
            case Burst:
                mark = {.161f, .155f, .043f};
                break;
            default:
                return;
            }
            reach(weight * (.69f + .29f * drive), mark);
        };
        gesture(phrase.entry, arc(.95f, 2.86f, 4.87f));
        gesture(phrase.finish, arc(4.66f, 6.68f, 8.36f));
    }
};

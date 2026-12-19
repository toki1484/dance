#pragma once
#include "footwork.hpp"
#include "game/chorus.hpp"
#include "render/render.hpp"

// Each mark is authored once for the leading side. The supporting leg,
// counterweight, torso and wrists mirror together when the lead changes.
struct SoloPose {
    enum Gesture { Open, Point, Peace, Fist };
    struct Hand {
        vec3 wrist, fingers;
        Gesture shape;
    };
    struct Stance {
        Hand lead, answer;
        vec3 freeFoot;
        float plant, shift, bank, lean, tilt;
    };
    // Wrists relative to the shoulder midpoint, in body heights. Positive
    // X is outwards for either arm. The ankle marks use the same convention.
    static constexpr Stance marks[] = {
        // Lemon Orbit: an overhead halo on a single supporting leg.
        {{{.047f, .198f, .059f}, {-.9f, .38f, .04f}, Open},
         {{.047f, .198f, .059f}, {-.9f, .38f, .04f}, Open},
         {.126f, .113f, -.143f},
         .055f,
         .046f,
         .09f,
         .01f,
         .17f},
        // Poolside FM: let the diagonal continue down the trailing leg.
        {{{.216f, .129f, .038f}, {.84f, .49f, .07f}, Open},
         {{.233f, -.066f, .024f}, {.91f, -.45f, .16f}, Open},
         {.201f, .111f, -.16f},
         .047f,
         .041f,
         -.15f,
         .16f,
         .24f},
        // Peach Radio: double V and a wink.
        {{{.111f, .053f, .095f}, {-.16f, .95f, .19f}, Peace},
         {{.112f, .033f, .099f}, {-.15f, .97f, .15f}, Peace},
         {.141f, .165f, -.184f},
         .06f,
         .057f,
         -.06f,
         .092f,
         -.29f},
        // Velvet Sky: one fingertip to the stars, one hand at the heart.
        {{{.123f, .23f, .04f}, {.16f, .98f, .09f}, Point},
         {{.028f, -.045f, .128f}, {-.96f, .28f, .02f}, Open},
         {.131f, 0, -.066f},
         .108f,
         .035f,
         .136f,
         .015f,
         -.14f},
        // Bubble Rush: punch up with the opposite knee.
        {{{.137f, .141f, .134f}, {.09f, .98f, .36f}, Fist},
         {{.083f, -.053f, .134f}, {-.3f, .53f, .83f}, Fist},
         {.09f, .161f, -.038f},
         .045f,
         .038f,
         .15f,
         .123f,
         -.17f},
        // Moon Taxi: salute, with the other hand on the hip.
        {{{.112f, .119f, .092f}, {-.73f, .6f, .28f}, Open},
         {{.116f, -.164f, .067f}, {-.47f, -.64f, .43f}, Fist},
         {.031f, 0, .082f},
         .06f,
         .052f,
         -.18f,
         .033f,
         .26f},
        // Pixel Picnic: lock one elbow up and the other down.
        {{{.214f, .117f, .042f}, {-.93f, .09f, .14f}, Open},
         {{.217f, -.124f, .044f}, {.94f, .03f, .08f}, Open},
         {.152f, 0, -.015f},
         .157f,
         0,
         .015f,
         .087f,
         -.26f},
        // Star Relay: crossed wrists with the index fingers pointing up.
        {{{-.076f, .026f, .139f}, {-.55f, .83f, .16f}, Point},
         {{-.068f, .017f, .192f}, {-.53f, .84f, .17f}, Point},
         {.124f, .06f, -.13f},
         .09f,
         .064f,
         .12f,
         .084f,
         -.23f},
        // Neon Comet: long side slash above a low, wide base.
        {{{.267f, .014f, .07f}, {1, .08f, .13f}, Open},
         {{.079f, -.038f, .127f}, {.25f, .36f, .88f}, Fist},
         {.162f, 0, -.051f},
         .132f,
         .067f,
         -.21f,
         .24f,
         .21f},
        // Supernova: starburst.
        {{{.225f, .154f, .029f}, {.75f, .66f, .04f}, Open},
         {{.225f, .154f, .029f}, {.75f, .66f, .04f}, Open},
         {.141f, 0, -.031f},
         .144f,
         0,
         .012f,
         .01f,
         .074f}};
    static_assert(std::size(marks) == std::size(songs));

    const Stance& mark;
    int style;
    bool both;
    float side, pose, turn, reach, amount, twist, gaze;
    SoloPose(const ChorusMove& m, float five, float look)
        : mark(marks[std::clamp(m.style, 0, 9)]), style(m.style), both(m.twoHands()), side(m.hand),
          pose(m.pose * (1 - five)), turn(m.turn), reach(m.reach * (1 - five)), amount(pose + turn + reach),
          twist(sinf(m.angle * .5f)), gaze(look) {}

    // Weights already carry the phrasing of the cue. Preserve a smooth
    // transition when the song's highlight begins or ends mid-gesture.
    template <class T> T mixMark(T base, T held, T spin, T offer) const {
        return base * (1 - amount) + held * pose + spin * turn + offer * reach;
    }
    void foot(Footwork& shoe, float s) const {
        bool lead = s == side;
        vec3 held = lead ? vec3(mark.plant, 0, .024f) : mark.freeFoot;
        vec3 spin = lead ? vec3(0) : vec3(.092f, .148f, -.127f);
        vec3 offer = lead ? vec3(.084f, 0, .073f) : vec3(.121f, 0, -.104f);
        vec3 offset = mixMark(shoe.offset * vec3(s, 1, 1), held, spin, offer);
        shoe.offset = offset * vec3(s, 1, 1);
        float raised = smoothstep(0.f, .12f, held.y);
        shoe.lift = mixMark(shoe.lift, raised, lead ? 0.f : 1.f, 0.f);
        shoe.toe = mixMark(shoe.toe, .57f * raised, lead ? 0.f : .65f, 0.f);
        shoe.swivel = mixMark(shoe.swivel, s * .19f, lead ? 0.f : s * .35f, s * (lead ? .05f : .39f));
    }
    Hand hand(float s) const {
        bool lead = s == side;
        Hand h = lead ? mark.lead : mark.answer;
        // Gather the elbows around the spin axis. The trailing arm and
        // skirt lag just behind the turn before opening on the exit.
        vec3 spin = lead ? vec3(.039f, -.038f, .144f) : vec3(.093f, -.107f, .146f);
        if (style == 0 || style == 3 || style == 9)
            spin = vec3(.076f, .181f, .058f);
        bool offer = lead || both;
        vec3 palm = offer ? vec3(both ? .124f : .13f, .119f, .244f) : vec3(.221f, -.074f, -.012f);
        if (offer)
            palm.x += s * (both ? .012f : .047f) * gaze;
        vec3 open = offer ? vec3(.24f, .966f, .263f) : vec3(.92f, -.53f, .1f);
        h.wrist = h.wrist * pose + spin * turn + palm * reach;
        h.fingers = h.fingers * pose + vec3(-.63f, .66f, .21f) * turn + open * reach;
        h.wrist.x *= s;
        h.fingers.x *= s;
        return h;
    }
};

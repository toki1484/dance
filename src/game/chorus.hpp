#pragma once
#include <algorithm>
#include <iterator>

// One four-beat bar of choreography. All signals are evaluated from the song
// clock, including the turn, so a pause or a second eye cannot advance them.
struct ChorusMove {
    float pose = 0, reach = 0, turn = 0, angle = 0;
    float hand = 1; // +1 is the performer's left (screen right).
    int style = 0;
    float jump = 0, approach = 0, retreat = 0;
    bool twoHands() const { return style == 0 || style == 2 || style == 9; }

    bool offers(int side) const { return twoHands() || side == hand; }

    enum Action { Dance, Pose, Reach, Spin, Pivot, Jump };
    static constexpr Action bars[][8] = {
        {Spin, Pose, Reach, Dance, Reach, Pivot, Jump, Reach}, // Lemon Orbit
        {Reach, Pivot, Pose, Dance, Jump, Spin, Reach, Reach}, // Poolside FM
        {Pose, Spin, Reach, Dance, Jump, Reach, Pose, Reach},  // Peach Radio
        {Reach, Pose, Spin, Dance, Pivot, Reach, Jump, Reach}, // Velvet Sky
        {Jump, Pose, Reach, Dance, Spin, Reach, Pivot, Reach}, // Bubble Rush
        {Pivot, Reach, Spin, Pose, Jump, Reach, Pose, Reach},  // Moon Taxi
        {Pose, Reach, Jump, Dance, Reach, Spin, Pivot, Reach}, // Pixel Picnic
        {Jump, Reach, Pose, Dance, Spin, Pivot, Reach, Reach}, // Star Relay
        {Spin, Reach, Pose, Dance, Pivot, Jump, Reach, Reach}, // Neon Comet
        {Jump, Spin, Pose, Reach, Pivot, Reach, Jump, Reach},  // Supernova
    };

    static ChorusMove sample(int song, int variant, int bar, float t, float power, bool fullBar) {
        ChorusMove m;
        m.style = song;
        // Reverse the lead on the second phrase. Imported songs also vary
        // the starting bar and the lead, independently of the chosen route.
        int slot = (bar + variant) % 8;
        m.hand = (song + slot / 4 + variant / 8) % 2 ? -1.f : 1.f;
        auto ease = [t](float a, float b) {
            float x = std::clamp((t - a) / (b - a), 0.f, 1.f);
            return x * x * (3 - 2 * x);
        };
        // Leave the first two beats following a return to center for the high five.
        bool late = bar % 4 == 3;
        auto action = bars[song][slot];
        if (late && action != Pose && action != Reach)
            action = Dance;
        // A full circle must finish facing the audience. In a short or
        // fading import, turn out and back instead of cutting a spin short.
        if (action == Spin && !fullBar)
            action = Pivot;
        switch (action) {
        case Dance:
            break;
        case Pose:
            m.pose = power * ease(late ? 1.8f : .28f, late ? 2.48f : 1.25f) *
                     (1 - ease(late ? 3.19f : 2.74f, 3.94f));
            break;
        case Reach:
            m.retreat = power * ease(late ? 1.48f : 0.f, late ? 1.87f : .6f) *
                        (1 - ease(late ? 1.87f : .6f, late ? 2.52f : 1.55f));
            m.approach =
                power * ease(late ? 1.8f : .52f, late ? 2.44f : 1.56f) * (1 - ease(late ? 3.3f : 2.82f, 4.f));
            m.reach = power * ease(late ? 1.99f : .86f, late ? 2.66f : 1.82f) *
                      (1 - ease(late ? 3.17f : 2.68f, 3.9f));
            break;
        case Spin: {
            // A sustained revolution or two accents with a held side
            // profile. The supporting foot is planted before rotation.
            struct SpinTiming {
                float start, end, direction, firstArc;
            };
            static constexpr SpinTiming turns[] = {
                {.53f, 3.55f, 1, 0},     // Lemon Orbit
                {.48f, 3.5f, -1, .5f},   // Poolside FM
                {.69f, 3.31f, 1, 0},     // Peach Radio
                {.42f, 3.58f, -1, 0},    // Velvet Sky
                {.55f, 3.56f, -1, .66f}, // Bubble Rush
                {.64f, 3.42f, 1, .34f},  // Moon Taxi
                {.42f, 3.57f, 1, .25f},  // Pixel Picnic
                {.46f, 3.54f, -1, .62f}, // Star Relay
                {.46f, 3.12f, -1, 0},    // Neon Comet
                {.77f, 3.54f, 1, 0},     // Supernova
            };
            static_assert(std::size(turns) == std::size(bars));
            auto spin = turns[song];
            m.hand = variant & 4 ? -spin.direction : spin.direction;
            m.turn = ease(0, spin.start) * (1 - ease(spin.end, 4.f));
            float progress = ease(spin.start, spin.end);
            if (spin.firstArc) {
                float stop = spin.start + (spin.end - spin.start) * spin.firstArc;
                progress = spin.firstArc * ease(spin.start, stop - .07f) +
                           (1 - spin.firstArc) * ease(stop + .07f, spin.end);
            }
            m.angle = m.hand * 6.28318530718f * progress;
            break;
        }
        case Pivot:
            m.turn = power * ease(.04f, .85f) * (1 - ease(3.08f, 3.96f));
            m.angle = m.hand * power * (1.12f + .18f * (song % 4)) * (ease(.72f, 1.73f) - ease(2.1f, 3.32f));
            break;
        case Jump: {
            float u = (t - .8f) / .76f;
            float arc = std::max(0.f, 1 - u * u);
            m.jump = power * arc * arc;
            // Sink back into the stage after landing to frame the next move.
            m.retreat = .72f * power * ease(1.08f, 2.36f) * (1 - ease(2.65f, 4.f));
            break;
        }
        }
        return m;
    }
};

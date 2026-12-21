#pragma once
#include "chorus.hpp"

// Presentation snapshot shared by the dancer and stage for both eyes.
// Gaze follows the viewer in screen space. Route is -1 LOVE, +1 BEAT.
struct Reaction {
    // One musical phrase shared by the floor and the skeleton.
    struct Weave {
        float amount = 0, side = 0, low = 0, turn = 0;
        float count = 0, lead = 0; // Beats from the pickup and opening direction.
        int phrase = 0, streak = 0;
        float drive = 0, finish = 0;
    } weave;
    float gaze = 0, choice = 0, highFive = 0, perfect = 0, cheer = 0;
    int route = 0, previousRoute = 0;
    float routeMix = 1.f;
    float chorus = 0;
    float palmJoy = 0;
    float heartAge = -1; // Beats since the two-handed heart pose began.
    float catchWink = 0;
    int variant = 0;
    ChorusMove solo;
    // Age in beats, indexed by the avatar's left and right hands.
    float touch[2] = {-1.f, -1.f};
};

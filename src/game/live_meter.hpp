#pragma once
#include <algorithm>
#include <cmath>
#include <string>

// One event per scored judgement, including each side of a chord and the
// completed tail of a hold. Bonus points never change the hit rate.
struct LiveMeter {
    static constexpr int window = 16;
    int samples = 0, hits = 0, level = 0;
    int total = 0, successes = 0;
    unsigned history = 0;
    float startPower = 0;
    double changedAt = -10;

    int percent() const { return samples ? (hits * 100 + samples / 2) / samples : 0; }
    double overall() const { return total ? 100. * successes / total : 0.; }
    std::string overallLabel() const {
        // Even a single miss on a long import must stay distinct from a full clear.
        int tenths = std::min(successes < total ? 999 : 1000, int(std::lround(overall() * 10)));
        // Never round an almost-earned STAR up to its displayed threshold.
        if (10LL * successes < 9LL * total)
            tenths = std::min(tenths, 899);
        std::string label = std::to_string(tenths / 10);
        if (tenths % 10)
            label += "." + std::to_string(tenths % 10);
        return label + "%";
    }
    float power(double beat) const {
        // Beat-domain easing is independent of render rate and stops while paused.
        float t = std::clamp(float((beat - changedAt) / 1.3), 0.f, 1.f);
        return startPower + (.25f * level - startPower) * t * t * (3.f - 2.f * t);
    }
    void record(int grade, double beat) {
        int hit = grade < 3;
        successes += hit;
        ++total;
        hits += hit - int(history >> (window - 1));
        history = ((history << 1) | unsigned(hit)) & ((1u << window) - 1);
        samples = std::min(samples + 1, window);
        int next = 0;
        constexpr int gates[] = {60, 75, 85, 90};
        while (next < 4 && samples >= (next + 1) * 4 && hits * 100 >= samples * gates[next])
            ++next;
        if (next != level) {
            startPower = power(beat);
            changedAt = beat;
            level = next;
        }
    }
};

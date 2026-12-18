#pragma once
#include "dualsense.hpp"

inline int laneIndex(int key) {
    for (int i = 0; i < 4; ++i)
        if (dualsense::Input::laneKeys[i] == key)
            return i;
    return -1;
}

// Merge simultaneous down edges. Never cross a release, command or timestamp.
// 'index' ends on the last event consumed, ready for the caller's increment.
inline unsigned chord(const std::vector<Press>& events, size_t& index) {
    const auto time = events[index].time;
    unsigned mask = 0;
    for (size_t i = index; i < events.size(); ++i) {
        const auto& e = events[i];
        int lane = laneIndex(e.key);
        if (lane < 0 || e.released || e.time != time)
            break;
        mask |= 1u << lane;
        index = i;
    }
    return mask;
}

// Track Q/E and the two shoulders independently. Simultaneous direction
// changes must not briefly appear to be a return to center.
inline unsigned headChord(const std::vector<Press>& events, size_t& index, unsigned held) {
    const auto time = events[index].time;
    for (size_t i = index; i < events.size(); ++i) {
        const auto& e = events[i];
        if ((e.key != 'Q' && e.key != 'E') || e.time != time)
            break;
        unsigned bit = (e.key == 'Q' ? 1u : 2u) << (e.controller ? 2 : 0);
        held = e.released ? held & ~bit : held | bit;
        index = i;
    }
    return held;
}

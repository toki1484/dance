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

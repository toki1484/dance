#pragma once
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <utility>
#include <vector>

struct Press {
    int key;
    uint32_t time;
    bool controller = false;
    bool released = false;
    bool dualSense = false;
};

namespace dualsense {
using Mask = uint16_t;
using Device = uintptr_t;

// Share the XInput button layout without pulling Win32 into the parser.
constexpr Mask up = 1, down = 2, left = 4, right = 8, options = 0x10, create = 0x20;
constexpr Mask l3 = 0x40, r3 = 0x80;
constexpr Mask l1 = 0x100, r1 = 0x200, cross = 0x1000, circle = 0x2000, square = 0x4000, triangle = 0x8000;

// Keep keyboard and pad holds separate. A release from one source must not
// cancel the other, even when both events arrive in the same frame.
constexpr unsigned headBit(int key, bool controller = false) {
    if (key == 'S')
        return controller ? 32u : 16u;
    if (key == 'Q' || key == 'E')
        return (key == 'Q' ? 1u : 2u) << (controller ? 2 : 0);
    return 0;
}

inline bool supported(uint32_t vendor, uint32_t product) {
    return vendor == 0x054c && (product == 0x0ce6 || product == 0x0df2); // DualSense and Edge
}

inline std::optional<Mask> decode(const uint8_t* bytes, size_t size) {
    if (!bytes || !size)
        return {};
    // Raw Input includes the HID report ID. Basic Bluetooth reports may
    // be padded to the collection's maximum input length by Windows.
    size_t offset;
    if (bytes[0] == 0x01 && size == 64)
        offset = 8; // wired USB
    else if (bytes[0] == 0x01 && (size == 10 || size == 78))
        offset = 5; // basic Bluetooth
    else if (bytes[0] == 0x31 && size == 78)
        offset = 9; // enhanced Bluetooth
    else
        return {};
    constexpr Mask hat[] = {up, up | right, right, right | down, down, down | left, left, left | up, 0};
    uint8_t face = bytes[offset], extra = bytes[offset + 1];
    if ((face & 15) > 8)
        return {};
    Mask buttons = hat[face & 15];
    if (face & 0x10)
        buttons |= square;
    if (face & 0x20)
        buttons |= cross;
    if (face & 0x40)
        buttons |= circle;
    if (face & 0x80)
        buttons |= triangle;
    if (extra & 0x01)
        buttons |= l1;
    if (extra & 0x02)
        buttons |= r1;
    if (extra & 0x10)
        buttons |= create;
    if (extra & 0x20)
        buttons |= options;
    buttons |= extra & (l3 | r3);
    return buttons;
}

// Merge physical controllers before emitting edges. All timestamps use
// the same wrapping Windows message clock as keyboard input.
class Input {
    struct Pad {
        Device device;
        Mask held = 0;
        bool resync = false;
    };
    struct Port {
        Mask held = 0, mirrored = 0;
    };
    std::vector<Pad> pads;
    std::array<Port, 4> ports{};
    Mask native = 0, xbox = 0, recent = 0;
    std::array<uint32_t, 16> changedAt{};
    bool pendingFocusLoss = false;

    auto find(Device id) {
        return std::find_if(pads.begin(), pads.end(), [id](const Pad& p) { return p.device == id; });
    }
    void update(bool sony, uint32_t time, bool playing, bool focused, Mask keyboard) {
        if (sony) {
            Mask before = native;
            native = 0;
            for (const auto& pad : pads)
                native |= pad.held;
            Mask changed = before ^ native;
            recent |= changed;
            for (int i = 0; i < 16; ++i)
                if (changed & (1 << i))
                    changedAt[i] = time;
        }
        Mask next = native | xbox;
        Mask pressed = next & ~buttons, lifted = buttons & ~next;
        buttons = next;
        if (!focused)
            return;
        auto emit = [&](Mask button, int key) {
            if (pressed & button)
                queuePress({key, time, true, false, sony}, playing);
        };
        // Win32 virtual keys (LEFT, RIGHT, UP, DOWN, RETURN, ESCAPE, F2).
        emit(left, 0x25);
        emit(right, 0x27);
        emit(up, 0x26);
        if (!playing)
            emit(down, 0x28);
        emit(options, playing ? 'P' : 0x0d);
        emit(create, 0x1b);
        constexpr int menu[] = {0x71, 0x0d, 'V', 0x1b};
        for (int i = 0; i < 4; ++i) {
            if (!playing || !(keyboard & laneButtons[i]))
                emit(laneButtons[i], playing ? laneKeys[i] : menu[i]);
            if (playing && (lifted & laneButtons[i]) && !(keyboard & laneButtons[i]))
                presses.push_back({laneKeys[i], time, true, true, sony});
        }
        if (!playing) {
            emit(l3, 0x72); // F3 hit sounds
            emit(r3, 0x77); // F8 album
        }
        emit(l1, 'Q');
        emit(r1, 'E');
        if (playing)
            emit(down, 'S');
        if (playing && (lifted & l1))
            presses.push_back({'Q', time, true, true, sony});
        if (playing && (lifted & r1))
            presses.push_back({'E', time, true, true, sony});
        if (playing && (lifted & down))
            presses.push_back({'S', time, true, true, sony});
    }

  protected:
    Mask buttons = 0;
    void queuePress(Press event, bool playing) {
        if (!playing) {
            // Several physical controls can request one menu action during
            // a single pump. Keep the first source, including its timestamp.
            auto action = [](int key) { return key == 'Q' || key == 'E' ? 0x09 : key; }; // Tab
            for (const auto& p : presses)
                if (action(p.key) == action(event.key))
                    return;
        }
        presses.push_back(event);
    }
    // Capture even a loss followed by a regain between two game updates.
    void finishPump() { lostFocus = std::exchange(pendingFocusLoss, false); }

  public:
    static constexpr char laneKeys[] = "DFJK";
    static constexpr Mask laneButtons[] = {square, cross, triangle, circle};
    std::vector<Press> presses;
    bool lostFocus = false;
    bool dualSenseConnected() const { return !pads.empty(); }
    bool laneDown(int lane) const { return (buttons & laneButtons[lane]) != 0; }
    unsigned headButtons(bool keyLeft = false, bool keyRight = false, bool keyDuck = false) const {
        return (keyLeft ? headBit('Q') : 0) | (keyRight ? headBit('E') : 0) | (keyDuck ? headBit('S') : 0) |
               (buttons & l1 ? headBit('Q', true) : 0) | (buttons & r1 ? headBit('E', true) : 0) |
               (buttons & down ? headBit('S', true) : 0);
    }
    bool attach(Device id, uint32_t vendor, uint32_t product) {
        if (!id || !supported(vendor, product))
            return false;
        if (find(id) == pads.end())
            pads.push_back({id});
        return true;
    }
    void detach(Device id, uint32_t time, bool playing, bool focused, Mask keyboard = 0) {
        auto it = find(id);
        if (it == pads.end())
            return;
        pads.erase(it);
        update(true, time, playing, focused, keyboard);
    }
    void suspend() {
        pendingFocusLoss = true;
        for (auto& pad : pads) {
            pad.held = 0;
            pad.resync = true;
        }
        native = 0;
        buttons = xbox;
    }
    void report(Device id, const uint8_t* bytes, size_t size, uint32_t time, bool playing, bool focused,
                Mask keyboard = 0) {
        auto it = find(id);
        if (it == pads.end())
            return;
        auto state = decode(bytes, size);
        if (!state || (it->held == *state && !it->resync))
            return;
        it->held = *state;
        update(true, time, playing, focused && !it->resync, keyboard);
        it->resync = !focused;
    }
    void xinput(unsigned port, Mask state, uint32_t time, bool playing, bool focused, Mask keyboard = 0) {
        if (port >= ports.size())
            return;
        for (int i = 0; i < 16; ++i)
            if (time - changedAt[i] >= 50)
                recent &= ~(1 << i);
        // A virtual Xbox port can echo a Sony button one poll later, even
        // after a short tap ended. Classify only new presses on that port.
        // Never reclassify a held button when another device joins in.
        auto& p = ports[port];
        Mask newButtons = state & ~p.held;
        p.mirrored = (p.mirrored & state) | (newButtons & recent);
        p.held = state;
        xbox = 0;
        for (const auto& source : ports)
            xbox |= source.held & ~source.mirrored;
        update(false, time, playing, focused, keyboard);
    }
};
} // namespace dualsense

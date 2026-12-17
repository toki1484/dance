#pragma once
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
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
constexpr Mask l1 = 0x100, r1 = 0x200, cross = 0x1000, circle = 0x2000, square = 0x4000, triangle = 0x8000;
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
    std::vector<Pad> pads;
    std::array<Mask, 4> ports{};
    Mask native = 0, xbox = 0, mirrored = 0, recent = 0;
    std::array<uint32_t, 16> releasedAt{};

    auto find(Device id) {
        return std::find_if(pads.begin(), pads.end(), [id](const Pad& p) { return p.device == id; });
    }
    void update(bool sony, uint32_t time, bool playing, bool focused, Mask keyboard) {
        if (sony) {
            Mask before = native;
            native = 0;
            for (const auto& pad : pads)
                native |= pad.held;
            Mask released = before & ~native;
            recent |= released;
            for (int i = 0; i < 16; ++i)
                if (released & (1 << i))
                    releasedAt[i] = time;
        } else {
            xbox = 0;
            for (Mask state : ports)
                xbox |= state;
            for (int i = 0; i < 16; ++i)
                if (time - releasedAt[i] >= 50)
                    recent &= ~(1 << i);
        }
        // A mapper can expose the same press on a virtual Xbox port one
        // poll later. Ignore only those matching bits until their release.
        mirrored = xbox & (mirrored | native | recent);
        Mask next = native | (xbox & ~mirrored);
        Mask pressed = next & ~buttons, lifted = buttons & ~next;
        buttons = next;
        if (!focused)
            return;
        auto emit = [&](Mask button, int key) {
            if (pressed & button)
                presses.push_back({key, time, true, false, sony});
        };
        // Win32 virtual keys (LEFT, RIGHT, UP, DOWN, RETURN, ESCAPE, F2).
        emit(left, 0x25);
        emit(right, 0x27);
        emit(up, 0x26);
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
        emit(l1, 'Q');
        emit(r1, 'E');
    }

  protected:
    Mask buttons = 0;

  public:
    static constexpr char laneKeys[] = "DFJK";
    static constexpr Mask laneButtons[] = {square, cross, triangle, circle};
    std::vector<Press> presses;
    bool dualSenseConnected() const { return !pads.empty(); }
    bool laneDown(int lane) const { return (buttons & laneButtons[lane]) != 0; }
    int manualLean(bool keyLeft = false, bool keyRight = false) const {
        int l = (buttons & l1) || keyLeft, r = (buttons & r1) || keyRight;
        return 25 * (r - l);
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
        for (auto& pad : pads) {
            pad.held = 0;
            pad.resync = true;
        }
        native = 0;
        buttons = xbox & ~mirrored;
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
        ports[port] = state;
        update(false, time, playing, focused, keyboard);
    }
};
} // namespace dualsense

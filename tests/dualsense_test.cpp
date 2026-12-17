#include "dualsense.hpp"
#include "game.hpp"
#include <cassert>
#include <iostream>
#include <string_view>

namespace {
using namespace dualsense;
constexpr Device pad = 11;
struct Layout {
    uint8_t id;
    size_t size, offset;
};
constexpr Layout usb{1, 64, 8}, basic{1, 10, 5}, padded{1, 78, 5}, enhanced{0x31, 78, 9};

// Windows supplies report ID at byte zero. Include nonzero stick, trigger
// and sequence fields so reading a button from the wrong offset fails.
struct Fixture : Input {
    Layout layout;
    explicit Fixture(Layout format) : layout(format) {
        assert(attach(pad, 0x054c, 0x0ce6));
        assert(dualSenseConnected());
    }
    void send(uint8_t face, uint8_t extra = 0, bool playing = true, uint32_t time = 0, bool focus = true,
              Device device = pad, Mask keys = 0) {
        std::array<uint8_t, 78> bytes{};
        bytes.fill(0x98);
        bytes[0] = layout.id;
        bytes[layout.offset] = face;
        bytes[layout.offset + 1] = extra;
        bytes[layout.offset + 2] = 0;
        report(device, bytes.data(), layout.size, time, playing, focus, keys);
    }
    void expect(int key, bool release = false, bool sony = true) {
        assert(presses.size() == 1);
        const auto& e = presses.front();
        assert(e.key == key && e.controller && e.released == release && e.dualSense == sony);
        presses.clear();
    }
};

void menus(Layout layout) {
    Fixture f(layout);
    auto menu = [&](uint8_t face, uint8_t extra, int key) {
        f.send(face, extra, false);
        f.send(face, extra, false); // held across multiple reports
        f.send(8, 0, false);
        f.expect(key);
    };
    menu(0x18, 0, 0x71); // square, F2
    menu(0x28, 0, 0x0d); // cross, Enter
    menu(0x88, 0, 'V');
    menu(0x48, 0, 0x1b);
    menu(8, 0x10, 0x1b);
    menu(8, 0x20, 0x0d);
    menu(8, 1, 'Q');
    menu(8, 2, 'E');
    menu(0, 0, 0x26);
    menu(2, 0, 0x27);
    menu(4, 0, 0x28);
    menu(6, 0, 0x25);
    f.send(7, 0, false);
    assert(f.presses.size() == 2 && f.presses[0].key == 0x25 && f.presses[1].key == 0x26);
    f.presses.clear();
    f.send(6, 0, false);
    f.send(8, 0xcc); // trigger and stick clicks are not menu controls
    assert(f.presses.empty());
    f.send(8, 0x20);
    f.expect('P');
    f.send(8, 0x10);
    f.expect(0x1b);
    f.send(8, 1);
    f.expect('Q');
    assert(f.manualLean() == -25 && f.manualLean(false, true) == 0);
    f.send(8, 2);
    f.expect('E');
    assert(f.manualLean() == 25);
    f.send(8);
    assert(f.manualLean() == 0);
}

void gameplay(Layout layout) {
    Fixture f(layout);
    Game g;
    g.start(0);
    g.notes = {{4, 0, false, 2}, {5, 1}, {5.5, 2}, {7, 1}, {7, 3}, {8, 2, false, 2}};
    auto hit = [&](double beat, uint8_t face) {
        auto time = uint32_t(std::lround(g.seconds(beat) * 1000));
        f.send(face, 0, true, time);
        f.send(face, 0, true, time + 1);
        for (const auto& e : f.presses) {
            assert(e.controller && e.dualSense && e.time == time);
            int lane = int(std::string_view("DFJK").find(char(e.key)));
            assert(lane >= 0 && lane < 4 && f.laneDown(lane) != e.released);
            g.tick(e.time * .001 / g.seconds(1), 0);
            if (e.released)
                g.release(lane);
            else
                g.press(lane);
        }
        f.presses.clear();
    };
    hit(4, 0x18); // square hold
    hit(5, 0x38); // cross
    hit(5.1, 0x18);
    hit(5.5, 0x98); // triangle
    hit(5.6, 0x18);
    assert(g.holding(0) && f.laneDown(0) && g.combo == 2);
    hit(5.98, 8);
    assert(!g.holding(0) && g.combo == 3);
    hit(7, 0x68); // cross + circle
    hit(7.1, 8);
    assert(g.combo == 5 && g.score == 5000 && g.hp == 100);
    hit(8, 0x88);
    hit(8.5, 8); // early release
    assert(g.counts[3] == 1 && g.hp == 90 && g.combo == 0);
}

void routing() {
    Fixture f(usb);
    assert(!f.attach(20, 0x045e, 0x0ce6) && !f.attach(21, 0x054c, 0x09cc));
    f.send(0x18, 0, true, 1, true, 20);
    assert(f.presses.empty());
    f.send(0x18, 0, true, 10);
    f.expect('D');
    f.xinput(1, square, 11, true, true);
    assert(f.presses.empty());
    f.xinput(3, triangle, 12, true, true); // independent Xbox controller
    f.expect('J', false, false);
    f.send(8, 0, true, 20);
    f.expect('D', true);
    f.xinput(1, square, 110, true, true); // stale mirror still held
    f.xinput(1, 0, 115, true, true);
    assert(!f.laneDown(0) && f.presses.empty());
    f.xinput(3, 0, 120, true, true);
    f.expect('J', true, false);
    f.xinput(0, cross, 130, true, true);
    f.expect('F', false, false);
    f.xinput(0, 0, 140, true, true);
    f.expect('F', true, false);

    f.send(0x48, 0, true, 150);
    f.expect('K');
    f.suspend();
    assert(!f.laneDown(3));
    f.send(0x48, 0, true, 155, false);
    f.send(0x48, 0, true, 156);
    assert(f.presses.empty() && f.laneDown(3)); // resume reads current hold
    f.send(8, 0, true, 157, true, pad, circle);
    assert(f.presses.empty()); // physical keyboard still has K down

    assert(f.attach(12, 0x054c, 0x0df2));
    f.send(0x28, 0, true, 160);
    f.expect('F');
    f.send(0x28, 0, true, 170, true, 12);
    f.detach(pad, 180, true, true);
    assert(f.presses.empty() && f.laneDown(1) && f.dualSenseConnected());
    f.detach(12, 190, true, true);
    f.expect('F', true);
    assert(!f.dualSenseConnected() && !f.laneDown(1));
    f.xinput(0, cross, 205, true, true); // delayed mirrored tap
    f.xinput(0, 0, 215, true, true);
    assert(f.presses.empty());
}
} // namespace

int main() {
    for (auto layout : {usb, basic, padded, enhanced}) {
        menus(layout);
        gameplay(layout);
    }
    std::array<uint8_t, 78> bytes{};
    assert(!dualsense::decode(nullptr, 64) && !dualsense::decode(bytes.data(), bytes.size()));
    bytes[0] = 0x31;
    assert(!dualsense::decode(bytes.data(), 77));
    bytes[0] = 1;
    bytes[8] = 0x0f;
    assert(!dualsense::decode(bytes.data(), 64) && !dualsense::decode(bytes.data(), 9));
    routing();
    std::cout << "DualSense USB, Bluetooth, menu, holds, chords, focus, hotplug and XInput passed\n";
}

#include "input/chord.hpp"
#include "game/game.hpp"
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
    using Input::finishPump;
    using Input::queuePress;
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
    menu(0x08, 0x40, 0x72); // L3, sound
    menu(0x08, 0x80, 0x77); // R3, album
    menu(0x18, 0, 0x71);    // square, F2
    menu(0x28, 0, 0x0d);    // cross, Enter
    menu(0x88, 0, 'V');
    menu(0x48, 0, 0x1b);
    menu(8, 0x10, 0x1b);
    menu(8, 0x20, 0x0d);
    menu(0x48, 0x10, 0x1b); // Create + circle must not also exit after dismissing help
    menu(0x28, 0x20, 0x0d); // Options + cross must not also start a song
    menu(8, 3, 'Q');        // L1 + R1 switch the library once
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
    assert(f.headButtons() == 4 && f.headButtons(false, true) == 6);
    f.send(8, 2, true, 123);
    assert(f.presses.size() == 2 && f.presses[0].key == 'E' && f.presses[1].key == 'Q' &&
           f.presses[1].released && f.presses[1].time == 123);
    size_t index = 0;
    assert(headChord(f.presses, index, 4) == 8 && index == 1);
    f.presses.clear();
    assert(f.headButtons() == 8);
    f.send(8);
    f.expect('E', true);
    assert(f.headButtons() == 0);
    std::vector<Press> keys = {{'Q', 124}, {'E', 124}, {'Q', 125, false, true}, {'D', 125}};
    index = 0;
    assert(headChord(keys, index, 4) == 7 && index == 1);
    ++index;
    assert(headChord(keys, index, 7) == 6 && index == 2);
}

void menuSources() {
    Fixture f(usb);
    f.send(8, 1, false, 101);
    f.send(8, 3, false, 102);
    f.queuePress({0x09, 103}, false); // Tab in the same pump
    assert(f.presses.size() == 1 && f.presses.front().time == 101);
    f.expect('Q');
    f.queuePress({0x1b, 200}, false);
    f.send(0x48, 0, false, 201);
    f.send(8, 0, false, 202);
    assert(f.presses.size() == 1 && !f.presses.front().controller);
    f.presses.clear();
    f.xinput(1, options | cross, 300, false, true);
    f.expect(0x0d, false, false);
    f.xinput(1, 0, 301, false, true);
    f.xinput(1, cross, 302, false, true);
    f.expect(0x0d, false, false); // next pump accepts the same action again
    f.xinput(1, 0, 303, false, true);
    f.send(0x18, 0, true, 400);
    f.send(8, 0, true, 420);
    f.send(0x18, 0, true, 455);
    assert(f.presses.size() == 3 && !f.presses[0].released && f.presses[1].released &&
           !f.presses[2].released); // repeated gameplay strikes in a single pump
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

void duck(Layout layout) {
    Fixture f(layout);
    f.send(4, 0, true, 10);
    f.send(4, 0, true, 20);
    assert(f.presses.size() == 1 && f.presses.front().time == 10);
    f.expect('S');
    assert(f.headButtons() == headBit('S', true));
    assert(f.headButtons(false, false, true) == (headBit('S') | headBit('S', true)));
    f.send(8, 0, true, 30);
    f.expect('S', true);
    assert(f.headButtons(false, false, true) == headBit('S'));

    // A face chord on a simultaneous duck stays together. Shoulder and
    // D-pad handoffs are also one event group at their original timestamp.
    f.send(0x34, 1, true, 40);
    size_t i = 0;
    assert(chord(f.presses, i) == 3 && i == 1);
    ++i;
    auto held = headChord(f.presses, i, 0);
    assert(i == 3 && held == f.headButtons() && held == (headBit('S', true) | headBit('Q', true)));
    f.presses.clear();
    f.send(0x38, 2, true, 50);
    i = 0;
    held = headChord(f.presses, i, held);
    assert(i == 2 && held == f.headButtons() && held == headBit('E', true));
    f.presses.clear();
    f.send(8, 0, true, 60);
    f.presses.clear();

    f.send(4, 0, true, 70);
    f.expect('S');
    f.suspend();
    assert(f.headButtons() == 0);
    f.send(4, 0, true, 80, false);
    f.send(4, 0, true, 90);
    assert(f.presses.empty() && f.headButtons() == headBit('S', true));
    f.detach(pad, 100, true, true);
    f.expect('S', true);
    assert(!f.headButtons());

    f.xinput(0, down, 200, false, true);
    f.expect(0x28, false, false);
    f.xinput(0, 0, 210, false, true);
    assert(f.presses.empty());
    f.xinput(0, down, 220, true, true);
    f.expect('S', false, false);
    assert(f.headButtons() == headBit('S', true));
    f.xinput(0, 0, 230, true, true);
    f.expect('S', true, false);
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
    f.finishPump();
    assert(f.lostFocus); // focus lost and regained within one pump
    f.finishPump();
    assert(!f.lostFocus);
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

void independentHolds() {
    Fixture f(usb);
    f.xinput(0, square, 10, true, true);
    f.expect('D', false, false);
    f.send(0x18, 0, true, 20);
    f.xinput(0, square, 21, true, true);
    f.xinput(2, square, 22, true, true); // a separate virtual port echoes the Sony press
    f.send(8, 0, true, 30);
    assert(f.presses.empty() && f.laneDown(0));
    f.xinput(0, 0, 70, true, true);
    f.expect('D', true, false); // virtual port cannot extend the physical hold
    f.xinput(2, 0, 75, true, true);
    assert(f.presses.empty() && !f.laneDown(0));

    f.send(0x28, 0, true, 100);
    f.expect('F');
    f.xinput(3, cross, 300, true, true); // independent pad joined well after the Sony press
    f.detach(pad, 350, true, true);
    assert(f.presses.empty() && f.laneDown(1));
    f.xinput(3, 0, 360, true, true);
    f.expect('F', true, false);

    assert(f.attach(pad, 0x054c, 0x0ce6));
    f.xinput(1, circle, 400, true, true);
    f.expect('K', false, false);
    f.send(0x48, 0, true, 410);
    f.xinput(1, 0, 420, true, true); // Xbox unplugged while Sony is held
    assert(f.presses.empty() && f.laneDown(3));
    f.send(8, 0, true, 430);
    f.expect('K', true);

    // The 50 ms echo window also spans the Windows message clock rollover.
    f.send(0x88, 0, true, UINT32_MAX - 20);
    f.expect('J');
    f.send(8, 0, true, UINT32_MAX - 10);
    f.expect('J', true);
    f.xinput(0, triangle, 38, true, true); // +49 ms
    assert(f.presses.empty() && !f.laneDown(2));
    f.xinput(1, triangle, 39, true, true); // +50 ms on another port
    f.expect('J', false, false);
    f.xinput(0, 0, 40, true, true);
    assert(f.presses.empty() && f.laneDown(2));
    f.xinput(1, 0, 41, true, true);
    f.expect('J', true, false);
}
} // namespace

int main() {
    for (auto layout : {usb, basic, padded, enhanced}) {
        menus(layout);
        gameplay(layout);
        duck(layout);
    }
    std::array<uint8_t, 78> bytes{};
    assert(!dualsense::decode(nullptr, 64) && !dualsense::decode(bytes.data(), bytes.size()));
    bytes[0] = 0x31;
    assert(!dualsense::decode(bytes.data(), 77));
    bytes[0] = 1;
    bytes[8] = 0x0f;
    assert(!dualsense::decode(bytes.data(), 64) && !dualsense::decode(bytes.data(), 9));
    menuSources();
    routing();
    independentHolds();
    std::cout << "DualSense USB, Bluetooth, menu, holds, chords, focus, hotplug and XInput passed\n";
}

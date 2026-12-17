#include "audio/feedback_bank.hpp"
#include <cassert>
#include <iostream>

using orbitfx::Bank;
using orbitfx::Cue;

static double power(const Cue& cue, int side) {
    double p = 0;
    for (size_t i = side; i < cue.size(); i += 2)
        p += double(cue[i]) * cue[i];
    return p;
}

static void check(const Cue& cue) {
    assert(cue.size() % 2 == 0);
    assert(cue.size() > orbitfx::rate / 10 && cue.size() <= orbitfx::rate);
    assert(cue[0] == 0 && cue[1] == 0);
    assert(cue[cue.size() - 2] == 0 && cue.back() == 0);
    assert(power(cue, 0) > 0 && power(cue, 1) > 0);
    assert(std::all_of(cue.begin(), cue.end(), [](int16_t x) { return std::abs(int(x)) < 14000; }));
}

int main() {
    const Bank cues;
    size_t bytes = 0;
    auto add = [&](const Cue& cue) {
        check(cue);
        bytes += cue.capacity() * sizeof(int16_t);
    };
    auto tap = [&](int grade, int lane, int route) -> const Cue& {
        const Cue* sample = nullptr;
        cues.hit(grade, lane, 1, route, [&](const Cue& cue) {
            assert(!sample);
            sample = &cue;
        });
        assert(sample);
        return *sample;
    };

    for (int route : {-1, 0, 1}) {
        for (int lane = 0; lane < 4; ++lane) {
            auto& perfect = tap(0, lane, route);
            auto& soft = tap(1, lane, route);
            add(perfect);
            add(soft);
            assert(tap(2, lane, route) == soft);
            assert(power(perfect, 0) > 1.6 * power(soft, 0));
            assert((power(perfect, 0) > power(perfect, 1)) == (lane < 2));
            assert(perfect != tap(0, (lane + 1) % 4, route));
            // The strike is audible within the first three milliseconds.
            auto end = perfect.begin() + orbitfx::rate * 2 * 3 / 1000;
            assert(std::any_of(perfect.begin(), end, [](int16_t x) { return std::abs(int(x)) > 1200; }));
        }
        int plays = 0;
        auto count = [&](const Cue&) { ++plays; };
        cues.hit(3, 0, 8, route, count);
        cues.hit(0, -1, 1, route, count);
        assert(!plays);
        cues.hit(0, 0, 0, route, count);
        cues.hit(0, 0, 7, route, count);
        assert(plays == 2);
        cues.hit(0, 0, 8, route, [&](const Cue& cue) {
            if (++plays == 4)
                add(cue);
        });
        assert(plays == 4);
        add(cues.highFive(route));
        if (route) {
            add(cues.choose(route));
            add(cues.link(route));
            assert(cues.link(route) != cues.choose(route));
        }
    }
    assert(cues.choose(0).empty() && cues.link(0).empty());
    assert(cues.choose(-1) != cues.choose(1));
    assert(cues.link(-1) != cues.link(1));
    assert(cues.highFive(-1) != cues.highFive(1));
    assert(tap(0, 0, -1) != tap(0, 0, 1));
    assert(bytes < 1024 * 1024);
    std::cout << "Stereo feedback cues: " << bytes << " bytes of PCM\n";
}

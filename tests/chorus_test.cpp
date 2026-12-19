#include "game/duet.hpp"
#include <cassert>
#include <set>

static void track(int song, std::set<std::array<int, 8>>& sequences) {
    Game g;
    g.start(song);
    Duet d;
    std::array<int, 8> sequence{};
    int jumps = 0, poses = 0, reaches = 0, spins = 0;
    assert(!g.soloAt(67.8).pose && !g.soloAt(100).turn);
    for (int i = 0; i < 8; ++i) {
        float leap = 0, pose = 0, reach = 0, turn = 0, angle = 0;
        for (int tick = 0; tick < 256; ++tick) {
            g.beat = 68 + 4 * i + tick / 64.;
            auto m = g.soloAt(g.beat);
            assert(m.style == song && std::abs(m.hand) == 1);
            assert(m.jump >= 0 && m.pose >= 0 && m.turn >= 0 && m.reach >= 0);
            assert(m.jump + m.pose + m.reach + m.turn <= 1.00001f);
            // No competing pose, turn or leap during the two high-fives.
            if (i % 4 == 3 && tick < 115)
                assert(!(m.jump || m.pose || m.reach || m.turn));
            leap = std::max(leap, m.jump);
            pose = std::max(pose, m.pose);
            reach = std::max(reach, m.reach);
            turn = std::max(turn, m.turn);
            assert(std::abs(m.angle - angle) < .12f);
            angle = m.angle;
            // Tracking and elapsed wall time cannot alter the musical cue.
            auto paused = d.sample(g, 100, 24, true, true, false).solo;
            assert(paused.angle == m.angle && paused.pose == m.pose && paused.reach == m.reach);
        }
        assert(std::abs(std::sin(angle)) < 1e-5f && std::cos(angle) > .999f);
        sequence[i] = (leap > .99f) + 2 * (pose > .99f) + 3 * (reach > .99f) + 4 * (turn > .99f) +
                      (std::abs(angle) > 6);
        jumps += leap > .99f;
        poses += pose > .99f;
        reaches += reach > .99f;
        spins += std::abs(angle) > 6;
    }
    assert(jumps >= 1 && jumps <= 2 && poses >= 1 && reaches == 3 && spins == 1);
    assert(sequences.insert(sequence).second);
    assert(!d.sample(g, 101, 0, false, false, true).solo.pose);
}

int main() {
    std::set<std::array<int, 8>> sequences;
    for (int i = 0; i < int(std::size(songs)); ++i)
        track(i, sequences);
    Game g;
    g.start(9);
    g.localBpm = 127;
    g.localStyle = 2;
    g.variant = 1;
    g.highlights.assign(10, .85f);
    assert(g.soloAt(6).style == 2 && std::abs(g.soloAt(7.8).angle) > 6);
    // The same turn must come back to the front if a highlight ends mid-bar.
    g.highlights[3] = 0;
    assert(std::abs(g.soloAt(6).angle) < 1.7f && g.soloAt(7.8).angle == 0);
    g.highlights.clear();
    assert(!g.soloAt(6).turn && !g.soloAt(68).jump);
}

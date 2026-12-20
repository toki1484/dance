#include "avatar/wall_dance.hpp"
#include "game/duet.hpp"
#include <cassert>

int main() {
    Game game;
    Duet scene;
    // Compare the actual moving shoe against a neutral step on all ten
    // tracks, independent of their usual LOVE/BEAT arm choreography.
    std::array<std::array<glm::vec3, 32>, std::size(songs)> paths{};
    for (int id = 0; id < int(std::size(songs)); ++id) {
        auto sample = [&](double beat, bool paused = false) {
            game.beat = beat;
            auto frame = scene.sample(game, 0, 0, true, paused, false);
            return WallDance(id, frame.weave);
        };
        game.start(id, 2);
        assert(!sample(16).amount && !sample(25.5).amount && !sample(68).amount);
        float firstAxis = 0, firstAngle = 0;
        for (int phrase = 0; phrase < 3; ++phrase) {
            float previous = 0, angle = 0, axis = 0;
            double start = 16 + 16 * phrase;
            for (int i = 0; i <= 10 * 64; ++i) {
                double beat = start + i / 64.;
                auto move = sample(beat);
                auto paused = sample(beat, true);
                assert(move.angle == paused.angle && move.accent == paused.accent);
                // A whole revolution returns to zero modulo 2 pi.
                float change = std::remainder(move.angle - previous, circleRad);
                assert(std::abs(change) < .1f);
                previous = move.angle;
                if (std::abs(angle) < std::abs(move.angle))
                    angle = move.angle;
                if (std::abs(change) > .0001f) {
                    assert(move.anchor == 1 && move.plant == 1);
                    axis = move.support;
                }
                glm::vec3 feet[2];
                for (int k : {0, 1}) {
                    float side = k ? -1.f : 1.f;
                    auto shoe = footwork(float(beat), side, 0, 1, 0);
                    move.foot(shoe, side);
                    feet[k] = shoe.offset;
                    if (side == move.support && move.anchor == 1)
                        assert(glm::distance(shoe.offset, glm::vec3(.043f * side, 0, 0)) < 1e-5f);
                    if (move.step == WallDance::Tap && move.amount == 1 && i % 64 == 32)
                        assert(shoe.offset.y == 0);
                    glm::vec3 mic(.1f, .2f, .1f);
                    move.arm(mic, side, 0);
                    assert(mic == glm::vec3(.1f, .2f, .1f));
                }
                assert(std::min(feet[0].y, feet[1].y) < 1e-6f);
                if (!phrase && i >= 64 && i < 9 * 64 && i % 16 == 0)
                    paths[id][i / 16 - 4] = feet[0] - feet[1];
            }
            assert(std::abs(std::abs(angle) - circleRad * std::abs(WallDance::phrases[id].rotation)) < .002f);
            if (!phrase) {
                firstAxis = axis;
                firstAngle = angle;
            } else {
                int sign = phrase == 1 ? -1 : 1;
                assert(axis == firstAxis * sign && std::abs(angle - firstAngle * sign) < .002f);
            }
        }
        for (int prev = 0; prev < id; ++prev) {
            float distance = 0;
            for (size_t i = 0; i < paths[id].size(); ++i)
                distance += glm::distance(paths[prev][i], paths[id][i]);
            assert(distance > .5f);
        }
        // Imported songs use the selected style even if the song index
        // differs. An omitted phrase leaves the original steps untouched.
        game.id = (id + 1) % 10;
        game.localBpm = 131;
        game.localStyle = id;
        game.highlights.assign(96, 0.f);
        game.highlights[16] = 1.f;
        game.prepareGates();
        assert(!sample(19).amount && sample(35).lead == (id % 2 ? 1.f : -1.f));
    }
}

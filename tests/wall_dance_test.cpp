#include "avatar/wall_dance.hpp"
#include "game/duet.hpp"
#include <cassert>

int main() {
    Game game;
    Duet scene;
    // Compare actual trajectories, independent of the LOVE/BEAT wrist
    // score. Changing the cue direction alone cannot make a new phrase.
    constexpr int groups = WallDance::variations;
    using Path = std::array<glm::vec3, 32>;
    std::array<Path, std::size(songs) * groups> paths{};
    for (int id = 0; id < int(std::size(songs)); ++id) {
        auto sample = [&](double beat, bool paused = false) {
            game.beat = beat;
            return scene.sample(game, 0, 0, true, paused, false).weave;
        };
        game.start(id, 2);
        assert(!sample(16).amount && !sample(25.5).amount && !sample(68).amount);
        std::array<Path, groups> hands{};
        for (int phrase = 0; phrase < groups; ++phrase) {
            float previous = 0, angle = 0, gainedLift = 0;
            double start = 16 + 16 * phrase;
            int slot = id * groups + phrase;
            const auto& pattern = WallDance::phrases[id][phrase];
            for (int i = 0; i <= 10 * 64; ++i) {
                double beat = start + i / 64.;
                auto frame = sample(beat);
                WallDance move(id, frame), paused(id, sample(beat, true));
                assert(move.angle == paused.angle && move.accent == paused.accent);
                if (frame.amount > 0) {
                    assert(frame.phrase == phrase);
                    assert(&move.phrase == &pattern);
                }
                // A whole revolution returns to zero modulo 2 pi.
                float change = std::remainder(move.angle - previous, circleRad);
                assert(std::abs(change) < .1f);
                previous = move.angle;
                if (std::abs(angle) < std::abs(move.angle))
                    angle = move.angle;
                if (std::abs(change) > .0001f) {
                    assert(move.anchor == 1 && move.plant == 1);
                    assert(move.support == (pattern.pivot % 2 ? 1 : -1));
                }
                // A streak can enlarge a step but cannot change its timing
                // or make the supporting foot leave the stage.
                frame.drive = 1;
                WallDance full(id, frame);
                assert(full.angle == move.angle && full.support == move.support);
                glm::vec3 feet[2], arms[2]{};
                for (int k : {0, 1}) {
                    float side = k ? -1.f : 1.f;
                    auto shoe = footwork(float(beat), side, 0, 1, 0);
                    auto high = shoe;
                    move.foot(shoe, side);
                    full.foot(high, side);
                    feet[k] = shoe.offset;
                    assert(high.offset.y >= shoe.offset.y - 1e-6f);
                    gainedLift += high.offset.y - shoe.offset.y;
                    if (side == move.support && move.anchor == 1) {
                        assert(glm::distance(shoe.offset, glm::vec3(.043f * side, 0, 0)) < 1e-5f);
                        assert(high.offset == shoe.offset);
                    }
                    if (move.step == WallDance::Tap && move.amount == 1 && !move.lift && i % 64 == 32)
                        assert(shoe.offset.y == 0);
                    glm::vec3 mic(.1f, .2f, .1f);
                    move.arm(mic, side, 0);
                    assert(mic == glm::vec3(.1f, .2f, .1f));
                    arms[k] = glm::vec3(.1f * side, 0, .1f);
                    move.arm(arms[k], side, 1);
                }
                assert(std::min(feet[0].y, feet[1].y) < 1e-6f);
                if (i >= 64 && i < 9 * 64 && i % 16 == 0) {
                    paths[slot][i / 16 - 4] = feet[0] - feet[1];
                    hands[phrase][i / 16 - 4] = arms[0];
                }
            }
            assert(gainedLift > 1.f);
            assert(std::abs(std::abs(angle) - circleRad * std::abs(pattern.rotation)) < .002f);
            auto distance = [](const Path& a, const Path& b) {
                float sum = 0;
                for (size_t i = 0; i < a.size(); ++i)
                    sum += glm::distance(a[i], b[i]);
                return sum;
            };
            for (int prev = 0; prev < slot; ++prev)
                assert(distance(paths[prev], paths[slot]) > .5f);
            for (int prev = 0; prev < phrase; ++prev)
                assert(distance(hands[prev], hands[phrase]) > .5f);
        }
        // An omitted phrase in an import does not consume a variation.
        game.id = (id + 1) % 10;
        game.localBpm = 131;
        game.localStyle = id;
        game.highlights.assign(96, 0.f);
        game.highlights[16] = 1.f;
        game.prepareGates();
        assert(!sample(19).amount && sample(35).lead == (id % 2 ? 1.f : -1.f));
        assert(sample(35).phrase == 0 && sample(51).phrase == 1);
        auto later = sample(83);
        assert(later.phrase == groups);
        WallDance reprise(id, later);
        assert(&reprise.phrase == &WallDance::phrases[id][0]);
        if (reprise.phrase.pivot)
            assert(reprise.support == (reprise.phrase.pivot % 2 ? -1 : 1));
    }
}

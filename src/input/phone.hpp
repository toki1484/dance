#pragma once
#include "game/game.hpp"

namespace phone {

// Bind a touch to its starting lane until it ends. Combine begin()'s
// return values for one UI event before calling Game::pressMask.
class Keys {
    struct Finger {
        uint64_t id = 0;
        int lane = -1;
    };
    std::array<Finger, 10> fingers{};

  public:
    unsigned held() const {
        unsigned mask = 0;
        for (auto f : fingers)
            if (f.lane >= 0)
                mask |= 1u << f.lane;
        return mask;
    }

    unsigned begin(uint64_t id, int lane) {
        if (lane < 0 || lane >= 4)
            return 0;
        Finger* empty = nullptr;
        bool down = false;
        for (auto& f : fingers) {
            if (f.lane < 0)
                empty = &f;
            else if (f.id == id)
                return 0;
            else if (f.lane == lane)
                down = true;
        }
        if (!empty)
            return 0;
        *empty = {id, lane};
        return down ? 0 : 1u << lane;
    }

    void end(Game& game, uint64_t id) {
        for (auto& f : fingers) {
            if (f.lane < 0 || f.id != id)
                continue;
            int lane = f.lane;
            f = {};
            if (!(held() & (1u << lane)))
                game.release(lane);
            return;
        }
    }

    void cancel(Game& game) {
        unsigned mask = held();
        fingers = {};
        for (int lane = 0; lane < 4; ++lane)
            if (mask & (1u << lane))
                game.release(lane);
    }
};

struct Pose {
    float lean = 0, drop = 0;
    bool tracked = false;
};

// Device-coordinate gravity in g, not user acceleration. Use the tangent
// plane of the first sample as a neutral reference, including when held
// at an angle. Recreate Tilt to calibrate again. No gyro integration.
class Tilt {
    double nx = 0, ny = 0, nz = 0, last = -1;
    Pose filtered;

    static float travel(double component) {
        // Rest through ~3 degrees, clear a wall at ~12 degrees.
        double mm = std::clamp((std::abs(component) - .05) / .22, 0., 1.) * 25;
        return float(std::copysign(mm, component));
    }

  public:
    Pose sample(double x, double y, double z, double seconds) {
        double length = std::sqrt(x * x + y * y + z * z);
        if (!std::isfinite(length) || length < .8 || length > 1.2 || !std::isfinite(seconds) || seconds < 0)
            return {};
        x /= length;
        y /= length;
        z /= length;
        if (last < 0) {
            if (std::abs(x) > .92)
                return {}; // Sideways, with no usable tilt reference.
            nx = x;
            ny = y;
            nz = z;
            last = seconds;
            filtered.tracked = true;
            return filtered;
        }
        // Touch events and several draws may share one motion sample.
        if (seconds <= last)
            return filtered;
        const double span = std::sqrt(ny * ny + nz * nz);
        const double dot = nx * x + ny * y + nz * z;
        float lean = travel((x - nx * dot) / span);
        float drop = std::max(0.f, travel((ny * z - nz * y) / span));
        float amount = float(1 - std::exp(-(seconds - last) / .038));
        last = seconds;
        filtered.lean += (lean - filtered.lean) * amount;
        filtered.drop += (drop - filtered.drop) * amount;
        return filtered;
    }
};

inline Pose wallPose(const Game& game, int route) {
    if (auto w = game.weave())
        return {25.f * w->side, w->low() ? 25.f : 0.f, true};
    if (game.dodgeKind() == Game::Wall::Side)
        return {route > 0 ? 25.f : -25.f, 0, true};
    return {0, game.dodgeKind() == Game::Wall::Duck ? 25.f : 0.f, true};
}

// AUTO supplies just head input. Advance through each wall at its beat
// even if a display frame spans multiple targets. Note hits must still
// come from the user, and expired notes retain their normal deadlines.
inline Pose assist(Game& game, double targetBeat, int route = -1) {
    if (!std::isfinite(targetBeat))
        return {};
    targetBeat = std::max(game.beat, targetBeat);
    while (!game.over()) {
        const int at = game.dodgeBeat();
        if (!at || at > targetBeat)
            break;
        auto pose = wallPose(game, route);
        game.tick(at, pose.lean, true, 0, pose.drop);
        if (game.dodgeBeat() == at)
            break;
    }
    game.advance(targetBeat);
    if (game.over())
        return {};

    const int at = game.dodgeBeat();
    const double until = at ? at - game.beat : 99.;
    const double elapsed = game.beat - game.headAt;
    Pose pose{0, 0, true};
    if (game.headGrade >= 0 && game.headGrade < 3) {
        // Hold until the wall passes. In the four-wall phrase, move
        // directly to the next corner without crossing neutral twice.
        const float keep = 1 - Game::PalmTap::ease((elapsed - .35) / 1.1);
        if (game.lastWall == Game::Wall::Side)
            pose.lean = game.route * 25.f * keep;
        if (game.lastWall == Game::Wall::Duck)
            pose.drop = 25.f * keep;
        if (game.lastWall == Game::Wall::Weave && game.nextWeave) {
            const auto& previous = game.weaves[game.nextWeave - 1];
            pose.lean = 25.f * previous.side * (previous.step < 4 ? 1.f : keep);
            pose.drop = previous.low() ? 25.f : 0.f;
        }
    }
    if (until <= 1.6) {
        const auto next = wallPose(game, route);
        float t = Game::PalmTap::ease((1.6 - until) / 1.2);
        pose.lean += (next.lean - pose.lean) * t;
        pose.drop += (next.drop - pose.drop) * t;
    } else if (game.palm.catchSide && game.palm.age(game.beat) >= Game::PalmTap::release) {
        pose.lean = Game::PalmTap::catchMM * game.palm.catchSide;
    } else if (auto offer = game.palmCue(); offer.reach > 0) {
        // The actual contact is still resolved after posing the model.
        pose.lean = Game::PalmTap::catchMM * offer.hand;
    }
    game.headBeat(pose.lean, true, 0, pose.drop);
    return pose;
}

} // namespace phone

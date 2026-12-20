#pragma once
#include "dualsense.hpp"
#include "game/game.hpp"

inline bool headHeld(unsigned held, int key) {
    return (held & (dualsense::headBit(key) | dualsense::headBit(key, true))) != 0;
}

inline int headDirection(unsigned held) {
    bool left = headHeld(held, 'Q'), right = headHeld(held, 'E');
    return left && right ? Game::conflict : left ? -25 : right ? 25 : 0;
}

inline bool headDuck(unsigned held) {
    return headHeld(held, 'S');
}

// Button edges have timestamps. Before applying the next edge, the previous
// state is known throughout the open interval, even if a frame missed the
// whole hit window. Never extrapolate an optical pose or a conflicting chord.
inline void advanceButtons(Game& game, double target, unsigned held) {
    if (!std::isfinite(target))
        return;
    // A stall can span more than one wall. Settle the preceding deadline
    // first so its miss cannot also swallow a correctly held next action.
    while (!game.over()) {
        const int at = game.dodgeBeat();
        if (!at || at >= target)
            break;
        const int side = game.dodgeRoute(0, false, headDirection(held), 0, headDuck(held));
        if (side && game.beat <= at) {
            game.advance(at);
            if (!game.over())
                game.judgeHead(side, true);
        } else {
            const double deadline = at + game.headWindow();
            if (target <= deadline)
                break;
            game.advance(std::nextafter(deadline, target));
        }
    }
    game.advance(target);
}

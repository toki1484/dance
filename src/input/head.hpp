#pragma once
#include "game/game.hpp"

inline int headDirection(unsigned held) {
    bool left = held & 5, right = held & 10;
    return left && right ? Game::conflict : left ? -25 : right ? 25 : 0;
}

// Button edges have timestamps. Before applying the next edge, the previous
// state is known throughout the open interval, even if a frame missed the
// whole hit window. Never extrapolate an optical pose or a conflicting chord.
inline void advanceButtons(Game& game, double target, unsigned held) {
    const int at = game.dodgeBeat();
    if (at && game.beat <= at && at < target && std::isfinite(target)) {
        const int side = game.dodgeRoute(0, false, headDirection(held));
        if (side) {
            game.advance(at);
            if (!game.over())
                game.judgeHead(side, true);
        }
    }
    game.advance(target);
}

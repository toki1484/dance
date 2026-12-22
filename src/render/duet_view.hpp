#pragma once
#include "volley.hpp"
#include "dodge.hpp"
#include "palm_hearts.hpp"
#include "game/duet.hpp"
#include "storage/album.hpp"

struct DuetView : Volley {
    Game game;
    Album album;
    Duet duet;
    Reaction response;
    unsigned addedMedals = 0;
    int albumIndex = 0;
    bool albumOpen = false, tracked = false;
    float lean = 0;
    int manualLean = 0;
    float downMM = 0;
    bool duckHeld = false;
    vec3 tapOrigin{}, heartOrigin{};
    static std::string digits(int n, int count = 2) {
        auto str = std::to_string(n);
        return std::string(std::max(0, count - int(str.size())), '0') + str;
    }
    void panel(float x, float y, float w, float h, Color color = iris) {
        front.pill({x, y, 0}, w, h, rgba(color, .62f), 2.8f);
        front.pill({x, y, 0}, w - .54f, h - .54f, rgba(0x10142f, .95f), 2.6f);
    }
    void title(const std::string& name, float x, float y, float size, Color a, Color b, float slant = .16f) {
        text.label(name, x, y - .74f, size, 0x22184f, 0, slant);
        size_t first = text.vertices.size();
        text.label(name, x, y, size, white, 0, slant);
        for (size_t i = first; i < text.vertices.size(); i++) {
            auto& v = text.vertices[i];
            v.color = mix(rgba(a), rgba(b), clamp(.5f + (v.p.y - y) / size, 0.f, 1.f));
        }
    }
    static constexpr Color love = 0xff78aa, electric = 0x5ff7ff;
    static constexpr Color stampColors[] = {love, electric, gold};
    static bool prism(unsigned bits) { return (bits & (loveMedal | beatMedal)) == (loveMedal | beatMedal); }
    const char* albumKey() const { return ps5() ? "R3" : pad() ? "RS" : "F8"; }
    const char* soundKey() const { return ps5() ? "L3" : pad() ? "LS" : "F3"; }
    void stamp(int type, float x, float y, float r, bool earned, bool fresh = false) {
        vec3 p(x, y, 0);
        Color c = earned ? stampColors[type] : 0x66638b;
        front.ring(p, r, r, rgba(earned ? 0x332049 : 0x1f2042));
        front.ring(p, r, .12f * r, rgba(c));
        if (earned)
            glow.halo(p, 1.9f * r, 1.9f * r, c, fresh ? .25f + .2f * pulse : .14f);
        if (type == 0)
            front.heart(p, r * .62f, c);
        else if (type == 1) {
            auto point = [&](float dx, float dy) { return p + r * vec3(dx, dy, 0); };
            front.tri(point(.16f, .83f), point(-.55f, -.10f), point(.20f, -.10f), rgba(c));
            front.tri(point(-.16f, -.83f), point(.55f, .10f), point(-.20f, .10f), rgba(c));
        } else {
            auto v = [&](int i) {
                return p + radial(circleRad * (.25f + i * .1f)) * r * (i % 2 ? .33f : .72f);
            };
            for (int i = 0; i < 10; ++i)
                front.tri(p, v(i), v(i + 1), rgba(c));
        }
    }
    void stampRow(float x, float y, float r, unsigned bits, unsigned added = 0) {
        for (int i = 0; i < 3; ++i)
            stamp(i, x + (i - 1) * r * 2.62f, y, r, bits & (1u << i), added & (1u << i));
    }

    // One column per medal. A recording shares its progress across all levels.
    void albumPanel() {
        const float left = wide ? -36 : 0;
        float body = wide ? 1.18f : 1.f;
        auto at = [&](float x) { return left + x * body; };
        panel(left, 0, 64 * body, 125, iris);
        title("LIVE ALBUM", at(-9), 54, 4.75f * body, love, snow);
        text.label(std::to_string(album.total()) + " / 30", at(19), 54, 3.65f * body, gold);
        front.pill({left, 48, 0}, 56 * body, 1.15f, rgba(0x373663));
        float bar = 56 * body * album.total() / 30;
        front.pill({left - 28 * body + bar / 2, 48, 0}, bar, 1.15f, rgba(gold));
        text.label("TRACK", at(-16), 42, 2.37f * body, lilac);
        for (int i = 0; i < 3; ++i) {
            const char* name[] = {"LOVE", "BEAT", "90%"};
            text.label(name[i], at(7 + i * 9), 42, 2.21f * body, stampColors[i]);
        }
        for (int i = 0; i < 10; ++i) {
            float y = 35.f - i * 7.65f;
            unsigned bits = album.medals(i);
            bool focused = albumIndex == i;
            front.pill({left, y, 0}, 58 * body, 6.86f,
                       rgba(focused ? 0x45357d
                            : i % 2 ? 0x191938
                                    : 0x232247),
                       1.25f);
            if (focused)
                front.pill({at(-28.7f), y, 0}, .8f, 5, rgba(ice));
            text.label(digits(i + 1), at(-25), y, 2.22f * body, prism(bits) ? gold : lilac);
            text.label(songs[i].title, at(-10), y, 2.76f * body, focused ? ice : snow);
            for (int j = 0; j < 3; ++j)
                stamp(j, at(7 + j * 9), y, 2.57f, bits & (1u << j));
        }
        text.jp(U"両ルートでクリアするとプリズム解放", left, -42.3f, 2.27f * body, gold);
        text.jp(U"上下で選曲　決定で選曲画面へ", left, -49, 2.15f * body, snow);
        text.label(std::string(albumKey()) + "   BACK      " + soundKey() +
                       (album.sound ? "   SFX ON" : "   SFX OFF"),
                   left, -56, 2.37f * body, ice);
        if (!wide)
            return;
        float x = 51.f;
        panel(x, 0, 82, 109, iris);
        title(songs[albumIndex].title, x, 44, 5.1f, ice, snow);
        unsigned bits = album.medals(albumIndex);
        for (int i = 0; i < 3; ++i) {
            float y = 28 - 18 * i;
            stamp(i, x - 30, y, 5.4f, bits & (1u << i));
            text.label(i == 0   ? "LOVE"
                       : i == 1 ? "BEAT"
                                : "STAR",
                       x - 14, y + 3, 3.9f, stampColors[i], 0, .12f);
            text.jp(i == 0   ? U"左を選んで完走"
                    : i == 1 ? U"右を選んで完走"
                             : U"正答率９０％以上で完走",
                    x + 5, y - 3.7f, 2.82f, snow);
            text.label(bits & (1u << i) ? "GET" : "---", x + 26, y + 3, 3.2f,
                       bits & (1u << i) ? gold : lilac);
        }
        front.pill({x, -28, 0}, 66, 11, rgba(prism(bits) ? 0x634998 : 0x2c2652), 2);
        text.label(prism(bits) ? "PRISM   /   UNLOCKED" : "PRISM   /   LOVE + BEAT", x, -28, 3.46f,
                   prism(bits) ? gold : lilac);
        text.jp(U"最後に選んだルートのメダルを獲得", x, -41, 2.72f, snow);
        text.jp(U"マイ曲のメダルは選曲画面で確認", x, -47, 2.34f, lilac);
    }

    void palmShow() {
        const auto& tap = game.palm;
        if (tap.count)
            palmHearts(*this, tapOrigin, float(game.beat - tap.at), tap.side, maxDepth, face);
        if (fx.heartAge >= 0)
            heartFinale(*this, heartOrigin, tap.age(game.beat), maxDepth, face, tap.catchSide, tap.caught());
        // A ring follows each offered hand in 3D. Leave the palm visible
        // inside the ring and the note highway clear below it.
        if (solo.reach < .35f || !game.palmCue().reach)
            return;
        for (int side : {-1, 1}) {
            if (!solo.offers(side))
                continue;
            vec3 p = palms[side > 0 ? 0 : 1] + singerShift;
            p.z = std::min(maxDepth - .9f, p.z + .75f);
            auto space = room(p + Z * .9f);
            float u = smoothstep(.35f, Game::PalmTap::open, solo.reach);
            float r = std::min({6.2f - 2.f * u, space.x, space.y, 47.f - p.y, p.y - 1.f});
            if (r < 2.f)
                continue;
            front.ring(p, r, .65f, rgba(0xae145d, .85f * u));
            front.ring(p, r - .12f, .32f, rgba(white, u));
            for (int k = 0; k < 4; ++k)
                segment(front, p, r, .64f, k * circleRad / 4 + side * beat, .8f, rgba(love, u), 1, 10);
            emblem(front, p - Y * (r - 1.28f), 1.2f, true, u);
            halo(glow, p, r * 1.4f, r * 1.4f, love, .32f * u);
        }
    }

    // The head rail is on the glass. The arriving heart moves in depth,
    // so this marker is the reliable alignment reference in either eye.
    void catchRail(float y, float scale, float age) {
        const auto& tap = game.palm;
        bool aligned = tap.aligned(lean, tracked, manualLean);
        float aim = tap.catchSide * Game::PalmTap::catchMM;
        auto point = [&](float x) { return vec3(x * scale, y, 0); };
        vec3 target = point(aim);
        Color hue = aligned ? gold : love;
        float travel = smoothstep(Game::PalmTap::release, Game::PalmTap::catchOpen, age);
        front.pill(point(0), 44 * scale, .75f * scale, rgba(0x726da0));
        front.pill(point(aim * .5f), std::abs(aim) * scale, .75f * scale, rgba(hue, .75f));
        front.ring(target, 4.15f * scale, 4.15f * scale, rgba(0x381638));
        front.ring(target, 4.15f * scale, .48f * scale, rgba(hue));
        front.heart(target, (2.25f + .55f * travel) * scale, hue);
        glow.halo(target, 8 * scale, 6 * scale, hue, aligned ? .59f : .32f);
        if (manualLean == Game::conflict)
            return;
        float x = manualLean                       ? std::copysign(Game::PalmTap::catchMM, float(manualLean))
                  : tracked && std::isfinite(lean) ? std::clamp(lean, -23.f, 23.f)
                                                   : 0.f;
        for (int sign : {-1, 1}) {
            auto cursor = point(x + sign * 3.2f);
            front.pill(cursor, 1.05f * scale, 4.2f * scale, rgba(white));
            for (int dy : {-1, 1})
                front.pill(cursor + vec3(-sign * .54f, dy * 1.9f, 0) * scale, 2.f * scale, .83f * scale,
                           rgba(white));
        }
        if (!aligned)
            front.ring(point(x), 1.25f * scale, 1.25f * scale, rgba(white));
    }

    const char* sideKey(int side) const {
        return ps5() ? (side < 0 ? "L1" : "R1") : pad() ? (side < 0 ? "LB" : "RB") : (side < 0 ? "Q" : "E");
    }

    void wallGrade(float x, float y) {
        const char* grades[] = {"PERFECT", "GREAT", "GOOD", "FAIL"};
        std::string score = std::string(grades[game.headGrade]) + (game.headPoints > 0 ? "   +" : "   ") +
                            std::to_string(game.headPoints);
        text.label(score, x, y, wide ? 3.08f : 2.64f, game.headGrade == 3 ? pink : gold);
    }

    void weaveStreak(vec3 origin, float scale) {
        for (int i = 0; i < 4; ++i) {
            bool lit = i < fx.weave.streak;
            vec3 p = origin + X * ((i - 1.5f) * 4.1f * scale);
            diamond(front, p, 1.55f * scale, 1.55f * scale, lit ? 1.f : .37f, rgba(lit ? gold : iris));
        }
    }

    // In the PC mirror the raised hands can reach the second prompt
    // row. Use the free space below LIFE for the whole wall phrase.
    float weaveHintX() const { return wide ? 77.f : 0.f; }

    void weaveHint(Dodge& wall, const Game::Weave& cue, bool safe, float t, float scale, float y) {
        const float x = manualLean == Game::conflict     ? 0.f
                        : manualLean                     ? float(manualLean)
                        : tracked && std::isfinite(lean) ? lean
                                                         : 0.f;
        const float drop = duckHeld ? 25.f : manualLean || !tracked || !std::isfinite(downMM) ? 0.f : downMM;
        wall.weave(cue, t, safe, x, drop);
        panel(0, y, 90 * scale, 10.1f * scale, safe ? Dodge::mint : Dodge::red);
        wall.weaveMap(cue, {-31 * scale, y, 0}, scale, safe, x, drop);
        const bool left = cue.side < 0;
        const auto move = cue.step == 1   ? (left ? U"頭を左へ" : U"頭を右へ")
                          : cue.step == 2 ? (left ? U"左で頭を下げる" : U"右で頭を下げる")
                          : cue.step == 3 ? (left ? U"下げたまま左へ" : U"下げたまま右へ")
                                          : (left ? U"左で元の高さへ" : U"右で元の高さへ");
        if (phoneControls()) {
            std::string dir = left ? "LEFT" : "RIGHT";
            text.label(dir + (cue.low() ? " + DOWN" : ""), 0, y + .39f * scale, 3.88f * scale,
                       safe ? Dodge::mint : white);
        } else
            text.jp(move, 0, y + .39f * scale, 3.88f * scale, safe ? Dodge::mint : white);
        text.label(safe ? "SAFE" : std::to_string(cue.step) + " / 4", 32 * scale, y + 1.85f * scale,
                   3.28f * scale, Dodge::mint);
        weaveStreak({32 * scale, y - 1.9f * scale, 0}, scale);
        const vec3 start(-18.f * scale, y - 3.61f * scale, 0);
        front.line(start, start + X * 39.f * scale, .66f * scale, rgba(0x464878));
        front.line(start, start + X * 39.f * scale * t, .83f * scale, rgba(safe ? Dodge::mint : gold));

        // Keep the new target visible for the full two beats. Put the last
        // judgement in the second row, then preview the next dance step.
        const float xx = weaveHintX(), yy = wide ? 52.15f : -64.f;
        front.pill({xx, yy, 0}, wide ? 61.f : 56.f, wide ? 6.1f : 5.6f, rgba(night, .95f));
        std::string keys = sideKey(cue.side);
        if (cue.low())
            keys += pad() ? "+DOWN" : " + S";
        if (phoneControls())
            keys = controls == Controls::Auto ? "AUTO" : "TILT";
        text.label(keys, xx - 18.4f, yy, wide ? 2.55f : 2.16f, ice);
        front.box({xx - 8, yy, 0}, .35f, 3.4f, rgba(iris));
        if (game.beat - game.headAt < .67) {
            wallGrade(xx + 9.1f, yy);
            return;
        }
        const auto next = cue.step == 1   ? U"次は頭を下げる"
                          : cue.step == 2 ? (left ? U"次は下げたまま右へ" : U"次は下げたまま左へ")
                          : cue.step == 3 ? U"次は元の高さへ"
                                          : U"通り過ぎるまでキープ！";
        if (phoneControls()) {
            const char* nextMove = cue.step == 1   ? "NEXT  DOWN"
                                   : cue.step == 2 ? (left ? "NEXT  RIGHT" : "NEXT  LEFT")
                                   : cue.step == 3 ? "NEXT  UP"
                                                   : "HOLD";
            text.label(nextMove, xx + 9.1f, yy, 2.26f, snow);
        } else
            text.jp(next, xx + 9.1f, yy, wide ? 2.62f : 2.26f, snow);
    }

    void dodgeHint(Dodge& wall, Game::Wall kind, bool safe, float t, float scale, float y) {
        const bool home = kind == Game::Wall::Center;
        const bool duck = kind == Game::Wall::Duck;
        const bool vertical = duck || kind == Game::Wall::Rise;
        const bool buttons = vertical ? (duck ? !tracked || duckHeld : game.manualRise)
                             : home   ? game.manualHome
                                      : !tracked || manualLean;
        const auto accent = safe ? Dodge::mint : white;
        const auto msg = safe       ? U"そのままキープ！"
                         : duck     ? (buttons ? (pad() ? U"十字キー下を押す" : U"Sを長押し") : U"頭を下げる")
                         : vertical ? (buttons ? U"ボタンを離す" : U"元の高さへ")
                         : home     ? (buttons ? U"ボタンを離す" : U"頭を中央へ")
                         : buttons  ? U"左か右を押す"
                                    : U"頭を左か右へ";
        panel(0, y, 90 * scale, 10.1f * scale, safe ? Dodge::mint : Dodge::red);
        if (phoneControls())
            text.label(controls == Controls::Auto ? "AUTO"
                       : safe                     ? "HOLD"
                       : duck                     ? "TILT DOWN"
                       : vertical || home         ? "RETURN"
                                                  : "TILT",
                       0, y + .39f * scale, 3.74f * scale, accent);
        else
            text.jp(msg, 0, y + .39f * scale, 3.74f * scale, accent);
        const float yy = wide ? 52.15f : -64.f;
        if (vertical) {
            const int step = duck ? 1 : 2;
            const int length = game.noFail() ? 1 : 2;
            text.label(duck ? "DUCK" : "RISE", -32 * scale, y + .32f * scale, 3.62f * scale, ice);
            text.label(safe ? "SAFE" : std::to_string(step) + " / " + std::to_string(length), 32 * scale,
                       y + .32f * scale, 3.62f * scale, Dodge::mint);
            const bool release = !duck && game.manualRise;
            float drop = duckHeld ? 25.f : release || !tracked || !std::isfinite(downMM) ? 0.f : downMM;
            wall.heightMarker(drop, duck, safe);
            front.pill({0, yy, 0}, wide ? 61.f : 56.f, wide ? 6.1f : 5.6f, rgba(night, .93f));
            const auto hint = safe && step < length ? U"次は元の高さへ"
                              : safe                ? U"通り過ぎるまで待ってね"
                              : duck    ? (buttons ? U"押したまま上の壁をくぐる" : U"頭を約２cm下げてくぐる")
                              : buttons ? U"離して下の壁をよける"
                                        : U"頭を元の高さに戻す";
            if (game.beat - game.headAt < .67)
                wallGrade(0, yy);
            else if (phoneControls())
                text.label(controls == Controls::Auto ? "AUTO"
                           : duck                     ? "TILT DOWN"
                                                      : "RETURN",
                           0, yy, 2.37f, accent);
            else
                text.jp(hint, 0, yy, wide ? 2.68f : 2.27f, accent);
        } else {
            for (int i : {-1, 1}) {
                const char* direction = i < 0 ? ">>" : "<<";
                std::string label = safe      ? "SAFE"
                                    : home    ? direction
                                    : buttons ? sideKey(i)
                                    : i < 0   ? "LEFT"
                                              : "RIGHT";
                text.label(label, i * 32 * scale, y + .32f * scale, 3.71f * scale, Dodge::mint);
            }
            wall.player(std::isfinite(lean) ? lean : 0, safe, home, yy, wide ? 1.05f : 1.f);
        }
        front.pill({0, y - 3.61f * scale, 0}, 70 * scale, .66f * scale, rgba(0x464878));
        for (int i : {-1, 1})
            front.pill({i * 35 * scale * (1 - t * .5f), y - 3.61f * scale, 0}, 35 * t * scale, .74f * scale,
                       rgba(safe ? Dodge::mint : gold));
    }
    void headRail() {
        auto& g = game;
        const float scale = wide ? 1.f : .667f, y = wide ? 61.2f : 63.25f;
        const bool home = g.home != 0;
        const float remaining = float(g.dodgeBeat() - g.beat);
        const auto kind = g.dodgeKind();
        const bool vertical =
            kind == Game::Wall::Duck || kind == Game::Wall::Rise || kind == Game::Wall::Weave;
        const float duration = kind == Game::Wall::Weave ? 2.f : 4.f;
        bool hit = g.beat - g.headAt < 1.12 && (!g.dodgeBeat() || remaining > (vertical ? 2.f : .65f));
        bool fail = hit && g.headGrade == 3;
        bool cue = !hit && g.dodgeBeat() && remaining <= duration;
        bool gift = fx.heartAge >= 0 && !hit && !cue;
        float giftAge = g.palm.age(g.beat);
        bool caught = gift && g.palm.caught();
        bool aiming =
            gift && g.palm.catchSide && !caught && giftAge >= 0 && giftAge <= Game::PalmTap::catchClose;
        auto offer = g.palmCue();
        bool highFive = offer.reach > 0 && g.beat - g.headAt > .65 && (!cue || remaining > 1.4);
        bool success = g.beat - g.palm.at < 1.2 && !hit && (!cue || remaining > 1.4);
        Dodge dodge{*this};
        if (g.beat - g.headAt < .72)
            dodge.passage(g.lastWall != Game::Wall::Side, g.headGrade == 3, float(g.beat - g.headAt));
        if (cue) {
            const bool invite = highFive || success;
            const int selected = g.dodgeRoute(lean, tracked, manualLean, downMM, duckHeld);
            float progress = clamp(1 - remaining / duration, 0.f, 1.f);
            if (const auto* step = g.weave()) {
                weaveHint(dodge, *step, selected != 0, progress, scale, y);
                return;
            }
            dodge.approach(kind, progress, invite, selected);
            if (!invite) {
                dodgeHint(dodge, kind, selected != 0, progress, scale, y);
                return;
            }
        }
        int route = g.route;
        Color accent = fail ? pink : route < 0 ? love : route > 0 ? electric : lilac;
        if (highFive || success || gift)
            accent = love;
        auto point = [&](float x, float dy = 0) { return vec3(x * scale, y + dy * scale, 0); };
        bool link = g.beat - g.linkAt < 2;
        panel(0, y, 90 * scale, 10.1f * scale,
              fail              ? pink
              : hit || success  ? gold
              : cue || highFive ? accent
                                : 0x7463cf);
        if (aiming) {
            catchRail(y, scale, giftAge);
        } else if (gift) {
            for (int i : {-1, 0, 1}) {
                auto p = point(i * 10);
                front.heart(p, (3.1f + .45f * pulse) * scale, caught ? gold : love);
                glow.halo(p, 9 * scale, 6 * scale, love, .46f);
            }
        } else {
            front.pill(point(0), 42 * scale, .77f * scale, rgba(0x726da0));
            for (int i : {-1, 0, 1}) {
                if (highFive) {
                    if (i && offer.offers(i)) {
                        float x = (palms[i > 0 ? 0 : 1] + singerShift).x;
                        float goal = solo.reach < .35f ? i * 17.f : Game::PalmTap::target(i, x);
                        auto heart = point(goal);
                        front.pill(heart, 2 * Game::PalmTap::tolerance * scale, 6.5f * scale,
                                   rgba(love, .41f), 2.3f * scale);
                        front.heart(heart, 2.6f * scale, love);
                        glow.halo(heart, 9 * scale, 7 * scale, love, .39f);
                    }
                    continue;
                }
                auto mark = point(i * 18);
                Color c = i < 0 ? love : i > 0 ? electric : gold;
                front.ring(mark, 1.1f * scale, .44f * scale, rgba(c));
            }
            auto cursor = point(std::clamp(lean, -21.f, 21.f));
            front.ring(cursor, 2.72f * scale, 2.72f * scale, rgba(white));
            front.pill(cursor, 4.65f * scale, 3.65f * scale, rgba(0x15143a));
            for (int i : {-1, 1}) {
                front.pill(cursor + X * (.92f * i * scale), .66f * scale, 1.55f * scale, rgba(accent));
                front.pill(cursor + X * (2.74f * i * scale), 1.05f * scale, 2.37f * scale, rgba(accent));
            }
        }
        auto tag = [&](int i, const std::string& label, Color c) {
            text.label(label, i * 33 * scale, y, 2.96f * scale, c, 0, .07f);
        };
        if (gift) {
            bool sent = fx.heartAge >= Game::PalmTap::release;
            if (aiming) {
                const bool left = g.palm.catchSide < 0;
                tag(-1, "CATCH", love);
                tag(1,
                    tracked ? (left ? "LEFT" : "RIGHT")
                    : ps5() ? (left ? "L1" : "R1")
                    : pad() ? (left ? "LB" : "RB")
                            : (left ? "Q" : "E"),
                    gold);
            } else {
                tag(-1,
                    caught ? "CAUGHT!"
                    : wide ? (sent ? "FOR YOU!" : "FINALE")
                           : "HEART",
                    caught ? gold : love);
                tag(1, "3 / 3", gold);
            }
            // In landscape the second hint row would cover the raised hand.
            if (wide)
                return;
        } else if (highFive) {
            tag(-1, "HIGH", love);
            tag(1, "FIVE", love);
        } else {
            const char* input = controls == Controls::Auto   ? "AUTO"
                                : controls == Controls::Tilt ? "TILT"
                                : tracked                    ? "HEAD"
                                : ps5()                      ? "L1 / R1"
                                : pad()                      ? "LB / RB"
                                                             : "Q / E";
            if (hit && g.lastWall == Game::Wall::Weave)
                weaveStreak(point(-33), scale);
            else
                tag(-1, g.route ? (g.route < 0 ? "LOVE" : "BEAT") : input, accent);
            tag(1,
                hit           ? (fail ? "" : "+") + std::to_string(g.headPoints)
                : home        ? "CENTER"
                : link        ? "+1000"
                : g.linking() ? std::to_string(g.progress) + " / " + std::to_string(g.goal())
                              : "LINK " + std::to_string(g.links),
                fail          ? pink
                : hit || link ? gold
                              : snow);
        }
        const char* left = tracked ? "LEFT" : sideKey(-1);
        const char* right = tracked ? "RIGHT" : sideKey(1);
        std::string hint;
        if (caught)
            hint = "THANK YOU!";
        else if (aiming) {
            if (g.palm.aligned(lean, tracked, manualLean))
                hint = "HOLD   /   CATCH";
            else if (g.palm.catchSide < 0)
                hint = std::string(left) + "   <   CATCH";
            else
                hint = std::string("CATCH   >   ") + right;
        } else if (highFive) {
            if (offer.offers(-1))
                hint = std::string(left) + "   <   ";
            hint += "HIGH FIVE";
            if (offer.offers(1))
                hint += std::string("   >   ") + right;
        } else if (success)
            hint = "HIGH FIVE!    " + std::to_string(g.palm.streak) + " / 3";
        else if (gift)
            hint = fx.heartAge < Game::PalmTap::release ? "HEART FINALE" : "FOR YOU!";
        else if (hit) {
            const char* grades[] = {"PERFECT", "GREAT", "GOOD"};
            if (fail)
                hint = "WALL   FAIL    -10 HP";
            else
                hint = std::string("DODGE   ") + grades[g.headGrade] + "   " +
                       (g.headErrorMs > 0 ? "+" : "") + std::to_string(g.headErrorMs) + " ms";
        } else if (link)
            hint = "LINK   +1,000";
        else if (g.linking())
            hint = std::string(g.route < 0 ? "STREAK  " : "PERFECT  ") + std::to_string(g.progress) + " / " +
                   std::to_string(g.goal());
        else if (g.chorusAt(g.beat) > .5f)
            hint = g.palm.streak > 0 && g.palm.streak < Game::PalmTap::goal
                       ? "HIGH FIVE    " + std::to_string(g.palm.streak) + " / 3"
                       : "CHORUS";
        else if (g.route)
            hint = prismActive ? "PRISM LIVE" : "LINK  x " + std::to_string(g.links);
        else if (g.gate < g.musicEnd)
            hint = controls == Controls::Auto   ? "AUTO"
                   : controls == Controls::Tilt ? "TILT   /   LEFT   RIGHT"
                   : tracked                    ? "HEAD   /   2 cm"
                                                : "LEAN    " + std::string(left) + "  /  " + right;
        if (!hint.empty()) {
            float xx = fx.weave.count > 0 ? weaveHintX() : 0.f;
            float yy = wide ? 52.15f : -64.f;
            float h = wide ? 2.85f : 2.37f;
            front.pill({xx, yy, 0}, wide ? 61.f : 56.f, wide ? 6.1f : 5.6f, rgba(night, .9f));
            text.label(hint, xx, yy, h,
                       caught                             ? gold
                       : highFive                         ? love
                       : fail                             ? pink
                       : hit || success || (link && !cue) ? gold
                       : cue                              ? snow
                                                          : accent);
        } else if (!wide)
            text.label(difficulties[g.difficulty], 0, -64, 2.3f, lilac);
    }
};

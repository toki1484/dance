#pragma once
#include "highway.hpp"
enum Mode { Menu, Playing, Result };
struct Stage : Highway {
    Renderer renderer;
    Game game;
    Mode mode = Menu;
    bool pad = false, diagnostic = false, studio = false;
    Placement placement;
    bool paused = false, help = false, tracked = false;
    int model = 0, offset = 0;
    std::array<int, 10> records{};
    float lean = 0;
    Stage() {
        auto file = readFile("assets/type.png");
        text.upload(file.data(), int(file.size()), true);
        topText.texture = eyeLetters.texture = text.texture;
    }
    std::string modelName() const {
        static constexpr const char* names[]{"Melo", "Seren", "Lumi"};
        return model < 3 ? names[model] : "VRM " + std::to_string(model - 2);
    }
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
    void playStats() {
        auto& g = game;
        float progress = clamp(float(g.beat / endBeat), 0.f, 1.f);
        float ratio = clamp(g.score / (1000.f * g.notes.size()), 0.f, 1.f);
        float x = wide ? -107.f : -29.f;
        float y = wide ? 58 : 61;
        int rank = ratio >= .94 ? 4 : ratio >= .83 ? 3 : ratio >= .67 ? 2 : ratio >= .46 ? 1 : 0;
        Color grades[] = {lime, ice, iris, bloom, lemon};
        float w = wide ? 52.f : 21.f;
        float left = x + (wide ? 9.4f : 4.9f);
        front.pill({x, y, 0}, wide ? 13.5f : 6.8f, wide ? 15.f : 8.6f, rgba(0x1c214e, .91f), 1.1f);
        text.label(std::string(1, "DCBAS"[rank]), x, y, wide ? 10.7f : 5.7f, grades[rank], 0, .1f);
        text.label("SCORE", left + (wide ? 5.6f : 4.2f), y + (wide ? 5.65f : 3.4f), wide ? 3.f : 1.95f, snow);
        front.pill({left + w / 2, y, 0}, w, wide ? 2.85f : 1.44f, rgba(0x565688));
        front.pill({left + w * ratio / 2, y, 0}, w * ratio, wide ? 2.85f : 1.44f, rgba(grades[rank]));
        for (int i = 0; i < 4; i++) {
            float loc = left + w * (i == 0 ? .46f : i == 1 ? .67f : i == 2 ? .83f : .94f);
            front.box({loc, y, 0}, .22f, wide ? 3.8f : 1.75f, rgba(white));
            if (wide)
                text.label(std::string(1, "CBAS"[i]), loc, y + 4.4f, 2.5f, snow);
        }
        text.label(digits(g.score, 8), left + (wide ? 16.f : 9.f), y - (wide ? 5.75f : 3.55f),
                   wide ? 5.1f : 2.85f, snow);
        float right = wide ? 94 : 31, lifeW = wide ? 41 : 20;
        Color life = g.hp > 30 ? 0x74f9ac : 0xff525e;
        front.heart({right - lifeW - (wide ? 4.3f : 2.5f), y, 0}, wide ? 2.48f : 1.55f, life);
        text.label("LIFE", right - lifeW + (wide ? 3.5f : 2.15f), y + (wide ? 4.3f : 3.24f),
                   wide ? 3 : 1.95f);
        text.label(std::to_string(g.hp), right - (wide ? 3.5f : 2.5f), y + (wide ? 4.3f : 3.24f),
                   wide ? 3.8f : 2.3f);
        front.pill({right - lifeW / 2, y, 0}, lifeW, wide ? 3 : 1.92f, rgba(0x434570));
        front.pill({right - lifeW + lifeW * g.hp / 200, y, 0}, lifeW * g.hp / 100, wide ? 3 : 1.92f,
                   rgba(life));
        if (wide) {
            front.ring({107, 59, 0}, 4.6f, 4.6f, rgba(snow));
            for (float i : {-1.05f, 1.05f})
                front.box({107 + i, 59, 0}, 1.18f, 4.25f, rgba(night));
            text.label(pad ? "START" : "P", 107, 51.8f, 2.45f, lilac);
            panel(-87, 22, 51, 16, blue);
            text.label(songs[g.id].title, -87, 24.2f, 3.95f);
            text.label("TRACK " + digits(g.id + 1) + "    /    " + std::to_string(songs[g.id].bpm) + " BPM",
                       -87, 18.8f, 2.35f, ice);
        }
        front.box({0, 67.64f, 0}, half() * 2, .6f, rgba(0x292b55));
        front.box({half() * (progress - 1), 67.64f, 0}, half() * 2 * progress, .6f, rgba(ice));
        if (g.combo) {
            float cx = wide ? 90 : 23.85f, cy = wide ? 13 : 44;
            float kick = 1 + .09f * expf(-14.f * float(g.seconds(g.beat - g.last)));
            glow.halo({cx, cy, 0}, wide ? 32 : 11, wide ? 23 : 10, 0xb335ff, .38f);
            text.label("COMBO", cx, cy + (wide ? 12.5f : 5.2f), wide ? 4.2f : 1.96f, lilac);
            title(std::to_string(g.combo), cx, cy, (wide ? 16.8f : 6.8f) * kick, 0xd3b6ff, white, .06f);
        }
        float hitAt = g.last;
        int grade = g.grade;
        for (auto& hit : g.hits)
            if (hit.beat > hitAt) {
                hitAt = hit.beat;
                grade = hit.grade;
            }
        bool bonus = g.beat - g.flash < 1.6;
        bool ready = beat < 3.98f;
        if (ready || bonus || (grade >= 0 && g.seconds(g.beat - hitAt) < .46)) {
            const char* name[] = {"PERFECT", "GREAT", "GOOD", "FAIL"};
            const Color color[] = {ice, lime, lemon, 0xff657e};
            std::string word = bonus   ? "LEAN  +1500"
                               : ready ? "READY  " + std::to_string(4 - int(beat))
                                       : name[grade];
            auto c = bonus ? lemon : ready ? ice : color[grade];
            float age = ready || bonus ? 0 : float(g.seconds(g.beat - hitAt));
            float scale = 1 + .16f * expf(-age * 17);
            float h = (wide ? 6.5f : 3.55f) * scale;
            float xx = wide ? -79.f : -21.8f;
            float yy = (wide ? -1.3f : 44.f) + age * 4;
            if (!wide)
                h = 2.63f * scale;
            glow.halo({xx, yy, 0}, wide ? 32 : 13, h * 1.63f, c, .52f);
            for (int j = 0; j < 8; j++) {
                float a = circleRad * j / 8;
                text.label(word, xx + .44f * cosf(a), yy + .44f * sinf(a), h, 0x191534, 0, .17f);
            }
            title(word, xx, yy, h, c, white, .17f);
        }
        if (g.gate < 100 && g.gate - g.beat < 3.5) {
            float x = wide ? 89.f : 15.f, y = wide ? -9.f : -63.75f;
            panel(x, y, 28, 5.6f, iris);
            front.box({x, y, 0}, 24, .42f, rgba(iris));
            front.box({x + g.side * 9, y, 0}, 4.6f, 3.25f, rgba(lemon));
            front.ring({x + std::clamp(lean * .5f, -10.f, 10.f), y, 0}, 1.26f, 1.26f, rgba(snow), 24);
            text.label(g.side < 0 ? "< LEAN LEFT" : "LEAN RIGHT >", wide ? x : -15, y + (wide ? 6.1f : 0.f),
                       wide ? 3.2f : 2.36f, lemon);
        } else if (!wide)
            text.label(songs[g.id].title, 0, -64, 2.55f, lilac);
    }

    void menuCard() {
        auto& song = songs[game.id];
        float x = wide ? -78 : 0, y = wide ? 31.5f : 55.6f;
        glow.halo({x, y, 0}, 46, 16, iris, .40f);
        if (wide) {
            auto center = vec3(x, y, 0);
            for (int i = 0; i < 92; i++) {
                auto at = [&](int j) {
                    float a = j * circleRad / 92;
                    return center + vec3(39 * cosf(a), 9.6f * sinf(a) + 5.4f * cosf(a), 3 * sinf(a));
                };
                front.line(at(i), at(i + 1), .28f, rgba(ice, .79f));
            }
            float a = -beat * .45f;
            vec3 comet = center + vec3(39 * cosf(a), 9.6f * sinf(a) + 5.4f * cosf(a), 3 * sinf(a));
            sparkle(front, comet, 2.15f, snow);
            glow.halo(comet, 8, 8, ice, .86f);
        }
        text.label("O R B I T    /    L I V E", x, y + (wide ? 15.5f : 8.3f), wide ? 2.86f : 1.9f, ice);
        title("Orbit", x - (wide ? 16.8f : 12.4f), y, wide ? 13.3f : 9.5f, 0x7fe9ff, white);
        title("Pop", x + (wide ? 21.f : 15.8f), y, wide ? 13.3f : 9.5f, 0xf585df, white);
        if (wide) {
            text.label("TRACK  SELECT", 78, 53, 4.7f, white, 0, .1f);
            for (int j = 0; j < 10; j++) {
                bool sel = j == game.id;
                float px = sel ? 75.f : 78.f, py = 41 - j * 9.55f;
                if (sel)
                    glow.halo({px, py, 0}, 52, 10, iris, .27);
                front.pill({px, py, 0}, 66, 8.5f, rgba(sel ? ice : 0x171b40, sel ? 1 : .87f), 1.85f);
                front.pill({px - 31, py, 0}, .92f, 5, rgba(sel ? night : songs[j].accent));
                text.label(digits(j + 1), px - 26, py, 2.55f, sel ? night : lilac);
                text.label(songs[j].title, px - 2, py, 3.25f, sel ? night : snow);
                text.label(std::to_string(songs[j].bpm), px + 25, py, 2.55f, sel ? night : lilac);
            }
            text.label(pad ? "D-PAD    SELECT" : "<    SELECT    >", 78, -56.6f, 2.78f, ice);
        }
        float cy = wide ? -.7f : -37.f;
        panel(x, cy, wide ? 68 : 60, wide ? 23 : 17, iris);
        text.label(song.title, x, cy + (wide ? 3 : 2.05f), wide ? 5.4f : 4.1f, snow);
        text.label(std::to_string(song.bpm) + " BPM", x - (wide ? 15 : 12), cy - (wide ? 5 : 4),
                   wide ? 3.14f : 2.29f, ice);
        text.label("BEST " + std::to_string(records[game.id]), x + (wide ? 13 : 10), cy - (wide ? 5 : 4),
                   wide ? 3.14f : 2.29f, 0xffb6ed);
        if (!wide) {
            for (int s : {-1, 1})
                text.label(s < 0 ? "<" : ">", s * 26, cy, 3.5f, ice);
            front.pill({0, cy + 9, 0}, 24, 4.15f, rgba(0x5846ae));
            text.label("TRACK  " + digits(game.id + 1) + " / 10", 0, cy + 9, 2.1f);
        }
        float by = wide ? -24 : -51.88f;
        front.pill({x, by - 1, 0}, wide ? 53 : 42, wide ? 12 : 7.3f, rgba(0x6b3e9a));
        front.pill({x, by, 0}, wide ? 53 : 42, wide ? 12 : 7.3f, rgba(0xfe83d1));
        text.label(pad ? "A   PLAY" : "ENTER   PLAY", x, by, wide ? 4.25f : 2.85f, night);
        float keysY = wide ? -39 : -59.5f;
        text.label(std::string(pad ? "Y" : "V") + "   " + modelName(), x - (wide ? 14 : 11), keysY,
                   wide ? 3.6 : 2.35, snow);
        text.label(pad ? "X   HELP" : "F2   HELP", x + (wide ? 14 : 11), keysY, wide ? 3.6 : 2.35, snow);
    }
    void resultCard() {
        float x = wide ? 76 : 0, y = wide ? 8 : -40;
        panel(x, y, 63, 29, iris);
        auto& g = game;
        title(g.hp ? "STAGE CLEAR" : "TRY AGAIN", x, y + 10, 4.4f, g.hp ? ice : pink, snow);
        text.label(std::to_string(g.score) + " pts", x, y + 3.4f, 4.65f, snow);
        text.label("BEST " + std::to_string(g.best) + "    LEAN " + std::to_string(g.bonus), x, y - 2, 2.24f,
                   lilac);
        const char* label[] = {"Perfect", "Great", "Good", "Fail"};
        for (int i = 0; i < 4; i++) {
            float px = x + (i - 1.5f) * 14;
            text.label(label[i], px, y - 6.65f, 2.35f, i == 3 ? pink : ice);
            text.label(std::to_string(g.counts[i]), px, y - 10.5f, 2.5f);
        }
        front.pill({x, y - 19.5f, 0}, 41, 6.7f, rgba(ice));
        text.label(pad ? "A   TRACKS" : "ENTER   TRACKS", x, y - 19.5f, 2.5f, night);
        if (wide)
            title(songs[g.id].title, -78, 0, 6, ice, white);
    }
    void instructions() {
        panel(0, 0, 63, 124, iris);
        text.jp(U"遊び方", 0, 54, 4.6f, snow);
        text.jp(U"判定ラインに重なる瞬間に押してね", 0, 46, 2.48f, ice);
        for (int i = 0; i < 4; i++) {
            float x = (i - 1.5f) * 13;
            front.pill({x, 37, 0}, 11, 8, rgba(lanes[i]), 1.8f);
            text.label(std::string(1, (pad ? "XAYB" : "DFJK")[i]), x, 37, 4.3f, night);
        }
        text.jp(U"金色は帯の終わりまで長押し", 0, 28, 2.5f, lemon);
        text.jp(U"緑のペアは同時押し", 0, 22.4f, 2.5f, lime);
        const char* label[] = {"Perfect", "Great", "Good", "Fail"};
        const char* ms[] = {"45 ms", "90 ms", "130 ms", "Miss"};
        const char* points[] = {"+1,000", "+600", "+300", "-10 HP"};
        for (int i = 0; i < 4; i++) {
            float y = 15 - i * 5.8f;
            text.label(label[i], -17, y, 2.9f, i == 3 ? pink : ice);
            text.label(ms[i], 0, y, 2.65f, snow);
            text.label(points[i], 17, y, 2.65f, i == 3 ? pink : lilac);
        }
        text.jp(U"合図で頭を左右に約２cm動かそう", 0, -10, 2.33f, ice);
        text.jp(pad ? U"LB / RB で代用" : U"Q / E で代用", 0, -15.4f, 2.24f, lilac);
        text.jp(pad ? U"Start  一時停止" : U"P  一時停止", 0, -21, 2.25f, snow);
        text.jp(U"左右キーでタイミング調整", 0, -30, 2.46f, snow);
        text.label("<   " + std::to_string(offset) + " ms   >", 0, -37, 3.64f, ice);
        text.jp(U"音が遅い場合は値を増やす", 0, -44, 2.1f, lilac);
        text.jp(pad ? U"A  戻る" : U"Enter  戻る", 0, -55, 2.8f, snow);
    }
    void studioCard() {
        title(modelName() + "   /   STUDIO", 0, 58, 3.85f, ice, snow);
        text.jp(U"頭を左右に動かしてみよう", 0, 51, 2.3f, lilac);
        panel(0, -42, 59, 21);
        text.jp(U"飛び出し", -14, -36, 2.55f, snow);
        text.jp(U"大きさ", 14, -36, 2.55f, snow);
        const char32_t* levels[] = {U"控えめ", U"標準", U"手前"};
        text.jp(levels[placement.depth], -14, -42, 3.5f, bloom);
        text.label(std::to_string(placement.percent()) + "%", 14, -42, 3.8f, ice);
        for (int s : {-1, 1}) {
            front.pill({14 * s, -48, 0}, 13, 4.7f, rgba(s < 0 ? bloom : ice));
            text.label(s < 0 ? "F5" : "F6", 14 * s, -48, 2.45f, night);
        }
        text.jp(U"F7  初期化    F9  戻る", 0, -58.5f, 2.1f, lilac);
    }
    // PC-only status is appended after both XR layers have been released.
    void pcStatus(const std::string& status, const std::string& layers) {
        if (mode != Menu || help)
            return;
        bool live = status == "MN1 LIVE" || status == "MN1 TRACKED";
        if (diagnostic) {
            topText.jp(U"PC  平面表示", 0, 62, 2.2, white);
            topText.label(status, 0, -42.5f, 2.7f, live ? mint : gold);
            if (live && !layers.empty())
                topText.label(layers, 0, -53, 2.35, layers.find("OK") != std::string::npos ? mint : gold);
            if (live)
                topText.jp(U"立体は本体を確認", 0, -48, 2.2, white);
            else if (status == "NO RUNTIME")
                topText.jp(U"ランタイム未検出", 0, -48, 2.2, white);
            else if (status == "XR HELD")
                topText.jp(U"顔の位置と機種を確認", 0, -48, 2.2, white);
            else if (status == "XR WAIT")
                topText.jp(U"ランタイムの開始待ち", 0, -48, 2.2, white);
            else
                topText.jp(U"接続設定を確認", 0, -48, 2.2, white);
        } else {
            overlay.pill({0, -65, 0}, 59, 3.9f, rgba(night, .94));
            topText.label("PC 2D   /   " + status + "   /   F1  XR    F9  3D", 0, -65, 1.9, white);
        }
    }
    void make(Avatar& dancer, float time) {
        beat = studio ? .7f : mode == Playing ? float(game.beat) : time * songs[game.id].bpm / 60;
        pulse = .5f + .5f * cosf(beat * circleRad);
        if (!diagnostic && !help)
            dancer.pose(beat, studio ? 0 : game.id, placement);
        layout(dancer, false);
    }
    // Called once per screen shape. An entire OpenXR pair shares the same
    // layout and skinning results, including the contact shadows.
    void layout(const Avatar& dancer, bool landscape) {
        wide = landscape;
        for (auto batch : {&back, &lights, &deck, &front, &text, &overlay, &topText, &glow, &road, &accents,
                           &targets, &bars})
            batch->vertices.clear();
        lift = 0;
        if (diagnostic) {
            text.label("DEPTH CHECK", 0, 51, 4);
            text.label("F1   BACK     R   RETRY     F10   LOG", 0, -58, 2.5f);
            text.jp(U"手前", 0, 35, 2.5f, pink);
            text.jp(U"奥", 0, -35, 2.5f, mint);
            int i = -1;
            for (auto c : {mint, white, pink}) {
                back.ring({0, i * 23, i * 6}, 8, 1, rgba(c));
                text.label((i == 1 ? "+" : "") + std::to_string(i * 6) + " MM", 0, i * 23, 2, c, i * 6);
                i++;
            }
            return;
        }
        auditorium(songs[game.id].accent, mode == Playing);
        if (help) {
            instructions();
            return;
        }
        if (mode == Playing)
            lift = (wide ? 18.2f : 10.7f) - (placement.size == 1 ? 5.75f : 0.f);
        podium(dancer, placement, mode == Playing);
        if (mode == Playing) {
            float since = beat - game.fever;
            if (since < 3.f)
                flourish(since, 1.f - smoothstep(1.f, 3.f, since));
        } else
            flourish(beat * .47f, .86f);
        if (studio)
            studioCard();
        else if (mode == Menu)
            menuCard();
        else if (mode == Result)
            resultCard();
        else {
            highway(game, pad);
            playStats();
            if (paused) {
                overlay.box({0, 0, 0}, half() * 2, 140, rgba(0x070819, .73f));
                overlay.pill({0, 0, 0}, 57, 34, rgba(iris), 3);
                overlay.pill({0, 0, 0}, 56.5f, 33.5f, rgba(night), 3);
                topText.jp(U"一時停止", 0, 9, 4.5f, snow);
                topText.label(pad ? "START   RESUME" : "P   RESUME", 0, 0, 2.8, ice);
                topText.label(pad ? "BACK   TRACKS" : "ESC   TRACKS", 0, -7, 2.4, lilac);
            }
        }
    }
    void render(Avatar& dancer, mat4 panel, int eyeIndex = -1) {
        renderer.begin(panel, placement.frontLimit());
        renderer.draw(back);
        auto add = [&](const Batch& b) {
            glBlendFuncSeparate(GL_ONE_MINUS_DST_COLOR, GL_ONE, GL_ZERO, GL_ONE);
            renderer.draw(b, false, true);
            glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ZERO, GL_ONE);
        };
        add(lights);
        renderer.draw(road);
        add(accents);
        renderer.draw(targets);
        renderer.draw(bars);
        // The translucent podium stays above the distant end of the runway.
        renderer.draw(deck);
        if (!diagnostic && !help) {
            glEnable(GL_DEPTH_TEST);
            renderer.projection(panel * shift(Y * lift));
            for (auto& p : dancer.parts)
                renderer.draw(p.batch, model < 2);
            renderer.projection(panel);
            glDisable(GL_DEPTH_TEST);
        }
        renderer.draw(front);
        add(glow);
        renderer.draw(text);
        renderer.draw(overlay);
        renderer.draw(topText);
        if (diagnostic && eyeIndex >= 0) {
            eyeLetters.vertices.clear();
            eyeLetters.label(eyeIndex ? "R" : "L", eyeIndex ? 23 : -23, 45, 3.6, white);
            renderer.draw(eyeLetters);
        }
        glDisable(GL_BLEND);
        glBindVertexArray(0);
        glUseProgram(0);
        glDisable(GL_CLIP_DISTANCE0);
        glDisable(GL_CLIP_DISTANCE1);
    }
};

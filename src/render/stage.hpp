#pragma once
#include "duet_view.hpp"
#include "microphone.hpp"
#include "audio/music_library.hpp"
#include "track_label.hpp"
enum Mode { Menu, Playing, Result };
struct Stage : DuetView {
    Renderer renderer;
    Batch microphone;
    localmusic::Library library;
    std::array<TrackLabel, 10> names;
    TrackLabel avatarName;
    TrackLabel& localTitle() { return names[library.index % 10]; }
    double tempo() const {
        if (library.active)
            return library.track ? library.track->analysis.bpm : 120.;
        return songs[game.id].bpm;
    }
    int style() const { return library.active && library.track ? int(library.track->key % 10) : game.id; }
    Mode mode = Menu;
    bool xyna = false;
    bool diagnostic = false, studio = false;
    Placement placement;
    bool paused = false, help = false;
    int model = 0, offset = 0;
    std::array<std::array<int, 10>, 3> records{};
    std::optional<uint64_t> localKey() const {
        if (library.active && library.track)
            return library.track->key;
        return {};
    }
    unsigned medals() const {
        return library.active && !library.track ? 0 : album.medals(game.id, localKey());
    }
    unsigned recordFinale() {
        if (!game.over() || game.failed() || (library.active && !library.track))
            return 0;
        unsigned ending = game.route < 0 ? loveMedal : game.route > 0 ? beatMedal : 0;
        return album.earn(game.id, localKey(), ending | (game.starClear() ? starMedal : 0));
    }
    explicit Stage(const std::filesystem::path& atlas = "assets/type.png") {
        auto file = readFile(atlas);
        text.upload(file.data(), int(file.size()), true);
        topText.texture = eyeLetters.texture = text.texture;
    }
    bool customModel() const { return model >= 3 && !xyna; }
    std::string modelName() const {
        static constexpr const char* names[]{"Melo", "Seren", "Lumi"};
        if (xyna)
            return "XYNA";
        return customModel() ? "VRM" : names[model];
    }
    static Color difficultyColor(int level) {
        constexpr Color palette[] = {lime, ice, bloom};
        return palette[level];
    }
    void liveGauge() {
        auto& live = game.live;
        float x = wide ? -87.f : 0.f, y = wide ? 39.f : 58.f;
        Color c = live.level == 4 ? gold : live.level >= 2 ? bloom : ice;
        float step = wide ? 10.f : 2.52f;
        if (wide) {
            text.label("LIVE", x - 14.9f, y, 3.2f, c, 0, .12f);
            text.label(difficulties[game.difficulty], x, y, 2.6f, difficultyColor(game.difficulty));
        }
        auto rate = live.samples ? std::to_string(live.percent()) + "%" : "--%";
        text.label(rate, wide ? x + 14.9f : x, y, wide ? 3.7f : 2.65f, snow, 0, .1f);
        for (int i = 0; i < 4; i++) {
            vec3 q(x + step * (i - 1.5f), y - (wide ? 4.35f : 3.5f), 0);
            bool active = i < live.level;
            front.pill(q, step * .88f, wide ? 1.67f : .94f, rgba(active ? c : 0x484773));
            if (active)
                glow.halo(q, step * 1.35f, wide ? 5.f : 2.25f, c, .45f);
        }
    }
    void difficultyPicker(float x, float y) {
        constexpr int tracks = 10;
        static const auto counts = [] {
            std::array<std::array<int, 3>, tracks> r{};
            for (int k = 0; k < tracks; k++)
                for (int d = 0; d < 3; d++)
                    r[k][d] = int(chart(k, d).size());
            return r;
        }();
        float step = wide ? 19.6f : 16.2f;
        for (int d = 0; d < 3; d++) {
            bool on = game.difficulty == d;
            Color c = difficultyColor(d);
            vec3 q(x + (d - 1) * step, y, 0);
            if (on)
                glow.halo(q, step * .86f, 6, c, .43f);
            front.pill(q, step - .95f, wide ? 7.8f : 5.7f, rgba(on ? c : 0x23254f), wide ? 1.7f : 1.1f);
            text.label(difficulties[d], q.x, y, wide ? 2.67f : 2.13f, on ? night : lilac, 0, on ? .08f : 0.f);
        }
        for (int side : {-1, 1}) {
            vec3 p(x + side * step * 1.69f, y, 0);
            float r = wide ? 1.69f : 1.33f;
            for (int h : {-1, 1})
                front.line(p + side * r * .52f * Y, p - side * r * .52f * Y + h * r * X, .65f, rgba(snow));
        }
        float yy = y + (wide ? 7.9f : 5.26f);
        float spacing = game.noFail() ? step * 1.11f : (wide ? 14.f : 12.f);
        text.jp(U"上下で難易度", x - spacing, yy, wide ? 2.56f : 1.94f, snow);
        if (game.noFail()) {
            front.pill({x, yy, 0}, wide ? 17.f : 14.f, wide ? 4.7f : 3.55f, rgba(0x15404e));
            text.label("NO FAIL", x, yy, wide ? 2.35f : 1.85f, lime);
        }
        auto count = library.active
                         ? (library.track ? int(library.track->analysis.charts[game.difficulty].size()) : 0)
                         : counts[game.id][game.difficulty];
        text.label((count ? std::to_string(count) : "--") + " NOTES", x + spacing, yy, wide ? 2.61f : 1.93f,
                   difficultyColor(game.difficulty));
    }
    void playStats() {
        auto& g = game;
        liveGauge();
        headRail();
        float progress = clamp(float(g.beat / g.finishBeat), 0.f, 1.f);
        float ratio = clamp(g.score / (1000.f * g.notes.size()), 0.f, 1.f);
        float x = wide ? -107.f : -29.f;
        float y = wide ? 58 : 57.7f;
        int rank = g.rank();
        Color grades[] = {lime, ice, iris, bloom, lemon};
        float w = wide ? 52.f : 16.8f;
        float left = x + (wide ? 9.4f : 4.9f);
        front.pill({x, wide ? y : y - 1.4f, 0}, wide ? 13.5f : 6.8f, wide ? 15.f : 6.73f,
                   rgba(0x1c214e, .91f), 1.1f);
        text.label(std::string(1, "DCBAS"[rank]), x, wide ? y : y - 1.4f, wide ? 10.7f : 4.85f, grades[rank],
                   0, .1f);
        if (wide)
            text.label("SCORE", left + 5.6f, y + 5.65f, 3.f, snow);
        front.pill({left + w / 2, y, 0}, w, wide ? 2.85f : 1.44f, rgba(0x565688));
        front.pill({left + w * ratio / 2, y, 0}, w * ratio, wide ? 2.85f : 1.44f, rgba(grades[rank]));
        for (int i = 0; i < 4; i++) {
            float loc = left + w * Game::rankPoints[i] / 1000.f;
            front.box({loc, y, 0}, .22f, wide ? 3.8f : 1.75f, rgba(white));
            if (wide)
                text.label(std::string(1, "CBAS"[i]), loc, y + 4.4f, 2.5f, snow);
        }
        text.label(digits(g.score, 8), left + (wide ? 16.f : 8.4f), y - (wide ? 5.75f : 3.36f),
                   wide ? 5.1f : 2.52f, snow);
        float right = wide ? 94 : 31, lifeW = wide ? 41 : 14.6f;
        Color life = g.hp > 30 ? 0x74f9ac : g.noFail() ? ice : 0xff525e;
        front.heart({right - lifeW - (wide ? 4.3f : 2.5f), y, 0}, wide ? 2.48f : 1.55f, life);
        if (wide) {
            text.label("LIFE", right - lifeW + 3.5f, y + 4.3f, 3.f);
            if (g.noFail())
                text.label("NO FAIL", right - lifeW * .5f, y + 4.3f, 2.5f, lime);
        }
        text.label(std::to_string(g.hp), wide ? right - 3.5f : 8.94f, wide ? y + 4.3f : y,
                   wide ? 3.8f : 2.15f);
        front.pill({right - lifeW / 2, y, 0}, lifeW, wide ? 3 : 1.92f, rgba(0x434570));
        front.pill({right - lifeW + lifeW * g.hp / 200, y, 0}, lifeW * g.hp / 100, wide ? 3 : 1.92f,
                   rgba(life));
        if (!wide && g.noFail() && !g.hp)
            text.label("NO FAIL", right - lifeW * .5f, y, 1.86f, lime);
        if (wide) {
            front.ring({107, 59, 0}, 4.6f, 4.6f, rgba(snow));
            for (float i : {-1.05f, 1.05f})
                front.box({107 + i, 59, 0}, 1.18f, 4.25f, rgba(night));
            text.label(ps5() ? "OPTIONS" : pad() ? "START" : "P", 107, 51.8f, 2.45f, lilac);
            panel(-87, 22, 51, 16, blue);
            if (library.active)
                localTitle().label(-87, 24.2f, 3.85f, 46, snow);
            else
                text.label(songs[g.id].title, -87, 24.2f, 3.95f);
            text.label((library.active ? "MY MUSIC" : "TRACK " + digits(g.id + 1)) + "    /    " +
                           std::to_string(int(std::lround(tempo()))) + " BPM",
                       -87, 18.8f, 2.35f, ice);
        }
        front.box({0, 67.64f, 0}, half() * 2, .6f, rgba(0x292b55));
        front.box({half() * (progress - 1), 67.64f, 0}, half() * 2 * progress, .6f, rgba(ice));
        if (g.combo) {
            float cx = wide ? 90 : 26.4f, cy = wide ? 13 : 53.62f;
            float kick = 1 + .09f * expf(-14.f * float(g.seconds(g.beat - g.last)));
            glow.halo({cx, cy, 0}, wide ? 32 : 11, wide ? 23 : 10, 0xb335ff, .38f);
            text.label("COMBO", wide ? cx : 14.4f, wide ? cy + 12.5f : cy, wide ? 4.2f : 2.24f, lilac);
            title(std::to_string(g.combo), cx, cy, (wide ? (g.combo >= 1000 ? 13.3f : 16.8f) : 3.6f) * kick,
                  0xd3b6ff, white, .06f);
        }
        float hitAt = g.last;
        int grade = g.grade;
        for (auto& hit : g.hits)
            if (hit.beat > hitAt) {
                hitAt = hit.beat;
                grade = hit.grade;
            }
        bool ready = beat < 3.98f;
        if (ready || (grade >= 0 && g.seconds(g.beat - hitAt) < .46)) {
            const char* name[] = {"PERFECT", "GREAT", "GOOD", "FAIL"};
            const Color color[] = {ice, lime, lemon, 0xff657e};
            std::string word = ready ? "READY  " + std::to_string(4 - int(beat)) : name[grade];
            auto c = ready ? ice : color[grade];
            float age = ready ? 0 : float(g.seconds(g.beat - hitAt));
            float scale = 1 + .16f * expf(-age * 17);
            float h = (wide ? 6.5f : 3.55f) * scale;
            float xx = wide ? -79.f : -21.8f;
            float yy = (wide ? -1.3f : 49.6f) + age * 4;
            if (!wide)
                h = 2.63f * scale;
            glow.halo({xx, yy, 0}, wide ? 32 : 13, h * 1.63f, c, .52f);
            for (int j = 0; j < 8; j++) {
                float a = circleRad * j / 8;
                text.label(word, xx + .44f * cosf(a), yy + .44f * sinf(a), h, 0x191534, 0, .17f);
            }
            title(word, xx, yy, h, c, white, .17f);
        }
    }

    void importHint(float x, float y, float h) {
        if (pad())
            text.jp(ps5() ? U"L1 / R1   曲リスト切替" : U"LB / RB   曲リスト切替", x, y, h, ice);
        else
            text.jp(library.active ? U"O   曲を追加     Tab   内蔵曲" : U"O   曲を追加     Tab   マイ曲", x,
                    y, h, ice);
    }
    void localList() {
        const int page = library.index / 10 * 10;
        const int rows = std::min(10, library.count() - page);
        text.label("MY MUSIC", 68, 53, 4.6f, white, 0, .1f);
        front.pill({100, 53, 0}, 23, 6.3f, rgba(0x37286b));
        text.label(digits(library.index + 1) + " / " + digits(library.count()), 100, 53, 2.51f, ice);
        for (int j = 0; j < rows; ++j) {
            bool on = j + page == library.index;
            float px = on ? 75 : 78, py = 41 - j * 9.55f;
            if (on)
                glow.halo({px, py, 0}, 52, 10, iris, .32f);
            front.pill({px, py, 0}, 66, 8.5f, rgba(on ? ice : 0x171b40, on ? 1.f : .9f), 1.85f);
            Color fg = on ? night : lilac;
            text.label(digits(j + page + 1), px - 27, py, 2.48f, fg);
            names[j].label(px - 2, py, 3.02f, 39, on ? night : snow);
            auto ext = library.files[j + page].extension().u8string().substr(1);
            for (char& ch : ext)
                if (ch >= 'a' && ch <= 'z')
                    ch -= 32;
            text.label(ext, px + 25, py, 2.26f, fg);
        }
        if (rows < 7) {
            float y = std::min(-13.f, 26.f - rows * 9.55f);
            panel(78, y, 65, 19, iris);
            text.jp(U"音楽ファイルをドロップ", 78, y + 3.4f, 2.78f, snow);
            text.label("MP3   WAV   FLAC   OGG   M4A", 78, y - 3.8f, 2.32f, ice);
        }
        text.label(pad() ? "D-PAD    SELECT"
                         : (library.count() > 10 ? "<   SELECT   >      PgUp / PgDn" : "<    SELECT    >"),
                   78, -56.6f, 2.78f, ice);
    }
    void localCard(float x, float cy) {
        localTitle().label(x, cy + (wide ? 3.25f : 2.15f), wide ? 4.95f : 3.8f, wide ? 62 : 44, snow);
        float y = cy - (wide ? 5.1f : 3.1f);
        if (library.failed)
            text.jp(U"読込失敗  形式と長さを確認", x, y, wide ? 2.87f : 2.05f, pink);
        else if (!library.track)
            text.jp(library.queued ? U"解析後にスタート" : U"曲を解析中", x, y, wide ? 2.91f : 2.05f, ice);
        else {
            auto seconds = int(library.track->duration);
            text.label(std::to_string(int(std::lround(tempo()))) + " BPM", x - (wide ? 22 : 18), y,
                       wide ? 2.79f : 2.1f, ice);
            text.label(std::to_string(seconds / 60) + ":" + digits(seconds % 60), x - (wide ? 5 : 4), y,
                       wide ? 2.79f : 2.1f, lilac);
            text.label("BEST " + std::to_string(library.best(game.difficulty)), x + (wide ? 15 : 12), y,
                       wide ? 2.8f : 2.05f, 0xffb6ed);
        }
    }
    struct Picker {
        vec2 center, size;
        bool contains(vec2 p) const { return all(lessThanEqual(abs(p - center), size * .5f)); }
    };
    static Picker avatarButton(bool landscape) {
        return landscape ? Picker{{0, -52}, {45, 9}} : Picker{{2, -61.15f}, {22, 4.25f}};
    }
    static Picker avatarCycle(bool landscape) {
        return landscape ? Picker{{1, -41.7f}, {45, 7}} : Picker{{-20.5f, -61.15f}, {22, 4.25f}};
    }
    void prompt(int lane, const char* keyboard, const std::string& action, float x, float y, float h,
                Color color) {
        if (ps5()) {
            float width = 0;
            for (unsigned char c : action)
                width += (advances[c] + 1) * h / 36;
            symbol(lane, {x - width * .5f - .4f * h, y, 0}, h, color == night ? night : symbols[lane]);
            text.label(action, x + .9f * h, y, h, color);
        } else {
            auto key = pad() ? std::string(1, "XAYB"[lane]) : std::string(keyboard);
            text.label(key + "   " + action, x, y, h, color);
        }
    }
    void avatarControls() {
        const auto button = avatarButton(wide);
        const vec3 c(button.center, 0);
        const auto size = button.size;
        float unit = size.y;
        front.pill(c, size.x, size.y, rgba(ice), unit * .46f);
        front.pill(c, size.x - .1f * unit, .9f * unit, rgba(0x252453), unit * .42f);
        vec3 key = c - X * (size.x * .5f - unit * .65f);
        front.pill(key, unit * .8f, unit * .66f, rgba(ice), unit * .18f);
        text.label("M", key.x, key.y, unit * .41f, night);
        text.jp(U"VRMを選択", c.x + unit * .4f, c.y, unit * .405f, snow);

        vec2 name = avatarCycle(wide).center;
        float h = wide ? 3.55f : 2.25f, span = wide ? 20.f : 9.7f;
        if (ps5())
            symbol(2, {name.x - span, name.y, 0}, h, symbols[2]);
        else
            text.label(pad() ? "Y" : "V", name.x - span, name.y, h, ice);
        if (customModel())
            avatarName.label(name.x, name.y, h, wide ? 32 : 15.f, snow);
        else if (xyna && wide)
            text.label("XYNA  /  REMmaple", name.x, name.y, 2.55f, snow);
        else
            text.label(modelName(), name.x, name.y, h, snow);
        text.label(">", name.x + span, name.y, h, ice);
    }
    static Picker albumButton(bool landscape) {
        return landscape ? Picker{{-78, 16.5f}, {62, 6.3f}} : Picker{{-20, -25.2f}, {19, 4.3f}};
    }
    void albumShortcut() {
        auto button = albumButton(wide);
        auto [x, y] = std::pair{button.center.x, button.center.y};
        front.pill({x, y, 0}, button.size.x, button.size.y, rgba(0x282153, .97f), 1.55f);
        auto bits = medals();
        text.label(std::string(albumKey()) + "  ALBUM", wide ? x - 18 : x, y, wide ? 2.68f : 1.96f, ice);
        if (wide) {
            stampRow(x, y, 2.48f, bits);
            if (prism(bits))
                text.label("PRISM", x + 19, y, 2.82f, gold, 0, .1f);
            else
                text.label(std::to_string(album.total()) + " / 30", x + 19, y, 2.68f, lilac);
        } else {
            front.pill({20, y, 0}, 18, 4.4f, rgba(0x282153, .97f), 1.55f);
            stampRow(20, y, 1.89f, bits);
        }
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
        if (wide) {
            text.label("D U E T    /    L I V E     2", x, y + 15.5f, 2.86f, ice);
            text.label(std::string(soundKey()) + (album.sound ? "   SFX ON" : "   SFX OFF"), 0, 55.3f, 2.48f,
                       album.sound ? ice : lilac);
            importHint(x, -57, 2.72f);
        } else
            importHint(x, 63.45f, 2.12f);
        title("Orbit", x - (wide ? 16.8f : 12.4f), y, wide ? 13.3f : 9.5f, 0x7fe9ff, white);
        title("Pop", x + (wide ? 21.f : 15.8f), y, wide ? 13.3f : 9.5f, 0xf585df, white);
        if (wide && library.active)
            localList();
        else if (wide) {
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
            text.label(pad() ? "D-PAD    SELECT" : "<    SELECT    >", 78, -56.6f, 2.78f, ice);
        }
        float cy = wide ? 1.3f : -33.4f;
        panel(x, cy, wide ? 68 : 60, wide ? 21 : 13.8f, iris);
        if (library.active)
            localCard(x, cy);
        else {
            text.label(song.title, x, cy + (wide ? 3 : 2.18f), wide ? 5.4f : 4.1f, snow);
            text.label(std::to_string(song.bpm) + " BPM", x - (wide ? 15 : 12), cy - (wide ? 5 : 3.1f),
                       wide ? 3.14f : 2.29f, ice);
            text.label("BEST " + std::to_string(records[game.difficulty][game.id]), x + (wide ? 13 : 10),
                       cy - (wide ? 5 : 3.1f), wide ? 3.14f : 2.29f, 0xffb6ed);
        }
        if (!wide) {
            for (int s : {-1, 1})
                text.label(s < 0 ? "<" : ">", s * 26, cy, 3.5f, ice);
            front.pill({0, cy + 7.5f, 0}, 24, 4.15f, rgba(0x5846ae));
            text.label(library.active ? "MY  " + digits(library.index + 1) + " / " + digits(library.count())
                                      : "TRACK  " + digits(game.id + 1) + " / 10",
                       0, cy + 7.5f, 2.1f);
        }
        albumShortcut();
        difficultyPicker(x, wide ? -22.f : -48.18f);
        float by = wide ? -36 : -55.2f;
        front.pill({x, by - 1, 0}, wide ? 53 : 42, wide ? 10.6f : 5.66f, rgba(0x6b3e9a));
        front.pill({x, by, 0}, wide ? 53 : 42, wide ? 10.6f : 5.66f, rgba(0xfe83d1));
        prompt(1, "ENTER",
               library.failed   ? "RETRY"
               : library.queued ? "WAIT"
                                : "PLAY",
               x, by, wide ? 4.25f : 2.49f, night);
        avatarControls();
        if (wide) {
            prompt(0, "F2", "HELP", x - 14, -48, 3.35f, snow);
            text.label("F9   STUDIO", x + 14, -48, 3.35f, snow);
        } else
            prompt(0, "F2", "HELP", 23, -61.15f, 2.25f, snow);
    }
    void resultCard() {
        float x = wide ? 76 : 0, y = wide ? 8 : -41.8f;
        panel(x, y + 2.5f, 63, 34, iris);
        auto& g = game;
        title(g.failed() ? "TRY AGAIN" : "STAGE CLEAR", x, y + 10, 4.4f, g.failed() ? pink : ice, snow);
        text.label(std::to_string(g.score) + " pts", x, y + 3.4f, 4.65f, snow);
        text.label("MAX COMBO " + std::to_string(g.best) + "    DODGE " + std::to_string(g.dodgesCleared()),
                   x, y - 2, 2.06f, lilac);
        const char* label[] = {"Perfect", "Great", "Good", "Fail"};
        for (int i = 0; i < 4; i++) {
            float px = x + (i - 1.5f) * 14;
            text.label(label[i], px, y - 6.65f, 2.35f, i == 3 ? pink : ice);
            text.label(std::to_string(g.counts[i] + g.headCounts[i]), px, y - 10.5f, 2.5f);
        }
        front.pill({x, y - 19.5f, 0}, 41, 6.7f, rgba(ice));
        prompt(1, "ENTER", "TRACKS", x, y - 19.5f, 2.5f, night);
        text.label(std::string(difficulties[g.difficulty]) + "    /    HIT  " + g.live.overallLabel(), x,
                   y + 16.3f, wide ? 2.85f : 2.45f, difficultyColor(g.difficulty));
        if (wide) {
            if (library.active)
                localTitle().label(-78, 22, 5.6f, 68, snow);
            else
                title(songs[g.id].title, -78, 22, 6, ice, white);
        }
        float cx = wide ? -78 : 0, cy = wide ? 0 : -16;
        unsigned bits = medals();
        bool unlocked = prism(bits) && (addedMedals & (loveMedal | beatMedal));
        panel(cx, cy, wide ? 62 : 60, wide ? 30 : 10.5f, unlocked ? gold : iris);
        if (wide) {
            text.label(g.route < 0   ? "LOVE    /    FINALE"
                       : g.route > 0 ? "BEAT    /    FINALE"
                                     : "DUET LIVE",
                       cx, cy + 10, 3.25f, g.route < 0 ? love : electric, 0, .13f);
            stampRow(cx, cy, 5.65f, bits, addedMedals);
        } else
            stampRow(cx - 17, cy, 3.36f, bits, addedMedals);
        std::string reward = unlocked      ? "PRISM UNLOCKED!"
                             : addedMedals ? "NEW MEDAL!"
                             : g.failed()  ? "RETRY"
                             : prism(bits) ? "PRISM LIVE"
                                           : "LIVE ALBUM";
        auto infoX = wide ? cx : cx + 10;
        text.label(reward, infoX, cy + (wide ? -10.f : 1.75f), wide ? 3.6f : 2.53f,
                   addedMedals ? gold : lilac);
        text.label(std::string(g.route < 0   ? "LOVE   /   "
                               : g.route > 0 ? "BEAT   /   "
                                             : "") +
                       "LINK  x " + std::to_string(g.links),
                   infoX, cy + (wide ? -20.f : -2.1f), wide ? 3.2f : 2.f, g.route < 0 ? love : electric);
        if (wide)
            text.jp(U"両ルートで完走するとプリズム解放", cx, -29, 2.46f, lilac);
    }
    void instructions() {
        panel(0, 0, 63, 124, iris);
        text.jp(U"遊び方", 0, 56, 4.35f, snow);
        text.jp(U"選曲中は上下で難易度を変更", 0, 50.6f, 2.35f, ice);
        text.jp(U"判定ラインに重なる瞬間に押してね", 0, 46, 2.29f, ice);
        for (int i = 0; i < 4; i++) {
            float x = (i - 1.5f) * 13;
            front.pill({x, 37, 0}, 11, 8, rgba(lanes[i]), 1.8f);
            legend(i, {x, 37, 0}, 4.3f, true);
        }
        text.jp(U"金は長押し　緑のペアは同時押し", 0, 28, 2.28f, lemon);
        text.jp(U"ラブは３連続成功　ビートは満点２回", 0, 22.4f, 2.31f, lime);
        const char* label[] = {"Perfect", "Great", "Good", "Fail"};
        const char* ms[] = {"45 ms", "90 ms", "130 ms", "Miss"};
        const char* points[] = {"+1,000", "+600", "+300", "-10 HP"};
        for (int i = 0; i < 4; i++) {
            float y = 15 - i * 5.8f;
            text.label(label[i], -17, y, 2.9f, i == 3 ? pink : ice);
            text.label(ms[i], 0, y, 2.65f, snow);
            text.label(points[i], 17, y, 2.65f, i == 3 ? pink : lilac);
        }
        text.jp(game.difficulty == 2 ? U"HARD　頭を下げたまま左右へ" : U"EASY は HP 0 でも続行", 0, -7.9f,
                2.25f, lime);
        text.jp(U"赤い壁をよけて緑へ　頭を左右に約２cm", 0, -12.6f, 2.34f, ice);
        text.jp(ps5()   ? U"L1 / R1 で代用　中央で離す"
                : pad() ? U"LB / RB で代用　中央で離す"
                        : U"Q / E で代用　中央で離す",
                0, -17, 2.24f, lilac);
        text.jp(ps5()   ? U"Options  一時停止"
                : pad() ? U"Start  一時停止"
                        : U"P  一時停止",
                0, -21.5f, 2.25f, snow);
        text.jp(U"O で音楽を追加   Tab で切替", 0, -26, 2.26f, lemon);
        text.jp(U"左右キーでタイミング調整", 0, -31.5f, 2.46f, snow);
        text.label("<   " + std::to_string(offset) + " ms   >", 0, -37, 3.64f, ice);
        text.jp(U"音が遅い場合は値を増やす", 0, -41.9f, 2.1f, lilac);
        text.jp(U"HIGH FIVE　手に頭を合わせてね", 0, -45.7f, 2.2f, love);
        text.jp(pad() ? U"頭を下げる　十字キー下でもOK　離すと戻る" : U"頭を下げる　SでもOK　離すと戻る", 0,
                -49.5f, 2.12f, lemon);
        text.jp(ps5()   ? U"M  VRMを選択    △  切替"
                : pad() ? U"M  VRMを選択    Y  切替"
                        : U"M  VRMを選択    V  切替",
                0, -53.4f, 2.2f, ice);
        text.jp(ps5() ? U"○  戻る" : pad() ? U"A  戻る" : U"Enter  戻る", 0, -57.5f, 2.65f, snow);
    }
    void studioCard() {
        if (customModel())
            avatarName.label(0, 58, 3.85f, 52, snow);
        else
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
    void pcStatus(const std::string& status, const std::string& layers, const std::string& binding) {
        if (mode != Menu || help || albumOpen)
            return;
        bool live = status == "MN1 LIVE" || status == "MN1 TRACKED";
        if (diagnostic) {
            topText.jp(U"PC  平面表示", 0, 62, 2.2, white);
            topText.label("F4   D3D11 / OpenGL", 0, 56.8f, 2.17f, ice);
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
            float y = wide ? -65.f : -65.55f;
            overlay.pill({0, y, 0}, 64, 3.9f, rgba(night, .94));
            auto connection = live ? status + "  " + binding : status;
            topText.label("PC 2D  /  " + connection + "  /  F1 XR   F9 3D", 0, y, 1.9, white);
        }
    }
    Placement livePlacement() const {
        Placement placed = placement;
        // Increase apparent size as she steps in. Respect the studio
        // settings and leave headroom for the largest model preset.
        const float closeUp = std::max(steps, 2.7f * fx.weave.finish);
        placed.extraHeight = closeUp * (placed.size == 1 ? 1.f : 2.65f) * (placed.depth == 0 ? .56f : 1.f);
        return placed;
    }
    float wallFocus = 0;
    void positionSinger(bool landscape) {
        wide = landscape;
        lift = 0;
        if (mode == Menu && !wide && !studio)
            lift = 2.8f + std::max(0.f, placement.slide()) * .46631f;
        if (mode == Playing)
            lift = (wide ? 11.65f : 10.7f) - (placement.size == 1 ? 5.75f : 0.f) -
                   .65f * livePlacement().extraHeight;
        travel(livePlacement(), mode == Playing ? wallFocus : 0);
    }
    void make(Avatar& dancer, float time) {
        beat = studio ? .7f : mode == Playing ? float(game.beat) : float(time * tempo() / 60);
        if (library.active) {
            int first = library.index / 10 * 10;
            for (int j = 0; j < 10 && first + j < library.count(); ++j)
                names[j].set(library.files[first + j], text.texture);
        }
        pulse = .5f + .5f * cosf(beat * circleRad);
        rehearse(game, mode == Playing);
        const float until = game.dodgeBeat() ? game.dodgeBeat() - beat : 99.f;
        wallFocus = std::max(1 - smoothstep(2.f, 4.5f, until),
                             1 - smoothstep(.5f, 2.f, float(game.beat - game.headAt)));
        float priorHeart = response.heartAge;
        response =
            studio ? Reaction{} : duet.sample(game, time, lean, mode == Playing, paused, mode == Result);
        showReaction(response, mode != Menu && prism(medals()));
        if (!diagnostic && !help && !albumOpen) {
            dancer.pose(beat, studio ? 0 : style(), livePlacement(), energy, jump, response);
            microphone.vertices.clear();
            if (dancer.micSize > 0)
                drawMicrophone(microphone, dancer.hands[1], dancer.micTip, dancer.micSize * .79f,
                               game.route < 0 ? love : electric);
            dancer.uploadPose();
            measure(dancer);
            // Judge once, after skinning, on the MN1's panel. The desktop
            // mirror and the two eyes can redraw without consuming a touch.
            // Follow both skinned hands until release. Once the heart is
            // airborne its trajectory no longer follows the spreading arms.
            if (response.heartAge >= 0 && (response.heartAge <= Game::PalmTap::release || priorHeart < 0)) {
                positionSinger(false);
                heartOrigin = (palms[0] + palms[1]) * .5f + singerShift + vec3(0, -.8f, .8f);
            }
            if (mode == Playing && !paused && !studio && solo.reach >= Game::PalmTap::open) {
                positionSinger(false);
                if (game.meetPalm(lean, tracked, manualLean, palms[0].x + singerShift.x,
                                  palms[1].x + singerShift.x))
                    tapOrigin = palms[game.palm.side > 0 ? 0 : 1] + singerShift;
            }
        }
        layout(dancer, false);
    }
    // Called once per screen shape. An entire OpenXR pair shares the same
    // layout and skinning results, including the contact shadows.
    void layout(const Avatar& dancer, bool landscape) {
        wide = landscape;
        for (auto batch : {&back, &lights, &walls, &wallLights, &deck, &front, &text, &overlay, &topText,
                           &glow, &road, &accents, &targets, &bars})
            batch->vertices.clear();
        avatarName.clear();
        if (library.active)
            for (auto& name : names)
                name.clear();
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
        auditorium(songs[style()].accent, mode == Playing);
        if (albumOpen) {
            albumPanel();
            return;
        }
        if (help) {
            instructions();
            return;
        }
        positionSinger(landscape);
        podium(dancer, livePlacement(), mode == Playing, floorShift, singerShift);
        if (mode == Playing) {
            float since = beat - game.fever;
            if (since < 3.f)
                flourish(since, 1.f - smoothstep(1.f, 3.f, since));
            float headAge = float(beat - game.flash);
            if (headAge < 1.6f)
                flourish(headAge * 1.5f, 1.f - smoothstep(.4f, 1.6f, headAge));
        } else
            flourish(beat * .47f, .86f);
        if (xyna && (studio || (mode == Menu && !wide)))
            text.label("XYNA   /   REMmaple", 0, studio ? -29.4f : 44.5f, wide ? 2.7f : 1.9f, snow);
        // The phone has native controls around the live model.
        if (phoneControls() && mode != Playing)
            return;
        if (studio)
            studioCard();
        else if (mode == Menu)
            menuCard();
        else if (mode == Result)
            resultCard();
        else {
            highway(game);
            if (spotlight > 0)
                back.box({0, 0, 0}, half() * 2, 140, rgba(0x210c34, .49f * spotlight));
            if (spotlight < 1) {
                // Fade the concert lighting behind the hands, keeping
                // the highway and all scored cues at full brightness.
                const auto firstLight = lights.vertices.size(), firstGlow = glow.vertices.size(),
                           firstEffect = front.vertices.size();
                lightShow(livePlacement());
                routeShow(game);
                volleys(game);
                if (spotlight > 0) {
                    auto dim = [&](Batch& batch, size_t first) {
                        for (size_t i = first; i < batch.vertices.size(); ++i)
                            batch.vertices[i].color.a *= 1 - spotlight;
                    };
                    dim(lights, firstLight);
                    dim(glow, firstGlow);
                    dim(front, firstEffect);
                }
            }
            palmShow();
            playStats();
            if (paused && !phoneControls()) {
                overlay.box({0, 0, 0}, half() * 2, 140, rgba(0x070819, .73f));
                overlay.pill({0, 0, 0}, 57, 34, rgba(iris), 3);
                overlay.pill({0, 0, 0}, 56.5f, 33.5f, rgba(night), 3);
                topText.jp(U"一時停止", 0, 9, 4.5f, snow);
                topText.label(ps5()   ? "OPTIONS   RESUME"
                              : pad() ? "START   RESUME"
                                      : "P   RESUME",
                              0, 0, 2.8, ice);
                topText.label(ps5()   ? "CREATE   TRACKS"
                              : pad() ? "BACK   TRACKS"
                                      : "ESC   TRACKS",
                              0, -7, 2.4, lilac);
            }
        }
    }
    void render(Avatar& dancer, mat4 panel, int eyeIndex = -1) {
        renderer.begin(panel, placement.frontLimit());
        renderer.draw(back);
        auto add = [&](const Batch& b) {
            glBlendFuncSeparate(GL_ONE_MINUS_DST_COLOR, GL_ONE, GL_ZERO, GL_ONE);
            renderer.draw(b, true);
            glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ZERO, GL_ONE);
        };
        add(lights);
        renderer.draw(walls);
        add(wallLights);
        renderer.draw(road);
        add(accents);
        renderer.draw(targets);
        renderer.draw(bars);
        // The translucent podium stays above the distant end of the runway.
        renderer.draw(deck);
        if (!diagnostic && !help && !albumOpen) {
            glEnable(GL_DEPTH_TEST);
            renderer.offset(singerShift, true);
            dancer.draw(renderer, model < 2);
            if (dancer.micSize > 0)
                renderer.draw(microphone);
            renderer.offset(vec3(0));
            glDisable(GL_DEPTH_TEST);
        }
        renderer.draw(front);
        add(glow);
        renderer.draw(text);
        if (customModel())
            avatarName.draw(renderer);
        if (library.active)
            for (auto& name : names)
                name.draw(renderer);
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
#ifndef ORBIT_GLES
        glDisable(GL_CLIP_DISTANCE0);
        glDisable(GL_CLIP_DISTANCE1);
#endif
    }
};

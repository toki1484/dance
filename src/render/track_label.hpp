#pragma once

#include "render.hpp"
#include <filesystem>
#include <memory>
#ifdef _WIN32
#include <windows.h>
#endif

// Imported tracks can contain characters outside the compact UI atlas. Keep
// their measured advances so the list and the HUD can share a single texture.
class TrackLabel {
    Batch batch;
    std::filesystem::path title;
    struct Glyph {
        float width;
        int tile;
    };
    std::vector<Glyph> letters;
    Glyph dots{};
    bool clipped = false;

#ifdef _WIN32
    static constexpr float em = 46;
    struct Texture {
        GLuint id = 0;
        ~Texture() {
            if (id)
                glDeleteTextures(1, &id);
        }
    };
    std::unique_ptr<Texture> texture;
    int pixels = 0;
    static constexpr int rows = 96, pad = 10;

    static HFONT selectFont(HDC dc, const std::wstring& text) {
        bool japanese = std::any_of(text.begin(), text.end(), [](wchar_t ch) {
            return (ch >= 0x3000 && ch < 0xa000) || (ch >= 0xff00 && ch < 0xffef);
        });
        // GDI silently substitutes a Latin-only font when the requested
        // family is missing. Check the selected face before accepting it.
        for (auto face :
             {L"Meiryo UI", L"Yu Gothic UI", L"Noto Sans CJK JP", L"Noto Sans JP", L"MS Gothic"}) {
            HFONT font =
                CreateFontW(-56, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_TT_PRECIS,
                            CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, DEFAULT_PITCH, face);
            if (!font)
                continue;
            HGDIOBJ old = SelectObject(dc, font);
            WORD glyph = 0xffff;
            if (old &&
                (!japanese || (GetGlyphIndicesW(dc, L"\u3042", 1, &glyph, GGI_MARK_NONEXISTING_GLYPHS) == 1 &&
                               glyph != 0xffff)))
                return font;
            if (old)
                SelectObject(dc, old);
            DeleteObject(font);
        }
        return nullptr;
    }

    bool rasterize(const std::wstring& text) {
        struct Canvas {
            HDC dc = CreateCompatibleDC(nullptr);
            HFONT font = nullptr;
            HBITMAP bitmap = nullptr;
            ~Canvas() {
                if (dc)
                    DeleteDC(dc);
                if (bitmap)
                    DeleteObject(bitmap);
                if (font)
                    DeleteObject(font);
            }
        } surface;
        HDC dc = surface.dc;
        if (!dc)
            return false;
        surface.font = selectFont(dc, text);
        if (!surface.font)
            return false;

        // Separate cells prevent the next glyph bleeding into a shortened
        // title under mipmapping. Never break a UTF-16 pair or voiced kana.
        struct Cell {
            const wchar_t* start;
            int length, x;
        };
        std::vector<Cell> cells;
        pixels = 0;
        auto measure = [&](const wchar_t* start, int n, Glyph& glyph) {
            SIZE size{};
            if (!GetTextExtentPoint32W(dc, start, n, &size) || size.cx <= 0 || size.cx > 256)
                return false;
            cells.push_back({start, n, pixels + pad});
            glyph = {float(size.cx) / em, pixels};
            pixels += int(size.cx) + 2 * pad;
            return true;
        };
        if (!measure(L"\u2026", 1, dots))
            return false;
        for (size_t i = 0; i < text.size();) {
            size_t first = i++;
            if (IS_HIGH_SURROGATE(text[first]) && i < text.size() && IS_LOW_SURROGATE(text[i]))
                ++i;
            while (i < text.size() &&
                   (text[i] == 0x3099 || text[i] == 0x309a || (text[i] >= 0x300 && text[i] <= 0x36f) ||
                    (text[i] >= 0xfe00 && text[i] <= 0xfe0f)))
                ++i;
            Glyph g{};
            if (!measure(text.data() + first, int(i - first), g))
                continue;
            if (pixels > 2048) {
                pixels = g.tile;
                cells.pop_back();
                clipped = true;
                break;
            }
            letters.push_back(g);
        }
        if (letters.empty())
            return false;
        pixels = (pixels + 7) & ~7;
        BITMAPINFO info{};
        auto& h = info.bmiHeader;
        h.biSize = sizeof h;
        h.biWidth = pixels;
        h.biHeight = -rows;
        h.biPlanes = 1;
        h.biBitCount = 32;
        h.biCompression = BI_RGB;
        void* bits = nullptr;
        surface.bitmap = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
        if (!surface.bitmap || !bits || !SelectObject(dc, surface.bitmap))
            return false;
        PatBlt(dc, 0, 0, pixels, rows, BLACKNESS);
        SetBkMode(dc, TRANSPARENT);
        SetTextAlign(dc, TA_LEFT | TA_BASELINE);
        SetTextColor(dc, RGB(255, 255, 255));
        for (const auto& c : cells)
            if (!TextOutW(dc, c.x, rows / 2 + 20, c.start, c.length))
                return false;
        GdiFlush();
        std::vector<unsigned char> mask(pixels * rows);
        for (size_t i = 0; i < mask.size(); ++i)
            mask[i] = static_cast<unsigned char*>(bits)[i * 4 + 1];
        texture = std::make_unique<Texture>();
        glGenTextures(1, &texture->id);
        if (!texture->id)
            return false;
        batch.texture = texture->id;
        glBindTexture(GL_TEXTURE_2D, batch.texture);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_R8, pixels, rows, 0, GL_RED, GL_UNSIGNED_BYTE, mask.data());
        const GLint swizzle[]{GL_ONE, GL_ONE, GL_ONE, GL_RED};
        glTexParameteriv(GL_TEXTURE_2D, GL_TEXTURE_SWIZZLE_RGBA, swizzle);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
        glGenerateMipmap(GL_TEXTURE_2D);
        return true;
    }
#endif

    void emit(Glyph g, float x, float y, float height, Color color) {
#ifdef _WIN32
        if (texture) {
            float w = g.width * em + pad * 2;
            for (auto q : {vec2(0, 0), vec2(1, 0), vec2(1, 1), vec2(1, 1), vec2(0, 1), vec2(0, 0)}) {
                vec3 p{x + (q.x * w - pad) * height / em, y + (.5f - q.y) * rows * height / em, 0};
                batch.vertices.push_back({p, {}, {(g.tile + q.x * w) / pixels, q.y}, rgba(color)});
            }
            return;
        }
#endif
        if (g.tile == -1)
            batch.label("...", x + g.width * height / 2, y, height, color);
        else
            batch.glyph(g.tile, {x + g.width * height / 2, y, 0}, height, color);
    }

  public:
    TrackLabel() = default;
    TrackLabel(const TrackLabel&) = delete;
    TrackLabel& operator=(const TrackLabel&) = delete;
    TrackLabel(TrackLabel&&) noexcept = default;
    TrackLabel& operator=(TrackLabel&&) noexcept = default;

    void set(const std::filesystem::path& file, GLuint atlas = 0, const char* fallback = "Local Track") {
        auto stem = file.stem();
        if (stem == title && batch.texture) {
#ifdef _WIN32
            if (texture)
                return;
#endif
            if (batch.texture == atlas)
                return;
        }
        clear();
        title = std::move(stem);
        letters.clear();
        clipped = false;
        batch.texture = 0;
#ifdef _WIN32
        texture.reset();
        if (!title.empty() && rasterize(title.native()))
            return;
        texture.reset();
        letters.clear();
        clipped = false;
#endif
        // The headless preview borrows the game's existing font texture.
        batch.texture = atlas;
        dots = {3 * (advances['.'] + 1) / 36.f, -1};
        if (!atlas || title.empty())
            return;
        std::string ascii;
        for (auto ch : title.native()) {
            if (ch > 32 && ch < 127)
                ascii += char(ch);
            else if (!ascii.empty() && ascii.back() != ' ')
                ascii += ' ';
        }
        if (!ascii.empty() && ascii.back() == ' ')
            ascii.pop_back();
        if (ascii.empty())
            ascii = fallback;
        for (unsigned char c : ascii)
            letters.push_back({(advances[c] + 1) / 36.f, c});
    }

    void clear() { batch.vertices.clear(); }

    void label(float x, float y, float height, float maxWidth, Color color) {
        if (!batch.texture || letters.empty() || height <= 0 || maxWidth <= 0)
            return;
        float width = 0;
        for (auto g : letters)
            width += g.width;
        size_t n = letters.size();
        // Allow modest scaling, then truncate to keep the title readable.
        bool shorten = clipped || width * height * .8f > maxWidth;
        if (shorten) {
            width += dots.width;
            while (n && width * height * .8f > maxWidth)
                width -= letters[--n].width;
        }
        height = std::min(height, maxWidth / width);
        x -= width * height / 2;
        for (size_t i = 0; i < n; ++i) {
            emit(letters[i], x, y, height, color);
            x += letters[i].width * height;
        }
        if (shorten)
            emit(dots, x, y, height, color);
    }

    void draw(Renderer& renderer) { renderer.draw(batch); }
};

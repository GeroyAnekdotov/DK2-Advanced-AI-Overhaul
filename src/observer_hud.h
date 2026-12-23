// Created and maintained by GeroyAnekdotov.
// Copyright (c) 2026 GeroyAnekdotov.
#pragma once

// AAO Observer HUD (Stage 1): a compact panel of live keeper statistics drawn over the frame in Observer Mode.
// Pure part: the font, the pixel formats, the canvas, the panel text model, the layout and the HUD state. It reads and
// writes nothing of the game and is tested without it (tests/session_log_driver.cpp, group "Observer HUD"). The game
// side (observer_hud.cpp) fills a Snapshot from the world and hands a locked frame to the Canvas.
//
// Design (docs/AAO_NEXT_ARCHITECTURE.md, "Observer HUD"):
// - Rendering is AAO's own software rasterizer on the composed frame: the frame's off-screen surface is locked with the
//   game's own lock (MyDdSurfaceEx_resolveDesc 005B5BE0), as the native screenshot does, after the scene is drawn and
//   before it is presented. It needs no GDI (the GOG patch's surfaces have no device context), no font of the system and
//   no texture of the game, so it works in a window and full screen, with every engine and at any resolution.
// - A panel is text: lines of positioned, coloured segments in character cells (PanelText). The keeper table is one
//   such panel; a later Strategy Inspector (current objective, next objective, decision criteria, blockers) is planned
//   as another panel built from a read-only inspection of the planners, laid out by the same code. Not implemented.
// - The font is an original 5x7 capital font of AAO, drawn in integer multiples so that it stays sharp at 4K.

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "team_numbers.h"

namespace aao::hud {

    // ---- Configuration and state ------------------------------------------------------------------------------------

    // DIK_F11. Not bound by the DK2 default key table (Flame PlayerCfg.cpp, defaultKeyTable: F1-F6 only), not F9
    // (Observer view, DIK 0x43), not F10 (the Windows menu key) and not F12 (Flame's wireframe patch).
    inline constexpr unsigned toggleKeyDik = 0x57;
    inline constexpr const wchar_t *toggleKeyName = L"F11";
    inline constexpr const char *toggleKeyText = "F11";

    // Native gameCfg.useFe_playMode of a network game (the same rule as Observer Mode: never in network play).
    inline constexpr int networkPlayMode = 3;

    // The HUD exists only while Observer Mode is configured (DK2_AAO_OBSERVER PLAYER or FULL_MAP) in a playable,
    // non-network map. It is presentation state of this process only: never saved, never sent, never read by AI code.
    struct State {
        bool matchActive = false;
        bool allowed = false;
        bool visible = false;
        unsigned toggles = 0;

        void beginMatch(bool observerEnabled, bool playable, int playMode) {
            matchActive = true;
            allowed = observerEnabled && playable && playMode != networkPlayMode;
            visible = allowed; // shown at the start of every match, also after loading a save
            toggles = 0;
        }
        void endMatch() {
            matchActive = false;
            allowed = false;
            visible = false;
        }
        // F11: shows or hides the panel. Returns false when the request is refused.
        bool toggle() {
            if (!matchActive || !allowed) return false;
            visible = !visible;
            ++toggles;
            return true;
        }
        bool shouldDraw(bool inMenu) const { return matchActive && allowed && visible && !inMenu; }
    };

    // The toggle key: one request per press. DirectInput reports a key's changes only, so a held key arrives once; a
    // repeated "pressed" without a release between (a keyboard that repeats, a remote desktop) is the same press. A
    // release that never arrived (the window lost the keyboard meanwhile) must not swallow the next press, so a
    // "pressed" later than staleMs after the last one counts as a new press: a repeating key repeats faster.
    struct KeyEdge {
        static constexpr uint64_t staleMs = 1500;
        bool down = false;
        uint64_t lastMs = 0;

        // Returns true for a new press.
        bool press(bool pressed, uint64_t nowMs) {
            const bool edge = pressed && (!down || nowMs - lastMs > staleMs);
            if (pressed) lastMs = nowMs;
            down = pressed;
            return edge;
        }
    };

    // ---- Colours ----------------------------------------------------------------------------------------------------

    struct Rgb {
        uint8_t r = 0, g = 0, b = 0;
        constexpr bool operator==(const Rgb &o) const { return r == o.r && g == o.g && b == o.b; }
    };

    // AAO's own palette for the panel (not the game's interface colours).
    namespace palette {
        inline constexpr Rgb background{14, 11, 20};
        inline constexpr Rgb accent{226, 178, 74};     // AAO gold
        inline constexpr Rgb title{238, 206, 120};
        inline constexpr Rgb header{150, 142, 168};
        inline constexpr Rgb value{222, 222, 228};
        inline constexpr Rgb name{240, 240, 244};
        inline constexpr Rgb aaoProfile{232, 190, 96};
        inline constexpr Rgb originalProfile{150, 184, 214};
        inline constexpr Rgb humanProfile{180, 220, 170};
        inline constexpr Rgb inactive{112, 108, 120};
        inline constexpr Rgb heartHigh{150, 224, 140};
        inline constexpr Rgb heartMid{238, 206, 92};
        inline constexpr Rgb heartLow{242, 96, 82};
        inline constexpr Rgb swatchFrame{0, 0, 0};
        inline constexpr unsigned backgroundAlpha = 205; // of 255
    }

    // ---- Font -------------------------------------------------------------------------------------------------------

    // 5x7 glyphs for ASCII 32..95, one byte per row from the top, bit 4 the left column. Lower-case letters are drawn
    // as capitals; any other character as '?'.
    inline constexpr int glyphWidth = 5, glyphHeight = 7, glyphAdvance = 6, lineHeight = 9;
    inline constexpr uint8_t font[64][7] = {
        {0b00000, 0b00000, 0b00000, 0b00000, 0b00000, 0b00000, 0b00000}, // ' '
        {0b00100, 0b00100, 0b00100, 0b00100, 0b00100, 0b00000, 0b00100}, // '!'
        {0b01010, 0b01010, 0b00000, 0b00000, 0b00000, 0b00000, 0b00000}, // '"'
        {0b01010, 0b01010, 0b11111, 0b01010, 0b11111, 0b01010, 0b01010}, // '#'
        {0b00100, 0b01111, 0b10100, 0b01110, 0b00101, 0b11110, 0b00100}, // '$'
        {0b11001, 0b11010, 0b00010, 0b00100, 0b01000, 0b01011, 0b10011}, // '%'
        {0b01100, 0b10010, 0b10100, 0b01000, 0b10101, 0b10010, 0b01101}, // '&'
        {0b00100, 0b00100, 0b00000, 0b00000, 0b00000, 0b00000, 0b00000}, // '\''
        {0b00010, 0b00100, 0b01000, 0b01000, 0b01000, 0b00100, 0b00010}, // '('
        {0b01000, 0b00100, 0b00010, 0b00010, 0b00010, 0b00100, 0b01000}, // ')'
        {0b00000, 0b00100, 0b10101, 0b01110, 0b10101, 0b00100, 0b00000}, // '*'
        {0b00000, 0b00100, 0b00100, 0b11111, 0b00100, 0b00100, 0b00000}, // '+'
        {0b00000, 0b00000, 0b00000, 0b00000, 0b00110, 0b00100, 0b01000}, // ','
        {0b00000, 0b00000, 0b00000, 0b11111, 0b00000, 0b00000, 0b00000}, // '-'
        {0b00000, 0b00000, 0b00000, 0b00000, 0b00000, 0b01100, 0b01100}, // '.'
        {0b00001, 0b00010, 0b00010, 0b00100, 0b01000, 0b01000, 0b10000}, // '/'
        {0b01110, 0b10001, 0b10011, 0b10101, 0b11001, 0b10001, 0b01110}, // '0'
        {0b00100, 0b01100, 0b00100, 0b00100, 0b00100, 0b00100, 0b01110}, // '1'
        {0b01110, 0b10001, 0b00001, 0b00010, 0b00100, 0b01000, 0b11111}, // '2'
        {0b11110, 0b00001, 0b00001, 0b01110, 0b00001, 0b00001, 0b11110}, // '3'
        {0b00010, 0b00110, 0b01010, 0b10010, 0b11111, 0b00010, 0b00010}, // '4'
        {0b11111, 0b10000, 0b11110, 0b00001, 0b00001, 0b10001, 0b01110}, // '5'
        {0b00110, 0b01000, 0b10000, 0b11110, 0b10001, 0b10001, 0b01110}, // '6'
        {0b11111, 0b00001, 0b00010, 0b00100, 0b01000, 0b01000, 0b01000}, // '7'
        {0b01110, 0b10001, 0b10001, 0b01110, 0b10001, 0b10001, 0b01110}, // '8'
        {0b01110, 0b10001, 0b10001, 0b01111, 0b00001, 0b00010, 0b01100}, // '9'
        {0b00000, 0b01100, 0b01100, 0b00000, 0b01100, 0b01100, 0b00000}, // ':'
        {0b00000, 0b01100, 0b01100, 0b00000, 0b01100, 0b00100, 0b01000}, // ';'
        {0b00010, 0b00100, 0b01000, 0b10000, 0b01000, 0b00100, 0b00010}, // '<'
        {0b00000, 0b00000, 0b11111, 0b00000, 0b11111, 0b00000, 0b00000}, // '='
        {0b01000, 0b00100, 0b00010, 0b00001, 0b00010, 0b00100, 0b01000}, // '>'
        {0b01110, 0b10001, 0b00001, 0b00010, 0b00100, 0b00000, 0b00100}, // '?'
        {0b01110, 0b10001, 0b10111, 0b10101, 0b10111, 0b10000, 0b01110}, // '@'
        {0b01110, 0b10001, 0b10001, 0b11111, 0b10001, 0b10001, 0b10001}, // 'A'
        {0b11110, 0b10001, 0b10001, 0b11110, 0b10001, 0b10001, 0b11110}, // 'B'
        {0b01110, 0b10001, 0b10000, 0b10000, 0b10000, 0b10001, 0b01110}, // 'C'
        {0b11100, 0b10010, 0b10001, 0b10001, 0b10001, 0b10010, 0b11100}, // 'D'
        {0b11111, 0b10000, 0b10000, 0b11110, 0b10000, 0b10000, 0b11111}, // 'E'
        {0b11111, 0b10000, 0b10000, 0b11110, 0b10000, 0b10000, 0b10000}, // 'F'
        {0b01110, 0b10001, 0b10000, 0b10111, 0b10001, 0b10001, 0b01111}, // 'G'
        {0b10001, 0b10001, 0b10001, 0b11111, 0b10001, 0b10001, 0b10001}, // 'H'
        {0b01110, 0b00100, 0b00100, 0b00100, 0b00100, 0b00100, 0b01110}, // 'I'
        {0b00111, 0b00010, 0b00010, 0b00010, 0b00010, 0b10010, 0b01100}, // 'J'
        {0b10001, 0b10010, 0b10100, 0b11000, 0b10100, 0b10010, 0b10001}, // 'K'
        {0b10000, 0b10000, 0b10000, 0b10000, 0b10000, 0b10000, 0b11111}, // 'L'
        {0b10001, 0b11011, 0b10101, 0b10101, 0b10001, 0b10001, 0b10001}, // 'M'
        {0b10001, 0b10001, 0b11001, 0b10101, 0b10011, 0b10001, 0b10001}, // 'N'
        {0b01110, 0b10001, 0b10001, 0b10001, 0b10001, 0b10001, 0b01110}, // 'O'
        {0b11110, 0b10001, 0b10001, 0b11110, 0b10000, 0b10000, 0b10000}, // 'P'
        {0b01110, 0b10001, 0b10001, 0b10001, 0b10101, 0b10010, 0b01101}, // 'Q'
        {0b11110, 0b10001, 0b10001, 0b11110, 0b10100, 0b10010, 0b10001}, // 'R'
        {0b01111, 0b10000, 0b10000, 0b01110, 0b00001, 0b00001, 0b11110}, // 'S'
        {0b11111, 0b00100, 0b00100, 0b00100, 0b00100, 0b00100, 0b00100}, // 'T'
        {0b10001, 0b10001, 0b10001, 0b10001, 0b10001, 0b10001, 0b01110}, // 'U'
        {0b10001, 0b10001, 0b10001, 0b10001, 0b10001, 0b01010, 0b00100}, // 'V'
        {0b10001, 0b10001, 0b10001, 0b10101, 0b10101, 0b10101, 0b01010}, // 'W'
        {0b10001, 0b10001, 0b01010, 0b00100, 0b01010, 0b10001, 0b10001}, // 'X'
        {0b10001, 0b10001, 0b10001, 0b01010, 0b00100, 0b00100, 0b00100}, // 'Y'
        {0b11111, 0b00001, 0b00010, 0b00100, 0b01000, 0b10000, 0b11111}, // 'Z'
        {0b01110, 0b01000, 0b01000, 0b01000, 0b01000, 0b01000, 0b01110}, // '['
        {0b10000, 0b01000, 0b01000, 0b00100, 0b00010, 0b00010, 0b00001}, // '\\'
        {0b01110, 0b00010, 0b00010, 0b00010, 0b00010, 0b00010, 0b01110}, // ']'
        {0b00100, 0b01010, 0b10001, 0b00000, 0b00000, 0b00000, 0b00000}, // '^'
        {0b00000, 0b00000, 0b00000, 0b00000, 0b00000, 0b00000, 0b11111}, // '_'
    };

    // The glyph index of a character (lower case drawn as capitals, anything else as '?').
    constexpr int glyphIndex(char c) {
        auto u = static_cast<unsigned char>(c);
        if (u >= 'a' && u <= 'z') u = static_cast<unsigned char>(u - 'a' + 'A');
        if (u < 32 || u > 95) u = '?';
        return int(u) - 32;
    }

    // ---- Pixel formats ----------------------------------------------------------------------------------------------

    // One colour channel of a direct-colour surface, from its DDPIXELFORMAT mask.
    struct Channel {
        uint32_t mask = 0;
        unsigned shift = 0;
        unsigned bits = 0;

        static constexpr Channel of(uint32_t mask) {
            Channel c;
            c.mask = mask;
            if (!mask) return c;
            while (!((mask >> c.shift) & 1u)) ++c.shift;
            while (c.shift + c.bits < 32 && ((mask >> (c.shift + c.bits)) & 1u)) ++c.bits;
            return c;
        }
        // Contiguous masks of 1 to 8 bits only (the formats DirectDraw gives the game: 555, 565, 888).
        constexpr bool valid() const { return bits >= 1 && bits <= 8 && ((mask >> shift) == ((1u << bits) - 1u)); }
        constexpr unsigned maximum() const { return (1u << bits) - 1u; }
        constexpr uint32_t encode(uint8_t v) const { return ((uint32_t(v) * maximum() + 127u) / 255u) << shift; }
        constexpr uint8_t decode(uint32_t pixel) const {
            return uint8_t(((pixel & mask) >> shift) * 255u / maximum());
        }
    };

    // The format of the locked frame: MySurface.desc (MySurfDesc, filled by MyDdSurfaceEx::fillDesc 005B80F0 from the
    // lock's DDSURFACEDESC: the RGB masks and dwRGBBitCount). 8-bit palette surfaces are not supported.
    struct PixelFormat {
        Channel r, g, b;
        unsigned bytes = 0;

        static constexpr PixelFormat of(uint32_t rMask, uint32_t gMask, uint32_t bMask, uint32_t bitCount) {
            PixelFormat f;
            f.r = Channel::of(rMask);
            f.g = Channel::of(gMask);
            f.b = Channel::of(bMask);
            f.bytes = bitCount == 15 ? 2u : (bitCount + 7u) / 8u;
            return f;
        }
        constexpr bool valid() const {
            if (bytes < 2 || bytes > 4 || !r.valid() || !g.valid() || !b.valid()) return false;
            if ((r.mask & g.mask) || (r.mask & b.mask) || (g.mask & b.mask)) return false;
            const uint64_t limit = uint64_t(1) << (8 * bytes);
            return (uint64_t(r.mask | g.mask | b.mask)) < limit;
        }
        constexpr uint32_t encode(Rgb c) const { return r.encode(c.r) | g.encode(c.g) | b.encode(c.b); }
        constexpr Rgb decode(uint32_t p) const { return Rgb{r.decode(p), g.decode(p), b.decode(p)}; }
        // Bits of a pixel outside the three channels (an X or alpha byte) are kept as the frame has them.
        constexpr uint32_t otherBits() const { return ~(r.mask | g.mask | b.mask); }
        constexpr bool eightBitChannels() const { return r.bits == 8 && g.bits == 8 && b.bits == 8; }
    };

    // alpha of 255 is the colour itself, 0 the background.
    constexpr Rgb mix(Rgb over, Rgb under, unsigned alpha) {
        const auto channel = [](unsigned a, unsigned b, unsigned t) { return uint8_t((a * t + b * (255u - t) + 127u) / 255u); };
        return Rgb{channel(over.r, under.r, alpha), channel(over.g, under.g, alpha), channel(over.b, under.b, alpha)};
    }

    // ---- Canvas -----------------------------------------------------------------------------------------------------

    struct Rect {
        int x = 0, y = 0, w = 0, h = 0;
    };

    // A locked frame (or a test buffer). Every drawing call is clipped to it.
    struct Canvas {
        uint8_t *pixels = nullptr;
        int width = 0, height = 0, pitch = 0;
        PixelFormat format;

        bool valid() const {
            return pixels && width > 0 && height > 0 && format.valid() && pitch >= width * int(format.bytes);
        }
        uint32_t load(int x, int y) const {
            uint32_t p = 0;
            std::memcpy(&p, pixels + size_t(y) * size_t(pitch) + size_t(x) * format.bytes, format.bytes);
            return p;
        }
        void store(int x, int y, uint32_t p) {
            std::memcpy(pixels + size_t(y) * size_t(pitch) + size_t(x) * format.bytes, &p, format.bytes);
        }
        // The part of r inside the canvas.
        Rect clip(Rect r) const {
            int x0 = r.x < 0 ? 0 : r.x, y0 = r.y < 0 ? 0 : r.y;
            int x1 = r.x + r.w > width ? width : r.x + r.w, y1 = r.y + r.h > height ? height : r.y + r.h;
            if (x1 < x0) x1 = x0;
            if (y1 < y0) y1 = y0;
            return Rect{x0, y0, x1 - x0, y1 - y0};
        }
        void fill(Rect r, Rgb c) {
            r = clip(r);
            const uint32_t p = format.encode(c), keep = format.otherBits();
            for (int y = r.y; y < r.y + r.h; ++y)
                for (int x = r.x; x < r.x + r.w; ++x) store(x, y, (load(x, y) & keep) | p);
        }
        void blend(Rect r, Rgb c, unsigned alpha) {
            r = clip(r);
            if (alpha > 255) alpha = 255;
            const uint32_t keep = format.otherBits();
            if (format.eightBitChannels()) {
                // The common 32- and 24-bit frames: the same arithmetic as mix(), without decoding through the masks.
                const unsigned inverse = 255u - alpha;
                const unsigned addR = c.r * alpha + 127u, addG = c.g * alpha + 127u, addB = c.b * alpha + 127u;
                const unsigned sr = format.r.shift, sg = format.g.shift, sb = format.b.shift;
                for (int y = r.y; y < r.y + r.h; ++y)
                    for (int x = r.x; x < r.x + r.w; ++x) {
                        const uint32_t p = load(x, y);
                        const uint32_t nr = (((p >> sr) & 0xFFu) * inverse + addR) / 255u;
                        const uint32_t ng = (((p >> sg) & 0xFFu) * inverse + addG) / 255u;
                        const uint32_t nb = (((p >> sb) & 0xFFu) * inverse + addB) / 255u;
                        store(x, y, (p & keep) | (nr << sr) | (ng << sg) | (nb << sb));
                    }
                return;
            }
            for (int y = r.y; y < r.y + r.h; ++y)
                for (int x = r.x; x < r.x + r.w; ++x) {
                    const uint32_t p = load(x, y);
                    store(x, y, (p & keep) | format.encode(mix(c, format.decode(p), alpha)));
                }
        }
        void glyph(int x, int y, char ch, Rgb c, int scale) {
            const auto &rows = font[glyphIndex(ch)];
            for (int row = 0; row < glyphHeight; ++row)
                for (int col = 0; col < glyphWidth; ++col)
                    if (rows[row] & (0x10u >> col)) fill(Rect{x + col * scale, y + row * scale, scale, scale}, c);
        }
        // Draws at most maxChars characters; returns the number drawn.
        int text(int x, int y, const char *s, Rgb c, int scale, int maxChars) {
            int n = 0;
            for (; s && s[n] && n < maxChars; ++n) glyph(x + n * glyphAdvance * scale, y, s[n], c, scale);
            return n;
        }
    };

    // ---- Number formatting ------------------------------------------------------------------------------------------

    // At most five characters for every value of an int: 9999, 12.3K, 123K, 1.23M, 12.3M, 123M, 2.14B; negatives:
    // -999, -1.2K, -123K, -1.2M, -2.1B. Values are truncated, not rounded, so a shown value is never more than the real
    // one in magnitude.
    inline void compactNumber(long long value, char (&out)[12]) {
        const bool negative = value < 0;
        const unsigned long long v = negative ? 0ull - static_cast<unsigned long long>(value) : static_cast<unsigned long long>(value);
        if (!negative && v < 10000ull) { std::snprintf(out, sizeof(out), "%llu", v); return; }
        if (negative && v < 1000ull) { std::snprintf(out, sizeof(out), "-%llu", v); return; }
        struct Unit { unsigned long long size; char suffix; };
        static constexpr Unit units[] = {{1000ull, 'K'}, {1000000ull, 'M'}, {1000000000ull, 'B'}};
        for (const auto &unit : units) {
            const unsigned long long whole = v / unit.size;
            if (whole >= 1000ull && unit.suffix != 'B') continue;
            const unsigned long long rest = v % unit.size;
            if (negative) {
                if (whole < 10ull) std::snprintf(out, sizeof(out), "-%llu.%llu%c", whole, rest * 10ull / unit.size, unit.suffix);
                else std::snprintf(out, sizeof(out), "-%llu%c", whole, unit.suffix);
            } else if (whole < 10ull) {
                std::snprintf(out, sizeof(out), "%llu.%02llu%c", whole, rest * 100ull / unit.size, unit.suffix);
            } else if (whole < 100ull) {
                std::snprintf(out, sizeof(out), "%llu.%llu%c", whole, rest * 10ull / unit.size, unit.suffix);
            } else {
                std::snprintf(out, sizeof(out), "%llu%c", whole, unit.suffix);
            }
            return;
        }
    }

    // "4.5", "10.0", or "-" without creatures (sum and count of creature levels).
    inline void averageLevel(unsigned levelSum, unsigned count, char (&out)[12]) {
        if (!count) { std::snprintf(out, sizeof(out), "-"); return; }
        const unsigned tenths = levelSum * 10u / count;
        std::snprintf(out, sizeof(out), "%u.%u", tenths / 10u, tenths % 10u);
    }

    // ---- Snapshot of the keepers ------------------------------------------------------------------------------------

    enum class Controller : uint8_t { Human, Original, Aao };

    // What the panel shows of one keeper, read by observer_hud.cpp from the game (or made by a test).
    struct KeeperRow {
        uint8_t number = 0;          // logical keeper number (CPlayer +0x10FC), 3..9
        Rgb colour;                  // the native player colour table entry (CWorld::fun_50F830, variant 0)
        char name[32]{};             // CPlayer playerName, ASCII; empty when the player has none
        char profile[24]{};          // AAO profile label, original personality, or "Human"
        Controller controller = Controller::Original;
        int gold = 0;                // CPlayer +0x7E
        int mana = 0;                // CPlayer +0x82
        unsigned fighters = 0;       // living non-worker creatures
        unsigned fighterLevels = 0;  // sum of their levels
        unsigned imps = 0;           // worker creatures (definition flag 1)
        int territory = 0;           // CPlayer::dungeonArea +0xB3F, owned map tiles
        int heartPercent = -1;       // -1 when the Heart cannot be read
        int status = 0;              // CPlayer +0x19A: 0 playing, 2 won, 1 and 3 defeated
        bool listComplete = true;    // the creature list was walked to its end
        // Bit n: allied both ways with the keeper of logical number n (the ally tables CPlayer +0x1AE, the players 0
        // to 7 only, so the keepers 8 and 9 never show a team).
        uint8_t allies = 0;
        char team = 0;               // '1', '2', ...: its team's number (assignTeams); 0 without an ally
    };

    inline constexpr unsigned maxKeepers = 7; // logical keepers 3..9

    struct Snapshot {
        unsigned tick = 0;
        unsigned count = 0;
        KeeperRow rows[maxKeepers];
    };

    // Teams as the game has them now: the connected groups of mutual allies among the snapshot's keepers, numbered by
    // the one rule of team_numbers.h (`lobby`: the team the lobby gave every keeper of this match, by logical number;
    // all 0 when it gave none). A keeper without an ally in the snapshot has no team. The alliances are read every
    // tick, so a team made or broken during the match shows at once.
    inline void assignTeams(Snapshot &s, const teams::Numbers &lobby = {}) {
        teams::Numbers mutual{};
        const unsigned count = s.count < maxKeepers ? s.count : maxKeepers;
        for (unsigned a = 0; a < count; ++a)
            for (unsigned b = 0; b < count; ++b) {
                const unsigned first = s.rows[a].number, second = s.rows[b].number;
                if (a == b || first >= teams::playerLimit || second >= teams::playerLimit) continue;
                if ((s.rows[a].allies >> second & 1) && (s.rows[b].allies >> first & 1)) mutual[first] |= uint8_t(1u << second);
            }
        const teams::Numbers team = teams::numbers(mutual, lobby);
        for (unsigned i = 0; i < count; ++i)
            s.rows[i].team = s.rows[i].number < teams::playerLimit ? teams::mark(team[s.rows[i].number]) : char(0);
    }

    inline const char *colourName(unsigned number) {
        static constexpr const char *names[] = {"Red", "Blue", "Green", "Yellow", "Purple"};
        return number >= 3 && number <= 7 ? names[number - 3] : nullptr;
    }

    // Lobby IDs 0..8 of the original personalities (gameCfg.aiType[number - 3]; docs/DK2_NATIVE_AI_PROFILES.md).
    inline const char *originalPersonality(unsigned id) {
        static constexpr const char *names[] = {"Master Keeper", "Conqueror", "Psychotic", "Stalwart", "Greyman", "Idiot",
                                                "Guardian", "Thick Skinned", "Paranoid"};
        return id < 9 ? names[id] : nullptr;
    }

    // ---- Panel text -------------------------------------------------------------------------------------------------

    enum class Align : uint8_t { Left, Right };
    enum class SegmentKind : uint8_t { Text, Swatch };

    // A run of text in character cells. A left-aligned segment starts at `column`; a right-aligned one ends there.
    struct Segment {
        SegmentKind kind = SegmentKind::Text;
        Align align = Align::Left;
        uint8_t column = 0;
        uint8_t maxChars = 0;
        Rgb colour;
        char text[32]{};
    };

    struct Line {
        uint8_t count = 0;
        uint8_t gapBefore = 0; // extra font pixels above the line
        bool ruleBefore = false; // a thin accent rule in that gap
        Segment segments[10];

        Segment *add(SegmentKind kind, Align align, unsigned column, unsigned maxChars, Rgb colour, const char *text) {
            if (count >= sizeof(segments) / sizeof(segments[0])) return nullptr;
            Segment &s = segments[count++];
            s.kind = kind;
            s.align = align;
            s.column = uint8_t(column);
            s.maxChars = uint8_t(maxChars > sizeof(s.text) - 1 ? sizeof(s.text) - 1 : maxChars);
            s.colour = colour;
            if (text) std::snprintf(s.text, sizeof(s.text), "%.*s", int(s.maxChars), text);
            return &s;
        }
    };

    // The panels share this model: the keeper table (Stage 1) and the Strategy Inspector (strategy_panel.h).
    enum class PanelKind : uint8_t { KeeperTable, StrategyInspector };

    // The keeper table at its largest has 2 + 2 * maxKeepers lines, the inspector at its fullest 18.
    inline constexpr unsigned maxLines = 20;
    static_assert(maxLines >= 2 + 2 * maxKeepers);

    struct PanelText {
        PanelKind kind = PanelKind::KeeperTable;
        uint8_t columns = 0;
        uint8_t lineCount = 0;
        Line lines[maxLines];

        Line *addLine(unsigned gapBefore = 0, bool rule = false) {
            if (lineCount >= sizeof(lines) / sizeof(lines[0])) return nullptr;
            Line &l = lines[lineCount++];
            l = Line{};
            l.gapBefore = uint8_t(gapBefore);
            l.ruleBefore = rule;
            return &l;
        }
        // Height in font pixels, without the padding.
        int contentHeight() const {
            int h = 0;
            for (unsigned i = 0; i < lineCount; ++i) h += lines[i].gapBefore + lineHeight;
            return h - (lineCount ? lineHeight - glyphHeight : 0);
        }
    };

    // Columns of the keeper table (character cells): the statistics line is indented by two cells, every value is
    // right-aligned at the end of its column.
    namespace table {
        inline constexpr unsigned columns = 41;
        struct Column { const char *header; uint8_t end; };
        inline constexpr Column stats[] = {
            {"GOLD", 8}, {"MANA", 14}, {"ARMY", 19}, {"LV", 24}, {"IMPS", 29}, {"LAND", 35}, {"HEART", 41},
        };
        inline constexpr unsigned profileChars = 16;
    }

    inline Rgb heartColour(int percent) {
        if (percent >= 50) return palette::heartHigh;
        if (percent >= 20) return palette::heartMid;
        return palette::heartLow;
    }

    // ASCII copy of a wide name: printable characters kept, others '?', spaces at both ends removed.
    inline void asciiName(const wchar_t *wide, size_t capacity, char (&out)[32]) {
        size_t n = 0;
        for (size_t i = 0; wide && i < capacity && wide[i] && n + 1 < sizeof(out); ++i)
            out[n++] = wide[i] >= 32 && wide[i] < 127 ? char(wide[i]) : '?';
        out[n] = 0;
        size_t start = 0;
        while (out[start] == ' ') ++start;
        size_t end = std::strlen(out);
        while (end > start && out[end - 1] == ' ') --end;
        std::memmove(out, out + start, end - start);
        out[end - start] = 0;
    }

    // The keeper table of a snapshot.
    inline void buildKeeperTable(const Snapshot &s, PanelText &panel) {
        panel = PanelText{};
        panel.kind = PanelKind::KeeperTable;
        panel.columns = uint8_t(table::columns);
        char text[32];
        Line *title = panel.addLine();
        title->add(SegmentKind::Text, Align::Left, 0, 20, palette::title, "AAO OBSERVER");
        std::snprintf(text, sizeof(text), "TICK %u", s.tick);
        title->add(SegmentKind::Text, Align::Right, table::columns, 16, palette::header, text);
        Line *header = panel.addLine(3, true);
        for (const auto &column : table::stats)
            header->add(SegmentKind::Text, Align::Right, column.end, 6, palette::header, column.header);
        for (unsigned i = 0; i < s.count && i < maxKeepers; ++i) {
            const KeeperRow &k = s.rows[i];
            const bool out = k.status == 1 || k.status == 3;
            const bool won = k.status == 2;
            Line *identity = panel.addLine(i ? 4 : 3);
            identity->add(SegmentKind::Swatch, Align::Left, 0, 1, k.colour, nullptr);
            const char *colour = colourName(k.number);
            char who[64];
            if (colour && *k.name) std::snprintf(who, sizeof(who), "%s  %s", colour, k.name);
            else if (colour) std::snprintf(who, sizeof(who), "%s keeper", colour);
            else if (*k.name) std::snprintf(who, sizeof(who), "Keeper %u  %s", unsigned(k.number), k.name);
            else std::snprintf(who, sizeof(who), "Keeper %u", unsigned(k.number));
            const size_t profileLength = std::strlen(k.profile) > table::profileChars ? table::profileChars : std::strlen(k.profile);
            // The team mark "T1" stands before the name, so that a long name never hides it; without a team the name
            // starts where it did.
            unsigned nameColumn = 2;
            if (k.team) {
                const char mark[3] = {'T', k.team, 0};
                identity->add(SegmentKind::Text, Align::Left, nameColumn, 2, out ? palette::inactive : palette::accent, mark);
                nameColumn += 3;
            }
            const unsigned nameChars = unsigned(table::columns - nameColumn - profileLength - 1);
            identity->add(SegmentKind::Text, Align::Left, nameColumn, nameChars, out ? palette::inactive : palette::name, who);
            const Rgb profileColour = out ? palette::inactive
                : k.controller == Controller::Aao ? palette::aaoProfile
                : k.controller == Controller::Human ? palette::humanProfile : palette::originalProfile;
            identity->add(SegmentKind::Text, Align::Right, table::columns, table::profileChars, profileColour, k.profile);

            Line *stats = panel.addLine(1);
            const Rgb value = out ? palette::inactive : palette::value;
            char number[12];
            compactNumber(k.gold, number);
            stats->add(SegmentKind::Text, Align::Right, table::stats[0].end, 6, value, number);
            compactNumber(k.mana, number);
            stats->add(SegmentKind::Text, Align::Right, table::stats[1].end, 6, value, number);
            std::snprintf(number, sizeof(number), "%u%s", k.fighters, k.listComplete ? "" : "+");
            stats->add(SegmentKind::Text, Align::Right, table::stats[2].end, 5, value, number);
            averageLevel(k.fighterLevels, k.fighters, number);
            stats->add(SegmentKind::Text, Align::Right, table::stats[3].end, 5, value, number);
            std::snprintf(number, sizeof(number), "%u%s", k.imps, k.listComplete ? "" : "+");
            stats->add(SegmentKind::Text, Align::Right, table::stats[4].end, 5, value, number);
            compactNumber(k.territory, number);
            stats->add(SegmentKind::Text, Align::Right, table::stats[5].end, 6, value, number);
            Rgb heart = palette::inactive;
            if (won) { std::snprintf(number, sizeof(number), "WIN"); heart = palette::accent; }
            else if (out) std::snprintf(number, sizeof(number), "OUT");
            else if (k.heartPercent < 0) std::snprintf(number, sizeof(number), "--");
            else { std::snprintf(number, sizeof(number), "%d%%", k.heartPercent); heart = heartColour(k.heartPercent); }
            stats->add(SegmentKind::Text, Align::Right, table::stats[6].end, 5, heart, number);
        }
    }

    // ---- Layout -----------------------------------------------------------------------------------------------------

    inline constexpr int padding = 4;   // font pixels around the text
    inline constexpr int margin = 6;    // font pixels from the frame's edges

    struct Layout {
        int scale = 0;   // 0: the panel does not fit the frame and is not drawn
        Rect panel;
    };

    // The pixel size of a panel at a scale.
    inline int panelWidth(const PanelText &p, int scale) { return (2 * padding + p.columns * glyphAdvance - 1) * scale; }
    inline int panelHeight(const PanelText &p, int scale) { return (2 * padding + p.contentHeight()) * scale; }

    // The scale grows with the frame's height (1 below 720 lines, 2 below 1200, 3 below 1800, 4 above), then shrinks
    // until the panel takes at most 45% of the width and 90% of the height. The panel sits at the top right.
    inline Layout layoutPanel(const PanelText &p, int frameWidth, int frameHeight) {
        Layout l;
        if (frameWidth <= 0 || frameHeight <= 0 || !p.columns) return l;
        int scale = frameHeight < 720 ? 1 : frameHeight < 1200 ? 2 : frameHeight < 1800 ? 3 : 4;
        for (; scale > 1; --scale)
            if (panelWidth(p, scale) * 100 <= frameWidth * 45 && panelHeight(p, scale) * 10 <= frameHeight * 9) break;
        const int w = panelWidth(p, scale), h = panelHeight(p, scale);
        if (w + 2 * margin * scale > frameWidth || h + 2 * margin * scale > frameHeight) return l;
        l.scale = scale;
        l.panel = Rect{frameWidth - margin * scale - w, margin * scale, w, h};
        return l;
    }

    // ---- Rendering --------------------------------------------------------------------------------------------------

    inline void drawPanel(Canvas &canvas, const PanelText &p, const Layout &l) {
        if (!l.scale || !canvas.valid()) return;
        const int s = l.scale;
        const Rect box = l.panel;
        canvas.blend(box, palette::background, palette::backgroundAlpha);
        canvas.fill(Rect{box.x, box.y, box.w, s}, palette::accent);           // top accent
        canvas.fill(Rect{box.x, box.y + box.h - s, box.w, s}, palette::accent); // bottom accent
        const int left = box.x + padding * s;
        int y = box.y + padding * s;
        for (unsigned i = 0; i < p.lineCount; ++i) {
            const Line &line = p.lines[i];
            if (line.ruleBefore && line.gapBefore >= 2)
                canvas.blend(Rect{left, y + (line.gapBefore / 2 - 1) * s, p.columns * glyphAdvance * s - s, s}, palette::accent, 120);
            y += line.gapBefore * s;
            for (unsigned k = 0; k < line.count; ++k) {
                const Segment &seg = line.segments[k];
                if (seg.kind == SegmentKind::Swatch) {
                    const Rect r{left + seg.column * glyphAdvance * s, y, glyphWidth * s, glyphHeight * s};
                    canvas.fill(r, palette::swatchFrame);
                    canvas.fill(Rect{r.x + s, r.y + s, r.w - 2 * s, r.h - 2 * s}, seg.colour);
                    continue;
                }
                const int length = int(std::strlen(seg.text)) < seg.maxChars ? int(std::strlen(seg.text)) : seg.maxChars;
                const int startColumn = seg.align == Align::Left ? seg.column : seg.column - length;
                canvas.text(left + startColumn * glyphAdvance * s, y, seg.text, seg.colour, s, length);
            }
            y += lineHeight * s;
        }
    }
}

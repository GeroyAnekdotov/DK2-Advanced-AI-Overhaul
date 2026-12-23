// Created and maintained by GeroyAnekdotov.
// Copyright (c) 2026 GeroyAnekdotov.
// AAO Observer HUD tests (src/observer_hud.h), included by tests/session_log_driver.cpp: the font, the pixel formats,
// the canvas, number formatting, the HUD state, the keeper table, the layout at every resolution class and drawing.
// `--hud-preview <folder>` writes PNG pictures of sample panels for a visual check (no game needed).

namespace hudtest {
    namespace hud = aao::hud;

    // A frame with guard bytes around it, to see that drawing never leaves the canvas.
    struct Frame {
        std::vector<uint8_t> memory;
        hud::Canvas canvas;
        int guard = 64;

        Frame(int width, int height, hud::PixelFormat format, int extraPitch = 12) {
            canvas.width = width;
            canvas.height = height;
            canvas.format = format;
            canvas.pitch = width * int(format.bytes) + extraPitch;
            memory.assign(size_t(canvas.pitch) * size_t(height) + 2 * size_t(guard), 0xA5);
            canvas.pixels = memory.data() + guard;
        }
        bool guardsIntact() const {
            for (int i = 0; i < guard; ++i)
                if (memory[size_t(i)] != 0xA5 || memory[memory.size() - 1 - size_t(i)] != 0xA5) return false;
            // The padding at the end of every row is not part of the picture.
            for (int y = 0; y < canvas.height; ++y)
                for (int x = canvas.width * int(canvas.format.bytes); x < canvas.pitch; ++x)
                    if (canvas.pixels[size_t(y) * size_t(canvas.pitch) + size_t(x)] != 0xA5) return false;
            return true;
        }
        // A scene to draw over: a colour gradient, so that blending is visible in the preview.
        void paintScene() {
            for (int y = 0; y < canvas.height; ++y)
                for (int x = 0; x < canvas.width; ++x) {
                    const auto r = uint8_t(40 + (x * 150) / (canvas.width ? canvas.width : 1));
                    const auto g = uint8_t(60 + ((x / 16 + y / 16) % 2) * 40);
                    const auto b = uint8_t(50 + (y * 140) / (canvas.height ? canvas.height : 1));
                    canvas.store(x, y, canvas.format.encode(hud::Rgb{r, g, b}));
                }
        }
    };

    const hud::PixelFormat format8888 = hud::PixelFormat::of(0xFF0000, 0xFF00, 0xFF, 32);
    const hud::PixelFormat format565 = hud::PixelFormat::of(0xF800, 0x07E0, 0x001F, 16);
    const hud::PixelFormat format555 = hud::PixelFormat::of(0x7C00, 0x03E0, 0x001F, 16);
    const hud::PixelFormat format888 = hud::PixelFormat::of(0xFF0000, 0xFF00, 0xFF, 24);
    const hud::PixelFormat formatBgr = hud::PixelFormat::of(0xFF, 0xFF00, 0xFF0000, 32);

    hud::Snapshot sampleSnapshot(unsigned keepers) {
        hud::Snapshot s;
        s.tick = 48213;
        const struct {
            uint8_t number; hud::Rgb colour; const char *name; const char *profile; hud::Controller controller;
            int gold, mana; unsigned fighters, levels, imps; int land, heart, status; bool complete;
        } rows[] = {
            {3, {230, 50, 50}, "", "AAO - Normal", hud::Controller::Aao, 123456, 48210, 23, 104, 31, 1840, 100, 0, true},
            {4, {50, 78, 230}, "", "Master Keeper", hud::Controller::Original, 9876, 1200, 17, 61, 18, 1210, 43, 0, true},
            {5, {50, 230, 51}, "A very long keeper name that does not fit", "My Keeper", hud::Controller::Aao, 2147483647, 0, 0, 0, 4, 87, 9, 0, false},
            {6, {226, 230, 50}, "Guest", "Human", hud::Controller::Human, 0, 7, 2, 3, 1, 12, -1, 0, true},
            {7, {230, 50, 212}, "", "Conqueror", hud::Controller::Original, 15, 0, 0, 0, 0, 0, 0, 3, true},
            {8, {191, 213, 224}, "", "Paranoid", hud::Controller::Original, 1000, 999, 1, 10, 1, 9999, 100, 2, true},
            {9, {191, 213, 224}, "", "Original AI", hud::Controller::Original, 1, 2, 3, 30, 4, 5, 6, 0, true},
        };
        for (unsigned i = 0; i < keepers && i < hud::maxKeepers; ++i) {
            const auto &r = rows[i];
            auto &k = s.rows[s.count++];
            k.number = r.number;
            k.colour = r.colour;
            std::snprintf(k.name, sizeof(k.name), "%s", r.name);
            std::snprintf(k.profile, sizeof(k.profile), "%s", r.profile);
            k.controller = r.controller;
            k.gold = r.gold;
            k.mana = r.mana;
            k.fighters = r.fighters;
            k.fighterLevels = r.levels;
            k.imps = r.imps;
            k.territory = r.land;
            k.heartPercent = r.heart;
            k.status = r.status;
            k.listComplete = r.complete;
        }
        return s;
    }

    bool fontTest() {
        const auto fail = [](const char *what) { std::printf("observer hud font: %s\n", what); return false; };
        for (int c = 0; c < 64; ++c) {
            unsigned pixels = 0;
            for (int row = 0; row < hud::glyphHeight; ++row) {
                if (hud::font[c][row] > 0x1F) return fail("a glyph is wider than 5 columns");
                for (unsigned bits = hud::font[c][row]; bits; bits >>= 1) pixels += bits & 1u;
            }
            if ((c == 0) != (pixels == 0)) return fail("only the space is empty");
            for (int d = 0; d < c; ++d)
                if (std::memcmp(hud::font[c], hud::font[d], sizeof(hud::font[c])) == 0) return fail("two glyphs are equal");
        }
        if (hud::glyphIndex('A') != 'A' - 32 || hud::glyphIndex('a') != 'A' - 32 || hud::glyphIndex('z') != 'Z' - 32 ||
            hud::glyphIndex(' ') != 0 || hud::glyphIndex('_') != 63) return fail("letters and ends of the table");
        if (hud::glyphIndex('~') != '?' - 32 || hud::glyphIndex('\n') != '?' - 32 || hud::glyphIndex(char(0xE9)) != '?' - 32)
            return fail("characters outside the table are '?'");
        return true;
    }

    bool pixelFormatTest() {
        const auto fail = [](const char *what) { std::printf("observer hud pixels: %s\n", what); return false; };
        for (const auto &f : {format8888, format565, format555, format888, formatBgr})
            if (!f.valid()) return fail("supported formats are valid");
        if (format565.bytes != 2 || format555.bytes != 2 || format888.bytes != 3 || format8888.bytes != 4)
            return fail("bytes per pixel");
        if (hud::PixelFormat::of(0x7C00, 0x03E0, 0x001F, 15).bytes != 2) return fail("15-bit count is two bytes");
        if (hud::PixelFormat::of(0, 0, 0, 8).valid()) return fail("8-bit palette refused");
        if (hud::PixelFormat::of(0xF800, 0xF800, 0x001F, 16).valid()) return fail("overlapping masks refused");
        if (hud::PixelFormat::of(0xF0F0, 0x0700, 0x000F, 16).valid()) return fail("broken masks refused");
        if (hud::PixelFormat::of(0xFF0000, 0xFF00, 0xFF, 16).valid()) return fail("masks beyond the pixel refused");
        if (format565.encode({255, 255, 255}) != 0xFFFF || format565.encode({255, 0, 0}) != 0xF800 ||
            format565.encode({0, 255, 0}) != 0x07E0 || format565.encode({0, 0, 255}) != 0x001F) return fail("565 encode");
        if (format555.encode({255, 255, 255}) != 0x7FFF) return fail("555 encode");
        if (formatBgr.encode({1, 2, 3}) != 0x030201u || format8888.encode({1, 2, 3}) != 0x010203u) return fail("888 order");
        for (unsigned v = 0; v < 256; v += 5) {
            const hud::Rgb c{uint8_t(v), uint8_t(255 - v), uint8_t((v * 7) & 255)};
            if (!(format8888.decode(format8888.encode(c)) == c) || !(format888.decode(format888.encode(c)) == c))
                return fail("8-bit channels round trip");
            const hud::Rgb back = format565.decode(format565.encode(c));
            const auto within = [](int a, int b) { return a - b <= 8 && b - a <= 8; };
            if (!within(back.r, c.r) || !within(back.g, c.g) || !within(back.b, c.b)) return fail("565 round trip");
        }
        if (!(hud::mix({200, 100, 0}, {0, 100, 200}, 255) == hud::Rgb{200, 100, 0}) ||
            !(hud::mix({200, 100, 0}, {0, 100, 200}, 0) == hud::Rgb{0, 100, 200})) return fail("mix ends");
        return true;
    }

    bool canvasTest() {
        const auto fail = [](const char *what) { std::printf("observer hud canvas: %s\n", what); return false; };
        for (const auto &f : {format8888, format565, format888}) {
            Frame frame(40, 30, f);
            frame.canvas.fill({0, 0, 40, 30}, {10, 20, 30});
            frame.canvas.fill({-20, -20, 30, 30}, {255, 255, 255});
            frame.canvas.fill({35, 25, 100, 100}, {255, 0, 0});
            frame.canvas.blend({-5, 10, 100, 3}, {0, 0, 0}, 128);
            frame.canvas.text(30, 2, "AAO OBSERVER", {255, 255, 0}, 3, 99);
            frame.canvas.glyph(-4, -4, 'W', {0, 255, 0}, 2);
            if (!frame.guardsIntact()) return fail("drawing stays inside the canvas");
            if (!(f.decode(frame.canvas.load(0, 0)) == f.decode(f.encode({255, 255, 255})))) return fail("clipped fill drawn");
            if (!(f.decode(frame.canvas.load(39, 29)) == f.decode(f.encode({255, 0, 0})))) return fail("fill to the edge");
            if (!(f.decode(frame.canvas.load(20, 20)) == f.decode(f.encode({10, 20, 30})))) return fail("untouched pixel");
        }
        // Blending: alpha 255 is the colour, 0 keeps the pixel, and the fast 8-bit path equals mix().
        Frame frame(8, 4, format8888, 0);
        for (int x = 0; x < 8; ++x) frame.canvas.store(x, 0, 0xAB000000u | format8888.encode({uint8_t(x * 30), 90, 250}));
        frame.canvas.blend({0, 0, 8, 1}, {14, 11, 20}, 205);
        for (int x = 0; x < 8; ++x) {
            const uint32_t p = frame.canvas.load(x, 0);
            if ((p >> 24) != 0xAB) return fail("the X byte of a 32-bit pixel is kept");
            if (!(format8888.decode(p) == hud::mix({14, 11, 20}, {uint8_t(x * 30), 90, 250}, 205))) return fail("fast blend");
        }
        frame.canvas.store(0, 1, format8888.encode({1, 2, 3}));
        frame.canvas.blend({0, 1, 1, 1}, {200, 200, 200}, 0);
        if (!(format8888.decode(frame.canvas.load(0, 1)) == hud::Rgb{1, 2, 3})) return fail("alpha 0");
        frame.canvas.blend({0, 1, 1, 1}, {200, 100, 50}, 255);
        if (!(format8888.decode(frame.canvas.load(0, 1)) == hud::Rgb{200, 100, 50})) return fail("alpha 255");
        Frame wide(4, 1, format565, 0);
        wide.canvas.store(0, 0, format565.encode({248, 252, 248}));
        wide.canvas.blend({0, 0, 1, 1}, {0, 0, 0}, 128);
        const hud::Rgb half = format565.decode(wide.canvas.load(0, 0));
        if (half.r < 116 || half.r > 132 || half.g < 118 || half.g > 132) return fail("565 blend");
        // A glyph is drawn exactly: 'T' at scale 2 has its bar on the top two rows.
        Frame letter(12, 14, format8888, 0);
        letter.canvas.glyph(0, 0, 'T', {255, 255, 255}, 2);
        // The frame's X byte (0xA5 here) is kept, so the colour is compared.
        const auto white = [&](int x, int y) { return format8888.decode(letter.canvas.load(x, y)) == hud::Rgb{255, 255, 255}; };
        for (int x = 0; x < 10; ++x)
            if (!white(x, 0) || !white(x, 1)) return fail("glyph bar");
        if (white(0, 2) || !white(4, 13) || white(10, 0)) return fail("glyph stem and width");
        if ((letter.canvas.load(4, 13) >> 24) != 0xA5) return fail("glyph keeps the X byte");
        hud::Canvas empty;
        if (empty.valid()) return fail("an empty canvas is not valid");
        hud::Canvas narrow = letter.canvas;
        narrow.pitch = 4;
        if (narrow.valid()) return fail("a pitch shorter than a row is not valid");
        return true;
    }

    bool formattingTest() {
        const auto fail = [](const char *what, const char *got) { std::printf("observer hud numbers: %s (%s)\n", what, got); return false; };
        const struct { long long value; const char *text; } cases[] = {
            {0, "0"}, {7, "7"}, {9999, "9999"}, {10000, "10.0K"}, {12345, "12.3K"}, {99999, "99.9K"}, {100000, "100K"},
            {123456, "123K"}, {999999, "999K"}, {1000000, "1.00M"}, {1234567, "1.23M"}, {12345678, "12.3M"},
            {123456789, "123M"}, {999999999, "999M"}, {1000000000, "1.00B"}, {2147483647, "2.14B"}, {-5, "-5"},
            {-999, "-999"}, {-1000, "-1.0K"}, {-12345, "-12K"}, {-123456, "-123K"}, {-1234567, "-1.2M"},
            {-2147483647 - 1, "-2.1B"},
        };
        char out[12];
        for (const auto &c : cases) {
            hud::compactNumber(c.value, out);
            if (std::strcmp(out, c.text) != 0) return fail(c.text, out);
        }
        for (long long v = 1; v < 3000000000ll; v = v * 3 + 7) {
            for (const long long s : {v, -v}) {
                if (s < -2147483648ll || s > 2147483647ll) continue;
                hud::compactNumber(s, out);
                if (std::strlen(out) > 5) return fail("at most five characters", out);
            }
        }
        hud::averageLevel(0, 0, out);
        if (std::strcmp(out, "-") != 0) return fail("no creatures", out);
        hud::averageLevel(9, 2, out);
        if (std::strcmp(out, "4.5") != 0) return fail("4.5", out);
        hud::averageLevel(100, 10, out);
        if (std::strcmp(out, "10.0") != 0) return fail("10.0", out);
        hud::averageLevel(10, 3, out);
        if (std::strcmp(out, "3.3") != 0) return fail("3.3", out);
        char name[32];
        hud::asciiName(L"  Ann\u00e9 ", 32, name);
        if (std::strcmp(name, "Ann?") != 0) return fail("ASCII name", name);
        hud::asciiName(L"", 32, name);
        if (*name) return fail("empty name", name);
        hud::asciiName(L"Keeper", 3, name);
        if (std::strcmp(name, "Kee") != 0) return fail("name capacity", name);
        if (std::strcmp(hud::colourName(3), "Red") != 0 || std::strcmp(hud::colourName(7), "Purple") != 0 ||
            hud::colourName(2) || hud::colourName(8)) return fail("colour names", "");
        if (std::strcmp(hud::originalPersonality(0), "Master Keeper") != 0 ||
            std::strcmp(hud::originalPersonality(8), "Paranoid") != 0 || hud::originalPersonality(9))
            return fail("personalities", "");
        return true;
    }

    bool stateTest() {
        const auto fail = [](const char *what) { std::printf("observer hud state: %s\n", what); return false; };
        if (hud::toggleKeyDik != 0x57 || hud::toggleKeyDik == aao::observer::cycleKeyDik ||
            aao::observer::cycleKeyDik != 0x43) return fail("F11 toggles, F9 stays the Observer view key");
        if (hud::toggleKeyDik == 0x44 || hud::toggleKeyDik == 0x58) return fail("not F10, not F12");
        hud::State off;
        off.beginMatch(false, true, 2);
        if (off.allowed || off.visible || off.toggle() || off.shouldDraw(false)) return fail("without Observer Mode");
        hud::State network;
        network.beginMatch(true, true, hud::networkPlayMode);
        if (network.allowed || network.toggle() || network.shouldDraw(false)) return fail("network game refused");
        hud::State frontEnd;
        frontEnd.beginMatch(true, false, 2);
        if (frontEnd.allowed || frontEnd.shouldDraw(false)) return fail("not a playable map");
        hud::State s;
        s.beginMatch(true, true, 2);
        if (!s.visible || !s.shouldDraw(false) || s.shouldDraw(true)) return fail("shown at start, hidden in a menu");
        if (!s.toggle() || s.visible || s.shouldDraw(false) || s.toggles != 1) return fail("F11 hides");
        if (!s.toggle() || !s.visible || s.toggles != 2) return fail("F11 shows");
        s.toggle();
        s.endMatch();
        if (s.matchActive || s.allowed || s.toggle() || s.shouldDraw(false)) return fail("match end");
        s.beginMatch(true, true, 1);
        if (!s.visible || s.toggles) return fail("every match starts shown");
        // One request per press of the toggle key. The first press hides, the next shows, a held key asks once.
        hud::KeyEdge key;
        hud::State t;
        t.beginMatch(true, true, 2);
        const auto send = [&](bool pressed, uint64_t ms) { if (key.press(pressed, ms)) t.toggle(); };
        send(true, 1000);
        if (t.visible || t.toggles != 1) return fail("the first press hides");
        for (uint64_t ms = 1030; ms < 9000; ms += 30) send(true, ms); // held: a keyboard that repeats
        if (t.visible || t.toggles != 1) return fail("a held key asks once");
        send(false, 9000);
        if (t.visible || t.toggles != 1) return fail("a release asks nothing");
        send(true, 9010);
        if (!t.visible || t.toggles != 2) return fail("the next press shows");
        send(false, 9020);
        for (unsigned i = 0; i < 40; ++i) { // throughout a match, fast presses included
            send(true, 10000 + i * 20);
            send(false, 10010 + i * 20);
            if (t.visible != (i % 2 != 0) || t.toggles != 3 + i) return fail("repeated toggling");
        }
        // A release that never arrived does not swallow a later press; a repeat sooner than staleMs is still the hold.
        hud::KeyEdge lost;
        if (!lost.press(true, 100) || lost.press(true, 100 + hud::KeyEdge::staleMs) ||
            lost.press(true, 100 + 2 * hud::KeyEdge::staleMs)) return fail("repeats at the limit are the same press");
        if (!lost.press(true, 101 + 3 * hud::KeyEdge::staleMs)) return fail("a press after a lost release counts");
        if (lost.press(false, 9000000) || !lost.press(true, 9000001)) return fail("a press right after a release counts");
        return true;
    }

    // Every segment of a panel lies inside its columns, and the values of the statistics line keep a space between them.
    bool panelFits(const hud::PanelText &p, const char *&why) {
        for (unsigned i = 0; i < p.lineCount; ++i) {
            const auto &line = p.lines[i];
            int lastEnd = -1;
            for (unsigned k = 0; k < line.count; ++k) {
                const auto &seg = line.segments[k];
                const int length = seg.kind == hud::SegmentKind::Swatch ? 1 : int(std::strlen(seg.text));
                if (length > seg.maxChars) { why = "a text longer than its segment"; return false; }
                const int start = seg.align == hud::Align::Left ? seg.column : seg.column - length;
                const int end = start + length;
                if (start < 0 || end > p.columns) { why = "a segment outside the panel"; return false; }
                if (start <= lastEnd && length) { why = "segments touch or overlap"; return false; }
                if (length) lastEnd = end;
            }
        }
        return true;
    }

    bool tableTest() {
        const auto fail = [](const char *what) { std::printf("observer hud table: %s\n", what); return false; };
        for (unsigned keepers = 0; keepers <= hud::maxKeepers; ++keepers) {
            hud::PanelText panel;
            hud::buildKeeperTable(sampleSnapshot(keepers), panel);
            if (panel.kind != hud::PanelKind::KeeperTable || panel.columns != hud::table::columns ||
                panel.lineCount != 2 + 2 * keepers) return fail("one title, one header and two lines per keeper");
            const char *why = "";
            if (!panelFits(panel, why)) return fail(why);
        }
        hud::PanelText panel;
        hud::buildKeeperTable(sampleSnapshot(7), panel);
        const auto text = [&](unsigned line, unsigned segment) { return std::string(panel.lines[line].segments[segment].text); };
        if (text(0, 0) != "AAO OBSERVER" || text(0, 1) != "TICK 48213") return fail("title");
        if (text(1, 0) != "GOLD" || text(1, 6) != "HEART") return fail("header");
        // Keeper 3: AAO profile in gold, full Heart.
        if (panel.lines[2].segments[0].kind != hud::SegmentKind::Swatch || !(panel.lines[2].segments[0].colour == hud::Rgb{230, 50, 50}))
            return fail("colour swatch");
        if (text(2, 1) != "Red keeper" || text(2, 2) != "AAO - Normal" ||
            !(panel.lines[2].segments[2].colour == hud::palette::aaoProfile)) return fail("AAO keeper identity");
        if (text(3, 0) != "123K" || text(3, 1) != "48.2K" || text(3, 2) != "23" || text(3, 3) != "4.5" ||
            text(3, 4) != "31" || text(3, 5) != "1840" || text(3, 6) != "100%") return fail("AAO keeper statistics");
        if (!(panel.lines[5].segments[6].colour == hud::palette::heartMid) || text(5, 6) != "43%") return fail("Heart at 43%");
        if (!(panel.lines[4].segments[2].colour == hud::palette::originalProfile)) return fail("original profile colour");
        // Keeper 5: the long name is cut before the profile; the incomplete creature list is marked.
        if (text(6, 1).rfind("Green  A very long", 0) != 0 || text(6, 2) != "My Keeper") return fail("long name");
        if (text(7, 2) != "0+" || text(7, 3) != "-" || text(7, 4) != "4+" || text(7, 0) != "2.14B") return fail("partial list");
        if (!(panel.lines[7].segments[6].colour == hud::palette::heartLow)) return fail("Heart at 9% is red");
        if (text(8, 1) != "Yellow  Guest" || text(9, 6) != "--" || !(panel.lines[8].segments[2].colour == hud::palette::humanProfile))
            return fail("human keeper, unknown Heart");
        if (text(11, 6) != "OUT" || !(panel.lines[11].segments[0].colour == hud::palette::inactive) ||
            !(panel.lines[10].segments[1].colour == hud::palette::inactive)) return fail("defeated keeper is grey");
        if (text(13, 6) != "WIN" || text(12, 1) != "Keeper 8") return fail("won keeper, keeper without a colour name");
        return true;
    }

    bool layoutTest() {
        const auto fail = [](const char *what, int w, int h) { std::printf("observer hud layout: %s at %dx%d\n", what, w, h); return false; };
        const struct { int w, h, scale; } frames[] = {
            // 1024x768: scale 2 would take more than 45% of the width, so the panel stays at scale 1.
            {640, 480, 1}, {800, 600, 1}, {1024, 768, 1}, {1280, 720, 2}, {1280, 1024, 2}, {1600, 1200, 2},
            {1920, 1080, 2}, {1920, 1440, 3}, {2048, 1536, 3}, {2560, 1440, 3}, {2560, 1600, 3}, {3840, 2160, 4},
        };
        for (unsigned keepers = 1; keepers <= hud::maxKeepers; ++keepers) {
            hud::PanelText panel;
            hud::buildKeeperTable(sampleSnapshot(keepers), panel);
            for (const auto &f : frames) {
                const auto l = hud::layoutPanel(panel, f.w, f.h);
                if (!l.scale) return fail("the panel fits", f.w, f.h);
                if (l.panel.x < 0 || l.panel.y < 0 || l.panel.x + l.panel.w > f.w || l.panel.y + l.panel.h > f.h)
                    return fail("inside the frame", f.w, f.h);
                if (l.panel.w != hud::panelWidth(panel, l.scale) || l.panel.h != hud::panelHeight(panel, l.scale))
                    return fail("size", f.w, f.h);
                if (l.panel.x + l.panel.w + hud::margin * l.scale != f.w || l.panel.y != hud::margin * l.scale)
                    return fail("top right", f.w, f.h);
                if (l.scale > 1 && l.panel.w * 100 > f.w * 45) return fail("at most 45% of the width", f.w, f.h);
                if (keepers == 4 && l.scale != f.scale) return fail("scale of four keepers", f.w, f.h);
            }
        }
        hud::PanelText panel;
        hud::buildKeeperTable(sampleSnapshot(4), panel);
        if (hud::layoutPanel(panel, 200, 100).scale || hud::layoutPanel(panel, 0, 0).scale) return fail("too small", 200, 100);
        if (hud::panelWidth(panel, 1) != (2 * hud::padding + 41 * 6 - 1)) return fail("width in font pixels", 0, 0);
        return true;
    }

    bool drawTest() {
        const auto fail = [](const char *what) { std::printf("observer hud drawing: %s\n", what); return false; };
        for (const auto &f : {format8888, format565, format888}) {
            Frame frame(1920, 1080, f);
            frame.paintScene();
            const std::vector<uint8_t> before = frame.memory;
            hud::PanelText panel;
            hud::buildKeeperTable(sampleSnapshot(4), panel);
            const auto l = hud::layoutPanel(panel, 1920, 1080);
            hud::drawPanel(frame.canvas, panel, l);
            if (!frame.guardsIntact()) return fail("drawing stays inside the frame");
            size_t changedOutside = 0, changedInside = 0;
            for (int y = 0; y < 1080; ++y)
                for (int x = 0; x < 1920; ++x) {
                    const size_t at = size_t(frame.guard) + size_t(y) * size_t(frame.canvas.pitch) + size_t(x) * f.bytes;
                    const bool changed = std::memcmp(&before[at], &frame.memory[at], f.bytes) != 0;
                    const bool inside = x >= l.panel.x && x < l.panel.x + l.panel.w && y >= l.panel.y && y < l.panel.y + l.panel.h;
                    (inside ? changedInside : changedOutside) += changed;
                }
            if (changedOutside) return fail("nothing outside the panel changes");
            if (changedInside * 10 < size_t(l.panel.w) * size_t(l.panel.h) * 9) return fail("the panel covers its box");
            // The first pixel of "A" of the title (top row of 'A' is .###.): column 1 of the glyph, in the title colour.
            const int s = l.scale;
            const int titleX = l.panel.x + hud::padding * s + 1 * s, titleY = l.panel.y + hud::padding * s;
            if (!(f.decode(frame.canvas.load(titleX, titleY)) == f.decode(f.encode(hud::palette::title))))
                return fail("title glyph pixel");
            if (!(f.decode(frame.canvas.load(l.panel.x, l.panel.y)) == f.decode(f.encode(hud::palette::accent))))
                return fail("accent rule");
        }
        // A canvas that is not valid is left alone; a layout that does not fit draws nothing.
        Frame frame(64, 32, format8888);
        hud::PanelText panel;
        hud::buildKeeperTable(sampleSnapshot(2), panel);
        const std::vector<uint8_t> before = frame.memory;
        hud::drawPanel(frame.canvas, panel, hud::layoutPanel(panel, 64, 32));
        if (frame.memory != before) return fail("a panel that does not fit is not drawn");
        return true;
    }

    // ---- --hud-preview: PNG pictures (stored deflate blocks, no compression library) -----------------------------------

    uint32_t crc32(const uint8_t *data, size_t size, uint32_t crc = 0xFFFFFFFFu) {
        for (size_t i = 0; i < size; ++i) {
            crc ^= data[i];
            for (int k = 0; k < 8; ++k) crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
        }
        return crc;
    }

    bool writePng(const std::filesystem::path &path, const hud::Canvas &c, hud::Rect area) {
        std::vector<uint8_t> raw;
        raw.reserve(size_t(area.h) * (size_t(area.w) * 3 + 1));
        for (int y = area.y; y < area.y + area.h; ++y) {
            raw.push_back(0);
            for (int x = area.x; x < area.x + area.w; ++x) {
                const hud::Rgb p = c.format.decode(c.load(x, y));
                raw.push_back(p.r); raw.push_back(p.g); raw.push_back(p.b);
            }
        }
        std::vector<uint8_t> z{0x78, 0x01};
        uint32_t a = 1, b = 0;
        for (const uint8_t v : raw) { a = (a + v) % 65521u; b = (b + a) % 65521u; }
        for (size_t at = 0; at < raw.size() || at == 0;) {
            const size_t n = std::min<size_t>(65535, raw.size() - at);
            z.push_back(at + n == raw.size() ? 1 : 0);
            z.push_back(uint8_t(n)); z.push_back(uint8_t(n >> 8)); z.push_back(uint8_t(~n)); z.push_back(uint8_t(~n >> 8));
            z.insert(z.end(), raw.begin() + ptrdiff_t(at), raw.begin() + ptrdiff_t(at + n));
            at += n;
            if (!n) break;
        }
        const uint32_t adler = (b << 16) | a;
        for (int s = 24; s >= 0; s -= 8) z.push_back(uint8_t(adler >> s));
        std::ofstream out(path, std::ios::binary);
        const auto be = [&](uint32_t v) { const uint8_t q[4] = {uint8_t(v >> 24), uint8_t(v >> 16), uint8_t(v >> 8), uint8_t(v)}; out.write((const char *)q, 4); };
        const auto chunk = [&](const char *type, const std::vector<uint8_t> &data) {
            be(uint32_t(data.size()));
            std::vector<uint8_t> body(type, type + 4);
            body.insert(body.end(), data.begin(), data.end());
            out.write((const char *)body.data(), std::streamsize(body.size()));
            be(crc32(body.data(), body.size()) ^ 0xFFFFFFFFu);
        };
        out.write("\x89PNG\r\n\x1a\n", 8);
        std::vector<uint8_t> header;
        for (const uint32_t v : {uint32_t(area.w), uint32_t(area.h)})
            for (int s = 24; s >= 0; s -= 8) header.push_back(uint8_t(v >> s));
        header.insert(header.end(), {8, 2, 0, 0, 0});
        chunk("IHDR", header);
        chunk("IDAT", z);
        chunk("IEND", {});
        return bool(out);
    }

    int preview(const std::filesystem::path &folder) {
        std::error_code error;
        std::filesystem::create_directories(folder, error);
        const struct { int w, h; hud::PixelFormat format; unsigned keepers; const char *name; } frames[] = {
            {640, 480, format565, 4, "hud-640x480-565.png"},
            {1920, 1080, format8888, 4, "hud-1920x1080.png"},
            {1920, 1440, format8888, 7, "hud-1920x1440-7keepers.png"},
            {3840, 2160, format8888, 4, "hud-3840x2160.png"},
        };
        for (const auto &f : frames) {
            Frame frame(f.w, f.h, f.format, 0);
            frame.paintScene();
            hud::PanelText panel;
            hud::buildKeeperTable(sampleSnapshot(f.keepers), panel);
            const auto l = hud::layoutPanel(panel, f.w, f.h);
            hud::drawPanel(frame.canvas, panel, l);
            // The top right of the frame around the panel.
            const int pad = 24 * l.scale;
            const hud::Rect area{l.panel.x - pad, 0, f.w - (l.panel.x - pad), l.panel.y + l.panel.h + pad};
            if (!writePng(folder / f.name, frame.canvas, area)) return 3;
            std::printf("%s scale=%d panel=%dx%d at %d,%d\n", f.name, l.scale, l.panel.w, l.panel.h, l.panel.x, l.panel.y);
        }
        return 0;
    }
}

bool observerHudTest() {
    return hudtest::fontTest() && hudtest::pixelFormatTest() && hudtest::canvasTest() && hudtest::formattingTest() &&
        hudtest::stateTest() && hudtest::tableTest() && hudtest::layoutTest() && hudtest::drawTest();
}

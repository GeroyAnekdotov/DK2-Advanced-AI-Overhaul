// Created and maintained by GeroyAnekdotov.
// Copyright (c) 2026 GeroyAnekdotov.
#include "local_art.h"

#include "lodepng.h"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string_view>
#include <system_error>

namespace aaocm {
    namespace {
        // The game's tiles: 64 px, a frame of 7 px (rings 0 to 6; ring 6 is black), a 50 px interior.
        constexpr unsigned tile = 64, frameWidth = 7, inside = tile - 2 * frameWidth;

        enum class Kind {
            Tile,     // a cell that is already a framed 64 px tile: used as it is
            Swatch,   // a terrain texture filling its cell: its middle fills the interior of the frame
            Object,   // an object on black: set, whole, in the middle of the interior
            Framed,   // a picture in a frame of its own: its inside is fitted into the interior of the game's frame
        };

        struct Original {
            std::string_view picture;  // the "@" name it is shown as (the manager's own picture it replaces, if any)
            std::string_view label;    // what it shows, for the About dialog: the key ui.pictures.original.<label>
            std::wstring_view file;
            unsigned sheetWidth, sheetHeight;  // the verified sheet; 0: any square picture of 64 to 4096 px
            unsigned columns, cell;
            Kind kind;
        };

        // The cells verified as described in local_art.h.
        constexpr Original originals[] = {
            {"@ITEM_GEMS", "gem_seams", L"TerrainIcons.bmp", 320, 320, 5, 5, Kind::Swatch},
            {"@ITEM_MANA_VAULT", "mana_vaults", L"TerrainIcons.bmp", 320, 320, 5, 10, Kind::Swatch},
            {"@ITEM_MAGIC", "magic_items", L"ObjectIcons.bmp", 256, 256, 4, 6, Kind::Object},
            {"@ITEM_NEUTRAL_LEVEL", "neutral_creatures", L"AAO_Neutral_Creature.png", 0, 0, 1, 0, Kind::Framed},
            {"@CREATURE_MAIDEN", "maiden_of_the_nest", L"CreatureIcons.bmp", 832, 192, 13, 25, Kind::Tile},
            // The keeper spells the configuration names (spellNames of behavior_config.h), a 7 x 2 sheet.
            {"@SPELL_SIGHT_OF_EVIL", "keeper_spells", L"KeeperSpellIcons.bmp", 448, 128, 7, 0, Kind::Tile},
            {"@SPELL_POSSESSION", "keeper_spells", L"KeeperSpellIcons.bmp", 448, 128, 7, 1, Kind::Tile},
            {"@SPELL_CALL_TO_ARMS", "keeper_spells", L"KeeperSpellIcons.bmp", 448, 128, 7, 2, Kind::Tile},
            {"@SPELL_CREATE_IMP", "keeper_spells", L"KeeperSpellIcons.bmp", 448, 128, 7, 3, Kind::Tile},
            {"@SPELL_SUMMON_HORNY", "keeper_spells", L"KeeperSpellIcons.bmp", 448, 128, 7, 4, Kind::Tile},
            {"@SPELL_THUNDERBOLT", "keeper_spells", L"KeeperSpellIcons.bmp", 448, 128, 7, 5, Kind::Tile},
            {"@SPELL_TURNCOAT", "keeper_spells", L"KeeperSpellIcons.bmp", 448, 128, 7, 6, Kind::Tile},
            {"@SPELL_TREMOR", "keeper_spells", L"KeeperSpellIcons.bmp", 448, 128, 7, 7, Kind::Tile},
            {"@SPELL_INFERNO", "keeper_spells", L"KeeperSpellIcons.bmp", 448, 128, 7, 8, Kind::Tile},
            {"@SPELL_HEAL", "keeper_spells", L"KeeperSpellIcons.bmp", 448, 128, 7, 9, Kind::Tile},
            {"@SPELL_CHICKEN", "keeper_spells", L"KeeperSpellIcons.bmp", 448, 128, 7, 10, Kind::Tile},
            {"@SPELL_CREATE_GOLD", "keeper_spells", L"KeeperSpellIcons.bmp", 448, 128, 7, 11, Kind::Tile},
        };

        const Original *findOriginal(const std::string &name) {
            for (const auto &original : originals)
                if (original.picture == name) return &original;
            return nullptr;
        }

        uint32_t u32(const std::vector<unsigned char> &b, size_t at) {
            uint32_t v = 0;
            std::memcpy(&v, b.data() + at, 4);
            return v;
        }
        uint16_t u16(const std::vector<unsigned char> &b, size_t at) {
            uint16_t v = 0;
            std::memcpy(&v, b.data() + at, 2);
            return v;
        }

        std::vector<unsigned char> readFile(const fs::path &path) {
            std::ifstream file(path, std::ios::binary);
            if (!file) return {};
            file.seekg(0, std::ios::end);
            const auto size = file.tellg();
            // The largest file read: a 4096 px PNG is far below this; anything larger is not one of ours.
            if (size <= 0 || size > (64 << 20)) return {};
            file.seekg(0);
            std::vector<unsigned char> bytes(static_cast<size_t>(size));
            file.read(reinterpret_cast<char *>(bytes.data()), size);
            return file ? bytes : std::vector<unsigned char>{};
        }

        unsigned char *pixel(Image &image, unsigned x, unsigned y) {
            return image.rgba.data() + (size_t(y) * image.width + x) * 4;
        }
        const unsigned char *pixel(const Image &image, unsigned x, unsigned y) {
            return image.rgba.data() + (size_t(y) * image.width + x) * 4;
        }

        Image blank(unsigned width, unsigned height) {
            Image image;
            image.width = width;
            image.height = height;
            image.rgba.assign(size_t(width) * height * 4, 0);
            return image;
        }

        // A cell of a sheet.
        Image cut(const Image &sheet, unsigned x0, unsigned y0, unsigned size) {
            Image cell = blank(size, size);
            for (unsigned y = 0; y < size; ++y)
                std::memcpy(pixel(cell, 0, y), pixel(sheet, x0, y0 + y), size_t(size) * 4);
            return cell;
        }

        // The rectangle (x0, y0, w, h) of `source`, reduced by area averaging to w2 x h2 (w2 <= w, h2 <= h).
        Image reduce(const Image &source, double x0, double y0, double w, double h, unsigned w2, unsigned h2) {
            Image out = blank(w2, h2);
            const double sx = w / w2, sy = h / h2;
            for (unsigned y = 0; y < h2; ++y)
                for (unsigned x = 0; x < w2; ++x) {
                    const double fx0 = x0 + x * sx, fy0 = y0 + y * sy;
                    double sum[4] = {}, area = 0;
                    for (unsigned py = unsigned(fy0); py < source.height && py < fy0 + sy; ++py) {
                        const double wy = std::min<double>(py + 1, fy0 + sy) - std::max<double>(py, fy0);
                        for (unsigned px = unsigned(fx0); px < source.width && px < fx0 + sx; ++px) {
                            const double wx = std::min<double>(px + 1, fx0 + sx) - std::max<double>(px, fx0);
                            const double weight = wx * wy;
                            if (weight <= 0) continue;
                            const unsigned char *p = pixel(source, px, py);
                            const double alpha = p[3] / 255.0;
                            for (int c = 0; c < 3; ++c) sum[c] += p[c] * alpha * weight;
                            sum[3] += alpha * weight;
                            area += weight;
                        }
                    }
                    unsigned char *q = pixel(out, x, y);
                    if (area <= 0 || sum[3] <= 0) continue;
                    for (int c = 0; c < 3; ++c) q[c] = static_cast<unsigned char>(std::clamp(sum[c] / sum[3] + 0.5, 0.0, 255.0));
                    q[3] = static_cast<unsigned char>(std::clamp(sum[3] / area * 255.0 + 0.5, 0.0, 255.0));
                }
            return out;
        }

        // The game's frame with a black interior.
        Image framed(const Image &frame) {
            Image out = frame;
            for (unsigned y = frameWidth; y < tile - frameWidth; ++y)
                for (unsigned x = frameWidth; x < tile - frameWidth; ++x) {
                    unsigned char *p = pixel(out, x, y);
                    p[0] = p[1] = p[2] = 0;
                    p[3] = 255;
                }
            return out;
        }

        // `picture` composited "over" the tile with its top left corner at (x0, y0).
        void place(Image &tileImage, const Image &picture, unsigned x0, unsigned y0) {
            for (unsigned y = 0; y < picture.height; ++y)
                for (unsigned x = 0; x < picture.width; ++x) {
                    const unsigned char *s = pixel(picture, x, y);
                    unsigned char *d = pixel(tileImage, x0 + x, y0 + y);
                    const unsigned a = s[3];
                    for (int c = 0; c < 3; ++c) d[c] = static_cast<unsigned char>((s[c] * a + d[c] * (255 - a) + 127) / 255);
                    d[3] = 255;
                }
        }

        // The terrain texture of a 64 px cell in the frame: the middle 50 px of the texture (the same place in the
        // cell), shaded towards the frame as the game's tiles are.
        Image swatch(const Image &cell, const Image &frame) {
            Image out = framed(frame);
            for (unsigned y = frameWidth; y < tile - frameWidth; ++y)
                for (unsigned x = frameWidth; x < tile - frameWidth; ++x) {
                    const unsigned edge = std::min({x - frameWidth, y - frameWidth, tile - frameWidth - 1 - x,
                                                    tile - frameWidth - 1 - y});
                    static constexpr double shade[] = {0.45, 0.62, 0.76, 0.87, 0.95};
                    const double factor = edge < std::size(shade) ? shade[edge] : 1.0;
                    const unsigned char *s = pixel(cell, x, y);
                    unsigned char *d = pixel(out, x, y);
                    for (int c = 0; c < 3; ++c) d[c] = static_cast<unsigned char>(s[c] * factor + 0.5);
                    d[3] = 255;
                }
            return out;
        }

        // An object drawn on black (the editor's object icons): the bounding box of its non-black pixels, set in the
        // middle of the interior with a margin of 2 px, reduced only if it does not fit.
        Image object(const Image &cell, const Image &frame) {
            unsigned x0 = cell.width, y0 = cell.height, x1 = 0, y1 = 0;
            for (unsigned y = 0; y < cell.height; ++y)
                for (unsigned x = 0; x < cell.width; ++x) {
                    const unsigned char *p = pixel(cell, x, y);
                    if (p[0] | p[1] | p[2]) {
                        x0 = std::min(x0, x), y0 = std::min(y0, y);
                        x1 = std::max(x1, x), y1 = std::max(y1, y);
                    }
                }
            if (x0 > x1) return {};
            const unsigned w = x1 - x0 + 1, h = y1 - y0 + 1, room = inside - 4;
            Image picture;
            if (w <= room && h <= room) {
                picture = blank(w, h);
                for (unsigned y = 0; y < h; ++y) std::memcpy(pixel(picture, 0, y), pixel(cell, x0, y0 + y), size_t(w) * 4);
            } else {
                const double scale = std::min(double(room) / w, double(room) / h);
                picture = reduce(cell, x0, y0, w, h, std::clamp(unsigned(w * scale + 0.5), 1u, room),
                                 std::clamp(unsigned(h * scale + 0.5), 1u, room));
            }
            Image out = framed(frame);
            place(out, picture, frameWidth + (inside - picture.width) / 2, frameWidth + (inside - picture.height) / 2);
            return out;
        }

        // How many pixels of a frame of its own the picture has on one side: from the edge, along the middle line,
        // up to the first run of four dark pixels (the picture's own black interior); 0 when it starts dark. At most a
        // quarter of the size.
        unsigned ownFrame(const Image &image, int dx, int dy) {
            const unsigned size = dx ? image.width : image.height;
            unsigned dark = 0;
            for (unsigned i = 0; i < size / 4; ++i) {
                const unsigned x = dx > 0 ? i : dx < 0 ? image.width - 1 - i : image.width / 2;
                const unsigned y = dy > 0 ? i : dy < 0 ? image.height - 1 - i : image.height / 2;
                const unsigned char *p = pixel(image, x, y);
                const unsigned luminance = (p[0] * 3 + p[1] * 6 + p[2]) / 10;
                dark = luminance <= 8 ? dark + 1 : 0;
                if (dark == 4) return i - 3;
            }
            return 0;
        }

        // A picture in a frame of its own (the neutral creatures' level marker): its inside, reduced to the interior.
        Image refit(const Image &picture, const Image &frame) {
            const unsigned left = ownFrame(picture, 1, 0), right = ownFrame(picture, -1, 0);
            const unsigned top = ownFrame(picture, 0, 1), bottom = ownFrame(picture, 0, -1);
            if (left + right >= picture.width || top + bottom >= picture.height) return {};
            Image out = framed(frame);
            place(out, reduce(picture, left, top, picture.width - left - right, picture.height - top - bottom, inside, inside),
                  frameWidth, frameWidth);
            return out;
        }

        bool sameFolder(const fs::path &a, const fs::path &b) {
            std::error_code error;
            return fs::equivalent(a, b, error) || a.lexically_normal() == b.lexically_normal();
        }
    }

    bool decodeBmp(const std::vector<unsigned char> &bytes, Image &image) {
        image = {};
        if (bytes.size() < 54 || bytes[0] != 'B' || bytes[1] != 'M') return false;
        const uint32_t offset = u32(bytes, 10), header = u32(bytes, 14);
        if (header < 40 || 14 + size_t(header) > bytes.size()) return false;
        int32_t width = 0, height = 0;
        std::memcpy(&width, bytes.data() + 18, 4);
        std::memcpy(&height, bytes.data() + 22, 4);
        const unsigned bits = u16(bytes, 28), compression = u32(bytes, 30);
        if (width <= 0 || width > 8192 || height == 0 || height > 8192 || height < -8192 || compression != 0 ||
            (bits != 8 && bits != 24 && bits != 32))
            return false;
        const bool bottomUp = height > 0;
        const unsigned w = unsigned(width), h = unsigned(bottomUp ? height : -height);
        const size_t stride = (size_t(w) * bits / 8 + 3) & ~size_t(3);
        if (offset > bytes.size() || stride * h > bytes.size() - offset) return false;
        unsigned colours = 0;
        if (bits == 8) {
            colours = u32(bytes, 46) ? u32(bytes, 46) : 256;
            if (colours > 256 || 14 + size_t(header) + size_t(colours) * 4 > offset) return false;
        }
        image = blank(w, h);
        const size_t palette = 14 + size_t(header);
        for (unsigned y = 0; y < h; ++y) {
            const unsigned char *row = bytes.data() + offset + stride * (bottomUp ? h - 1 - y : y);
            for (unsigned x = 0; x < w; ++x) {
                unsigned char *p = pixel(image, x, y);
                if (bits == 8) {
                    const unsigned index = row[x];
                    if (index >= colours) {
                        image = {};
                        return false;
                    }
                    const unsigned char *c = bytes.data() + palette + size_t(index) * 4;
                    p[0] = c[2], p[1] = c[1], p[2] = c[0];
                } else {
                    const unsigned char *c = row + size_t(x) * (bits / 8);
                    p[0] = c[2], p[1] = c[1], p[2] = c[0];
                }
                p[3] = 255;
            }
        }
        return true;
    }

    bool decodePng(const std::vector<unsigned char> &bytes, Image &image) {
        image = {};
        if (bytes.empty()) return false;
        std::vector<unsigned char> rgba;
        unsigned width = 0, height = 0;
        if (lodepng::decode(rgba, width, height, bytes) != 0 || !width || !height) return false;
        image.width = width;
        image.height = height;
        image.rgba = std::move(rgba);
        return bool(image);
    }

    std::vector<fs::path> localArtFolders(const std::vector<fs::path> &options, const fs::path &aao, const fs::path &game,
                                          const fs::path &resources) {
        std::vector<fs::path> folders;
        const auto add = [&](const fs::path &folder) {
            if (folder.empty()) return;
            std::error_code error;
            const fs::path full = fs::absolute(folder, error).lexically_normal();
            if (error) return;
            for (const auto &known : folders)
                if (sameFolder(known, full)) return;
            folders.push_back(full);
        };
        for (const auto &option : options) add(option);
        if (!aao.empty()) add(aao / L"Icons");
        for (const fs::path &base : {game, resources}) {
            if (base.empty()) continue;
            std::error_code error;
            const fs::path full = fs::absolute(base, error).lexically_normal();
            if (error) continue;
            add(full / L"DK2 Editor" / L"Graphics");
            add(full / L"Graphics");
            if (full.has_parent_path() && full.parent_path() != full)
                add(full.parent_path() / L"DK2 Editor" / L"Graphics");
        }
        return folders;
    }

    bool hasLocalOriginal(const std::string &name) { return findOriginal(name) != nullptr; }

    std::vector<LocalOriginalName> localOriginalNames() {
        std::vector<LocalOriginalName> names;
        for (const auto &original : originals)
            names.push_back({std::string(original.picture), std::string(original.label)});
        return names;
    }

    std::string localOriginalFile(const std::string &name) {
        const Original *original = findOriginal(name);
        if (!original) return {};
        std::string file;  // the names are ASCII
        for (const wchar_t c : original->file) file += static_cast<char>(c);
        return file;
    }

    namespace {
        // The source of an original in one folder: the cell of the verified sheet, or the whole square picture.
        bool sourceIn(const Original &original, const fs::path &folder, Image &source, fs::path &path) {
            source = {};
            path = folder / original.file;
            std::error_code error;
            if (!fs::is_regular_file(path, error)) return false;
            const auto bytes = readFile(path);
            Image whole;
            const bool png = path.extension() == L".png";
            if (!(png ? decodePng(bytes, whole) : decodeBmp(bytes, whole))) return false;
            if (original.sheetWidth) {
                // A sheet of another size could hold other pictures in its cells: not used.
                if (whole.width != original.sheetWidth || whole.height != original.sheetHeight) return false;
                source = cut(whole, (original.cell % original.columns) * tile, (original.cell / original.columns) * tile, tile);
            } else {
                if (whole.width != whole.height || whole.width < tile || whole.width > 4096) return false;
                source = std::move(whole);
            }
            return bool(source);
        }

        bool fromSource(const Original &original, const Image &source, const Image &frame, Image &image) {
            image = {};
            if (!source) return false;
            const bool haveFrame = frame.width == tile && frame.height == tile && bool(frame);
            if (original.kind != Kind::Tile && !haveFrame) return false;
            if (original.sheetWidth) {
                if (source.width != tile || source.height != tile) return false;
                if (original.kind == Kind::Tile) image = source;
                else if (original.kind == Kind::Swatch) image = swatch(source, frame);
                else image = object(source, frame);
            } else {
                if (source.width != source.height || source.width < tile || source.width > 4096) return false;
                image = refit(source, frame);
            }
            return bool(image);
        }
    }

    bool localOriginalSource(const std::string &name, const std::vector<fs::path> &folders, Image &source, fs::path *file) {
        source = {};
        const Original *original = findOriginal(name);
        if (!original) return false;
        for (const auto &folder : folders) {
            fs::path path;
            if (!sourceIn(*original, folder, source, path)) continue;
            if (file) *file = path;
            return true;
        }
        source = {};
        return false;
    }

    bool localOriginalFromSource(const std::string &name, const Image &source, const Image &frame, Image &image) {
        image = {};
        const Original *original = findOriginal(name);
        return original && fromSource(*original, source, frame, image);
    }

    std::string shippedOriginalName(const std::string &name) {
        if (!findOriginal(name)) return {};
        std::string file;
        for (const char c : name.substr(1)) file += char(c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c);
        return file + ".png";
    }

    bool localOriginal(const std::string &name, const std::vector<fs::path> &folders, const Image &frame, Image &image,
                       fs::path *file) {
        image = {};
        const Original *original = findOriginal(name);
        if (!original) return false;
        const bool haveFrame = frame.width == tile && frame.height == tile && bool(frame);
        if (original->kind != Kind::Tile && !haveFrame) return false;
        for (const auto &folder : folders) {
            fs::path path;
            Image source;
            if (!sourceIn(*original, folder, source, path)) continue;
            if (!fromSource(*original, source, frame, image)) continue;
            if (file) *file = path;
            return true;
        }
        image = {};
        return false;
    }
}

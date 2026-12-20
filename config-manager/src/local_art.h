// Created and maintained by GeroyAnekdotov.
// Copyright (c) 2026 GeroyAnekdotov.
#pragma once

// Original Dungeon Keeper II pictures the manager shows in place of some of its own pictures:
//   * the Graphics folder of the DK2 World Editor, a separate download that is not part of the game installation:
//     TerrainIcons.bmp (gem seams, Mana Vaults), ObjectIcons.bmp (magic items), CreatureIcons.bmp (the Maiden of the
//     Nest, the one creature the game's EngineTextures.WAD has no picture of);
//   * AAO_Neutral_Creature.png, the level marker over a neutral creature;
//   * KeeperSpellIcons.bmp: the keeper spells, which the game's EngineTextures.WAD has no picture of.
// The launcher ships exactly these sources as files of its resource folder (resources.h, icons\<name>.png): the
// sixteen 64 px cells of the editor's sheets named below and the marker, made at build time from the developer's local
// files (tools\Build-ConfigManager.ps1; none of them is a file of the source tree). A file the user has in one of the
// folders below still goes first; without a shipped source and without a file, the manager shows its own original
// picture (config-manager/art, "@" names), and the keeper spells, which have none,
// their names. The frame is always the installed game's.
//
// Which picture is which was verified against the game, not assumed from the order of the sheets
// (docs/CONFIG_MANAGER.md, "Pictures"; tests/check_editor_icons.py repeats every check against the user's files). The
// game's Data\editor files are the editor's own (byte for byte):
//   * TerrainIcons.bmp: Terrain.kwd gives each terrain its icon at byte 406 of its 552-byte record: Gems 5, Mana Vault
//     10 (a 5 x 5 sheet of 64 px cells);
//   * CreatureIcons.bmp: Creatures.kwd names each creature's icon ("CreatureIcons#N" at byte 3224 of its 5449-byte
//     record): the Maiden of the Nest (type 45) cell 25. The pictures agree: every cell but two is, to a mean
//     difference of 2 to 3 of 255, the game's own picture of a creature (GUI\Creatures of EngineTextures.WAD), and the
//     spider of cell 25 matches none, the Maiden being the one creature without a game picture. The record is not
//     trusted alone: it gives the Knight cell 12 and the Black Knight cell 21, each the other's picture (an error of
//     the original data, which the manager never meets, since it shows the game's own pictures of both);
//   * ObjectIcons.bmp: Objects.kwd names cell 6 ("ObjectIcons#6" at byte 200 of its 894-byte record) for every
//     Special [ ... ], the box with a question mark on its lid that every magic item is in the game;
//   * KeeperSpellIcons.bmp: KeeperSpells.kwd names each spell's icon ("KeeperSpellIcons#N" at byte 116 of its
//     406-byte record; the spell's id at byte 238): spells 1 to 11 cells 0 to 10, Create Gold (13) cell 11. Each
//     picture shows its spell (an eye, a flag, a cross, a bag of gold, ...); the game has none to compare with.
// A sheet is used only with the size of the verified one (another edition could order its cells differently).
//
// Framing: the game's interface pictures are 64 px tiles in a 7 px steel frame (every room, creature, door and trap
// tile of EngineTextures.WAD has the same frame). The Maiden's and the spells' cells are such tiles. The terrain and
// object icons and the neutral creatures' marker are unframed or framed otherwise; they are set into the frame of the game's own blank room tile
// (GUI\Rooms\tba.png), so every picture of a list has the same frame and size.

#include <filesystem>
#include <string>
#include <vector>

namespace aaocm {
    namespace fs = std::filesystem;

    // An RGBA picture, 8 bits per channel, rows top-down.
    struct Image {
        unsigned width = 0, height = 0;
        std::vector<unsigned char> rgba;
        explicit operator bool() const { return width && height && rgba.size() == size_t(width) * height * 4; }
    };
    // A Windows bitmap: uncompressed, 8 bits with a palette or 24 / 32 bits, bottom-up or top-down. False otherwise.
    bool decodeBmp(const std::vector<unsigned char> &bytes, Image &image);
    bool decodePng(const std::vector<unsigned char> &bytes, Image &image);

    // The folders searched for the local pictures, in this order, each once:
    //   options                     --local-art, in their order (a test, a development command file)
    //   <aao>\Icons                 the user's own folder of pictures (AAO_Neutral_Creature.png); <aao> is the folder of
    //                               the AAO files: <game>\AAO in a release, the game folder in a development build
    //   <base>\DK2 Editor\Graphics  the editor in the game folder, as its README asks
    //   <base>\Graphics             the editor's files extracted straight into the game folder
    //   <base>\..\DK2 Editor\Graphics  the editor beside the game folder
    // where <base> is the game folder, then the folder the game's pictures are read from (--resources) when different.
    std::vector<fs::path> localArtFolders(const std::vector<fs::path> &options, const fs::path &aao, const fs::path &game,
                                          const fs::path &resources);

    // Whether the picture `name` ("@ITEM_GEMS", "@ITEM_MANA_VAULT", "@ITEM_MAGIC", "@ITEM_NEUTRAL_LEVEL",
    // "@CREATURE_MAIDEN", "@SPELL_<spell>") has a local original.
    bool hasLocalOriginal(const std::string &name);
    // Every picture that has a local original, in the table's order, with what it shows for the About dialog, as the
    // last part of its text key ui.pictures.original.<label>: "gem_seams", "keeper_spells", ...
    struct LocalOriginalName {
        std::string picture, label;
    };
    std::vector<LocalOriginalName> localOriginalNames();
    // The file name the local original of `name` is read from (TerrainIcons.bmp, ...), or empty.
    std::string localOriginalFile(const std::string &name);

    // The source of the original of `name` from the first of `folders` holding a usable file: the 64 px cell cut from
    // the verified sheet, or the whole marker picture. This is what the launcher ships in its icons folder.
    bool localOriginalSource(const std::string &name, const std::vector<fs::path> &folders, Image &source,
                             fs::path *file = nullptr);
    // The original of `name`, a 64 px tile, made from such a source with the game's frame (see localOriginal).
    bool localOriginalFromSource(const std::string &name, const Image &source, const Image &frame, Image &image);
    // The file name of the shipped source of `name` in the launcher's icons folder ("@ITEM_GEMS" -> "item_gems.png"),
    // or empty for a picture without an original.
    std::string shippedOriginalName(const std::string &name);

    // The local original of `name`, a 64 px tile, from the first of `folders` holding a usable file. `frame` is the
    // game's blank room tile (GUI\Rooms\tba.png, 64 px); without it only a picture that comes framed (the Maiden) is
    // made. False, and `image` empty, when there is none: the caller shows its own picture. `file` names the file read.
    bool localOriginal(const std::string &name, const std::vector<fs::path> &folders, const Image &frame, Image &image,
                       fs::path *file = nullptr);
}

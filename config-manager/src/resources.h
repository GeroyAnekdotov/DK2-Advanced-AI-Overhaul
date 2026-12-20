#pragma once

// The launcher's resource folder: its artwork, the original icons and the language files, kept beside the program
// rather than built into it, so that each can be changed or translated without rebuilding the program.
//
// Created and maintained by GeroyAnekdotov.
// Copyright (c) 2026 GeroyAnekdotov.
//
// Layout (every path relative to the folder of Advanced_AI_Overhaul.exe):
//   AAO\Launcher            a release: the program in the game folder, the AAO files in AAO
//   Launcher                a playable build of the project, the launcher's package and its work folder
// the first that exists is used. Inside it:
//   art\    AAO's own pictures, drawn by config-manager/art/make_icons.py: the application, Launch game and profile
//           chips, and the pictures shown where no original is found (gems, Mana Vaults, magic items, neutral
//           creatures, the Maiden of the Nest)
//   icons\  the approved original pictures (local_art.h): sixteen cells of the DK2 World Editor's icon sheets and the
//           neutral creatures' level marker, framed by the program with the installed game's tile
//   lang\   the language files (lang.h): en.json and any translation, and TRANSLATING.txt
// Nothing in it is required: a missing picture is drawn as a framed box with the item's name, a missing language file
// leaves the English texts built into the program. The program's own icon (the Windows file icon) stays built in.

#include <filesystem>
#include <string>

namespace aaocm {
    // The resource folder, or empty when neither exists.
    std::filesystem::path launcherResources();
    // The file of AAO's own picture `name` ("@AAO_APP", "@ITEM_GEMS", ...) in art\, or empty for another name.
    std::filesystem::path artFile(const std::string &name);
    // The file of the approved original `name` ("@ITEM_GEMS", "@SPELL_HEAL", ...) in icons\ (local_art.h), or empty.
    std::filesystem::path iconFile(const std::string &name);
    // The language folder (lang\), or empty.
    std::filesystem::path languageFolder();
}

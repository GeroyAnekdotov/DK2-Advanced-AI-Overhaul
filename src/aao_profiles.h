// Created and maintained by GeroyAnekdotov.
// Copyright (c) 2026 GeroyAnekdotov.
#pragma once

// The AAO profiles a computer keeper can be played with.
//
// A profile is data: a name and a behaviour configuration. Difficulty, priorities and playstyle are values of that file;
// the code of the keeper is one and never asks which profile it runs. Every keeper of a match has its own profile, and
// the lobby (lobby_keepers.cpp), the match (native_keeper.cpp), the save and the diagnostics read this table only.
//
// A new profile is a row here and its file in the AAO folder (tools/Prepare-Game.ps1 and tools/Build-Release.ps1 pack
// the files; native_keeper.cpp, configurationPath, says where the game looks).
//   id      stays with the profile for ever and is never given to another one: a saved game names the profile by it.
//   name    the profile in the diagnostics and in the launcher's DK2_AAO_PROFILE; no spaces.
//   label   the profile in the lobby. The hyphen instead of a dash: the game's fonts are not certain to have the dash.
//   file    its behaviour configuration, in the format of config/AAO_Behavior_Normal.toml.
//   legacyFile  the name the file had in earlier versions, or null: read while the profile has no file of the present
//           name (native_keeper.cpp), and carried into it by the launcher, which never changes the old one (import.cpp).
//   offered the lobby shows it. A profile not offered still plays in the saves that name it.
// The first row is the default: the launcher's keeper gets it unless the launcher names another one (DK2_AAO_PROFILE),
// and a saved game that names an unknown profile.
// AAO - Easy has the values of AAO - Normal with four differences (config/AAO_Behavior_Easy.toml, made by
// tools/derive_profile.py). AAO - Hard is the competitive profile: AAO - Normal with the strategy of [hard_strategy] and its
// own values (config/AAO_Behavior_Hard.toml); the launcher shows its ordinary settings only. My Keeper is the player's own profile: its supplied file has the values of
// config/AAO_Behavior.native-equivalent.toml (config/AAO_Behavior_MyKeeper.toml), so it starts as the original Master
// Keeper and changes only as the player edits it.
#include <cstddef>
#include <cstdint>
#include <iterator>

namespace aao::profiles {
    struct Profile {
        uint8_t id;
        const char *name;
        const wchar_t *label;
        const wchar_t *file;
        const wchar_t *legacyFile;
        bool offered;
    };

    inline constexpr Profile table[] = {
        {1, "AAO_Normal", L"AAO - Normal", L"AAO_Behavior_Normal.toml", L"AAO_Behavior.toml", true},
        {2, "AAO_Easy", L"AAO - Easy", L"AAO_Behavior_Easy.toml", nullptr, true},
        {4, "AAO_Hard", L"AAO - Hard", L"AAO_Behavior_Hard.toml", nullptr, true},
        {3, "AAO_MyKeeper", L"My Keeper", L"AAO_Behavior_MyKeeper.toml", nullptr, true},
    };
    inline constexpr unsigned count = unsigned(std::size(table));
    inline constexpr unsigned defaultProfile = 0;
    inline constexpr int none = -1;

    // The lobby draws its labels as pictures, 30 in a window; the original uses 15 of them (00546F00).
    inline constexpr unsigned offeredLimit = 15;

    // The mark of a profile in a saved game: a byte the original leaves 0 (native_keeper.cpp).
    inline constexpr uint8_t saveMark = 0x80;

    constexpr int fromId(unsigned id) {
        for (unsigned i = 0; i < count; ++i)
            if (table[i].id == id) return int(i);
        return none;
    }
    constexpr uint8_t markOf(unsigned profile) { return uint8_t(saveMark | table[profile].id); }
    // The profile a saved keeper's byte names; none: the original computer player.
    constexpr int fromMark(uint8_t mark) {
        if (!(mark & saveMark)) return none;
        const int profile = fromId(mark & 0x7Fu);
        return profile == none ? int(defaultProfile) : profile;
    }

    constexpr unsigned offeredCount() {
        unsigned offered = 0;
        for (const auto &profile : table) offered += profile.offered;
        return offered;
    }
    // The `position`-th profile the lobby shows, in the order of the table.
    constexpr int offeredAt(unsigned position) {
        for (unsigned i = 0; i < count; ++i)
            if (table[i].offered && position-- == 0) return int(i);
        return none;
    }
    // The position among the offered profiles of a profile, or none when it is not offered.
    constexpr int positionOf(unsigned profile) {
        if (profile >= count || !table[profile].offered) return none;
        int position = 0;
        for (unsigned i = 0; i < profile; ++i) position += table[i].offered;
        return position;
    }
    // The profile a name of the table names (ASCII letters compared without case), or none.
    constexpr int fromName(const char *name) {
        if (!name) return none;
        for (unsigned i = 0; i < count; ++i) {
            const char *a = table[i].name, *b = name;
            const auto lower = [](char c) { return c >= 'A' && c <= 'Z' ? char(c - 'A' + 'a') : c; };
            while (*a && lower(*a) == lower(*b)) ++a, ++b;
            if (!*a && !*b) return int(i);
        }
        return none;
    }

    constexpr bool validTable() {
        for (unsigned i = 0; i < count; ++i)
            if (table[i].id == 0 || table[i].id > 0x7F || fromId(table[i].id) != int(i)) return false;
        return table[defaultProfile].offered && offeredCount() <= offeredLimit;
    }
    static_assert(validTable(), "profile ids are 1 to 127 and unique, the default is offered, the lobby holds 15 labels");
}

// Created and maintained by GeroyAnekdotov.
// Copyright (c) 2026 GeroyAnekdotov.
#pragma once

// The rules of the personality button of the Skirmish lobby, without engine types
// (src/lobby_keepers.cpp applies them, aao_log_test checks them).
//
// The original lobby keeps one AI profile ID (0 to 8) per computer slot and changes it with two hard-coded switches: a
// left click at 005475A0, a right click (the other way round) at 00547720. The AAO profiles the lobby offers
// (aao_profiles.h) are further choices beside them, as many as there are: the slot keeps the ID 0 (Master Keeper, the
// personality every AAO keeper starts from) and a choice of this module names the AAO profile. In the round of a left
// click they stand right after Master Keeper, in the order of the table.
namespace aao::lobby {
    constexpr int masterKeeper = 0;     // the original ID a slot of AAO keeps
    constexpr unsigned firstKeeper = 3; // the logical number of the lobby's slot 0
    constexpr unsigned slotCount = 7;   // gameCfg.aiType

    // A slot's choice: the position of an offered AAO profile (0 and up), or one of these two.
    constexpr int original = -1;
    constexpr int unset = -2; // not touched since the slot was filled: the launcher's designated keeper then decides

    // The position of the AAO profile the slot (a row of the lobby) plays with, or `original`. `count`: the offered
    // profiles, 0 when AAO is not offered. The launcher's keeper, the row `designatedKeeper` less firstKeeper, gets
    // the launcher's profile, `launcherPosition`, or the first one when that is not an offered position; the row
    // keeps it on whichever seat (colour) it sits.
    constexpr int played(int choice, unsigned slot, unsigned designatedKeeper, unsigned count, int launcherPosition = 0) {
        if (!count) return original;
        if (choice == unset) {
            if (designatedKeeper != slot + firstKeeper) return original;
            return launcherPosition >= 0 && unsigned(launcherPosition) < count ? launcherPosition : 0;
        }
        return choice >= 0 && unsigned(choice) < count ? choice : original;
    }

    // What a click does: the choice the slot gets before the original handler, and whether that handler runs.
    struct Click {
        int choice;
        bool native;
    };
    constexpr Click leftClick(int position, int personality, unsigned count) {
        if (position >= 0) {
            if (unsigned(position) + 1 < count) return {position + 1, false};
            return {original, true}; // from the last AAO profile to the personality after Master Keeper
        }
        if (count && personality == masterKeeper) return {0, false};
        return {original, true};
    }
    // Backwards: from the first AAO profile to Master Keeper, and from the personality after it to the last profile.
    // `after` is the ID the original handler left; the second function is asked after it ran.
    constexpr Click rightClick(int position) {
        if (position > 0) return {position - 1, false};
        return {original, position < 0};
    }
    constexpr int afterRightClick(int before, int after, unsigned count) {
        return count && after == masterKeeper && before != masterKeeper ? int(count) - 1 : original;
    }
}

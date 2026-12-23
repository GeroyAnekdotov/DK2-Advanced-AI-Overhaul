// Created and maintained by GeroyAnekdotov.
// Copyright (c) 2026 GeroyAnekdotov.
#pragma once

// Logical checks between settings: combinations of individually valid values with which the keeper stops developing,
// waits without end for a requirement that cannot be met, or repeats an action that cannot succeed.
//
// The game's reader decides whether one value is valid (value_codec.h, the configuration checker). This module looks
// only at combinations, and only at those the code of the game module shows to block the keeper; a slow, weak or
// unusual keeper is the player's choice and gives no finding. The one exception is the advisory about a Treasury that
// is not the first room, which the launcher shows as a reminder. The warnings of the Temple recipes are computed here
// too, unchanged, so that every warning of the launcher has one source.
//
// A finding never changes a value and never prevents saving. check() is a pure function of the profile's values:
// fast, deterministic, without the game or a map. Where a check needs game data it uses the standard data of
// Dungeon Keeper II 1.7 (room prices, the gold a Heart and a Treasury tile hold); a map can change those, which the
// texts say.

#include "value_codec.h"

#include <array>
#include <string>
#include <vector>

namespace aaocm::consistency {
    enum class Severity {
        Note,          // no warning: what the keeper will do about a limit it resolves itself
        Advisory,      // a possible problem: it depends on the map or on how the match goes
        Contradiction, // the settings contradict each other wherever the feature they control is used
    };

    struct Finding {
        std::string code;             // stable name of the check ("order.blocked", "temple.never_surplus")
        Severity severity = Severity::Advisory;
        std::string group;            // the catalogue group the warning is shown in
        std::vector<EntryId> entries; // the settings that conflict
        int item = -1;                // a Temple recipe: its index in behavior::sacrificeRecipes; else -1
        std::string text;             // the warning, in the launcher's language
    };

    using Values = std::array<Value, behavior::Count>;

    // The value the keeper uses when an entry is "native", where the schema or another entry tells it (a room size
    // takes the profile's room area).
    Value nativeValue(const Values &current, EntryId id);
    Value effective(const Values &current, EntryId id);

    // Standard game data of Dungeon Keeper II 1.7.
    constexpr unsigned heartStoreTiles = 16;    // the ring of the Heart's 5 x 5 that takes gold
    constexpr unsigned heartTileGold = 1000;    // gold one of those tiles holds
    constexpr unsigned treasuryTileGold = 3000; // gold one Treasury tile holds
    constexpr unsigned heartStore = heartStoreTiles * heartTileGold;
    constexpr unsigned smallestRoomArea = 9;
    constexpr unsigned highestTrainedLevel = 8; // the Combat Pit trains to 8, the Training Room to 4
    constexpr unsigned selfTrainedLevel = 4;
    unsigned roomTilePrice(int room); // gold per tile; 0 for a room the keeper does not build

    // The gold a room needs before it is started: its tile price times the tiles the price test asks for
    // ([construction] initial_tiles_percent; at 100 the whole room).
    unsigned startFunds(int room, unsigned area, unsigned percent);
    // The rooms in the order the keeper chooses them: the configured order, then the rooms it leaves out in the
    // original order (the game appends them). A Guard Room only when the order names it and Guard Rooms are built.
    std::vector<int> effectiveRoomOrder(const Values &current);
    unsigned roomArea(const Values &current, int room);

    // Every finding of the profile, in a fixed order.
    std::vector<Finding> check(const Values &current);
    // Whether a finding belongs to a Temple recipe row or the Temple switch (drawn inside that layout).
    bool templeFinding(const Finding &finding);
}

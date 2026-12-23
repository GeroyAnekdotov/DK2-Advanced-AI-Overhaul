// Created and maintained by GeroyAnekdotov.
// Copyright (c) 2026 GeroyAnekdotov.
#pragma once

// The seats and teams of the Skirmish lobby (lobby_teams.h, lobby_keepers.cpp) applied to the loaded level
// (src/skirmish_setup.cpp). Two things the engine's start rules 0050C800 do not do for a local Skirmish:
//
// - The keeper of seat 0 (logical number 3, red). The slot binder skips every player number up to 3
//   (0050CB97..0050CB9B), because the original Skirmish seats the human there. When the human plays another colour,
//   that keeper gets what the binder gives every other one: a computer keeper its two calls and the start step of the
//   level set-up (004BB800, 004BB850, 004BB880; the calls AI vs AI already makes for the local keeper, ai_vs_ai.cpp),
//   an empty seat the destruction of its Heart (004DA200, as at 0050CBD1..0050CBE0).
//   justMORTISS's Flame fork found the skip and removes it by changing the two bytes at 0050CB9B while the Skirmish
//   starts; here the EXE stays as it is and the same native calls are made after the level set-up.
// - The alliances of two computer keepers. The start rules ally only keepers no computer player controls
//   (0050CC37..0050CC66). Every pair of one team is allied through the native handler of a map's alliance record
//   (0051DC90, the path the campaign's level18 uses): both sides of the ally table CPlayer +0x1AE.
//
// A loaded game needs neither: the save carries the computer players and the ally tables. Nothing here is read by a
// decision of AAO; the keepers find their allies as the original computer player does, through 004BF390.
//
// While a saved game is loaded the lobby's rows are held, so that the binder leaves every seat to the save
// (saved_seats.h).
#include <cstdint>

#include "team_numbers.h"

namespace aao {
    // After the level load and CWorld::sub_511280 and before the match records, beside prepareAiVsAiMatch (Flame
    // CGameComponent). Does nothing unless the lobby started this local Skirmish. In the AI vs AI mode the local
    // keeper, on whichever seat the lobby gave it, is the human of the seating; ai_vs_ai.cpp takes it over.
    void applySkirmishSetup(bool loadedFromSave);
    // After beginMatch: the record of what was applied (SKIRMISH_SETUP).
    void beginSkirmishSetup();
    // Around every call of the save loader CWorld::_loadSaveFile (Flame CGameComponent and CWorld::loadFromFile): the
    // lobby's rows are held for the time of the load and put back (saved_seats.h). Not in network play.
    void savedGameLoadBegins(const char *savePath);
    // After the engine has written a save file: AAO's memory file beside it (economic_stability.h).
    void savedGameWritten(const char *savePath);
    void savedGameLoadEnds();
    // After a load inside a running game opened its match log: the record of the seats the save kept
    // (SKIRMISH_SETUP reason=SAVED_SEATS). A load of the main menu writes it with beginSkirmishSetup.
    void reportSavedSeats();
    // The logical number of the local keeper of the running local Skirmish as the lobby seated it; 3 in every other
    // case (the original).
    unsigned localKeeperNumber();
    // The team the lobby gave every keeper of the running Skirmish, by logical number (team_numbers.h); all 0 when the
    // lobby did not start this match (a loaded game, a start without the lobby) or gave no team.
    teams::Numbers lobbyTeams();
}

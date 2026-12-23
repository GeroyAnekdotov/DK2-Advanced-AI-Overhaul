// Created and maintained by GeroyAnekdotov.
// Copyright (c) 2026 GeroyAnekdotov.
// The lobby's seats and teams applied to the loaded level; see skirmish_setup.h.

#include "skirmish_setup.h"
#include "ai_diagnostics.h"
#include "aao_core.h"
#include "economic_stability.h"
#include "diagnostic_scene_objects.h"
#include "lobby_keepers.h"
#include "lobby_teams.h"
#include "saved_seats.h"

#include <array>
#include <cstdio>
#include <cstring>
#include <dk2/CWorld.h>
#include <dk2/MyComputerPlayer.h>
#include <dk2/Obj6F2550.h>
#include <dk2/entities/CPlayer.h>
#include <dk2/resources/MyResources.h>
#include <dk2_globals.h>

namespace {
    namespace lobby = aao::lobby;

    constexpr int skirmishPlayMode = 2;
    constexpr unsigned allyTableEntries = 8;     // CPlayer +0x1AE: the players 0 to 7
    // A map's alliance record as 0051DC90 reads it: the two player numbers in the low bytes of +0x14 and +0x18.
    constexpr size_t recordSize = 0x1C, recordFirst = 0x14, recordSecond = 0x18;

    struct State {
        const char *result = "NOT_ATTEMPTED";
        const char *firstSeat = "native";
        unsigned localKeeper = lobby::firstKeeper;
        unsigned firstKeeperTag = 0;
        int levelResult = -1;                    // 004BB850; -1 when it was not called
        int startStepResult = -1;                // 004BB880
        unsigned pairsWanted = 0;
        unsigned pairsAllied = 0;                // both sides read back as allied
        unsigned teams = 0;                      // bit n for team n with at least two keepers
        bool applied = false;                    // the lobby's seating belongs to the running match
    } state;

    // The lobby's rows while a saved game is loaded, and what the last load held (for its record).
    struct SavedSeats {
        aao::seats::Hold hold;
        bool reported = true;                    // nothing to report before the first load
        bool held = false;                       // the last load held the rows (false: network play)
        int lobby[aao::seats::rows] = {};
    } savedSeats;

    // The keeper with this logical number. sceneObject validates the tag and returns a read-only view; the CPlayer
    // itself is a mutable engine object, and the native member functions below are called on it.
    dk2::CPlayer *keeper(dk2::CWorld &world, unsigned number) {
        aao::SceneTags seen;
        for (unsigned tag = world.playerList.allocatedList; tag;) {
            const auto *player = aao::sceneObject<dk2::CPlayer>(tag, seen);
            if (!player || player->plist != &world.playerList) break;
            if (player->playerNumber == number) return const_cast<dk2::CPlayer *>(player);
            tag = player->nextIdx;
        }
        return nullptr;
    }

    // A player's ally table entry for a logical player number below allyTableEntries, read as the native tests read
    // it (004BF3D0: the byte at +0x1AE + number).
    uint8_t allyEntry(const dk2::CPlayer &player, unsigned number) {
        return reinterpret_cast<const uint8_t *>(&player.ally)[number];
    }

    // The lobby's seating is this match's: the level was started with what the lobby wrote. A Skirmish started in any
    // other way (the launcher's -Map, a restart of another level) has the original seating.
    bool seatingOfThisMatch(const lobby::Seating &seating) {
        const auto &config = dk2::MyResources_instance.gameCfg;
        if (!lobby::skirmishStarted() || unsigned(config.useFe_unkTy) != seating.localKeeper) return false;
        for (unsigned seat = 0; seat < lobby::slotCount; ++seat)
            if (config.aiType[seat] != seating.aiType[seat]) return false;
        return true;
    }

    // Seat 0 as the slot binder treats every other seat (0050CB9D..0050CBE0).
    void bindFirstSeat(dk2::CWorld &world, const lobby::Seating &seating) {
        const auto wanted = lobby::firstSeat(seating);
        if (wanted == lobby::FirstSeat::Native) return;
        auto *player = keeper(world, lobby::firstKeeper);
        if (!player) {
            state.firstSeat = "no_player_object"; // a map without keeper 3
            return;
        }
        state.firstKeeperTag = player->f0_tagId;
        if (wanted == lobby::FirstSeat::Nobody) {
            // 0050CBD1: the Heart takes its whole health as damage, from the keeper itself.
            player->initAsNoPlayer(-int(dk2::Obj6F2550_instance.f3FB), player->f0_tagId);
            state.firstSeat = "nobody";
            return;
        }
        if (player->computerPlayerOn) state.firstSeat = "already_computer";
        else if (!player->pComputerPlayer || !player->taskStack) state.firstSeat = "no_native_controller";
        else {
            player->initAsAiPlayer();
            state.levelResult = player->setAiLevel(seating.aiType[0]);
            // The start step the level set-up gave the keepers the binder turned on (0050BC4B..0050BC57).
            if (player->computerPlayerOn) state.startStepResult = player->sub_4BB880();
            state.firstSeat = player->computerPlayerOn ? "computer" : "native_init_failed";
        }
    }

    void allyTeams(dk2::CWorld &world, const lobby::Seating &seating) {
        for (unsigned a = 0; a < lobby::slotCount; ++a)
            for (unsigned b = a + 1; b < lobby::slotCount; ++b) {
                if (!lobby::allied(seating, a, b)) continue;
                const unsigned first = lobby::firstKeeper + a, second = lobby::firstKeeper + b;
                if (second >= allyTableEntries) continue; // no entry of the ally table for the keepers 8 and 9
                ++state.pairsWanted;
                auto *one = keeper(world, first);
                auto *other = keeper(world, second);
                if (!one || !other) continue;
                std::array<uint8_t, recordSize> record{};
                record[recordFirst] = uint8_t(first);
                record[recordSecond] = uint8_t(second);
                world.sub_51DC90(int(reinterpret_cast<intptr_t>(record.data())));
                if (allyEntry(*one, second) == 1 && allyEntry(*other, first) == 1) {
                    ++state.pairsAllied;
                    state.teams |= 1u << seating.team[a];
                }
            }
    }
}

void aao::applySkirmishSetup(bool loadedFromSave) {
    state = {};
    const auto &config = dk2::MyResources_instance.gameCfg;
    if (config.useFe_playMode != skirmishPlayMode || config.useFe3d || config.useFe2d_unk1 ||
        dk2::MyResources_instance.packetRecord.state != 0) {
        state.result = "NOT_A_LOCAL_SKIRMISH";
        return;
    }
    if (loadedFromSave) {
        state.result = "SAVE_CARRIES_ITS_OWN";
        return;
    }
    const lobby::Seating &seating = lobby::startedSeating();
    if (!seatingOfThisMatch(seating)) {
        state.result = "NOT_STARTED_BY_THE_LOBBY";
        return;
    }
    auto &world = dk2::CWorld_instance;
    state.applied = true;
    state.localKeeper = seating.localKeeper;
    bindFirstSeat(world, seating);
    allyTeams(world, seating);
    state.result = state.pairsAllied != state.pairsWanted ? "TEAMS_INCOMPLETE"
        : seating.moved || state.pairsWanted ? "APPLIED" : "ORIGINAL_SEATING";
}

void aao::savedGameWritten(const char *savePath) { economy::gameSaved(savePath); }

void aao::savedGameLoadBegins(const char *savePath) {
    economy::loadBegins(savePath);
    auto &config = dk2::MyResources_instance.gameCfg;
    savedSeats.reported = false;
    savedSeats.held = seats::holdsIn(config.useFe_playMode);
    for (unsigned seat = 0; seat < seats::rows; ++seat) savedSeats.lobby[seat] = int(config.aiType[seat]);
    if (savedSeats.held) seats::hold(config.aiType, savedSeats.hold);
}

void aao::savedGameLoadEnds() {
    seats::release(dk2::MyResources_instance.gameCfg.aiType, savedSeats.hold);
}

// "3+4+6": the keepers a computer player controls after the load, as the save has them.
void aao::reportSavedSeats() {
    if (savedSeats.reported) return;
    savedSeats.reported = true;
    auto &world = dk2::CWorld_instance;
    char computers[48] = "none", rows[64] = "";
    size_t used = 0;
    SceneTags seen;
    for (unsigned tag = world.playerList.allocatedList; tag;) {
        const auto *player = sceneObject<dk2::CPlayer>(tag, seen);
        if (!player || player->plist != &world.playerList) break;
        if (player->playerNumber >= lobby::firstKeeper && player->computerPlayerOn) {
            const int written = std::snprintf(computers + used, sizeof(computers) - used, "%s%u", used ? "+" : "",
                unsigned(player->playerNumber));
            if (written <= 0 || size_t(written) >= sizeof(computers) - used) break;
            used += size_t(written);
        }
        tag = player->nextIdx;
    }
    used = 0;
    for (unsigned seat = 0; seat < seats::rows; ++seat) {
        const int written = std::snprintf(rows + used, sizeof(rows) - used, "%s%d", used ? "," : "",
            savedSeats.lobby[seat]);
        if (written <= 0 || size_t(written) >= sizeof(rows) - used) break;
        used += size_t(written);
    }
    char fields[320];
    std::snprintf(fields, sizeof(fields),
        "reason=SAVED_SEATS seats=%s lobby_rows=%s computer_keepers=%s aao_memory=%s aao_memory_keepers=%s",
        savedSeats.held ? "saved" : "lobby_rows", rows, computers, economy::loadedMemoryState(),
        keeperList(economy::loadedMemoryKeepers()).text);
    emitSkirmishSetupEvent(unsigned(world.v_getMEPlayerTagId()), world.getGameTick(), fields);
}

void aao::beginSkirmishSetup() {
    reportSavedSeats(); // a load of the main menu
    if (!state.applied && std::strcmp(state.result, "NOT_A_LOCAL_SKIRMISH") == 0) return;
    auto &world = dk2::CWorld_instance;
    const lobby::Seating &seating = lobby::startedSeating();
    // "3:0:1 4:255:1 5:6:2": keeper, native personality (255 the human), team; only for the applied seating.
    char seats[96] = "none";
    size_t used = 0;
    for (unsigned seat = 0; state.applied && seat < lobby::slotCount; ++seat) {
        if (seating.row[seat] == lobby::noSeat) continue;
        const int written = std::snprintf(seats + used, sizeof(seats) - used, "%s%u:%d:%u", used ? "," : "",
            lobby::firstKeeper + seat, seating.aiType[seat], unsigned(seating.team[seat]));
        if (written <= 0 || size_t(written) >= sizeof(seats) - used) break;
        used += size_t(written);
    }
    char fields[320];
    std::snprintf(fields, sizeof(fields),
        "reason=%s local_keeper=%u first_seat=%s first_keeper_tag=%u set_ai_level_result=%d start_step_result=%d "
        "ally_pairs_wanted=%u ally_pairs_allied=%u teams_mask=%u seats=%s",
        state.result, state.localKeeper, state.firstSeat, state.firstKeeperTag, state.levelResult,
        state.startStepResult, state.pairsWanted, state.pairsAllied, state.teams, seats);
    emitSkirmishSetupEvent(unsigned(world.v_getMEPlayerTagId()), world.getGameTick(), fields);
}

unsigned aao::localKeeperNumber() { return state.applied ? state.localKeeper : lobby::firstKeeper; }

aao::teams::Numbers aao::lobbyTeams() {
    teams::Numbers numbers{};
    if (!state.applied) return numbers;
    const lobby::Seating &seating = lobby::startedSeating();
    for (unsigned seat = 0; seat < lobby::slotCount && lobby::firstKeeper + seat < teams::playerLimit; ++seat)
        if (seating.row[seat] != lobby::noSeat) numbers[lobby::firstKeeper + seat] = seating.team[seat];
    return numbers;
}

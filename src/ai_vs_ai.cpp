// Created and maintained by GeroyAnekdotov.
// Copyright (c) 2026 GeroyAnekdotov.
// Developer-only AI vs AI test mode; see ai_vs_ai.h.
//
// Two arrangements. The takeover of the local slot is the same native pair of calls in both; what differs is which
// keeper AAO configures (aao::configuredRoomKeeper): the local slot itself (aao_local, the default of the launchers) or
// another computer slot (stock_local). Nothing here applies a configuration: the keeper
// module (native_keeper.cpp) does that for the designated keeper, whichever slot it is.
//
// The local keeper is the one the level gives the local player: keeper 3 in the original seating, another keeper of
// the map when the lobby seated the local row elsewhere (lobby_teams.h; gameCfg.useFe_unkTy). The takeover is the
// same for every number: the slot binder leaves a keeper the lobby marked as human alone, whatever its number.
//
// Native basis (docs/NATIVE_ENGINE_RESEARCH.md, "native walk geometry, fight branch and the local slot"):
// - CPlayer init 004B8640 allocates a MyComputerPlayer (0x4F9 bytes, 004F82E0, 004F8330) for every player whose
//   number is not 1 (heroes) or 2 (neutral), the local keeper included; computerPlayerOn (+0x10FA) stays 0.
// - The slot binder 0050C800 turns on only players above 3 (gameCfg.aiType[number - 3]): initAsAiPlayer 004BB800
//   (null-checks +0x1101, sets +0x10FA, then 004F8360) and setAiLevel 004BB850 (004F8C60, the profile preset).
// - Later in the same level set-up 0050B5B0 (0050BC4B..0050BC57) every player with computerPlayerOn
//   receives 004BB880, which calls 004F85F0 (world, player): the start directions of the room search, the Heart's side
//   of the map centre in flag bits 10-11 and the way to the centre in bits 12-13, read by the room planning 004FC690
//   and the site selection 004FCE70. The takeover comes after that loop and its 004F8360 clears those bits, so it ends
//   with the same call (docs/NATIVE_ENGINE_RESEARCH.md, "Multi-keeper consistency").
// - The per-player tick 004B9EC0 (call at 004B9FA9) runs pComputerPlayer->tick() for any player with computerPlayerOn
//   set and a status (+0x19A) other than 1 and 3 (the values the Core treats as out of the match; live keepers read
//   0 in MATCH_SLOT), so a turned-on local keeper is ticked like any computer keeper.
// - Computer state is saved and loaded with computerPlayerOn (004B91DF, 004B96B2), so a saved AI vs AI match comes
//   back with the stock AI on the local slot; the takeover itself runs only for a new match.
// - Computer actions go straight to the action table (0050E5C0); only queued commands pass handle138 (005119C0,
//   which itself returns 0 for an action it does not dispatch), so refusing the local slot's queued keeper commands
//   leaves the stock AI's own actions untouched.
#include "ai_vs_ai.h"
#include "ai_diagnostics.h"
#include "aao_core.h"
#include "diagnostic_scene_objects.h"

#include <array>
#include <climits>
#include <cstdio>
#include <Windows.h>
#include <dk2/CWorld.h>
#include <dk2/MyComputerPlayer.h>
#include <dk2/entities/CPlayer.h>
#include <dk2/resources/MyResources.h>
#include <dk2_globals.h>

namespace {
    constexpr int masterKeeperProfile = 0;   // native AI profile table 0066F168, ID 0 (docs/DK2_NATIVE_AI_PROFILES.md)
    constexpr unsigned localSlot = 3;        // the first keeper; the local one in the original seating (lobby row 0)
    constexpr int skirmishPlayMode = 2;
    constexpr unsigned keeperSlots = 10;
    constexpr unsigned refusalReportTicks = 600;

    // Queued keeper commands refused for a stock-controlled local slot: digging, rooms, keeper spells (Possession and
    // Call To Arms included), the hand, slaps, creature marks and Call To Arms removal. Other queued actions pass and
    // are counted, so the first AI vs AI session shows which further commands the observer can still send.
    bool keeperCommand(uint32_t kind) {
        switch (kind) {
            case 0x28: case 0x29: case 0x2F: case 0x30: case 0x31: case 0x36: case 0x39: case 0x3A: case 0x3D:
            case 0x3E: case 0x3F: case 0x6A:
                return true;
            default:
                return false;
        }
    }

    // One keeper's ticks in the match: runtime evidence that it plays.
    struct Ticks {
        unsigned count = 0;
        unsigned first = UINT_MAX;
        unsigned last = 0;
        bool reported = false;
    };

    struct State {
        const char *result = "NOT_ATTEMPTED";
        unsigned localTag = 0;
        unsigned localNumber = 0;
        int statusBefore = -1;
        int statusAfter = -1;
        unsigned computerBefore = 0;
        unsigned computerAfter = 0;
        unsigned nativeController = 0;
        unsigned taskStack = 0;
        int levelResult = 0;
        int startStepResult = -1;            // 004BB880; -1 when the takeover did not reach it
        int startDirection = -1;             // MyComputerPlayer flag bits 10-11 after the takeover
        int centreDirection = -1;            // flag bits 12-13
        bool takeover = false;               // the native computer player controls the local slot this match
        bool aaoLocal = false;               // the local slot is the keeper AAO configures (arrangement aao_local)
        std::array<Ticks, keeperSlots> ticks{}; // of every computer keeper, by logical number
        unsigned refused = 0;
        unsigned passed = 0;
        unsigned lastRefusalReport = 0;
        bool refusalReported = false;
        std::array<unsigned, 8> passedKinds{};
    } state;

    bool readConfiguration() {
        wchar_t value[8]{};
        const auto length = GetEnvironmentVariableW(L"DK2_AAO_AI_VS_AI", value, DWORD(std::size(value)));
        return length && length < std::size(value) && (_wcsicmp(value, L"ON") == 0 || _wcsicmp(value, L"1") == 0);
    }

    // sceneObject validates the tag and returns a read-only view; the local CPlayer itself is a mutable engine object,
    // and the takeover calls its native member functions on it.
    dk2::CPlayer *localPlayer(dk2::CWorld &world) {
        const auto *player = aao::sceneObject<dk2::CPlayer>(unsigned(world.v_getMEPlayerTagId()));
        return player && player->plist == &world.playerList ? const_cast<dk2::CPlayer *>(player) : nullptr;
    }

    // The computer keeper with the lowest number that AAO plays (`aao`) or does not play. For the arrangement aao_local
    // the first is the local keeper and the second the first original opponent of the lobby; for stock_local the other
    // way round. A match may have several of either kind, or no original one; keeperNumbers lists all.
    const dk2::CPlayer *firstKeeper(dk2::CWorld &world, bool aao) {
        const dk2::CPlayer *found = nullptr;
        aao::SceneTags seen;
        for (unsigned tag = world.playerList.allocatedList; tag;) {
            const auto *player = aao::sceneObject<dk2::CPlayer>(tag, seen);
            if (!player || player->plist != &world.playerList) break;
            tag = player->nextIdx;
            if (player->playerNumber < localSlot || !player->computerPlayerOn ||
                aao::keeperControlledByAao(player->playerNumber) != aao) continue;
            if (!found || player->playerNumber < found->playerNumber) found = player;
        }
        return found;
    }
    const dk2::CPlayer *aaoPlayer(dk2::CWorld &world) { return firstKeeper(world, true); }
    const dk2::CPlayer *stockPlayer(dk2::CWorld &world) { return firstKeeper(world, false); }

    // "4+6" or "none": the numbers of the original computer keepers.
    aao::KeeperList stockKeeperList(dk2::CWorld &world) {
        uint32_t numbers = 0;
        aao::SceneTags seen;
        for (unsigned tag = world.playerList.allocatedList; tag;) {
            const auto *player = aao::sceneObject<dk2::CPlayer>(tag, seen);
            if (!player || player->plist != &world.playerList) break;
            tag = player->nextIdx;
            if (player->playerNumber >= localSlot && player->playerNumber < keeperSlots && player->computerPlayerOn &&
                !aao::keeperControlledByAao(player->playerNumber)) numbers |= 1u << player->playerNumber;
        }
        return aao::keeperList(numbers);
    }

    const char *arrangementName() { return state.aaoLocal ? "aao_local" : "stock_local"; }
}

const char *aao::aiVsAiConfigName() { return aiVsAiConfigured() ? "on" : "off"; }

bool aao::aiVsAiConfigured() {
    static const bool enabled = readConfiguration();
    return enabled;
}

void aao::prepareAiVsAiMatch(bool loadedFromSave) {
    state = {};
    if (!aiVsAiConfigured()) return;
    state.aaoLocal = configuredRoomKeeper() == localSlot;
    const auto &config = dk2::MyResources_instance.gameCfg;
    auto &world = dk2::CWorld_instance;
    if (config.useFe_playMode != skirmishPlayMode || config.useFe3d || config.useFe2d_unk1 ||
        dk2::MyResources_instance.packetRecord.state != 0) {
        state.result = "REFUSED_NOT_LOCAL_SKIRMISH";
        return;
    }
    auto *player = localPlayer(world);
    if (!player) {
        state.result = "REFUSED_NO_LOCAL_PLAYER";
        return;
    }
    state.localTag = player->f0_tagId;
    state.localNumber = player->playerNumber;
    state.statusBefore = player->status;
    state.computerBefore = player->computerPlayerOn;
    state.nativeController = unsigned(player->pComputerPlayer != nullptr);
    state.taskStack = unsigned(player->taskStack != nullptr);
    if (loadedFromSave) {
        // The save carries computerPlayerOn: an AI vs AI save comes back with the computer player on the local slot,
        // a passive one without.
        state.takeover = player->computerPlayerOn && player->playerNumber >= localSlot &&
            player->playerNumber < keeperSlots;
        state.result = state.takeover ? "RESTORED_FROM_SAVE" : "REFUSED_SAVE_WITHOUT_STOCK_AI";
        state.computerAfter = player->computerPlayerOn;
        state.statusAfter = player->status;
        return;
    }
    if (player->playerNumber < localSlot || player->playerNumber >= keeperSlots)
        state.result = "REFUSED_LOCAL_PLAYER_NOT_A_KEEPER";
    else if (player->computerPlayerOn) state.result = "REFUSED_LOCAL_SLOT_ALREADY_COMPUTER";
    else if (!player->pComputerPlayer || !player->taskStack) state.result = "REFUSED_NO_NATIVE_CONTROLLER";
    else {
        player->initAsAiPlayer();
        state.levelResult = player->setAiLevel(masterKeeperProfile);
        // The native start step that the level set-up gave the slots the binder turned on (see above).
        if (player->computerPlayerOn) {
            state.startStepResult = player->sub_4BB880();
            state.startDirection = int((player->pComputerPlayer->flags >> 10) & 3);
            state.centreDirection = int((player->pComputerPlayer->flags >> 12) & 3);
        }
        state.takeover = player->computerPlayerOn != 0;
        // The same native takeover either way; the reason names whose keeper the local slot becomes.
        state.result = !state.takeover ? "REFUSED_NATIVE_INIT_FAILED"
            : state.aaoLocal ? "AAO_TAKES_LOCAL_SLOT" : "STOCK_AI_TAKES_LOCAL_SLOT";
    }
    state.computerAfter = player->computerPlayerOn;
    state.statusAfter = player->status;
}

unsigned aao::aiVsAiLocalKeeper() { return state.takeover ? state.localNumber : 0; }

void aao::beginAiVsAiMatch() {
    if (!aiVsAiConfigured()) return;
    auto &world = dk2::CWorld_instance;
    const auto *keeper = aaoPlayer(world);
    const auto *stock = stockPlayer(world);
    char fields[960];
    std::snprintf(fields, sizeof(fields),
        "reason=%s arrangement=%s local_tag=%u local_player=%u local_role=%s stock_profile=%d "
        "stock_profile_name=MasterKeeper computer_player_on_before=%u computer_player_on_after=%u status_before=%d "
        "status_after=%d native_controller=%u task_stack=%u set_ai_level_result=%d start_step_result=%d "
        "start_direction=%d centre_direction=%d aao_keeper=%u aao_keeper_tag=%u "
        "aao_keeper_present=%u stock_keeper=%u stock_keeper_tag=%u stock_keeper_present=%u room_mode=%s "
        "aao_keepers=%s stock_keepers=%s human=observer",
        state.result, arrangementName(), state.localTag, state.localNumber, state.aaoLocal ? "aao" : "stock",
        masterKeeperProfile, state.computerBefore, state.computerAfter, state.statusBefore, state.statusAfter,
        state.nativeController, state.taskStack, state.levelResult, state.startStepResult, state.startDirection,
        state.centreDirection, keeper ? unsigned(keeper->playerNumber) : configuredRoomKeeper(), keeper ? unsigned(keeper->f0_tagId) : 0u, unsigned(keeper != nullptr),
        stock ? unsigned(stock->playerNumber) : 0u, stock ? unsigned(stock->f0_tagId) : 0u,
        unsigned(stock != nullptr), roomModeName(), aaoKeeperList().text, stockKeeperList(world).text);
    emitAiVsAiEvent(state.localTag, world.getGameTick(), fields);
}

void aao::noteAiVsAiComputerTick(const dk2::MyComputerPlayer &computer) {
    if (!state.takeover || !computer.cplayer || computer.world != &dk2::CWorld_instance) return;
    auto &world = dk2::CWorld_instance;
    const unsigned number = unsigned(computer.cplayer->playerNumber);
    if (number >= keeperSlots) return;
    const bool aaoKeeper = keeperControlledByAao(number);
    Ticks &ticks = state.ticks[number];
    const unsigned tick = world.getGameTick();
    ++ticks.count;
    if (ticks.first == UINT_MAX) ticks.first = tick;
    ticks.last = tick;
    if (ticks.reported) return;
    ticks.reported = true;
    char fields[240];
    std::snprintf(fields, sizeof(fields), "reason=%s arrangement=%s ticking_player=%u local_player=%u first_tick=%u "
        "status=%d", aaoKeeper ? "AAO_KEEPER_TICKING" : "STOCK_KEEPER_TICKING", arrangementName(),
        unsigned(computer.cplayer->playerNumber), state.localNumber, tick, computer.cplayer->status);
    emitAiVsAiEvent(computer.cplayer->f0_tagId, tick, fields);
}

bool aao::aiVsAiRefusesLocalCommand(const dk2::CWorld &world, uint32_t owner, uint32_t kind) {
    if (!state.takeover || &world != &dk2::CWorld_instance || owner != state.localTag) return false;
    const auto *player = aao::sceneObject<dk2::CPlayer>(owner);
    if (!player || player->plist != &world.playerList || !player->computerPlayerOn) return false;
    const unsigned tick = const_cast<dk2::CWorld &>(world).getGameTick();
    const bool refuse = keeperCommand(kind);
    if (refuse) ++state.refused;
    else {
        ++state.passed;
        for (auto &slot : state.passedKinds) {
            if (slot == kind + 1) break;
            if (!slot) { slot = kind + 1; break; }
        }
    }
    if (!state.refusalReported || tick < state.lastRefusalReport ||
        tick - state.lastRefusalReport >= refusalReportTicks) {
        state.refusalReported = true;
        state.lastRefusalReport = tick;
        char fields[220];
        std::snprintf(fields, sizeof(fields), "reason=%s opcode=%u refused_total=%u passed_total=%u",
            refuse ? "OBSERVER_COMMAND_REFUSED" : "OBSERVER_COMMAND_PASSED", unsigned(kind), state.refused,
            state.passed);
        emitAiVsAiEvent(state.localTag, tick, fields);
    }
    return refuse;
}

void aao::endAiVsAiMatch() {
    if (!aiVsAiConfigured()) return;
    auto &world = dk2::CWorld_instance;
    const auto *local = localPlayer(world);
    const auto *keeper = aaoPlayer(world);
    const auto *stock = stockPlayer(world);
    char passed[64] = "none";
    size_t used = 0;
    for (const auto slot : state.passedKinds) {
        if (!slot) break;
        const int written = std::snprintf(passed + used, sizeof(passed) - used, "%s%u", used ? ":" : "", slot - 1);
        if (written <= 0 || size_t(written) >= sizeof(passed) - used) break;
        used += size_t(written);
    }
    const Ticks none{};
    const Ticks &stockTicks = stock && stock->playerNumber < keeperSlots ? state.ticks[stock->playerNumber] : none;
    const Ticks &aaoTicks = keeper && keeper->playerNumber < keeperSlots ? state.ticks[keeper->playerNumber] : none;
    char counted[160] = "none";
    size_t written = 0;
    for (unsigned number = 0; number < keeperSlots; ++number) {
        if (!state.ticks[number].count) continue;
        const int size = std::snprintf(counted + written, sizeof(counted) - written, "%s%u:%u", written ? "," : "", number,
            state.ticks[number].count);
        if (size <= 0 || size_t(size) >= sizeof(counted) - written) break;
        written += size_t(size);
    }
    char fields[960];
    std::snprintf(fields, sizeof(fields),
        "reason=MATCH_SUMMARY setup=%s arrangement=%s local_player=%u local_status=%d local_computer_player_on=%u "
        "stock_keeper=%u stock_ticks=%u first_stock_tick=%d last_stock_tick=%u stock_status=%d "
        "aao_keeper=%u aao_ticks=%u first_aao_tick=%d last_aao_tick=%u aao_status=%d refused_total=%u "
        "passed_total=%u passed_opcodes=%s aao_keepers=%s stock_keepers=%s keeper_ticks=%s",
        state.result, arrangementName(), state.localNumber, local ? local->status : -1,
        local ? unsigned(local->computerPlayerOn) : 0u, stock ? unsigned(stock->playerNumber) : 0u,
        stockTicks.count, stockTicks.first == UINT_MAX ? -1 : int(stockTicks.first), stockTicks.last,
        stock ? stock->status : -1, keeper ? unsigned(keeper->playerNumber) : configuredRoomKeeper(), aaoTicks.count,
        aaoTicks.first == UINT_MAX ? -1 : int(aaoTicks.first), aaoTicks.last,
        keeper ? keeper->status : -1, state.refused, state.passed, passed, aaoKeeperList().text,
        stockKeeperList(world).text, counted);
    emitAiVsAiEvent(state.localTag, world.getGameTick(), fields);
    state.takeover = false;
}

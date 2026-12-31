// Created and maintained by GeroyAnekdotov.
// Copyright (c) 2026 GeroyAnekdotov.
// Read-only Skirmish instrumentation. All state belongs to the current process or match.
#include <optional>
#include "native_ai_model.h"
#include "ai_diagnostics.h"
#include "aao_version.h"
#include "aao_core.h"
#include "ai_vs_ai.h"
#include "development_diagnostics.h"
#include "tile_connectivity.h"
#include "diagnostic_scene_objects.h"
#include "gold_block_trace.h"
#include "match_log.h"
#include "match_seed.h"
#include "background_runtime.h"
#include "diagnostic_scope.h"
#include "observer_runtime.h"
#include "player_activity.h"
#include "session_log.h"
#include "skirmish_setup.h"
#include "team_numbers.h"

#include <array>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <objbase.h>
#include <dk2/MyComputerPlayer.h>
#include <dk2/Obj6F2550.h>
#include <dk2/CWorld.h>
#include <dk2/computer_player_flags.h>
#include <dk2/entities/CPlayer.h>
#include <dk2/entities/CCreature.h>
#include <dk2/entities/CRoom.h>
#include <dk2/entities/data/MyCreatureDataObj.h>
#include <dk2/entities/player/MyTaskStack.h>
#include <dk2/room_type.h>
#include <dk2/world/map/MyMapElement.h>
#include <dk2/world/nav/MyNavigationSystem.h>
#include <dk2_globals.h>
#include <patches/logging.h>
#include <tools/flame_config.h>

namespace {
    flame_config::define_flame_option<bool> o_diagnostics(
        "aao:diagnostics", flame_config::OG_Config,
        "Record DK2 AAO Skirmish diagnostics", true
    );

    constexpr unsigned economyInterval = 120;
    constexpr unsigned developmentInterval = 480;
    constexpr unsigned activityInterval = 12;
    constexpr unsigned goldTaskList = 2;
    constexpr int skirmishMode = 2;
    constexpr uint64_t rotationLimit = 20 * 1024 * 1024;
    constexpr uint32_t threatFlags = MCPF_FightGoingOn | MCPF_HaveBeenAttacked | MCPF_CallToArmsInUse;

    enum class GoldGate { Unobserved, AtThreshold, TaskListActive, SearchRequested, SearchGrace };
    using aao::diagnostics::Level;

    struct LayoutTile {
        unsigned terrain = 0, owner = 0, room = 0, type = 0, flags = 0;
        unsigned dig = 0, reach = 0, reserved = 0;
        bool operator==(const LayoutTile &) const = default;
    };
    std::vector<LayoutTile> previousLayout;
    unsigned layoutFrame = 0;

    struct KeeperTrace {
        std::array<GoldGate, 2> gate{};
        std::array<unsigned, 2> gateTick{};
        bool logSearchReturn = false;
        aao::GoldBlockTrace block{};
        unsigned nextRoom = 0;
        unsigned currentRoom = 0;
        unsigned attackTarget = 0;
        uint32_t threats = 0;
        bool strategySampled = false;
        std::array<unsigned, 3> nativeCheckTick{};
        std::array<bool, 3> nativeCheckSeen{};
        aao::BudgetWindow budget{};
    };

    // The engine uses 12-bit scene tags. Out-of-range tag values are ignored.
    std::array<KeeperTrace, 1 << 12> traces{};
    aao::SessionLog sessionLog;
    char sessionId[96]{};
    char currentMap[512]{};
    unsigned matchNumber = 0;
    unsigned matchGroup = 0;
    unsigned observationSegment = 0;
    uint64_t sequence = 0;
    uint64_t dropped = 0;
    uint64_t flushFailures = 0;
    aao::diagnostics::Mode mode; // OFF, STANDARD or FULL, and the scopes written in full
    char scopeText[256] = "none";
    aao::diagnostics::Repeats repeats;
    uint64_t emitCost = 0, sampleCost = 0; // performance counter ticks of this map load
    bool matchActive = false;
    bool writeWarning = false;
    unsigned developmentTick = 0;
    int developmentKeeper = -1;
    const char *developmentController = nullptr;
    unsigned lastEconomySample = 0;
    unsigned lastDevelopmentSample = 0;
    unsigned lastActivitySample = 0;
    bool sampledKeepers = false;
    bool partialOwnershipSweep = false;

    // One match log per successful playable map load. Every record written while a map load is open goes
    // to the session log and to that load's match log, byte for byte, so the match log is a complete view of the
    // load and the session log stays the complete record of the process.
    aao::SessionLog matchLog;
    std::filesystem::path matchDirectory; // empty when the session has no writable log directory
    wchar_t wideSessionId[96]{};
    char sessionLogPath[2048] = "\"unknown\"";
    char sessionTestProfile[1100] = "\"\"";
    unsigned mapLoad = 0;     // map loads of this session, 1-based
    bool mapLoadActive = false;
    uint64_t matchLogRecords = 0;
    uint64_t matchLogFailures = 0;

    // Runtime evidence of AAO control per logical player for the current map load.
    struct AaoControl {
        bool engaged = false;
        aao::match::Authority authority = aao::match::Authority::None;
        unsigned engagedTick = 0;
        unsigned actions = 0;        // native player actions AAO submitted for this keeper
        unsigned nonzeroResults = 0; // of which the native handler returned nonzero
        unsigned firstActionTick = 0;
    };
    std::array<AaoControl, aao::match::logicalPlayers> aaoControl{};

    template <size_t Size>
    void quoteUtf8(char (&result)[Size], const wchar_t *value) {
        char utf8[Size]{};
        if (!value || !WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, value, -1,
                                           utf8, sizeof(utf8), nullptr, nullptr)) {
            std::strcpy(result, "\"unknown\"");
            return;
        }
        char *out = result;
        *out++ = '"';
        for (const char *c = utf8; *c; ++c) {
            if (static_cast<size_t>(out - result) + 3 >= Size) {
                std::strcpy(result, "\"unknown\"");
                return;
            }
            if (*c == '\\' || *c == '"') *out++ = '\\';
            *out++ = static_cast<unsigned char>(*c) < 32 ? ' ' : *c;
        }
        *out++ = '"';
        *out = 0;
    }

    void utcTimestamp(char (&value)[32]) {
        SYSTEMTIME now{};
        GetSystemTime(&now);
        std::snprintf(value, sizeof(value), "%04u-%02u-%02uT%02u:%02u:%02u.%03uZ",
            unsigned(now.wYear), unsigned(now.wMonth), unsigned(now.wDay),
            unsigned(now.wHour), unsigned(now.wMinute), unsigned(now.wSecond),
            unsigned(now.wMilliseconds));
    }

    // The logical number (3 to 9) of the keeper with this player tag; -1 when it names no player of the world.
    int logicalKeeper(int keeper) {
        if (keeper < 0) return -1;
        const auto *player = aao::sceneObject<dk2::CPlayer>(unsigned(keeper));
        return player && player->plist == &dk2::CWorld_instance.playerList ? int(player->playerNumber) : -1;
    }

    // Everything is written about this subsystem of this keeper (a player tag, or -1).
    bool fullFor(std::string_view subsystem, int keeper) { return mode.full(subsystem, logicalKeeper(keeper)); }

    // The time the diagnostics of a map load took, reported by MATCH_LOG_END.
    struct CostTimer {
        explicit CostTimer(uint64_t &total) : total_(total) { QueryPerformanceCounter(&start_); }
        ~CostTimer() {
            LARGE_INTEGER end;
            QueryPerformanceCounter(&end);
            total_ += uint64_t(end.QuadPart - start_.QuadPart);
        }
        uint64_t &total_;
        LARGE_INTEGER start_{};
    };
    unsigned long long costMicroseconds(uint64_t ticks) {
        LARGE_INTEGER frequency{};
        return QueryPerformanceFrequency(&frequency) && frequency.QuadPart
            ? ticks * 1000000ull / uint64_t(frequency.QuadPart) : 0ull;
    }

    // The record's keeper field is the player's tag; the Core identifies its keeper by logical number. The designation,
    // not the running match, decides: MATCH_SLOT and KEEPER_RESULT are written before and after it as well.
    bool aaoControlled(unsigned keeperTag) {
        const auto *player = aao::sceneObject<dk2::CPlayer>(keeperTag);
        return player && player->plist == &dk2::CWorld_instance.playerList && player->computerPlayerOn &&
            aao::keeperDesignated(player->playerNumber);
    }

    bool runtimeRecord = false;  // emitRuntimeRecord is writing

    void emit(const char *event, unsigned match, unsigned tick, int keeper,
              const char *fields = "", bool flush = false, const char *controller = nullptr) {
        if (!sessionLog.isOpen()) return;
        const CostTimer timer(emitCost);
        const std::string_view kind(event);
        const char *category = "development";
        const char *provenance = "observed_state";
        if (flush) {
            category = "lifecycle";
            // A record of the run itself is AAO's own judgment of the native statuses, not the engine's lifecycle.
            provenance = runtimeRecord ? "aao_runtime" : "native_lifecycle";
        } else if (kind == "MAP_LAYOUT") {
            category = "map";
        } else if (kind == "DIAGNOSTIC_GAP" || kind == "DIAGNOSTIC_REPEATS") {
            category = "integrity";
            provenance = "observer";
        } else if (kind == "OBSERVER_MODE" || kind == "OBSERVER_HUD") {
            category = "observer";
            provenance = "local_presentation";
        } else if (kind == "CHEAT") {
            // An original DK2 cheat requested through Cheats & Sandbox (cheats.cpp): a player action, not AI.
            category = "sandbox";
            provenance = "player_cheat";
        } else if (kind == "BACKGROUND_EXECUTION") {
            category = "runtime";
            provenance = "local_process";
        } else if (kind == "MATCH_SLOT" || kind == "KEEPER_RESULT") {
            category = "lifecycle";
        } else if (kind == "AAO_CONTROL" || kind == "AI_VS_AI" || kind == "SKIRMISH_SETUP") {
            category = "lifecycle";
            provenance = "aao_runtime";
        } else if (kind == "KEEPER_PROFILE") {
            // The keeper profile as the engine loaded it.
            category = "lifecycle";
            provenance = "native_profile";
        } else if (kind == "BEHAVIOR_CONFIG" || kind == "BEHAVIOR_APPLIED" || kind == "AAO_ROOM_AREA" ||
                   kind == "BEHAVIOR_VALUES" || kind == "BEHAVIOR_CONFIG_ERROR" ||
                   kind == "NATIVE_AI_FUNCTION" || kind == "AAO_KEEPER") {
            // AAO_Behavior_Normal.toml as read, the profile fields written, each room area resolution, and which
            // implementation of a reconstructed function runs.
            category = kind == "AAO_ROOM_AREA" ? "strategy" : "lifecycle";
            provenance = "aao_configuration";
        } else if (kind == "ECONOMY_CORRECTION") {
            // An [economy] correction acted (an AAO addition, never a native branch), or an economic policy branch in a
            // reconstructed function acted.
            category = "economy";
            provenance = "aao_policy_branch";
        } else if (kind == "CONSTRUCTION_POLICY" || kind == "ROOM_REQUEST_POLICY" || kind == "TRAINING_POLICY" ||
                   kind == "EXPANSION_OBJECTIVE" || kind == "CREATURE_POLICY" || kind == "MILITARY_POLICY") {
            // A policy branch acted: construction, room requests, the Combat Pit preference of the training moves
            // 004FF5C0, the expansion step, the creature expulsion (CREATURE_POLICY), or the Call to Arms removal
            // confirmation and the attack readiness and routes (MILITARY_POLICY).
            category = "strategy";
            provenance = "aao_policy_branch";
        } else if (kind == "ENGINE_GUARD") {
            // A defect of an original function did not take effect, for any computer player (src/native_keeper.cpp).
            category = "strategy";
            provenance = "aao_engine_guard";
        } else if (kind == "PRISONER_POLICY") {
            // The prisoner policy of [prisoners] acted (the torture choice of 005006D0, the Heal of a
            // tortured prisoner).
            category = "prisoners";
            provenance = "aao_policy_branch";
        } else if (kind == "HUMAN_COMMAND" || kind == "ORIGINAL_AI_COMMAND") {
            category = "action";
            provenance = kind == "HUMAN_COMMAND" ? "human_command" : "original_ai_command";
        } else if (kind.starts_with("NATIVE_")) {
            // The observed branches of the native computer player.
            category = "strategy";
            provenance = "observed_native_branch";
        } else if (kind == "GOLD_GATE" || kind == "GOLD_SEARCH_RETURNED" || kind == "STRATEGY_STATE") {
            category = "strategy";
            provenance = kind == "GOLD_GATE" ? "observed_native_branch" : "observed_state";
        } else if (kind == "ECONOMY" || kind == "GOLD_TARGET" || kind == "TREASURY_STORAGE") {
            category = "economy";
        } else if (kind == "CREATURE_STATE" || kind == "CREATURE_OBSERVED") {
            category = "roster";
        } else if (kind == "BATTLE_ACTIVITY" || kind == "CALL_TO_ARMS_STATE" || kind == "MILITARY") {
            category = "military";
        } else if (kind.starts_with("SPELL_") || kind == "HEAL_NEED") {
            // Keeper spellcasting (spell_prisoner_diagnostics.cpp).
            category = "spells";
        } else if (kind.starts_with("PRISONER_")) {
            category = "prisoners";
        }
        // What STANDARD leaves out (diagnostic_scope.h). Test evidence (lifecycle, integrity, observer) is always
        // written; a record left out takes no sequence number.
        const int logical = logicalKeeper(keeper);
        unsigned skipped = 0;
        const std::string_view subsystem(category);
        if (!flush && subsystem != "lifecycle" && subsystem != "integrity" && subsystem != "observer" &&
            subsystem != "sandbox" && !mode.full(subsystem, logical)) {
            if (aao::diagnostics::detailOnly(kind, fields)) return;
            const auto answer = repeats.judge(kind, fields, keeper, tick);
            if (!answer.write) return;
            skipped = answer.skipped;
        }
        const bool global = kind == "WORLD_FACTIONS" || kind == "HERO_FORCES" || kind == "GOLD_TARGET" ||
            kind == "MAP_LAYOUT";
        char utc[32];
        utcTimestamp(utc);
        char keeperField[96]{};
        // slot is the logical number of the keeper the record is about (keeper is its player tag).
        // profile is the AAO profile it is played with.
        char slotField[16] = "unknown";
        const char *profileName = nullptr;
        if (keeper >= 0) {
            std::snprintf(keeperField, sizeof(keeperField), " keeper=%d%s%s",
                keeper, controller ? " controller=" : "", controller ? controller : "");
            if (logical >= 0) {
                std::snprintf(slotField, sizeof(slotField), "%d", logical);
                profileName = aao::keeperProfileName(unsigned(logical));
            }
        }
        const bool computer = controller && std::strcmp(controller, "computer") == 0;
        // The keeper the Core plays is labelled aao; every other computer keeper is the stock AI (original).
        const bool aaoKeeper = computer && keeper >= 0 && aaoControlled(unsigned(keeper));
        ++sequence;
        char record[12288];
        const int prefix = std::snprintf(record, sizeof(record),
            "event=%s schema=1 session=%s version=%s utc=%s seq=%llu match=%u match_group=%u "
            "observation_segment=%u tick=%u%s%s%s slot=%s profile=%s "
            "controller_family=%s controller_version=%s category=%s provenance=%s scope=%s "
            "dropped_total=%llu flush_failures=%llu",
            event, sessionId, AAO_VERSION, utc, static_cast<unsigned long long>(sequence),
            match, match ? matchGroup : 0, match ? observationSegment : 0, tick, keeperField,
            match ? " requested_map=" : "", match ? currentMap : "", slotField,
            profileName ? profileName : (computer ? "original" : "none"),
            aaoKeeper ? "aao" : (computer ? "original" : (controller ? "human" : "unknown")),
            aaoKeeper ? AAO_VERSION : (computer ? "DK2_1.7" : "unknown"), category, provenance,
            global ? "global_diagnostic" : (keeper >= 0 ? "keeper_state" : "session"),
            static_cast<unsigned long long>(dropped), static_cast<unsigned long long>(flushFailures));
        if (prefix < 0 || static_cast<size_t>(prefix) >= sizeof(record)) {
            ++dropped;
            return;
        }
        const auto available = sizeof(record) - static_cast<size_t>(prefix);
        char repeated[40]{};
        if (skipped) std::snprintf(repeated, sizeof(repeated), " repeats_skipped=%u", skipped);
        int body = std::snprintf(record + prefix, available, "%s%s%s end=1\n", *fields ? " " : "", fields, repeated);
        if (body < 0 || static_cast<size_t>(body) >= available)
            body = std::snprintf(record + prefix, available, " clipped=1 reason=RECORD_CLIPPED end=1\n");
        bool flushFailed = false;
        const std::string_view text(record, prefix + body);
        if (!sessionLog.append(text, flush, &flushFailed)) ++dropped;
        if (flushFailed) ++flushFailures;
        if (matchLog.isOpen()) {
            // The same bytes, so both files agree; a match log failure is counted apart and reported at its end.
            bool matchFlushFailed = false;
            if (matchLog.append(text, flush, &matchFlushFailed) && !matchFlushFailed) ++matchLogRecords;
            else ++matchLogFailures;
        }
        if (dropped || flushFailures) {
            if (!writeWarning) {
                patch::log::err("DK2_AAO LOG_WRITE_FAILED session=%s", sessionId);
                writeWarning = true;
            }
        }
    }

    KeeperTrace *getTrace(const dk2::MyComputerPlayer &computer) {
        if (!matchActive || !computer.world || !computer.cplayer || !computer.cplayer->taskStack) return nullptr;
        unsigned tag = computer.cplayer->f0_tagId;
        return tag < traces.size() ? &traces[tag] : nullptr;
    }

    KeeperTrace *trainingTrace(const dk2::MyComputerPlayer &computer) {
        if (!computer.world || !aao::roomDiagnosticsEnabled(*computer.world) || !computer.cplayer ||
            !aao::keeperControlledByAao(computer.cplayer->playerNumber) ||
            !fullFor("strategy", computer.cplayer->f0_tagId)) return nullptr;
        return getTrace(computer);
    }

    bool checkDue(KeeperTrace &trace, unsigned slot, unsigned tick) {
        if (trace.nativeCheckSeen[slot] && tick - trace.nativeCheckTick[slot] < economyInterval) return false;
        trace.nativeCheckSeen[slot] = true;
        trace.nativeCheckTick[slot] = tick;
        return true;
    }

    struct ReadinessObservation {
        std::array<uint8_t, aao::sceneSize> levels{};
        unsigned fighters = 0;
        unsigned belowSkill = 0;
        unsigned skill = 0;
        bool complete = true;

        explicit ReadinessObservation(const dk2::MyComputerPlayer &computer) {
            skill = (computer.buildFlags & MCPBF_IACreatureSkillLevel) >> 19;
            aao::SceneTags visited;
            for (unsigned tag = computer.cplayer->ownedCreature_first; tag;) {
                const auto *creature = aao::sceneObject<dk2::CCreature>(tag, visited);
                if (!creature || creature->f24_playerId != computer.cplayer->f0_tagId ||
                    !creature->creatureData) {
                    complete = false;
                    break;
                }
                if (!(creature->creatureData->flags & 1)) {
                    levels[tag] = creature->level;
                    ++fighters;
                    belowSkill += creature->level < skill;
                }
                tag = creature->fC_playerNodeY;
            }
        }

        void observeAdvances(const dk2::MyComputerPlayer &computer, const char *context) const {
            aao::SceneTags visited;
            for (unsigned tag = computer.cplayer->ownedCreature_first; tag;) {
                const auto *creature = aao::sceneObject<dk2::CCreature>(tag, visited);
                if (!creature || creature->f24_playerId != computer.cplayer->f0_tagId) break;
                if (levels[tag] && creature->level > levels[tag]) {
                    char fields[224];
                    std::snprintf(fields, sizeof(fields),
                        "reason=ORIGINAL_READINESS_LEVEL_ADVANCE context=%s object_id=%u previous_level=%u "
                        "level=%u training_credit=0", context, tag, unsigned(levels[tag]), unsigned(creature->level));
                    aao::emitNativeAiDiagnostic("NATIVE_LEVEL_ADVANCE", computer, fields);
                }
                tag = creature->fC_playerNodeY;
            }
        }
    };

    int goldHeadTaskId(const dk2::MyTaskStack &tasks) {
        unsigned head = tasks.taskListHead[goldTaskList];
        if (!tasks.numberInTaskList[goldTaskList] || head >= std::size(tasks.tasks) ||
            !tasks.tasks[head].allocated) return -1;
        return tasks.tasks[head].id;
    }

    void observeBlock(KeeperTrace &trace, const dk2::MyComputerPlayer &computer, unsigned tick) {
        const auto &player = *computer.cplayer;
        const auto &tasks = *player.taskStack;
        int headId = goldHeadTaskId(tasks);
        unsigned headKey = (unsigned(tasks.taskListHead[goldTaskList]) << 16) | (unsigned(headId) & 0xFFFF);
        trace.block.observe(tick, player.money < unsigned(computer.tendancyMoney),
            headId >= 0 ? tasks.numberInTaskList[goldTaskList] : 0, headKey);
    }

    void writeEconomy(const char *event, const dk2::MyComputerPlayer &computer,
        unsigned tick, int phase, const char *phaseSource, const char *reason, unsigned blockedTicks,
        const char *extra = nullptr) {
        const auto &player = *computer.cplayer;
        const auto &tasks = *player.taskStack;
        char fields[1040];
        std::snprintf(fields, sizeof(fields),
            "phase=%d phase_source=%s reason=%s gold=%u threshold=%u "
            "gold_tasks=%u gold_head=%u gold_head_task_id=%d blocked_ticks=%u area=%u creatures=%u untag_timer=%u%s%s",
            phase, phaseSource, reason, unsigned(player.money), unsigned(computer.tendancyMoney),
            unsigned(tasks.numberInTaskList[goldTaskList]), unsigned(tasks.taskListHead[goldTaskList]),
            goldHeadTaskId(tasks), blockedTicks, unsigned(player.dungeonArea), unsigned(player.totalNumberOfOwnedThings[0]),
            unsigned(computer.untagGoldCounter), extra ? " " : "", extra ? extra : "");
        emit(event, matchNumber, tick, player.f0_tagId, fields, false, "computer");
    }

    void observeStrategy(KeeperTrace &trace, const dk2::MyComputerPlayer &computer, unsigned tick) {
        unsigned nextRoom = (computer.flags & MCPF_NextRoomToBuildSet) ? computer.nextRoomToBuild : 0;
        unsigned currentRoom = computer.currentRoomToBuild;
        unsigned attackTarget = computer.attackingPlayerId;
        uint32_t threats = computer.flags & threatFlags;
        if (trace.strategySampled && trace.nextRoom == nextRoom && trace.currentRoom == currentRoom &&
            trace.attackTarget == attackTarget && trace.threats == threats) return;

        trace.strategySampled = true;
        trace.nextRoom = nextRoom;
        trace.currentRoom = currentRoom;
        trace.attackTarget = attackTarget;
        trace.threats = threats;
        char fields[240];
        std::snprintf(fields, sizeof(fields),
            "next_room_raw=%u current_room_raw=%u attack_target_raw=%u threat_flags=0x%08x "
            "phase=%d phase_source=task_flags visibility=owner",
            nextRoom, currentRoom, attackTarget, threats, task_fromFlags(computer.flags));
        emit("STRATEGY_STATE", matchNumber, tick, computer.cplayer->f0_tagId, fields, false, "computer");
    }

    void emitDevelopment(const char *event, const char *fields) {
        emit(event, matchNumber, developmentTick, developmentKeeper, fields, false, developmentController);
    }

    void emitActivity(const char *event, unsigned keeper, bool computer, unsigned tick, const char *fields) {
        emit(event, matchNumber, tick, keeper, fields, false, computer ? "computer" : "human");
    }

    // The spell and prisoner records; keeper -1 is a record of the whole match.
    void emitSpellPrisoner(const char *event, int keeper, bool computer, unsigned tick, const char *fields) {
        emit(event, matchNumber, tick, keeper, fields, false,
            keeper < 0 ? nullptr : (computer ? "computer" : "human"));
    }

    void sampleKeeperEconomy(const dk2::CPlayer &player, const dk2::MyComputerPlayer *computer,
                             unsigned tick, const char *controller) {
        char context[256]{};
        if (computer && player.taskStack) {
            const auto &tasks = *player.taskStack;
            const auto &trace = traces[player.f0_tagId];
            std::snprintf(context, sizeof(context),
                " phase=%d phase_source=task_flags threshold=%u gold_tasks=%u gold_head=%u "
                "gold_head_task_id=%d blocked_ticks=%u untag_timer=%u",
                task_fromFlags(computer->flags), unsigned(computer->tendancyMoney),
                unsigned(tasks.numberInTaskList[goldTaskList]), unsigned(tasks.taskListHead[goldTaskList]),
                goldHeadTaskId(tasks), trace.block.elapsed(), unsigned(computer->untagGoldCounter));
        }
        char fields[640];
        std::snprintf(fields, sizeof(fields),
            "reason=PERIODIC_SAMPLE gold=%d area=%d creatures=%d mana=%d gold_mined_total=%d money_spent_total=%d%s",
            player.money, player.dungeonArea, player.totalNumberOfOwnedThings[0], player.mana,
            player.statictics.goldMined, player.statictics.moneySpent, context);
        emit("ECONOMY", matchNumber, tick, player.f0_tagId, fields, false, controller);
    }

    // PORTAL_LEDGER: who takes a place at the Portal and who does not. The Portal brings creatures while those it brought
    // (CCreature +0x3E6 bit 2, counted by 004DCCE0) are fewer than its limit (bytes 006F28B4 for the first Portal and
    // 006F28B5 for each further one) and no creature is without a bed (004DBF90); a Temple reward, an elite creature and
    // a converted prisoner take no place. Reads only.
    void samplePortalLedger(const dk2::CPlayer &player, unsigned tick, const char *controller) {
        namespace model = aao::model;
        unsigned portals = 0, lairFree = 0, brought = 0, walked = 0;
        uint32_t due = 0;
        for (const dk2::CRoom *room = model::firstRoom(player); room && walked < 1024; room = model::nextRoom(*room), ++walked) {
            if (model::roomDestroyed(*room)) continue;
            if (room->typeId == 2) lairFree += unsigned(uint16_t(room->totalCapacity - room->usedCapacity));
            if (room->typeId != 3 && room->typeId != 0x19) continue; // a Portal, or a Hero Portal
            const uint32_t n = model::rawDword(room, 0x4D), last = model::rawDword(room, 0x49);
            const uint32_t next = (n * n + model::rawDword(&dk2::Obj6F2550_instance, 0)) *
                model::rawDword(&dk2::Obj6F2550_instance, 0x40) + last;
            if (!portals || next < due) due = next;
            ++portals;
            brought += n;
        }
        unsigned counted = 0, countedLevels = 0, free = 0, freeLevels = 0, elites = 0, homeless = 0, workers = 0;
        unsigned number[64] = {}, levels[64] = {};
        walked = 0;
        for (const dk2::CCreature *creature = model::firstCreature(player); creature && walked < 2048;
             creature = model::nextOwned(*creature), ++walked) {
            const dk2::MyCreatureDataObj *const definition = model::definition(*creature);
            if (!definition) continue;
            if (model::isWorker(*definition)) {
                ++workers;
                continue;
            }
            const unsigned level = model::level(*creature);
            homeless += model::lairTag(*creature) == 0 && model::hasBedType(*definition);
            elites += (model::rawDword(definition, 0x686) & 0x8000000u) != 0;
            if (model::stateFlags(*creature) & model::flagCounted) {
                ++counted;
                countedLevels += level;
                continue;
            }
            ++free;
            freeLevels += level;
            if (creature->typeId < 64) {
                ++number[creature->typeId];
                levels[creature->typeId] += level;
            }
        }
        const uint32_t limits = model::rawDword(&dk2::Obj6F2550_instance, 0x364);
        const unsigned limit = portals ? (limits & 0xFF) + (portals - 1) * (limits >> 8 & 0xFF) : 0;
        char types[320] = "none";
        size_t used = 0;
        for (unsigned type = 0; type < 64 && used + 16 < sizeof(types); ++type)
            if (number[type])
                used += size_t(std::snprintf(types + used, sizeof(types) - used, "%s%u:%ux%u", used ? "+" : "", type,
                    number[type], levels[type]));
        char fields[640];
        std::snprintf(fields, sizeof(fields),
            "reason=PERIODIC_SAMPLE portals=%u portal_limit=%u counted=%u counted_levels=%u not_counted=%u "
            "not_counted_levels=%u elites=%u workers=%u free_beds=%d brought=%u portal_due_in=%d not_counted_types=%s",
            portals, limit, counted, countedLevels, free, freeLevels, elites, workers, int(lairFree) - int(homeless), brought,
            portals ? int(due > tick ? due - tick : 0) : -1, types);
        emit("PORTAL_LEDGER", matchNumber, tick, player.f0_tagId, fields, false, controller);
    }

    void closeMatch(unsigned tick, const char *reason) {
        if (!matchActive) return;
        aao::finishSpellPrisonerDiagnostics(tick);
        aao::configureSpellPrisonerDiagnostics(false, nullptr);
        // The records STANDARD skipped and no later record has named.
        repeats.pending([&](const aao::diagnostics::Repeats::Entry &entry) {
            char fields[160];
            std::snprintf(fields, sizeof(fields), "reason=REPEATS_SKIPPED record=%s skipped=%u seen=%u", entry.name,
                entry.skipped, entry.total);
            emit("DIAGNOSTIC_REPEATS", matchNumber, tick, entry.keeper, fields);
        });
        emit("MATCH_END", matchNumber, tick, -1, reason, true);
        matchActive = false;
    }

    void emitSaveLoad(const char *event, bool success, const char *source, bool requireMatch) {
        if (!sessionLog.isOpen() || (requireMatch && !matchActive)) return;
        if (!matchActive && dk2::MyResources_instance.gameCfg.useFe_playMode != skirmishMode) return;
        char fields[112];
        std::snprintf(fields, sizeof(fields), "result=%s source=%s",
            success ? "engine_success" : "engine_failure", source);
        emit(event, matchActive ? matchNumber : 0, matchActive ? dk2::CWorld_instance.getGameTick() : 0,
            -1, fields, true);
    }
}

// An error the player has to learn of in every mode. It goes to Flame's own log and, with no session log
// open (OFF), to flame/aao-logs/AAO_errors.log, which starts anew past 256 KiB.
void aao::reportError(const char *text) {
    patch::log::err("DK2_AAO %s", text);
    if (sessionLog.isOpen()) return;
    try {
        const auto path = std::filesystem::absolute(L"flame/aao-logs/AAO_errors.log");
        std::error_code error;
        std::filesystem::create_directories(path.parent_path(), error);
        const auto size = std::filesystem::file_size(path, error);
        const HANDLE file = CreateFileW(path.c_str(), FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
            !error && size > 256 * 1024 ? CREATE_ALWAYS : OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file == INVALID_HANDLE_VALUE) return;
        char utc[32], line[1200];
        utcTimestamp(utc);
        const int length = std::snprintf(line, sizeof(line), "%s %s %s\r\n", utc, AAO_VERSION, text);
        DWORD written = 0;
        if (length > 0) WriteFile(file, line, DWORD(std::min(size_t(length), sizeof(line) - 1)), &written, nullptr);
        CloseHandle(file);
    } catch (...) {
    }
}

// OFF unless DK2_AAO_DIAGNOSTICS_LEVEL asks for more (the test launchers set STANDARD): normal play writes no log.
// DK2_AAO_DIAGNOSTICS_DETAIL names the scopes written in full beside STANDARD.
void aao::initDiagnostics() {
    if (!o_diagnostics.get() || sessionLog.isOpen()) return;
    mode = {};
    std::strcpy(scopeText, "none");
    char level[32]{};
    const auto levelLength = GetEnvironmentVariableA("DK2_AAO_DIAGNOSTICS_LEVEL", level, sizeof(level));
    if (levelLength && (levelLength >= sizeof(level) || !diagnostics::levelFrom(level, mode.level)))
        reportError("DIAGNOSTICS_LEVEL_UNKNOWN expected=OFF,STANDARD,FULL used=OFF");
    if (mode.level == Level::Off) return;
    char scopes[sizeof(scopeText)]{};
    const auto scopesLength = GetEnvironmentVariableA("DK2_AAO_DIAGNOSTICS_DETAIL", scopes, sizeof(scopes));
    if (scopesLength && scopesLength < sizeof(scopes) && mode.scopes.parse(scopes)) std::strcpy(scopeText, scopes);
    else if (scopesLength) reportError("DIAGNOSTICS_DETAIL_INVALID expected=subsystem@keeper+... used=none");
    try {
        GUID uuid{};
        wchar_t guid[40];
        if (FAILED(CoCreateGuid(&uuid)) || !StringFromGUID2(uuid, guid, std::size(guid))) {
            patch::log::err("DK2_AAO SESSION_ID_FAILED");
            return;
        }
        wchar_t wideId[96];
        SYSTEMTIME now{};
        GetSystemTime(&now);
        std::swprintf(wideId, std::size(wideId), L"%04u%02u%02uT%02u%02u%02u%03uZ-%lu-%ls",
            unsigned(now.wYear), unsigned(now.wMonth), unsigned(now.wDay),
            unsigned(now.wHour), unsigned(now.wMinute), unsigned(now.wSecond),
            unsigned(now.wMilliseconds), GetCurrentProcessId(), guid + 1);
        // StringFromGUID2 wraps the GUID in braces. Use just its ASCII contents.
        wideId[std::wcslen(wideId) - 1] = 0;
        WideCharToMultiByte(CP_UTF8, 0, wideId, -1, sessionId, sizeof(sessionId), nullptr, nullptr);
        writeWarning = false;
        sequence = dropped = flushFailures = 0;
        matchNumber = matchGroup = observationSegment = 0;
        mapLoad = 0;
        mapLoadActive = false;
        matchDirectory.clear();
        std::wcsncpy(wideSessionId, wideId, std::size(wideSessionId) - 1);

        static wchar_t configured[32768];
        std::filesystem::path path;
        bool shared = false;
        const char *route = "fallback";
        SessionLogPrune prune;
        // One log per game process session in DK2_AAO_LOG_DIR (the project logs/sessions directory),
        // shared by every keeper and match of the session. It takes precedence over the legacy shared log.
        auto length = GetEnvironmentVariableW(L"DK2_AAO_LOG_DIR", configured, std::size(configured));
        if (length && length < std::size(configured)) {
            const std::filesystem::path directory = configured;
            if (directory.is_absolute()) {
                try {
                    const auto name = sessionLogFileName(wideId, AAO_VERSION);
                    if (sessionLog.openSession(directory, name)) {
                        path = directory / name;
                        shared = true;
                        route = "session";
                        matchDirectory = directory / L"matches";
                        // Prune after opening, so the retained count includes this session's own log.
                        prune = pruneSessionLogs(directory, name);
                    }
                } catch (...) {
                    sessionLog.close();
                }
            }
        }
        length = shared ? 0 : GetEnvironmentVariableW(L"DK2_AAO_LOG_PATH", configured, std::size(configured));
        if (length && length < std::size(configured)) {
            path = configured;
            if (path.is_absolute()) {
                try {
                    shared = sessionLog.openShared(path, path.parent_path() / L"logs" / L"archive",
                                            wideId, rotationLimit);
                    if (shared) {
                        route = "shared";
                        matchDirectory = path.parent_path() / L"logs" / L"matches";
                    }
                } catch (...) {
                    sessionLog.close();
                }
            }
        }
        if (!shared) {
            path = std::filesystem::absolute(std::filesystem::path(L"flame/aao-logs") /
                                            wideId / L"DK2_AAO_debug.log");
            if (!sessionLog.openLocal(path)) {
                patch::log::err("DK2_AAO LOG_OPEN_FAILED fallback=%ls", path.c_str());
                return;
            }
            patch::log::err("DK2_AAO LOG_FALLBACK path=%ls", path.c_str());
            OutputDebugStringW(path.c_str());
            matchDirectory = path.parent_path() / L"matches";
        }
        char quotedPath[2048];
        char arguments[4096];
        quoteUtf8(quotedPath, path.generic_wstring().c_str());
        std::strcpy(sessionLogPath, quotedPath);
        quoteUtf8(arguments, GetCommandLineW());
        // The launcher's recorded test profile (e.g. the Observer test profile), quoted as given.
        static wchar_t profileValue[512];
        char testProfile[1100] = "\"\"";
        const auto profileLength = GetEnvironmentVariableW(L"DK2_AAO_TEST_PROFILE", profileValue, DWORD(std::size(profileValue)));
        if (profileLength && profileLength < std::size(profileValue)) quoteUtf8(testProfile, profileValue);
        std::strcpy(sessionTestProfile, testProfile);
        char fields[7936];
        std::snprintf(fields, sizeof(fields),
            "flame_source=%s game=DK2_1.7 target=win32 diagnostics=1 behavior_changes=%u "
            "detail=%s full_scopes=%s log_route=%s log_path=%s log_retention=%u retained_logs=%u removed_logs=%u "
            "active_logs_kept=%u room_mode=%s room_keeper=%u observer=%s observer_hotkey=%ls "
            "background=%s silent_requested=%u ai_vs_ai=%s seed=%s test_profile=%s command_line=%s",
            AAO_FLAME_SOURCE, unsigned(configuredRoomMode() == RoomMode::Active),
            mode.name(), scopeText,
            route, quotedPath, sessionLogRetention, prune.found - prune.removed, prune.removed, prune.active,
            roomModeName(), configuredRoomKeeper(), observerConfigName(),
            observer::cycleKeyName, backgroundConfigName(), backgroundSilentRequested(), aiVsAiConfigName(),
            seedConfigName(), testProfile, arguments);
        emit("SESSION_BEGIN", 0, 0, -1, fields, true);
    } catch (...) {
        sessionLog.close();
        patch::log::err("DK2_AAO LOG_INITIALIZATION_FAILED");
    }
}

namespace {
    using aao::match::Authority;
    using aao::match::Role;

    const char *authorityName(Authority authority) {
        switch (authority) {
            case Authority::Controller: return "controller";
            case Authority::Observe: return "observe";
            case Authority::Native: return "native";
            default: return "none";
        }
    }

    // The local player's tag: CWorld vtable +0x264 (00508C60) reads CWorld+0x7243. 0 if it does not name an allocated
    // player of the world.
    unsigned localPlayerTag(dk2::CWorld &world) {
        const unsigned tag = unsigned(world.v_getMEPlayerTagId());
        const auto *player = aao::sceneObject<dk2::CPlayer>(tag);
        return player && player->plist == &world.playerList ? tag : 0;
    }

    // Native ally table (CPlayer+0x1AE), read as the native isAlly (004BF3D0) reads it; see match_log.h.
    static_assert(offsetof(dk2::CPlayer, ally) == 0x1AE && offsetof(dk2::CPlayer, f1B4) == 0x1B4);
    const unsigned char *allyTable(const dk2::CPlayer &player) {
        return reinterpret_cast<const unsigned char *>(&player) + offsetof(dk2::CPlayer, ally);
    }

    // One MATCH_SLOT record per allocated player of the world: keepers, heroes and neutral.
    void emitSlots(const char *reason, bool final) {
        auto &world = dk2::CWorld_instance;
        const auto &config = dk2::MyResources_instance.gameCfg;
        const unsigned tick = world.getGameTick();
        const unsigned local = localPlayerTag(world);
        struct Entry {
            const dk2::CPlayer *player = nullptr;
            aao::match::PlayerRef ref{};
        };
        std::array<Entry, 16> entries{};
        std::array<aao::match::PlayerRef, 16> refs{};
        size_t count = 0;
        bool complete = true;
        aao::SceneTags visited;
        for (unsigned tag = world.playerList.allocatedList; tag;) {
            const auto *player = aao::sceneObject<dk2::CPlayer>(tag, visited);
            if (!player || player->plist != &world.playerList || count == entries.size()) {
                complete = false;
                break;
            }
            entries[count] = {player, {tag, unsigned(player->playerNumber)}};
            refs[count] = entries[count].ref;
            ++count;
            tag = player->nextIdx;
        }
        // Teams: the groups of mutual allies among the keepers, numbered by the rule every place uses that shows a
        // team (team_numbers.h; the Observer HUD's assignTeams, the lobby's Team column): the lobby's number when it
        // gave one, else by the lowest keeper. A keeper without an allied keeper, the heroes and the neutral player
        // have none.
        const auto keeperAt = [&entries](size_t i) {
            const unsigned number = entries[i].ref.logical;
            return entries[i].ref.tag != dk2::g_goodPlayerId && entries[i].ref.tag != dk2::g_neutralPlayerId &&
                number >= aao::teams::firstKeeper && number < aao::teams::playerLimit;
        };
        aao::teams::Numbers mutual{};
        for (size_t a = 0; a < count; ++a)
            for (size_t b = 0; b < count; ++b) {
                if (a == b || !keeperAt(a) || !keeperAt(b)) continue;
                const unsigned na = entries[a].ref.logical, nb = entries[b].ref.logical;
                if (allyTable(*entries[a].player)[nb] == 1 && allyTable(*entries[b].player)[na] == 1)
                    mutual[na] |= uint8_t(1u << nb);
            }
        const aao::teams::Numbers teamNumbers = aao::teams::numbers(mutual, aao::lobbyTeams());
        std::array<char, 16> team{};
        for (size_t i = 0; i < count; ++i)
            if (keeperAt(i)) team[i] = aao::teams::mark(teamNumbers[entries[i].ref.logical]);
        for (size_t i = 0; i < count; ++i) {
            const auto &entry = entries[i];
            const auto &player = *entry.player;
            aao::match::SlotFacts slot;
            slot.role = entry.ref.tag == dk2::g_goodPlayerId ? Role::Heroes :
                entry.ref.tag == dk2::g_neutralPlayerId ? Role::Neutral : Role::Keeper;
            slot.computerPlayerOn = player.computerPlayerOn != 0;
            slot.local = local && entry.ref.tag == local;
            slot.network = config.useFe_playMode == aao::match::networkMode;
            slot.final = final;
            const AaoControl *control = entry.ref.logical < aaoControl.size() ? &aaoControl[entry.ref.logical] : nullptr;
            if (control && slot.role == Role::Keeper) {
                slot.aaoEngaged = control->engaged;
                slot.authority = control->authority;
            }
            char allies[96];
            const bool alliesComplete = aao::match::formatAllies(allies, sizeof(allies), allyTable(player),
                entry.ref.tag, refs.data(), count);
            char engagedTick[16] = "none";
            if (slot.aaoEngaged) std::snprintf(engagedTick, sizeof(engagedTick), "%u", control->engagedTick);
            const char teamName[5] = {team[i] ? team[i] : 'n', team[i] ? '\0' : 'o', 'n', 'e', '\0'};
            char fields[640];
            std::snprintf(fields, sizeof(fields),
                "map_load=%u reason=%s logical_player=%u role=%s control=%s seat=%s computer_player_on=%u "
                "team=%s allies=%s allies_complete=%u ally_source=native_ally_table player_status=%d "
                "aao_control=%s aao_engaged_tick=%s aao_actions=%u aao_action_results_nonzero=%u "
                "player_list_complete=%u",
                mapLoad, reason, entry.ref.logical, aao::match::roleName(slot.role), aao::match::controlName(slot),
                aao::match::seatName(slot), unsigned(slot.computerPlayerOn), teamName, allies, unsigned(alliesComplete),
                player.status, aao::match::aaoControlName(slot), engagedTick,
                slot.role == Role::Keeper && control ? control->actions : 0u,
                slot.role == Role::Keeper && control ? control->nonzeroResults : 0u, unsigned(complete));
            // The legacy controller field keeps its two historical values.
            const char *legacy = slot.role != Role::Keeper ? nullptr : slot.computerPlayerOn ? "computer" :
                std::string_view(aao::match::controlName(slot)) == "human" ? "human" : nullptr;
            emit("MATCH_SLOT", matchActive ? matchNumber : 0, tick, int(entry.ref.tag), fields, false, legacy);
        }
    }

    // One KEEPER_RESULT per keeper of the world and the outcome of the match for MATCH_END ("reason=...
    // outcome=... winner=... in_play=... defeated=..."). Only after the game loop, while the world still shows the
    // match; an in-place load and the process exit keep outcome=unknown. Read-only.
    void writeKeeperResults(unsigned tick, char *outcome, size_t size) {
        auto &world = dk2::CWorld_instance;
        const unsigned local = localPlayerTag(world);
        struct Entry {
            const dk2::CPlayer *player = nullptr;
            unsigned tag = 0;
        };
        std::array<Entry, 16> entries{};
        size_t count = 0;
        bool complete = true;
        aao::SceneTags visited;
        for (unsigned tag = world.playerList.allocatedList; tag;) {
            const auto *player = aao::sceneObject<dk2::CPlayer>(tag, visited);
            if (!player || player->plist != &world.playerList || count == entries.size()) {
                complete = false;
                break;
            }
            entries[count++] = {player, tag};
            tag = player->nextIdx;
        }
        // The Heart's destroyer (CPlayer +0x132, a player tag, compared with the heroes and neutral at 004BB313).
        const auto destroyer = [&](unsigned tag, char *text, size_t length) {
            if (tag && tag == dk2::g_goodPlayerId) std::snprintf(text, length, "heroes");
            else if (tag && tag == dk2::g_neutralPlayerId) std::snprintf(text, length, "neutral");
            else {
                std::snprintf(text, length, "none");
                for (size_t i = 0; tag && i < count; ++i)
                    if (entries[i].tag == tag) std::snprintf(text, length, "%u", unsigned(entries[i].player->playerNumber));
            }
        };
        // "3+5" or "none", by logical number.
        const auto addNumber = [](char *list, size_t length, unsigned number) {
            const size_t used = std::strlen(list);
            if (std::strcmp(list, "none") == 0) std::snprintf(list, length, "%u", number);
            else if (used < length) std::snprintf(list + used, length - used, "+%u", number);
        };
        char won[32] = "none", inPlay[32] = "none", defeated[32] = "none";
        unsigned winners = 0, playing = 0, keepers = 0;
        for (size_t i = 0; i < count; ++i) {
            const auto &player = *entries[i].player;
            const unsigned tag = entries[i].tag;
            if (tag == dk2::g_goodPlayerId || tag == dk2::g_neutralPlayerId) continue;
            ++keepers;
            const unsigned number = unsigned(player.playerNumber);
            const char *result = aao::match::resultName(player.status);
            if (player.status == 2) {
                addNumber(won, sizeof(won), number);
                ++winners;
            } else if (player.status == 0) {
                addNumber(inPlay, sizeof(inPlay), number);
                ++playing;
            } else if (player.status == 1 || player.status == 3) {
                addNumber(defeated, sizeof(defeated), number);
            }
            char by[16] = "none";
            if (player.status == 1 || player.status == 3) destroyer(player.killedByPlayerId, by, sizeof(by));
            const AaoControl *control = number < aaoControl.size() ? &aaoControl[number] : nullptr;
            const auto &statistics = player.statictics;
            char fields[512];
            std::snprintf(fields, sizeof(fields),
                "logical_player=%u result=%s status_raw=%d defeated_by=%s computer_player_on=%u seat=%s "
                "aao_authority=%s area=%d creatures=%d gold=%d mana=%d hearts_destroyed=%d enemy_killed=%d "
                "heroes_destroyed=%d rooms_taken_over=%d gold_mined=%d creatures_converted=%d",
                number, result, player.status, by, unsigned(player.computerPlayerOn),
                local && tag == local ? "local" : "none",
                control && control->engaged ? authorityName(control->authority) : "none", player.dungeonArea,
                player.totalNumberOfOwnedThings[0], player.money, player.mana, statistics.dungeonHeartsDestroyed,
                statistics.enemyCreaturesKilled, statistics.heroesDestroyed, statistics.roomsTakenOver,
                statistics.goldMined, statistics.creaturesConverted);
            emit("KEEPER_RESULT", matchNumber, tick, int(tag), fields, false,
                player.computerPlayerOn ? "computer" : (local && tag == local ? "human" : nullptr));
        }
        std::snprintf(outcome, size, "reason=GAME_LOOP_END outcome=%s winner=%s in_play=%s defeated=%s keepers=%u "
            "player_list_complete=%u", aao::match::outcomeName(winners, playing, complete && keepers), won, inPlay,
            defeated, keepers, unsigned(complete));
    }

    void openMapLoad(bool loadedFromSave, const char *source) {
        if (!sessionLog.isOpen() || mapLoadActive) return;
        const auto &config = dk2::MyResources_instance.gameCfg;
        if (!aao::match::playableMapLoad(config.useFe_playMode, config.useFe3d != 0, config.useFe2d_unk1 != 0))
            return;
        ++mapLoad;
        mapLoadActive = true;
        matchLogRecords = matchLogFailures = 0;
        emitCost = sampleCost = 0;
        aaoControl.fill({});
        char quotedMatchPath[2048] = "\"unknown\"";
        const char *matchRoute = "unavailable";
        aao::SessionLogPrune prune;
        if (!matchDirectory.empty() && mapLoad <= aao::maximumMapLoadNumber) {
            try {
                // The map and the fog setting the map load runs with name the file.
                const auto name = aao::matchLogFileName(wideSessionId, mapLoad,
                    config.levelName ? std::wstring_view(config.levelName) : std::wstring_view(),
                    int(config.fogOfWar != 0), AAO_VERSION);
                if (matchLog.openMatch(matchDirectory, name)) {
                    matchRoute = "match";
                    quoteUtf8(quotedMatchPath, (matchDirectory / name).generic_wstring().c_str());
                    // Prune after opening, so the retained count includes this map load's own log.
                    prune = aao::pruneMatchLogs(matchDirectory, name);
                }
            } catch (...) {
                matchLog.close();
            }
        }
        auto &world = dk2::CWorld_instance;
        const unsigned local = localPlayerTag(world);
        char localField[16] = "unknown";
        if (local) std::snprintf(localField, sizeof(localField), "%u", local);
        char level[400];
        quoteUtf8(level, config.levelName);
        char fields[7168];
        std::snprintf(fields, sizeof(fields),
            "map_load=%u load_source=%s save_loaded=%u game_mode=%s play_mode=%d network=%s requested_level=%s "
            "local_player=%s packet_record_state=%d fog_of_war=%u map_width=%d map_height=%d seed_state=%u "
            "shared_match_id=unknown shared_match_id_source=none match_log_route=%s match_log=%s "
            "match_log_retention=%u retained_match_logs=%u removed_match_logs=%u active_match_logs_kept=%u "
            "session_log=%s flame_source=%s detail=%s full_scopes=%s room_mode=%s room_keeper=%u "
            "aao_keepers=%s observer=%s test_profile=%s map_knowledge=native",
            mapLoad, source, unsigned(loadedFromSave), aao::match::gameModeName(config.useFe_playMode),
            config.useFe_playMode, aao::match::networkName(config.useFe_playMode), level, localField,
            int(dk2::MyResources_instance.packetRecord.state), unsigned(config.fogOfWar), world.cmap.width,
            world.cmap.height, unsigned(world.gameSeed), matchRoute, quotedMatchPath, aao::matchLogRetention,
            prune.found - prune.removed, prune.removed, prune.active, sessionLogPath, AAO_FLAME_SOURCE, mode.name(),
            scopeText, aao::roomModeName(), aao::configuredRoomKeeper(),
            aao::aaoKeeperList().text, aao::observerConfigName(), sessionTestProfile);
        emit("MATCH_LOG_BEGIN", matchActive ? matchNumber : 0, world.getGameTick(), -1, fields, true);
        emitSlots("MATCH_LOG_BEGIN", false);
    }

    // `finalSlots` writes the end state of every slot. It is false when the world no longer shows this map load:
    // after an in-place load (the world holds the loaded save) and at process exit (it may be released). The
    // AAO_CONTROL records already written stay the runtime evidence of AAO control in that case.
    void closeMapLoad(const char *reason, unsigned tick, bool finalSlots) {
        if (!mapLoadActive) return;
        if (finalSlots) emitSlots("MATCH_LOG_END", true);
        char fields[256];
        std::snprintf(fields, sizeof(fields),
            "map_load=%u reason=%s outcome=unknown final_slots=%u match_log_records=%llu "
            "match_log_write_failures=%llu log_cost_us=%llu sample_cost_us=%llu", mapLoad, reason, unsigned(finalSlots),
            static_cast<unsigned long long>(matchLogRecords), static_cast<unsigned long long>(matchLogFailures),
            costMicroseconds(emitCost), costMicroseconds(sampleCost));
        emit("MATCH_LOG_END", matchActive ? matchNumber : 0, tick, -1, fields, true);
        matchLog.close();
        mapLoadActive = false;
    }
}

void aao::beginMapLoad(bool loadedFromSave) { openMapLoad(loadedFromSave, loadedFromSave ? "saved_game" : "level"); }

void aao::endMapLoad() {
    if (mapLoadActive) closeMapLoad("GAME_LOOP_END", dk2::CWorld_instance.getGameTick(), true);
}

void aao::observeAaoEngagement(const dk2::MyComputerPlayer &computer, match::Authority authority) {
    if (!mapLoadActive || !computer.cplayer || !computer.world) return;
    const unsigned logical = computer.cplayer->playerNumber;
    if (logical >= aaoControl.size() || aaoControl[logical].engaged) return;
    auto &control = aaoControl[logical];
    const unsigned tick = computer.world->getGameTick();
    control.engaged = true;
    control.authority = authority;
    control.engagedTick = tick;
    char fields[224];
    std::snprintf(fields, sizeof(fields),
        "map_load=%u reason=AAO_CONTROLLER_ENGAGED logical_player=%u authority=%s aao_scope=behavior_configuration "
        "evidence=native_keeper_tick", mapLoad, logical, authorityName(authority));
    emit("AAO_CONTROL", matchActive ? matchNumber : 0, tick, computer.cplayer->f0_tagId, fields, false, "computer");
}

void aao::closeDiagnostics() {
    if (!sessionLog.isOpen()) return;
    // Normally closed after the game loop; at process exit the world may already be released, so no keeper is read.
    if (matchActive) closeMatch(dk2::CWorld_instance.getGameTick(), "reason=GAME_LOOP_END outcome=unknown");
    closeMapLoad("SESSION_END", 0, false);
    emit("SESSION_END", 0, 0, -1, "result=normal", true);
    sessionLog.close();
}

namespace {
void beginObservation(bool loadedFromSave, bool continuation) {
    if (!sessionLog.isOpen()) return;
    auto &config = dk2::MyResources_instance.gameCfg;
    if (config.useFe_playMode != skirmishMode || config.useFe3d || config.useFe2d_unk1) return;
    traces.fill({});
    aao::instrument::matchBegins();
    repeats.reset();
    aao::resetPlayerActivity();
    // Spells and prisoners, read with the ownership sweep.
    aao::resetSpellPrisonerDiagnostics();
    aao::configureSpellPrisonerDiagnostics(true, emitSpellPrisoner);
    sampledKeepers = false;
    previousLayout.clear();
    layoutFrame = 0;
    partialOwnershipSweep = false;
    ++matchNumber;
    if (continuation) {
        ++observationSegment;
    } else {
        ++matchGroup;
        observationSegment = 1;
    }
    matchActive = true;
    quoteUtf8(currentMap, config.levelName);
    char profiles[144] = "profile_source=unknown";
    if (!loadedFromSave) {
        std::snprintf(profiles, sizeof(profiles), "profile_source=frontend profiles=%u,%u,%u,%u,%u,%u,%u",
            unsigned(config.aiType[0]), unsigned(config.aiType[1]), unsigned(config.aiType[2]),
            unsigned(config.aiType[3]), unsigned(config.aiType[4]), unsigned(config.aiType[5]),
            unsigned(config.aiType[6]));
    }
    char fields[896];
    std::snprintf(fields, sizeof(fields),
        "mode=skirmish save_loaded=%u seed_state=%u %s %s settings_source=%s "
        "runtime_game_speed=%u fog_of_war=%u impenetrable_walls=%u lose_heart_type=%u max_creatures=%u "
        "gold_density=%u mana_regeneration=%u game_duration=%u map_width=%d map_height=%d",
        unsigned(loadedFromSave),
        unsigned(dk2::CWorld_instance.gameSeed), aao::matchSeedFields(continuation), profiles,
        loadedFromSave ? "saved_game" : "frontend",
        unsigned(config.gameSpeed), unsigned(config.fogOfWar), unsigned(config.impenetrableWalls),
        unsigned(config.loseHeartType), unsigned(config.maxCreatures), unsigned(config.goldDensity),
        unsigned(config.manaRegeneration), unsigned(config.gameDuration),
        dk2::CWorld_instance.cmap.width, dk2::CWorld_instance.cmap.height);
    emit("MATCH_BEGIN", matchNumber, dk2::CWorld_instance.getGameTick(), -1, fields, true);
}
}

void aao::beginMatch(bool loadedFromSave) { beginObservation(loadedFromSave, false); }

// After the game loop: the world still shows the match, so every keeper's result and the outcome are written.
void aao::endMatch() {
    if (!matchActive) return;
    const unsigned tick = dk2::CWorld_instance.getGameTick();
    char outcome[256];
    writeKeeperResults(tick, outcome, sizeof(outcome));
    closeMatch(tick, outcome);
}

void aao::saveGameResult(bool success) {
    emitSaveLoad("GAME_SAVE", success, "world_serializer", true);
}

void aao::loadGameResult(bool success) {
    emitSaveLoad("GAME_LOAD", success, "frontend", false);
}

void aao::inPlaceLoadResult(bool success, unsigned tickBefore) {
    const bool observed = matchActive;
    if (success) {
        if (observed) closeMatch(tickBefore, "reason=LOADED_IN_PLACE outcome=unknown");
        // A successful in-place load is a new map load with its own match log, in every game mode.
        if (mapLoadActive) {
            closeMapLoad("LOADED_IN_PLACE", tickBefore, false);
            openMapLoad(true, "in_place_save");
        }
        if (observed) beginObservation(true, true);
    }
    if (observed) emitSaveLoad("GAME_LOAD", success, "in_place", false);
}

void aao::observeComputerTick(const dk2::MyComputerPlayer &computer) {
    // The AI vs AI tick evidence, at every detail level.
    noteAiVsAiComputerTick(computer);
    auto *trace = getTrace(computer);
    if (!trace) return;
    unsigned tick = computer.world->getGameTick();
    observeBlock(*trace, computer, tick);
    if (fullFor("strategy", computer.cplayer->f0_tagId)) observeStrategy(*trace, computer, tick);
}

aao::TickBudget::~TickBudget() {
    endSpellStep();
    instrument::tickBoundary(computer_, step(), left(), BudgetStepCount);
    settle();
    if (sessionLog.isOpen()) {
        if (auto *trace = getTrace(computer_)) {
            const unsigned tick = computer_.world->getGameTick();
            if (trace->budget.due(tick)) {
                char fields[900];
                trace->budget.write(fields, sizeof(fields));
                emit("ACTION_BUDGET", matchNumber, tick, computer_.cplayer->f0_tagId, fields, false, "computer");
                trace->budget.start(tick);
            }
            addTo(trace->budget, tick);
        }
    }
    instrument::tickEnds(computer_, left());
}

bool aao::keeperTraced(const dk2::MyComputerPlayer &computer) {
    // getTrace: a running match with diagnostics, and a keeper with its player and task stack.
    return sessionLog.isOpen() && getTrace(computer) != nullptr;
}

void aao::emitKeeperRecord(const char *event, unsigned keeperTag, unsigned tick, const char *fields) {
    emit(event, matchNumber, tick, int(keeperTag), fields, false, "computer");
}

namespace {
void sampleLayout(dk2::CWorld &world, unsigned humanTag, unsigned tick) {
    if (!mode.full("map", -1)) return;
    const auto &map = world.cmap;
    const auto *nav = map.pNavigationSystem;
    if (!map.opened || !map.mapElements || map.width <= 0 || map.height <= 0 ||
        map.width > 256 || map.height > 256 || !nav || !nav->opened || !nav->map.mapBuf ||
        nav->map.width != map.width || nav->map.height != map.height) return;
    const unsigned width = unsigned(map.width), height = unsigned(map.height);
    std::vector<LayoutTile> layout(width * height);
    for (unsigned i = 0; i < layout.size(); ++i) {
        const auto &tile = map.mapElements[i];
        auto &out = layout[i];
        out.terrain = tile.arr6DA4A8_idx;
        out.owner = tile._playerIdFFF & 0xFFF;
        out.room = tile._roomIdFFF & 0xFFF;
        if (const auto *room = aao::sceneObject<dk2::CRoom>(out.room)) out.type = room->typeId;
        out.flags = (out.terrain == 9 ? 1u : 0u) | (!(nav->map.mapBuf[i] & 8) ? 2u : 0u);
    }

    char actors[160]{};
    size_t writtenActors = 0;
    aao::SceneTags players;
    std::vector<uint8_t> visited;
    for (unsigned tag = world.playerList.allocatedList; tag;) {
        const auto *player = aao::sceneObject<dk2::CPlayer>(tag, players);
        if (!player || player->plist != &world.playerList) break;
        tag = player->nextIdx;
        const unsigned logical = player->playerNumber;
        if (logical < 3 || logical >= 10 || (!player->computerPlayerOn && player->f0_tagId != humanTag)) continue;
        const unsigned mask = 1u << logical;
        const int length = std::snprintf(actors + writtenActors, sizeof(actors) - writtenActors, "%s%u:%u:%c",
            writtenActors ? "," : "", unsigned(player->f0_tagId), logical,
            player->computerPlayerOn ? 'c' : 'h');
        if (length > 0 && size_t(length) < sizeof(actors) - writtenActors) writtenActors += size_t(length);
        unsigned seed = unsigned(layout.size());
        aao::SceneTags rooms;
        for (unsigned roomTag = player->roomList; roomTag;) {
            const auto *room = aao::sceneObject<dk2::CRoom>(roomTag, rooms);
            if (!room || room->playerId != player->f0_tagId) break;
            if (room->typeId == CRoom_typeId_DungeonHeart) {
                if (room->firstSlab.x < width && room->firstSlab.y < height)
                    seed = room->firstSlab.y * width + room->firstSlab.x;
                break;
            }
            roomTag = room->playerRoomListNodeY;
        }
        aao::connectedTiles(width, height, seed, [&](unsigned i) {
            return layout[i].owner == player->f0_tagId && (layout[i].flags & 2);
        }, visited);
        for (unsigned i = 0; i < layout.size(); ++i)
            if (visited[i]) layout[i].reach |= mask;
        if (player->taskStack && player->taskStack->opened)
            for (const auto &task : player->taskStack->tasks)
                if (task.allocated && (task.type == 1 || task.type == 2) &&
                    task.positionX < width && task.positionY < height)
                    layout[task.positionY * width + task.positionX].dig |= mask;
    }

    const unsigned frame = ++layoutFrame;
    const bool full = previousLayout.size() != layout.size() || frame % 5 == 1;
    std::vector<unsigned> changed;
    for (unsigned i = 0; i < layout.size(); ++i)
        if (full || !(layout[i] == previousLayout[i])) changed.push_back(i);
    constexpr unsigned batchSize = 64;
    const unsigned batches = std::max(1u, unsigned((changed.size() + batchSize - 1) / batchSize));
    for (unsigned batch = 0; batch < batches; ++batch) {
        char fields[4600];
        size_t used = size_t(std::snprintf(fields, sizeof(fields),
            "frame=%u chunk=%u chunks=%u kind=%s width=%u height=%u actors=%s tiles=",
            frame, batch, batches, full ? "full" : "delta", width, height, writtenActors ? actors : "-"));
        const unsigned start = batch * batchSize;
        if (start >= changed.size()) std::snprintf(fields + used, sizeof(fields) - used, "-");
        for (unsigned j = start; j < changed.size() && j < start + batchSize; ++j) {
            const unsigned i = changed[j];
            const auto &tile = layout[i];
            used += size_t(std::snprintf(fields + used, sizeof(fields) - used,
                "%s%u:%u:%u:%u:%u:%u:%u:%u:%u", j == start ? "" : ",", i, tile.terrain,
                tile.owner, tile.room, tile.type, tile.flags, tile.dig, tile.reach, tile.reserved));
        }
        emit("MAP_LAYOUT", matchNumber, tick, -1, fields);
    }
    previousLayout.swap(layout);
}
}

void aao::sampleKeepers(dk2::CWorld &world, unsigned humanTag) {
    if (!matchActive || &world != &dk2::CWorld_instance) return;
    const unsigned tick = world.getGameTick();
    const bool first = !sampledKeepers;
    const bool economyDue = !sampledKeepers || tick - lastEconomySample >= economyInterval;
    const bool developmentDue = !sampledKeepers || tick - lastDevelopmentSample >= developmentInterval;
    const bool activityDue = first || tick - lastActivitySample >= activityInterval;
    if (!economyDue && !developmentDue && !activityDue) return;
    const CostTimer timer(sampleCost); // the records it writes are part of it
    sampledKeepers = true;
    if (economyDue) lastEconomySample = tick;
    if (developmentDue) lastDevelopmentSample = tick;
    if (activityDue) {
        lastActivitySample = tick;
        beginActivitySweep();
    }

    SceneTags visited;
    bool complete = true;
    unsigned tag = world.playerList.allocatedList;
    while (tag) {
        const auto *player = sceneObject<dk2::CPlayer>(tag, visited);
        if (!player || player->plist != &world.playerList) break;
        const unsigned id = tag;
        tag = player->nextIdx;
        if (id == dk2::g_goodPlayerId || id == dk2::g_neutralPlayerId) continue;
        const bool computer = player->computerPlayerOn != 0;
        if (!computer && id != humanTag) continue;
        const char *controller = computer ? "computer" : "human";
        if (first) {
            char fields[144];
            std::snprintf(fields, sizeof(fields), "gold=%d mana=%d area=%d creatures=%d baseline=%s",
                player->money, player->mana, player->dungeonArea, player->totalNumberOfOwnedThings[0],
                observationSegment > 1 ? "after_in_place_load" : "first_sample");
            emit("KEEPER_BASELINE", matchNumber, tick, id, fields, false, controller);
        }
        const auto *ai = computer ? player->pComputerPlayer : nullptr;
        if (ai && (ai->cplayer != player || ai->world != &world)) ai = nullptr;
        // STANDARD samples the economy with the other periodic summaries.
        if (developmentDue || (economyDue && fullFor("economy", int(id))))
            sampleKeeperEconomy(*player, ai, tick, controller);
        if (activityDue && !samplePlayerActivity(*player, computer, tick,
                fullFor("roster", int(id)) || fullFor("development", int(id)), emitActivity))
            complete = false;
        if (developmentDue) {
            developmentTick = tick;
            developmentKeeper = id;
            developmentController = controller;
            sampleDevelopment(*player, world, ai, emitDevelopment);
            samplePortalLedger(*player, tick, controller);
        }
    }
    if (activityDue) endActivitySweep(complete && !tag, tick, emitActivity);
    if (activityDue) sampleSpellsAndPrisoners(world, tick);
    if (first || activityDue) {
        const bool partial = !complete || tag;
        if (partial != partialOwnershipSweep)
            emit("DIAGNOSTIC_GAP", matchNumber, tick, -1, partial
                ? "reason=PARTIAL_OWNERSHIP_SWEEP state=began"
                : "reason=PARTIAL_OWNERSHIP_SWEEP state=resolved");
        partialOwnershipSweep = partial;
    }
    if (developmentDue) {
        developmentTick = tick;
        developmentKeeper = -1;
        developmentController = nullptr;
        sampleWorldDevelopment(world, emitDevelopment);
        sampleLayout(world, humanTag, tick);
    }
}

bool aao::humanCommandsEnabled(const dk2::CWorld &world) {
    return matchActive && &world == &dk2::CWorld_instance && dk2::MyResources_instance.packetRecord.state != 2;
}

bool aao::roomDiagnosticsEnabled(const dk2::CWorld &world) {
    return matchActive && sessionLog.isOpen() && &world == &dk2::CWorld_instance &&
        dk2::MyResources_instance.packetRecord.state == 0;
}

void aao::emitNativeAiDiagnostic(const char *event, const dk2::MyComputerPlayer &computer, const char *fields) {
    if (!roomDiagnosticsEnabled(*computer.world)) return;
    emit(event, matchNumber, computer.world->getGameTick(), computer.cplayer->f0_tagId, fields, false, "computer");
}

// Read-only observation of the native army-development and offensive call sites. The decisions are the computer
// player's; these functions record what was decided and what the native routine did. They return nothing and do
// nothing for a keeper that is not traced, so the availability, detail level and filters of the diagnostics cannot
// change behaviour.
namespace {
    std::optional<ReadinessObservation> levelWatch;
    const dk2::MyComputerPlayer *levelWatchKeeper = nullptr;
    unsigned attackWatchPhase = 0, attackWatchTarget = 0;
    int attackWatchCooldown = 0;
}

void aao::watchNativeLevels(const dk2::MyComputerPlayer &computer) {
    levelWatch.reset();
    levelWatchKeeper = nullptr;
    if (!trainingTrace(computer)) return;
    levelWatch.emplace(computer);
    levelWatchKeeper = &computer;
}

void aao::observeNativeReadiness(const dk2::MyComputerPlayer &computer, int result, const char *context, bool admitted) {
    if (result && std::strcmp(context, "training") == 0) instrument::armyReadyForTraining(computer);
    auto *trace = trainingTrace(computer);
    if (!trace || !levelWatch || levelWatchKeeper != &computer) return;
    const auto &observation = *levelWatch;
    observation.observeAdvances(computer, context);
    if (checkDue(*trace, 0, computer.world->getGameTick())) {
        char fields[260];
        std::snprintf(fields, sizeof(fields),
            "nonworkers=%u below_skill=%u required_skill=%u minimum_count_raw=%u roster_complete=%u handler_result=%d "
            "training_admitted=%u", observation.fighters, observation.belowSkill, observation.skill,
            unsigned(computer.iAMinimumCreatures), unsigned(observation.complete), result, unsigned(admitted));
        emitNativeAiDiagnostic("NATIVE_READINESS_CHECK", computer, fields);
    }
}

void aao::watchNativeAttack(const dk2::MyComputerPlayer &computer) {
    watchNativeLevels(computer);
    attackWatchPhase = task_fromFlags(computer.flags);
    attackWatchTarget = computer.attackingPlayerId;
    attackWatchCooldown = computer.cannotAttackCounter;
}

void aao::observeNativeAttack(const dk2::MyComputerPlayer &computer, int result) {
    if (computer.world && computer.cplayer && roomDiagnosticsEnabled(*computer.world) &&
        keeperControlledByAao(computer.cplayer->playerNumber) && !fullFor("strategy", computer.cplayer->f0_tagId) &&
        (attackWatchPhase != unsigned(task_fromFlags(computer.flags)) ||
         attackWatchTarget != unsigned(computer.attackingPlayerId))) {
        // STANDARD writes the change alone, without the roster scan of every turn.
        const ReadinessObservation roster(computer);
        char fields[420];
        std::snprintf(fields, sizeof(fields),
            "reason=ORIGINAL_ATTACK_STATE_CHANGED cooldown=%d previous_phase=%u phase=%u previous_target=%u "
            "attack_target_raw=%u nonworkers=%u below_skill=%u required_skill=%u minimum_count_raw=%u roster_complete=%u "
            "handler_result=%d readiness_source=NATIVE_ABSOLUTE players_attacked=0x%X",
            attackWatchCooldown, attackWatchPhase, unsigned(task_fromFlags(computer.flags)), attackWatchTarget,
            unsigned(computer.attackingPlayerId), roster.fighters, roster.belowSkill, roster.skill,
            unsigned(computer.iAMinimumCreatures), unsigned(roster.complete), result,
            unsigned(computer.playersAttackedFlags));
        emitNativeAiDiagnostic("NATIVE_ATTACK_CHECK", computer, fields);
        return;
    }
    auto *trace = trainingTrace(computer);
    if (!trace || !levelWatch || levelWatchKeeper != &computer) return;
    const auto &observation = *levelWatch;
    observation.observeAdvances(computer, "initial_offense");
    const unsigned afterPhase = task_fromFlags(computer.flags);
    const unsigned afterTarget = computer.attackingPlayerId;
    const bool changed = attackWatchPhase != afterPhase || attackWatchTarget != afterTarget;
    if (changed || checkDue(*trace, 1, computer.world->getGameTick())) {
        const char *reason = changed ? "ORIGINAL_ATTACK_STATE_CHANGED" :
            attackWatchCooldown ? "NATIVE_ATTACK_COOLDOWN" : "ORIGINAL_ATTACK_RESULT";
        char fields[520];
        std::snprintf(fields, sizeof(fields),
            "reason=%s cooldown=%d previous_phase=%u phase=%u previous_target=%u attack_target_raw=%u "
            "nonworkers=%u below_skill=%u required_skill=%u minimum_count_raw=%u roster_complete=%u handler_result=%d "
            "readiness_source=NATIVE_ABSOLUTE players_attacked=0x%X",
            reason, attackWatchCooldown, attackWatchPhase, afterPhase, attackWatchTarget, afterTarget,
            observation.fighters, observation.belowSkill, observation.skill, unsigned(computer.iAMinimumCreatures),
            unsigned(observation.complete), result, unsigned(computer.playersAttackedFlags));
        emitNativeAiDiagnostic("NATIVE_ATTACK_CHECK", computer, fields);
    }
}

// Configuration evidence (KEEPER_PROFILE, BEHAVIOR_CONFIG, BEHAVIOR_APPLIED, AAO_ROOM_AREA). Written while a
// match is active at every detail level and with every category filter, like the other test evidence records.
void aao::emitKeeperConfiguration(const char *event, const dk2::MyComputerPlayer &computer, const char *fields) {
    if (!matchActive || !sessionLog.isOpen() || !computer.world || !computer.cplayer) return;
    emit(event, matchNumber, computer.world->getGameTick(), computer.cplayer->f0_tagId, fields, false, "computer");
}

void aao::emitEconomyCorrection(const dk2::MyComputerPlayer &computer, const char *fields) {
    emitPolicyBranch("ECONOMY_CORRECTION", computer, fields);
}

void aao::emitPolicyBranch(const char *event, const dk2::MyComputerPlayer &computer, const char *fields) {
    if (!matchActive || !sessionLog.isOpen() || !computer.world || !computer.cplayer) return;
    emit(event, matchNumber, computer.world->getGameTick(), computer.cplayer->f0_tagId, fields, false, "computer");
}

void aao::emitObserverEvent(unsigned tick, const char *fields) {
    // Outside an observed skirmish (campaign, My Pet Dungeon) the record carries match=0.
    emit("OBSERVER_MODE", matchActive ? matchNumber : 0, tick, -1, fields);
}

void aao::emitObserverHudEvent(unsigned tick, const char *fields) {
    emit("OBSERVER_HUD", matchActive ? matchNumber : 0, tick, -1, fields);
}

void aao::emitCheatEvent(unsigned player, unsigned tick, const char *fields) {
    // Every cheat record is written (sandbox evidence); outside an observed skirmish it carries match=0.
    emit("CHEAT", matchActive ? matchNumber : 0, tick, player ? int(player) : -1, fields, false, "human");
}

void aao::emitBackgroundEvent(unsigned tick, const char *fields) {
    // Outside an observed skirmish (campaign, My Pet Dungeon) the record carries match=0.
    emit("BACKGROUND_EXECUTION", matchActive ? matchNumber : 0, tick, -1, fields);
}

void aao::emitAiVsAiEvent(unsigned keeper, unsigned tick, const char *fields) {
    // Outside an observed skirmish the record carries match=0; keeper 0 when the local slot was not found.
    emit("AI_VS_AI", matchActive ? matchNumber : 0, tick, keeper ? int(keeper) : -1, fields, false, "computer");
}

void aao::emitRuntimeRecord(const char *event, unsigned tick, const char *fields) {
    // A record of the run itself (development instrumentation); written at once, with the match it belongs to.
    runtimeRecord = true;
    emit(event, matchActive ? matchNumber : 0, tick, -1, fields, true);
    runtimeRecord = false;
}

void aao::emitSkirmishSetupEvent(unsigned keeper, unsigned tick, const char *fields) {
    // The seats and teams of the Skirmish lobby as skirmish_setup.cpp applied them; the local keeper's tag.
    emit("SKIRMISH_SETUP", matchActive ? matchNumber : 0, tick, keeper ? int(keeper) : -1, fields);
}

void aao::emitHumanCommand(unsigned keeper, unsigned tick, const char *fields) {
    emit("HUMAN_COMMAND", matchNumber, tick, keeper, fields, false, "human");
}
void aao::observeOriginalGoldUntag(const dk2::MyComputerPlayer &computer, unsigned task,
                                   unsigned x, unsigned y, int handlerResult) {
    if (!matchActive || computer.world != &dk2::CWorld_instance || !computer.cplayer) return;
    char fields[240];
    std::snprintf(fields, sizeof(fields),
        "command=untag_dig action_kind=41 reason=ORIGINAL_GOLD_UNTAG_TIMER task_id=%u x=%u y=%u handler_result=%d",
        task, x, y, handlerResult);
    emit("ORIGINAL_AI_COMMAND", matchNumber, computer.world->getGameTick(), computer.cplayer->f0_tagId,
        fields, false, "computer");
}
void aao::observeGoldGate(const dk2::MyComputerPlayer &computer, int phase, bool searchAllowed, bool aaoOwnsSearch) {
    auto *trace = getTrace(computer);
    if (!trace || !sessionLog.isOpen() || !fullFor("strategy", computer.cplayer->f0_tagId)) return;
    unsigned tick = computer.world->getGameTick();
    observeBlock(*trace, computer, tick);
    GoldGate gate = GoldGate::AtThreshold;
    const char *reason = "GOLD_AT_THRESHOLD";
    if (searchAllowed) {
        gate = GoldGate::SearchRequested;
        reason = "ORIGINAL_SEARCH";
    } else if (aaoOwnsSearch) {
        gate = GoldGate::SearchGrace;
        reason = "NATIVE_GOLD_SEARCH_GRACE";
    } else if (computer.cplayer->money < unsigned(computer.tendancyMoney)) {
        gate = GoldGate::TaskListActive;
        reason = "GOLD_TASK_LIST_ACTIVE";
    }
    unsigned slot = phase == 0 ? 0 : 1;
    bool logGate = trace->gate[slot] != gate || tick - trace->gateTick[slot] >= economyInterval;
    trace->logSearchReturn = searchAllowed && logGate;
    if (!logGate) return;
    trace->gate[slot] = gate;
    trace->gateTick[slot] = tick;
    writeEconomy("GOLD_GATE", computer, tick, phase, "switch", reason, trace->block.elapsed());
}

void aao::goldSearchReturned(const dk2::MyComputerPlayer &computer) {
    auto *trace = getTrace(computer);
    if (!trace || !trace->logSearchReturn) return;
    trace->logSearchReturn = false;
    unsigned tick = computer.world->getGameTick();
    observeBlock(*trace, computer, tick);
    // Candidate state chosen by the stock search (004FD590): the four ranked deposits with their
    // gold totals, the selected deposit index and the dig-room cursor that phases 5 to 7 follow.
    char candidates[400];
    std::snprintf(candidates, sizeof(candidates),
        "native_deposits=%u:%u:%d;%u:%u:%d;%u:%u:%d;%u:%u:%d current_gold_area=%u dig_room_x=%u dig_room_y=%u "
        "dig_current_x=%u dig_current_y=%u free_tasks=%u",
        unsigned(computer.goldDeposits[0].x), unsigned(computer.goldDeposits[0].y), computer.goldDeposits[0].f4,
        unsigned(computer.goldDeposits[1].x), unsigned(computer.goldDeposits[1].y), computer.goldDeposits[1].f4,
        unsigned(computer.goldDeposits[2].x), unsigned(computer.goldDeposits[2].y), computer.goldDeposits[2].f4,
        unsigned(computer.goldDeposits[3].x), unsigned(computer.goldDeposits[3].y), computer.goldDeposits[3].f4,
        unsigned(computer.currentGoldArea), unsigned(computer.digRoomAtX), unsigned(computer.digRoomAtY),
        unsigned(computer.digRoomAtCurrentX), unsigned(computer.digRoomAtCurrentY),
        unsigned(computer.cplayer->taskStack->numberOfFreeTasks));
    writeEconomy("GOLD_SEARCH_RETURNED", computer, tick, task_fromFlags(computer.flags),
        "task_flags", "ORIGINAL_CALL_COMPLETED", trace->block.elapsed(), candidates);
}

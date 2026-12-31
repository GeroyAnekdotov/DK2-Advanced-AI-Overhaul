// Created and maintained by GeroyAnekdotov.
// Copyright (c) 2026 GeroyAnekdotov.
// Read-only development diagnostics over the engine's live ownership lists.
#include "development_diagnostics.h"
#include "diagnostic_scene_objects.h"
#include "diagnostic_room_names.h"
#include "aao_core.h"
#include "native_ai_model.h"

#include "dk2/MyComputerPlayer.h"
#include "dk2/CWorld.h"
#include "dk2/Obj6F2550.h"
#include "dk2/entities/CCreature.h"
#include "dk2/entities/CPlayer.h"
#include "dk2/entities/CRoom.h"
#include "dk2/entities/CDoor.h"
#include "dk2/entities/CTrap.h"
#include "dk2/entities/creature_state.h"
#include "dk2/entities/data/MyCreatureDataObj.h"
#include "dk2/entities/data/MyTerrainDataObj.h"
#include "dk2/entities/entities_type.h"
#include "dk2/entities/player/MyTaskStack.h"
#include "dk2/room_type.h"
#include "dk2/computer_player_flags.h"
#include "dk2/world/map/MyMapElement.h"
#include "dk2_globals.h"

#include <algorithm>
#include <array>
#include <bitset>
#include <cstdio>
#include <cstring>
#include <iterator>
#include <type_traits>

namespace {
    using aao::sceneSize;
    using aao::sceneObject;
    constexpr size_t typeCount = 256;
    constexpr size_t stateCount = std::extent_v<decltype(dk2::g_stateEntries)>;

    // Original stateEntries_init (0x0047BBE0) registers these handlers in
    // g_stateEntries for the pinned GOG executable.
    constexpr unsigned trainState = 108;  // TrainState_cpp_485310
    constexpr unsigned researchStates[] = {53, 54, 60};
    constexpr unsigned pitStates[] = {142, 143};
    constexpr unsigned goldTaskList = 2;

    struct RoomTotals {
        unsigned count = 0;
        unsigned tiles = 0;
        unsigned functional = 0;
        unsigned used = 0;
        unsigned capacity = 0;
        unsigned creatureUsed = 0;
    };

    struct FieldBuffer {
        char data[4096]{};
        size_t used = 0;
        bool clipped = false;

        template <class... Args>
        void add(const char *format, Args... args) {
            if (clipped) return;
            // Reserve room for a truncation flag and preserve complete tokens.
            constexpr size_t reserve = sizeof(" clipped=1");
            auto space = sizeof(data) - used - reserve;
            if (!space) {
                clipped = true;
                return;
            }
            const auto length = std::snprintf(data + used, space, format, args...);
            if (length < 0 || static_cast<size_t>(length) >= space) {
                data[used] = '\0';
                clipped = true;
                return;
            }
            used += static_cast<size_t>(length);
        }

        const char *finish() {
            if (clipped) std::snprintf(data + used, sizeof(data) - used, " clipped=1");
            return data;
        }
    };

    void sampleGoldTarget(const dk2::CPlayer &player, const dk2::CWorld &world,
        void (*emit)(const char *, const char *)) {
        const auto *tasks = player.taskStack;
        if (!tasks || !tasks->numberInTaskList[goldTaskList]) return;

        // The original getter 0x00507E40 uses the list head as an array index.
        const unsigned head = tasks->taskListHead[goldTaskList];
        if (head >= std::size(tasks->tasks) || !tasks->tasks[head].allocated) return;
        const auto &task = tasks->tasks[head];
        const auto &map = world.cmap;
        if (!map.opened || !map.mapElements || map.width <= 0 || map.width > 256 ||
            map.height <= 0 || map.height > 256 || task.positionX >= unsigned(map.width) ||
            task.positionY >= unsigned(map.height))
            return;

        // Match original CWorld::getMapElem (0x00508FC0) after checking bounds.
        const auto &tile = map.mapElements[task.positionY * map.width + task.positionX];
        const unsigned terrainId = tile.arr6DA4A8_idx;
        FieldBuffer target;
        target.add("visibility=global task_id=%u x=%u y=%u terrain_id=%u tile_owner_id=%u",
            unsigned(task.id), unsigned(task.positionX), unsigned(task.positionY),
            terrainId, unsigned(tile._playerIdFFF & 0xFFF));
        if (terrainId < std::size(dk2::g_MyTerrainDataObj_arr)) {
            if (const auto *terrain = dk2::g_MyTerrainDataObj_arr[terrainId])
                target.add(" terrain_flags=0x%08x terrain_field_185=%d", unsigned(terrain->_flags), terrain->f185);
        }
        emit("GOLD_TARGET", target.finish());
    }

    template <class T>
    T rawField(const void *object, size_t offset) {
        T value{};
        std::memcpy(&value, static_cast<const char *>(object) + offset, sizeof(value));
        return value;
    }

    // Good and Evil creatures of one keeper: the grievances their company can bring and the rooms both use. Empty while
    // the keeper has one alignment only and nobody holds such a grievance. The anger record is six dwords from creature
    // +0x26E and the mood +0x28A; bucket 5 grows in a Guard Room, Library, Training Room or Workshop used by both
    // alignments (004E8C60), but also in the Casino and by the hand, and buckets 0 and 3 have other causes: the record
    // states which grievance is the greatest, not why. Alignment is the type's definition +0x686: 0x80 Evil, 0x100 Good.
    struct AlignmentText {
        char data[1024]{};
    };
    AlignmentText alignmentFields(const dk2::CPlayer &player) {
        constexpr unsigned evilFlag = 0x80, goodFlag = 0x100, buckets = 6;
        AlignmentText text;
        unsigned good = 0, evil = 0, unhappy[buckets]{}, angry[buckets]{};
        std::bitset<sceneSize> visited;
        unsigned tag = player.ownedCreature_first;
        while (tag) {
            const auto *creature = sceneObject<dk2::CCreature>(tag, visited);
            if (!creature || creature->f24_playerId != player.f0_tagId) break;
            tag = creature->fC_playerNodeY;
            if (creature->f3C_health <= 0 || !creature->creatureData) continue;
            const auto flags = rawField<uint32_t>(creature->creatureData, 0x686);
            if (flags & 1) continue; // a worker
            good += (flags & goodFlag) != 0;
            evil += (flags & evilFlag) != 0;
            const auto mood = rawField<uint32_t>(creature, 0x28A);
            if (!mood) continue;
            unsigned greatest = 0;
            for (unsigned i = 1; i < buckets; ++i)
                if (rawField<int32_t>(creature, 0x26E + 4 * i) > rawField<int32_t>(creature, 0x26E + 4 * greatest)) greatest = i;
            ++(mood >= 2 ? angry : unhappy)[greatest];
        }
        const bool complete = tag == 0;
        const bool grievance = unhappy[0] || unhappy[3] || unhappy[5] || angry[0] || angry[3] || angry[5];
        if (!(good && evil) && !grievance) return text;
        size_t used = 0;
        const auto add = [&](const char *format, auto... values) {
            if (used + 1 >= sizeof(text.data)) return;
            const int written = std::snprintf(text.data + used, sizeof(text.data) - used, format, values...);
            if (written > 0) used = std::min(sizeof(text.data) - 1, used + size_t(written));
        };
        add("visibility=owner creature_list_complete=%u good=%u evil=%u", unsigned(complete), good, evil);
        for (const unsigned bucket : {0u, 3u, 5u})
            add(" unhappy_grievance_%u=%u angry_grievance_%u=%u", bucket, unhappy[bucket], bucket, angry[bucket]);
        add("%s", " mixed_rooms=");
        // The room types of the engine's mixed-room step; the users are the list from room +0xA through creature +0x238.
        unsigned mixed = 0;
        visited.reset();
        tag = player.roomList;
        while (tag) {
            const auto *room = sceneObject<dk2::CRoom>(tag, visited);
            if (!room || room->playerId != player.f0_tagId) break;
            tag = room->playerRoomListNodeY;
            if ((room->destroyed & 1) || room->beingDeleted) continue;
            if (room->typeId != CRoom_typeId_Library && room->typeId != CRoom_typeId_unk_7 /* the Training Room */ &&
                room->typeId != CRoom_typeId_GuardPost && room->typeId != CRoom_typeId_Workshop) continue;
            unsigned goodUsers = 0, evilUsers = 0;
            std::bitset<sceneSize> users;
            for (unsigned user = rawField<uint16_t>(room, 0xA); user;) {
                const auto *creature = sceneObject<dk2::CCreature>(user, users);
                if (!creature || !creature->creatureData) break;
                user = rawField<uint16_t>(creature, 0x238);
                const auto flags = rawField<uint32_t>(creature->creatureData, 0x686);
                goodUsers += (flags & goodFlag) != 0;
                evilUsers += (flags & evilFlag) != 0;
            }
            if (!goodUsers || !evilUsers) continue;
            add("%s%u:%u:%u:%u:%u:%u", mixed ? "," : "", unsigned(room->typeId), unsigned(room->f0_tagId),
                unsigned(room->centrePos.x), unsigned(room->centrePos.y), goodUsers, evilUsers);
            ++mixed;
        }
        add("%s mixed_room_count=%u", mixed ? "" : "-", mixed);
        return text;
    }
}

void aao::sampleDevelopment(const dk2::CPlayer &player, const dk2::CWorld &world,
    const dk2::MyComputerPlayer *computer,
    void (*emit)(const char *, const char *)) {
    const auto &statistics = player.statictics;

    std::array<RoomTotals, typeCount> rooms{};
    aao::RoomCapacityMetrics libraryMetrics;
    FieldBuffer treasuries;
    treasuries.add("visibility=owner stores=");
    bool hasTreasuries = false;
    std::bitset<sceneSize> visited;
    unsigned tag = player.roomList;
    while (tag) {
        const auto *room = sceneObject<dk2::CRoom>(tag, visited);
        if (!room || room->playerId != player.f0_tagId) break;
        tag = room->playerRoomListNodeY;
        if ((room->destroyed & 1) || room->beingDeleted) continue;

        auto &totals = rooms[room->typeId];
        ++totals.count;
        totals.tiles += room->size;
        totals.functional += room->functional != 0;
        totals.used += room->usedCapacity;
        totals.capacity += room->totalCapacity;
        totals.creatureUsed += room->usedCreatureCapacity;
        if (room->typeId == CRoom_typeId_Library) {
            const auto metric = readRoomCapacity(world, *room);
            libraryMetrics.capacity += metric.capacity;
            libraryMetrics.used += metric.used;
            libraryMetrics.auxiliary += metric.auxiliary;
            libraryMetrics.competing += metric.competing;
        }
        if (room->typeId == CRoom_typeId_Treasury) {
            uint32_t stored = 0;
            std::memcpy(&stored, room->field_49_union_start, sizeof(stored));
            const uint64_t limit = uint64_t(std::max(0, dk2::Obj6F2550_instance.f54)) * room->size;
            treasuries.add("%s%u:%u:%u:%u:%llu", hasTreasuries ? "," : "", unsigned(room->f0_tagId),
                unsigned(room->centrePos.x), unsigned(room->centrePos.y), stored,
                static_cast<unsigned long long>(limit));
            hasTreasuries = true;
        }
    }
    const bool roomsComplete = tag == 0;
    if (hasTreasuries) {
        treasuries.add(" rooms_complete=%u", unsigned(roomsComplete));
        emit("TREASURY_STORAGE", treasuries.finish());
    }

    std::array<int, typeCount> roomStatus{};
    FieldBuffer dungeon;
    dungeon.add("visibility=owner room_list_complete=%u "
        "gold=%d gold_mined_total=%d money_spent_total=%d mana=%d mana_cap=%d mana_base_rate=%d "
        "mana_extra_rate=%d mana_imp_upkeep=%u mana_trap_upkeep=%u room_types=",
        unsigned(roomsComplete),
        player.money, statistics.goldMined, statistics.moneySpent, player.mana, player.maxMana, player.basicManaPerSecond,
        player.manaPerSecondExtra, player.maintainImpManaPerSecond, player.maintainTrapManaPerSecond);
    bool first = true;
    for (unsigned id = 0; id < rooms.size(); ++id) {
        const auto &totals = rooms[id];
        if (!totals.count) continue;
        dungeon.add("%s%u:%s:%u:%u:%u:%u:%u:%u", first ? "" : ",", id,
            aao::diagnosticRoomName(id), totals.count, totals.tiles, totals.functional,
            totals.used, totals.capacity, totals.creatureUsed);
        first = false;
    }
    if (first) dungeon.add("-");
    dungeon.add(" available_unbuilt_rooms=");
    first = true;
    const int roomTypes = world.roomDataObjArr_count;
    const bool roomStatusesKnown = roomTypes > 0 && roomTypes < int(roomStatus.size()) &&
        world.roomDataObjArr && player.roomInfos_count >= 0 &&
        player.roomInfos_count < int(roomStatus.size()) &&
        (player.roomInfos_count == 0 || player.roomInfos);
    if (roomStatusesKnown) {
        // 0x004BAB20 only reads room info. The original AI checks for status 3
        // before looking for a built room (0x004F93FE).
        for (int id = 1; id <= roomTypes; ++id) {
            roomStatus[id] = const_cast<dk2::CPlayer &>(player).fun_4BAB20(static_cast<uint8_t>(id));
            if (roomStatus[id] != 3 || rooms[id].count || !roomsComplete) continue;
            dungeon.add("%s%d:%s", first ? "" : ",", id, aao::diagnosticRoomName(id));
            first = false;
        }
    }
    if (first) dungeon.add("%s", roomStatusesKnown && roomsComplete ? "-" : "unknown");
    const auto writeRoomStatus = [&](const char *name, int id) {
        if (roomStatusesKnown && id <= roomTypes) dungeon.add(" %s=%d", name, roomStatus[id]);
        else dungeon.add(" %s=unknown", name);
    };
    writeRoomStatus("library_status", CRoom_typeId_Library);
    writeRoomStatus("combat_pit_status", CRoom_typeId_CombatPit);
    writeRoomStatus("temple_status", CRoom_typeId_Temple);
    // The keeper's traps and doors (the trap and door suspension: the outcome of profile.trap_and_door_usage). The
    // player's own lists (+0x0C traps, +0x0E doors), walked through the thing's player node as the creature list is; a
    // list that leaves the player or loops is reported as incomplete.
    const auto writeDevices = [&](const char *name, unsigned first, auto type) {
        using Device = typename decltype(type)::type;
        aao::SceneTags seen;
        unsigned count = 0;
        for (unsigned next = first; next;) {
            const auto *thing = sceneObject<Device>(next, seen);
            if (!thing || thing->f24_playerId != player.f0_tagId) {
                dungeon.add(" %s=%u+ %s_list_complete=0", name, count, name);
                return;
            }
            next = thing->fC_playerNodeY;
            ++count;
        }
        dungeon.add(" %s=%u %s_list_complete=1", name, count, name);
    };
    writeDevices("traps", unsigned(uint16_t(player.ownedTrap_first)), std::type_identity<dk2::CTrap>{});
    writeDevices("doors", unsigned(uint16_t(player.ownedDoor_first)), std::type_identity<dk2::CDoor>{});
    if (computer) dungeon.add(" building_room=%u next_room=%u next_room_set=%u",
        unsigned(computer->currentRoomToBuild), unsigned(computer->nextRoomToBuild),
        unsigned(bool(computer->flags & MCPF_NextRoomToBuildSet)));
    emit("DUNGEON", dungeon.finish());

    std::array<uint16_t, sceneSize> typeLevels{};
    std::array<unsigned, stateCount> states{};
    size_t creatureCount = 0;
    unsigned unknownStateCount = 0;
    unsigned livingNonWorkerCount = 0;
    unsigned nonWorkerLevelSum = 0;
    unsigned nonWorkerMaxLevel = 0;
    unsigned nonWorkerBaseThreat = 0;
    unsigned captives = 0, unconscious = 0; // of the living: neither fights for the keeper now
    unsigned availableFighters = 0, availableLevels = 0;
    uint64_t availableStrength = 0; // the threat at the level by the share of health, as the army's rules weigh it
    unsigned warlocks = 0;
    unsigned pitAssigned = 0;
    unsigned pitKills = 0;
    unsigned attackingCreatures = 0;
    visited.reset();
    tag = player.ownedCreature_first;
    while (tag) {
        const auto *creature = sceneObject<dk2::CCreature>(tag, visited);
        if (!creature || creature->f24_playerId != player.f0_tagId) break;
        tag = creature->fC_playerNodeY;
        const unsigned state = creature->cstate.currentStateId;
        if (state < states.size()) ++states[state];
        else ++unknownStateCount;
        typeLevels[creatureCount++] = uint16_t((creature->typeId << 8) | creature->level);
        if (creature->typeId == CCreature_typeId_Warlock || creature->typeId == CCreature_typeId_Warlock_2)
            ++warlocks;
        pitAssigned += bool(creature->stateFlags & StateFlags1_CombatPitFighter);
        pitKills += creature->killsInCombatPit;
        attackingCreatures += creature->attackingId != 0;
        // IsWorker is bit zero, as used by the original Flame response code.
        if (creature->f3C_health > 0 && creature->creatureData && !(creature->creatureData->flags & 1)) {
            ++livingNonWorkerCount;
            nonWorkerLevelSum += creature->level;
            nonWorkerMaxLevel = std::max(nonWorkerMaxLevel, unsigned(creature->level));
            nonWorkerBaseThreat += creature->creatureData->_threatLevel;
            namespace model = aao::model;
            if (model::heldByCaptor(*creature)) ++captives;
            else if (model::stateFlags(*creature) & model::flagNeverPicked) ++unconscious;
            else {
                ++availableFighters;
                availableLevels += creature->level;
                if (dk2::g_pObj6F2550) { // the level tables
                    const int64_t threat = model::threatAtLevel(*model::definition(*creature), uint8_t(creature->level));
                    const int64_t full = model::fullHealth(*creature), health = std::min<int64_t>(creature->f3C_health, full);
                    if (threat > 0 && full > 0) availableStrength += uint64_t(threat * health / full);
                }
            }
        }
    }
    std::sort(typeLevels.begin(), typeLevels.begin() + creatureCount);

    unsigned pitActive = 0;
    for (unsigned state : pitStates) pitActive += states[state];
    const unsigned averageLevel = livingNonWorkerCount ? 100 * nonWorkerLevelSum / livingNonWorkerCount : 0;
    FieldBuffer army;
    army.add("visibility=owner creature_list_complete=%u owned_count=%zu engine_owned_count=%d living_nonworkers=%u "
        "nonworker_level_sum=%u nonworker_level_avg_x100=%u nonworker_level_max=%u "
        "nonworker_base_threat_sum=%u captives=%u unconscious=%u available_fighters=%u available_level_sum=%u "
        "available_strength=%llu training_state_count=%u "
        "combat_pit_state_count=%u combat_pit_fighter_flag_count=%u creatures_with_attack_id=%u "
        "unknown_state_count=%u training_stat=%d training_level_cap=%u combat_pit_kills_sum=%u type_levels=",
        unsigned(tag == 0), creatureCount, player.totalNumberOfOwnedThings[0], livingNonWorkerCount,
        nonWorkerLevelSum, averageLevel, nonWorkerMaxLevel, nonWorkerBaseThreat, captives, unconscious, availableFighters,
        availableLevels, static_cast<unsigned long long>(availableStrength), states[trainState], pitActive, pitAssigned,
        attackingCreatures, unknownStateCount, statistics.creatureTraining,
        unsigned(static_cast<uint8_t>(dk2::Obj6F2550_instance.f3AC)), pitKills);
    if (!creatureCount) army.add("-");
    for (size_t i = 0; i < creatureCount;) {
        const auto entry = typeLevels[i];
        size_t end = i + 1;
        while (end < creatureCount && typeLevels[end] == entry) ++end;
        const unsigned id = entry >> 8;
        army.add("%s%u:%s:%u:%zu", i ? "," : "", id, CCreature_typeId_toString(id), entry & 0xFFu, end - i);
        i = end;
    }
    army.add(" states=");
    first = true;
    for (unsigned state = 0; state < states.size(); ++state) {
        if (!states[state]) continue;
        army.add("%s%u:%u", first ? "" : ",", state, states[state]);
        first = false;
    }
    if (first) army.add("-");
    emit("ARMY", army.finish());

    if (const auto text = alignmentFields(player); text.data[0]) emit("ALIGNMENT", text.data);

    unsigned researchActive = 0;
    for (unsigned state : researchStates) researchActive += states[state];
    FieldBuffer research;
    const auto &library = rooms[CRoom_typeId_Library];
    research.add("visibility=owner room_list_complete=%u library_count=%u library_tiles=%u library_used=%u "
        "library_capacity=%u warlocks=%u researchers=%d research_state_count=%u "
        "research_point=%d research_completed=%d research_progression_object=%u "
        "things_researched_total=%d",
        unsigned(roomsComplete), library.count, library.tiles, library.used, library.capacity,
        warlocks, player.numberOfResearchingCreatures, researchActive, player.researchPoint,
        player.researchCompleted, unsigned(player.researchProgressionObject), statistics.numberOfThingsResearched);
    // The storage fields precede spell_statuses, so the status list is a field of its own and never appended to
    // research_furniture (research_furniture=01:3,2:3,...).
    research.add(" spell_storage_slots=%u spell_storage_used=%u spell_storage_free=%u "
        "spell_storage_competing=%u research_furniture=%u spell_statuses=",
        libraryMetrics.capacity, libraryMetrics.used, libraryMetrics.capacity - libraryMetrics.used,
        libraryMetrics.competing, libraryMetrics.auxiliary);
    const int spellTypes = world.keeperSpellDataObjArr_count;
    int researchableSpells = -1;
    if (spellTypes > 0 && spellTypes < int(typeCount) && world.keeperSpellDataObjArr &&
        player.keeperSpellInfos_count >= 0 && player.keeperSpellInfos_count < int(typeCount) &&
        (player.keeperSpellInfos_count == 0 || player.keeperSpellInfos)) {
        // The 0x004BAFA0 accessor reads status without advancing research or RNG.
        researchableSpells = 0;
        for (int id = 1; id <= spellTypes; ++id) {
            const int status = const_cast<dk2::CPlayer &>(player).fun_4BAFA0(static_cast<uint8_t>(id));
            researchableSpells += status == 2;
            research.add("%s%d:%d", id == 1 ? "" : ",", id, status);
        }
    } else {
        research.add("unknown");
    }
    research.add(" researchable_spell_count=%d", researchableSpells);
    emit("RESEARCH", research.finish());

    if (!computer) return;
    FieldBuffer military;
    military.add("visibility=owner target_player_id=%u players_attacked_flags=%u first_attack_flag=%u "
        "fight_going_on=%u have_been_attacked=%u call_to_arms=%u "
        "cannot_attack_counter=%d call_to_arms_counter=%d response_events=%d killer_player_id=%u "
        "enemy_creatures_killed_stat=%d own_creatures_killed_stat=%d",
        unsigned(computer->attackingPlayerId), unsigned(computer->playersAttackedFlags),
        unsigned(computer->firstAttackFlag), unsigned(bool(computer->flags & MCPF_FightGoingOn)),
        unsigned(bool(computer->flags & MCPF_HaveBeenAttacked)), unsigned(bool(computer->flags & MCPF_CallToArmsInUse)),
        computer->cannotAttackCounter, computer->callToArmsCounter, numberOfEventTasks_fromFlags(computer->flags),
        unsigned(player.killedByPlayerId), statistics.enemyCreaturesKilled, statistics.wnCreaturesKilled);
    emit("MILITARY", military.finish());
    sampleGoldTarget(player, world, emit);
}

void aao::sampleWorldDevelopment(const dk2::CWorld &world, void (*emit)(const char *, const char *)) {
    FieldBuffer fields;
    fields.add("visibility=global map_width=%d map_height=%d hero_player_id=%u neutral_player_id=%u factions=",
        world.cmap.width, world.cmap.height, unsigned(dk2::g_goodPlayerId), unsigned(dk2::g_neutralPlayerId));

    // The original player-list iteration is also used in CWorld::spawnHeroParty.
    // Keep scene tags and player numbers separate. Neither is a team identity.
    std::bitset<sceneSize> visited;
    unsigned tag = world.playerList.allocatedList;
    bool first = true;
    const dk2::CPlayer *heroes = nullptr;
    while (tag) {
        const auto *player = sceneObject<dk2::CPlayer>(tag, visited);
        if (!player || player->plist != &world.playerList) break;
        const char *kind = "keeper";
        if (tag == dk2::g_goodPlayerId) {
            kind = "heroes";
            heroes = player;
        }
        else if (tag == dk2::g_neutralPlayerId) kind = "neutral";
        fields.add("%s%u:%u:%s:%u:%d:%d:%d:%d:%d", first ? "" : ",", tag,
            unsigned(player->playerNumber), kind, unsigned(player->computerPlayerOn),
            player->status, player->dungeonArea, player->totalNumberOfOwnedThings[0],
            player->money, player->mana);
        first = false;
        tag = player->nextIdx;
    }
    if (first) fields.add("-");
    fields.add(" player_list_complete=%u", unsigned(tag == 0));
    emit("WORLD_FACTIONS", fields.finish());
    if (!heroes) return;

    visited.reset();
    tag = heroes->ownedCreature_first;
    std::array<unsigned, typeCount> levels{};
    unsigned living = 0;
    unsigned levelSum = 0;
    unsigned maxLevel = 0;
    while (tag) {
        const auto *creature = sceneObject<dk2::CCreature>(tag, visited);
        if (!creature || creature->f24_playerId != heroes->f0_tagId) break;
        tag = creature->fC_playerNodeY;
        if (creature->f3C_health <= 0) continue;
        const unsigned level = static_cast<uint8_t>(creature->level);
        ++living;
        ++levels[level];
        levelSum += level;
        maxLevel = std::max(maxLevel, level);
    }
    FieldBuffer heroForces;
    heroForces.add("visibility=global owner=%u list_complete=%u living=%u level_sum=%u "
                   "level_max=%u levels=", unsigned(heroes->f0_tagId), unsigned(tag == 0),
                   living, levelSum, maxLevel);
    first = true;
    for (unsigned level = 0; level < levels.size(); ++level) {
        if (!levels[level]) continue;
        heroForces.add("%s%u:%u", first ? "" : ",", level, levels[level]);
        first = false;
    }
    if (first) heroForces.add("-");
    emit("HERO_FORCES", heroForces.finish());
}

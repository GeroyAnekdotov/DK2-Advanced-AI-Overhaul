// Created and maintained by GeroyAnekdotov.
// Copyright (c) 2026 GeroyAnekdotov.
// Compare bounded ownership lists. Report observations separately from engine commands.
#include "player_activity.h"
#include "aao_core.h"
#include "creature_observation_id.h"
#include "diagnostic_scene_objects.h"
#include "diagnostic_room_names.h"

#include <array>
#include <cstdio>
#include <dk2/Obj6F2550.h>
#include <dk2/entities/CCreature.h>
#include <dk2/entities/CObject.h>
#include <dk2/entities/CPlayer.h>
#include <dk2/entities/CRoom.h>
#include <dk2/entities/creature_state.h>
#include <dk2/entities/entities_type.h>
#include <dk2/room_type.h>

namespace {
    struct CreatureSample {
        unsigned owner = 0;
        unsigned type = 0;
        unsigned level = 0;
        unsigned room = 0;
        unsigned job = 0;
        unsigned state = 0;
        bool computer = false;
        bool dying = false;
        bool leaving = false;
        aao::CreatureObservationId identity{};
        unsigned lastCheckpoint = 0;
        int experience = 0;
        int health = 0;
    };

    struct RoomSample {
        unsigned owner = 0;
        unsigned type = 0;
        unsigned tiles = 0;
        bool functional = false;
        bool computer = false;
        unsigned lastCheckpoint = 0;
    };

    struct ActivitySample {
        bool sampled = false;
        bool inBattle = false;
        unsigned callToArms = 0;
        unsigned callToArmsX = 0;
        unsigned callToArmsY = 0;
        int bannerState = -1; // the state of the banner of the standing call (-1: none)
    };

    std::array<CreatureSample, aao::sceneSize> creatures;
    std::array<RoomSample, aao::sceneSize> rooms;
    std::array<ActivitySample, aao::sceneSize> activity;
    aao::SceneTags seenCreatures;
    aao::SceneTags seenRooms;
    unsigned nextGeneration = 0;
    constexpr unsigned creatureCheckpointInterval = 480;
    constexpr unsigned trainingCheckpointInterval = 120;

    enum Job { Other, Training, Research, Manufacturing, CombatPit };

    Job observeJob(const dk2::CCreature &creature) {
        // State IDs in the pinned EXE. The pit flag also covers pending fighters.
        if (creature.stateFlags & StateFlags1_CombatPitFighter) return CombatPit;
        switch (creature.cstate.currentStateId) {
            case 108: return Training;
            case 53: case 54: case 60: return Research;
            case 63: case 64: case 68: return Manufacturing;
            case 142: case 143: return CombatPit;
            default: return Other;
        }
    }

    const char *jobName(unsigned job) {
        constexpr const char *names[] = {"other", "training", "research", "manufacturing", "combat_pit"};
        return names[job];
    }

    void writeCreature(aao::ActivityEmitter emit, const char *event, unsigned tick, unsigned tag,
                       const dk2::CCreature &creature, const CreatureSample &current,
                       const CreatureSample &previous, const char *change) {
        char fields[640];
        std::snprintf(fields, sizeof(fields),
            "source=observation change=%s object_id=%u creature_uid=%u identity_basis=observed_generation "
            "creature_type=%u creature_name=%s level=%u "
            "previous_level=%u previous_owner=%u x_fixed=%d y_fixed=%d target_id=%u "
            "job=%s previous_job=%s state=%u room_id=%u portal_id_raw=%u "
            "experience=%d previous_experience=%d health=%d previous_health=%d pit_kills=%u dying=%u leaving=%u",
            change, tag, current.identity.generation, current.type, CCreature_typeId_toString(current.type), current.level,
            previous.level, previous.owner, creature.f16_pos.x, creature.f16_pos.y,
            unsigned(creature.attackingId), jobName(current.job), jobName(previous.job), current.state,
            current.room, unsigned(creature.portalGeneratedFromId), current.experience, previous.experience,
            current.health, previous.health,
            unsigned(creature.killsInCombatPit), unsigned(current.dying), unsigned(current.leaving));
        emit(event, current.owner, current.computer, tick, fields);
    }

    void writeCreatureBoundary(aao::ActivityEmitter emit, unsigned tick, unsigned tag,
                               const CreatureSample &previous, const char *change, int observedOwner = -1) {
        char fields[320];
        std::snprintf(fields, sizeof(fields),
            "source=observation change=%s object_id=%u creature_uid=%u identity_basis=observed_generation "
            "creature_type=%u level=%u experience=%d health=%d last_dying=%u last_leaving=%u observed_owner=%d",
            change, tag, previous.identity.generation, previous.type, previous.level, previous.experience, previous.health,
            unsigned(previous.dying), unsigned(previous.leaving), observedOwner);
        emit("CREATURE_STATE", previous.owner, previous.computer, tick, fields);
    }

    void writeRoom(aao::ActivityEmitter emit, unsigned tick, unsigned tag,
                   const RoomSample &current, const RoomSample &previous,
                   const dk2::CRoom *room, const char *change) {
        char fields[384];
        std::snprintf(fields, sizeof(fields),
            "source=observation change=%s object_id=%u room_type=%u room_name=%s tiles=%u "
            "previous_tiles=%u functional=%u was_functional=%u previous_owner=%u x=%d y=%d",
            change, tag, current.type, aao::diagnosticRoomName(current.type), current.tiles,
            previous.tiles, unsigned(current.functional), unsigned(previous.functional), previous.owner,
            room ? int(room->centrePos.x) : -1, room ? int(room->centrePos.y) : -1);
        emit("ROOM_STATE", current.owner, current.computer, tick, fields);
    }

    void sampleCreature(aao::ActivityEmitter emit, unsigned tick, const dk2::CCreature &creature,
                        CreatureSample current, bool baseline, bool full) {
        const unsigned tag = creature.f0_tagId;
        auto &previous = creatures[tag];
        current.identity = aao::CreatureObservationId::observe(previous.identity, nextGeneration,
            current.type, creature.createdAtMapX, creature.createdAtMapY);
        const bool same = current.identity.generation == previous.identity.generation;
        if (!same) {
            if (previous.owner) writeCreatureBoundary(emit, tick, tag, previous, "identity_replaced");
            current.lastCheckpoint = tick;
            if (baseline && full) writeCreature(emit, "CREATURE_OBSERVED", tick, tag, creature, current, {}, "baseline");
            if (!baseline) writeCreature(emit, "CREATURE_STATE", tick, tag, creature, current, {}, "joined_roster");
        } else {
            current.lastCheckpoint = previous.lastCheckpoint;
            if (previous.owner != current.owner)
                writeCreature(emit, "CREATURE_STATE", tick, tag, creature, current, previous, "owner_changed");
            if (previous.level != current.level)
                writeCreature(emit, "CREATURE_STATE", tick, tag, creature, current, previous, "level_changed");
            if (previous.job != current.job)
                writeCreature(emit, "CREATURE_STATE", tick, tag, creature, current, previous, "job_changed");
            else if (current.job != Other && previous.room != current.room)
                writeCreature(emit, "CREATURE_STATE", tick, tag, creature, current, previous, "work_room_changed");
            if (!previous.dying && current.dying)
                writeCreature(emit, "CREATURE_STATE", tick, tag, creature, current, previous, "dying");
            if (!previous.leaving && current.leaving)
                writeCreature(emit, "CREATURE_STATE", tick, tag, creature, current, previous, "leaving");
            const auto interval = current.job == Training || current.job == CombatPit
                ? trainingCheckpointInterval : creatureCheckpointInterval;
            if (full && tick - current.lastCheckpoint >= interval) {
                writeCreature(emit, "CREATURE_OBSERVED", tick, tag, creature, current, previous, "checkpoint");
                current.lastCheckpoint = tick;
            }
        }
        previous = current;
        seenCreatures.set(tag);
    }
}

void aao::resetPlayerActivity() {
    creatures.fill({});
    rooms.fill({});
    activity.fill({});
    nextGeneration = 0;
}

void aao::beginActivitySweep() {
    seenCreatures.reset();
    seenRooms.reset();
}

bool aao::samplePlayerActivity(const dk2::CPlayer &player, bool computer, unsigned tick,
                               bool full, ActivityEmitter emit) {
    const unsigned owner = player.f0_tagId;
    if (owner >= activity.size()) return false;
    auto &previousActivity = activity[owner];
    const bool baseline = !previousActivity.sampled;

    SceneTags visited;
    unsigned tag = player.ownedCreature_first;
    unsigned fighting = 0;
    std::array<uint16_t, sceneSize> traineesByRoom{};
    while (tag) {
        const auto *creature = sceneObject<dk2::CCreature>(tag, visited);
        if (!creature || creature->f24_playerId != owner) break;
        const Job job = observeJob(*creature);
        fighting += creature->isInBattleFlag != 0 && job != CombatPit;
        if (full && creature->roomId < traineesByRoom.size() && creature->f3C_health > 0 &&
            (job == Training || job == CombatPit)) ++traineesByRoom[creature->roomId];
        CreatureSample current{owner, creature->typeId, creature->level,
            creature->roomId, unsigned(job), creature->cstate.currentStateId, computer,
            bool(creature->stateFlags & StateFlags1_CreatureDying),
            bool(creature->stateFlags & StateFlags1_Leaving)};
        current.experience = creature->experiencePoints;
        current.health = creature->f3C_health;
        sampleCreature(emit, tick, *creature, current, baseline, full);
        tag = creature->fC_playerNodeY;
    }
    const bool completeCreatures = !tag;
    if (completeCreatures && (previousActivity.inBattle != (fighting != 0))) {
        char fields[112];
        std::snprintf(fields, sizeof(fields),
            "source=observation state=%s fighting_creatures=%u",
            fighting ? (baseline ? "initial" : "began") : "ended", fighting);
        emit("BATTLE_ACTIVITY", owner, computer, tick, fields);
        previousActivity.inBattle = fighting != 0;
    }
    // A call stands while bit 0x4 of CPlayer +0x76 is set; the tag +0x138 is never cleared by the engine and names the
    // last banner. The banner is the player's object of type 10 the tag names; its state (+0x13A: 15 once slapped, 19
    // and 20 while it goes) and slap byte (+0x14F) are reported with the state.
    const bool stands = (player.playerFlags & 0x4u) != 0;
    const unsigned callToArms = stands ? unsigned(player.callToArmsTag) : 0u;
    const unsigned ctaX = player.callToArmsPositionX;
    const unsigned ctaY = player.callToArmsPositionY;
    int bannerState = -1, bannerSlapped = 0;
    unsigned bannerOwner = 0;
    if (const auto *banner = aao::sceneObject<dk2::CObject>(callToArms); banner && banner->fE_type == 2 &&
        banner->typeId == 10) {
        bannerState = int(banner->stateId);
        bannerSlapped = reinterpret_cast<const uint8_t *>(banner)[0x14F];
        bannerOwner = banner->f24_playerId;
    }
    const bool relocated = callToArms && previousActivity.callToArms == callToArms &&
        (previousActivity.callToArmsX != ctaX || previousActivity.callToArmsY != ctaY);
    const bool bannerChanged = callToArms && previousActivity.callToArms == callToArms &&
        previousActivity.bannerState != bannerState;
    if (previousActivity.callToArms != callToArms || relocated || bannerChanged) {
        char fields[260];
        std::snprintf(fields, sizeof(fields),
            "source=observation state=%s object_id=%u previous_id=%u x=%u y=%u stands=%u tag=%u banner_state=%d "
            "banner_slapped=%d banner_owner=%u",
            relocated ? "position_changed" : bannerChanged ? "banner_changed" : (callToArms ? "active" : "inactive"),
            callToArms, previousActivity.callToArms, ctaX, ctaY, unsigned(stands), unsigned(player.callToArmsTag),
            bannerState, bannerSlapped, bannerOwner);
        emit("CALL_TO_ARMS_STATE", owner, computer, tick, fields);
        previousActivity.callToArms = callToArms;
        previousActivity.callToArmsX = ctaX;
        previousActivity.callToArmsY = ctaY;
    }
    previousActivity.bannerState = bannerState;

    visited.reset();
    tag = player.roomList;
    while (tag) {
        const auto *room = sceneObject<dk2::CRoom>(tag, visited);
        if (!room || room->playerId != owner) break;
        const unsigned id = tag;
        tag = room->playerRoomListNodeY;
        if ((room->destroyed & 1) || room->beingDeleted) continue;
        RoomSample current{owner, room->typeId, room->size, room->functional != 0, computer};
        auto &previous = rooms[id];
        if (baseline && full && !previous.owner) {
            writeRoom(emit, tick, id, current, previous, room, "baseline");
        } else if (!baseline) {
            if (!previous.owner || previous.type != current.type || previous.owner != owner)
                writeRoom(emit, tick, id, current, previous, room, "first_owned_observation");
            else if (current.tiles != previous.tiles || current.functional != previous.functional)
                writeRoom(emit, tick, id, current, previous, room, "size_or_function_changed");
        }
        current.lastCheckpoint = previous.lastCheckpoint;
        if (full && (current.type == CRoom_typeId_unk_7 || current.type == CRoom_typeId_CombatPit) &&
            (!previous.owner || previous.owner != owner || previous.type != current.type ||
             tick - previous.lastCheckpoint >= trainingCheckpointInterval)) {
            char fields[430];
            const bool pit = current.type == CRoom_typeId_CombatPit;
            const unsigned fightArea = pit ? readRoomCapacity(dk2::CWorld_instance, *room).capacity : 0;
            std::snprintf(fields, sizeof(fields),
                "source=observation object_id=%u room_type=%u room_name=%s tiles=%u functional=%u "
                "capacity=%u fighter_capacity_raw=%u used_capacity=%u used_creature_capacity=%u "
                "observed_trainees=%u creature_scan_complete=%u training_level_cap=%u x=%d y=%d "
                "pit_fighter_floor_tiles=%u pit_spectator_capacity=unknown",
                id, current.type, diagnosticRoomName(current.type), current.tiles, unsigned(current.functional),
                unsigned(room->totalCapacity), unsigned(room->totalFighterCapacity), unsigned(room->usedCapacity),
                unsigned(room->usedCreatureCapacity), unsigned(traineesByRoom[id]), unsigned(completeCreatures),
                unsigned(static_cast<uint8_t>(dk2::Obj6F2550_instance.f3AC)), int(room->centrePos.x), int(room->centrePos.y), fightArea);
            emit("TRAINING_ROOM_SAMPLE", owner, computer, tick, fields);
            current.lastCheckpoint = tick;
        }
        previous = current;
        seenRooms.set(id);
    }
    if (completeCreatures && !tag) previousActivity.sampled = true;
    return completeCreatures && !tag;
}

void aao::endActivitySweep(bool complete, unsigned tick, ActivityEmitter emit) {
    if (!complete) return;
    for (unsigned tag = 1; tag < sceneSize; ++tag) {
        auto &creature = creatures[tag];
        if (creature.owner && !seenCreatures.test(tag)) {
            const auto *current = sceneObject<dk2::CCreature>(tag);
            const bool same = current && creature.identity.matches(current->typeId,
                current->createdAtMapX, current->createdAtMapY);
            const bool transferred = same && current->f24_playerId != creature.owner;
            writeCreatureBoundary(emit, tick, tag, creature, transferred ? "owner_changed" : "left_roster",
                same ? int(current->f24_playerId) : -1);
            creature = {};
        }
        auto &room = rooms[tag];
        if (room.owner && !seenRooms.test(tag)) {
            RoomSample empty{room.owner, room.type, 0, false, room.computer};
            writeRoom(emit, tick, tag, empty, room, nullptr, "no_longer_owned");
            room = {};
        }
    }
}

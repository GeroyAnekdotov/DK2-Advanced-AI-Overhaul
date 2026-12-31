// Created and maintained by GeroyAnekdotov.
// Copyright (c) 2026 GeroyAnekdotov.
// AAO: the shared data model of the native AI.
//
// One place for the data access that the creature functions of the original computer player share and that other
// reconstructions need again (force assessment, defensive responses, offensive planning): the creature and its
// definition, the level tables, the keeper's hand, room lists and the job table. It holds no decision and no state.
//
// Source of every accessor: the machine code of the pinned DK2 1.7 GOG DKII-DX.exe. Each one names the instruction it
// was read from. The Flame field is used where Flame names the field; where the original reads a different width or
// signedness than Flame declares, the accessor follows the original (and says so).
//
// How it is verified (tests/native_ai_equivalence_model.inc, part of aao_recon_test):
//   - every accessor is applied to a block filled with a known byte pattern and compared with the value at the
//     listing's offset, width and signedness (the self check "model accessors");
//   - the mirrors of the engine's own leaf functions, which the test's stubs answer with, are written with these
//     accessors and compared with the ORIGINAL MACHINE CODE of those functions on generated state (the contract
//     phases). A wrong offset here is a difference there.
//
// Rules, as for native_ai_reconstruction.cpp: engine headers only; no diagnostics, no configuration, no AAO header.
// A reconstruction calls an engine function where the original calls it (CPlayer::hasThingInHand, CCreature::
// _belongsTo ...); the accessors below are for what the original reads in place.
#pragma once

#include <cstdint>
#include <cstring>

#include <dk2/CState.h>
#include <dk2/CWorld.h>
#include <dk2/MyComputerPlayer.h>
#include <dk2/MyStateEntry2.h>
#include <dk2/Obj6F2550.h>
#include <dk2/entities/CCreature.h>
#include <dk2/entities/CObject.h>
#include <dk2/entities/CPhysicalThing.h>
#include <dk2/entities/CPlayer.h>
#include <dk2/entities/CRoom.h>
#include <dk2/entities/CDoor.h>
#include <dk2/entities/CTrap.h>
#include <dk2/entities/data/MyDoorDataObj.h>
#include <dk2/entities/data/MyTrapDataObj.h>
#include <dk2/entities/data/MyCreatureDataObj.h>
#include <dk2/utils/Vec3i.h>
#include <dk2/world/map/MyMapElement.h>
#include <dk2_globals.h>

namespace aao::model {
    // ---------------------------------------------------------------------------------------------------------------
    // Constants of the original code.

    // Thing types (CThing +0x12): 004BC56D to 004BC5E9 of CPlayer::takeThingInHand tell a creature (0) from an object
    // (2); 005036F3 and 00500A8C of the AI test for 0.
    constexpr uint32_t thingIsCreature = 0, thingIsObject = 2;
    // A door. CDoor::init 004A5070 hands 4 to the thing initialiser 004B28D0 ("push 4"), which stores it
    // at +0x12 (004B4A32); Flame's reconstruction of the creature's attack code reads the same value for a door.
    constexpr uint32_t thingIsDoor = 4;
    // A trap. CTrap::init 004A7940 hands 3 to the same initialiser.
    constexpr uint32_t thingIsTrap = 3;
    // A trap that stands and works: not a blueprint (flag 0x20 of CTrap +0x10C, cleared by the build 004A96D0) and
    // with health left (+0x40), the test the trap's own tick makes before it looks for a target.
    inline bool trapStands(const dk2::CTrap &trap) {
        return !(uint8_t(trap.triggerTrapsInRange_flags) & 0x20) && trap.f3C_health > 0;
    }
    // A ranged trap: its data (CTrap +0xF7) names the line-of-sight trigger (type 1 at +0xBD) and a shot (+0xBB). A
    // pressure trap (2) acts on its own tile and an alarm has no shot.
    inline bool trapRanged(const dk2::CTrap &trap) {
        return trap.typeData && trap.typeData->fBD == 1 && trap.typeData->fBB != 0;
    }
    // Its reach in whole tiles (data +0x70); the trap takes a target whose squared tile distance is below the squared
    // reach (004A9617) and that it sees (004512F0).
    inline uint32_t trapRange(const dk2::CTrap &trap) { return trap.typeData->f70 > 0 ? uint32_t(trap.typeData->f70) : 0; }

    // The data of traps, doors, shots and creature attacks the shared threat model reads
    // (docs/NATIVE_ENGINE_RESEARCH.md; read in place, no engine function is called).
    // A trap with flag 0x80 of its data (+0x88) engages up to its reach plus 2: the trap update passes the flag to its
    // target finder, which adds 2 (004A8AB4..004A8AC1, 004A944F). The Sentry traps carry it.
    constexpr int32_t trapWideReachFlag = 0x80;
    inline uint32_t trapReach(const dk2::CTrap &trap) {
        return trapRange(trap) + ((trap.typeData->f88 & trapWideReachFlag) ? 2u : 0u);
    }
    inline uint8_t trapType(const dk2::CTrap &trap) { return trap.typeId; }                           // +0xF6
    inline uint8_t trapShot(const dk2::CTrap &trap) { return uint8_t(trap.typeData->fBB); }           // data +0xBB
    // The threat a trap radiates once it fired (data +0x8C; the Fear Trap 600): what the fear of its victims meets.
    inline int16_t trapThreat(const dk2::CTrap &trap) { return trap.typeData->f8C; }
    // A door's type (+0xF6) and the trap its data names (+0xB0; the Magic Door names trap 12, every other door none):
    // the door's own arm 004A6186 fires while the door is shut, at the 5 x 5 square around it (004A61B8).
    inline uint8_t doorType(const dk2::CDoor &door) { return door.typeId; }
    inline uint8_t doorTrap(const dk2::CDoor &door) { return door.typeData ? uint8_t(door.typeData->fB0) : 0; }
    constexpr int doorArmReach = 2;
    // A door that blocks the line of sight of creatures and traps (004511A0 with its first flag 0): completed (+0x109),
    // shut (+0x10D) and no barricade (bit 0x40 of its data +0x8B, 004512B0).
    inline bool doorBlocksSight(const dk2::CDoor &door) {
        if (door.blueprint != 0 || door.doorOpen != 0) return false;
        return !(door.typeData && (door.typeData->f8B & 0x40));
    }
    // The shot table of the world (CWorld +0x1624, count +0x162C, records of 0x76 bytes, the id byte +0x58; the
    // lookup of 0050E1E0) and the damage type of a shot (+0x6B; 0 for the Alarm and the Fear shots). Null when the id is
    // not in the table.
    constexpr unsigned shotRecordSize = 0x76, shotIdOffset = 0x58, shotDamageTypeOffset = 0x6B;
    inline const uint8_t *shotRecord(const dk2::CWorld &world, uint8_t id) {
        const auto *const table = reinterpret_cast<const uint8_t *>(world.shotDataObjArr);
        const int count = world.shotDataObjArr_count;
        if (!table || count <= 0 || count > 256) return nullptr;
        for (int i = 0; i < count; ++i)
            if (table[size_t(i) * shotRecordSize + shotIdOffset] == id) return table + size_t(i) * shotRecordSize;
        return nullptr;
    }
    // The creature spell table of the world (CWorld +0x1614, count +0x161C, records of 0x46 bytes, the id byte +0x43;
    // the lookup of 0050DFA0): the flags dword +0x27 (bit 0 an attack, bit 3 a status spell), the range +0x31 in 1/4096
    // tile and the shot id +0x44.
    constexpr unsigned spellRecordSize = 0x46, spellIdOffset = 0x43, spellFlagsOffset = 0x27, spellRangeOffset = 0x31,
                       spellShotOffset = 0x44;
    // The spell slots of a creature definition: the count at +0x789, slot i the 19 bytes at +0x5E1 + 19 i ([0] the
    // spell id, [1] the level it is available from; the loader 004935D3, the getter 004943F0). A slot is usable when its
    // level is at most the creature's level (0045CC79).
    constexpr unsigned spellSlotCountOffset = 0x789, spellSlotOffset = 0x5E1, spellSlotSize = 19, spellSlotLimit = 3;
    // The creature definition's flag IsFearless (+0x686 bit 0x40000; tested by 0045ECBD) and its Fear (+0x696).
    constexpr uint32_t definitionFearless = 0x40000;
    inline bool fearless(const dk2::MyCreatureDataObj &definition) { return (definition.flags & definitionFearless) != 0; }
    inline int16_t fear(const dk2::MyCreatureDataObj &definition) { return definition.fearThreshold; }

    // Creature states (CState +0x10) the creature functions compare with. Only what the listings show is named:
    //   0x4B  set by CPlayer::fun_4BFBD0 before a pick-up (004BFC01)
    //   0x4C  set by CPlayer::dropThingFromHand (004BC7CD); every AI pick-up routine skips a creature in it
    //   0x4E  set by CPlayer::takeThingInHand (004BC656): held in the hand
    //   0x33, 0x34  CPlayer::takeThingInHand and CCreature::_belongsTo refuse a creature in them
    constexpr uint32_t stateBeforePickUp = 0x4B, stateDropped = 0x4C, stateInHand = 0x4E;

    // Creature state flags (CCreature +0x3E6) as the listings test them.
    constexpr uint32_t flagInHand = 0x1;          // set by takeThingInHand (004BC663), cleared by dropThingFromHand
    constexpr uint32_t flagCounted = 0x2;         // counted by CPlayer::fun_4DCCE0 (004DCCF6)
    constexpr uint32_t flag8000 = 0x8000;         // tested by 004FF260, 0048E6A0, 0048B120; cleared by a pick-up
    constexpr uint32_t flagNeverPicked = 0x200000;// 0048E6A4, 004BC62E: never picked up

    // Creature definition flags (MyCreatureDataObj +0x686; the original tests its low byte).
    constexpr uint8_t definitionWorker = 0x1;     // 004FAB3B: not counted as army; 00478A42: the worker branch
    constexpr uint8_t definitionPickable = 0x2;   // 0048E6D1: CCreature::_belongsTo refuses without it
    constexpr uint8_t definitionWalksWater = 0x10;// 0048EC4D: the navigation may step into water (all but the Vampires)
    constexpr uint8_t definitionWalksLava = 0x20; // 0048EC20: the navigation may step into lava

    // The level tables of Obj6F2550 (through g_pObj6F2550, 006E4154): signed words, indexed by the level itself
    // (2 to 10 in play; level 1 never reads a table). The displacement is the one of the original instruction.
    constexpr unsigned healthByLevel = 0xE1;      // with MyCreatureDataObj +0x692 (004FF2CB, 004FF8B4, 0048B186)
    constexpr unsigned threatByLevel = 0x105;     // with MyCreatureDataObj +0x698 (004FBDCF)
    constexpr unsigned experienceByLevel = 0x1B9; // with MyCreatureDataObj +0x6B5 (004FF691)

    // The anti-thrash rule of every AI pick-up routine: a creature whose counter (+0x46D) is at most this is skipped
    // while the game tick is above it (004FF731 and its copies in 004FA9F5, 00503889, 004FF37F, 005007C2 ...).
    constexpr unsigned droppedCounterLimit = 0x12C;

    // The job table g_jobRooms (006ED490): 10 entries of 17 bytes, written by the static initialiser 004F8180.
    // +0 the room type of the job (0: none), +1 a 16-byte pointer to a member function of MyComputerPlayer that says
    // whether a creature may be placed for the job. 00503736 and 00503908 read no entry for a job of 10 and above.
    constexpr unsigned jobCount = 10, jobEntrySize = 17;

    // ---------------------------------------------------------------------------------------------------------------
    // Things and their lists. Every list is a chain of tags through the object table; tag 0 has no object.

    inline dk2::CThing *thing(unsigned tag) { return static_cast<dk2::CThing *>(dk2::sceneObjects[tag]); }
    inline dk2::CCreature *creature(unsigned tag) { return static_cast<dk2::CCreature *>(dk2::sceneObjects[tag]); }
    inline dk2::CRoom *room(unsigned tag) { return static_cast<dk2::CRoom *>(dk2::sceneObjects[tag]); }

    inline uint16_t tag(const dk2::CTag &object) { return object.f0_tagId; }                 // +0x04, players and rooms too
    inline uint32_t thingType(const dk2::CThing &thing) { return thing.fE_type; }            // +0x12
    inline uint16_t owner(const dk2::CThing &thing) { return thing.f24_playerId; }           // +0x28
    inline const dk2::Vec3i &position(const dk2::CThing &thing) { return thing.f16_pos; }    // +0x1A, 20.12 fixed point
    // The dword +0x16 (Flame's f12_mapWhoType). The Call to Arms removal test 004FEFC0 passes over a creature
    // whose dword is 2 (004FF083, 004FF1C4: "cmp dword ptr [creature + 0x16], 2").
    inline uint32_t mapWhoType(const dk2::CThing &thing) { return thing.f12_mapWhoType; }
    constexpr uint32_t mapWhoPassedOver = 2;
    // A door's health, the dword at +0x40 of the physical thing (004A50EA writes the door type's
    // starting health there, the word +0x91 of its data record).
    inline int32_t doorHealth(const dk2::CPhysicalThing &door) { return door.f3C_health; }

    // The creatures of a player: CPlayer +0x06, then CThing +0x10 (004FAB24, 004FAB64).
    inline dk2::CCreature *firstCreature(const dk2::CPlayer &player) { return creature(player.ownedCreature_first); }
    inline dk2::CCreature *nextOwned(const dk2::CThing &thing) { return creature(thing.fC_playerNodeY); }
    // The objects of a player: CPlayer +0x0A, then CThing +0x10 (00500545, 005005AA). The original reads the head as
    // an unsigned word.
    inline dk2::CObject *firstObject(const dk2::CPlayer &player) {
        return static_cast<dk2::CObject *>(dk2::sceneObjects[uint16_t(player.ownedObject_first)]);
    }
    // The creatures of a room: CRoom +0x0A, then CCreature +0x238 (005006F6, 0050074A).
    inline dk2::CCreature *firstOccupant(const dk2::CRoom &room) { return creature(room.creatureList); }
    inline dk2::CCreature *nextOccupant(const dk2::CCreature &creature) { return model::creature(creature.roomNodeY); }
    // The things on a map tile: the word at MyMapElement +0, then CThing +0x0C (00500A7E, 00500AA0).
    inline dk2::CThing *nextOnTile(const dk2::CThing &thing) { return model::thing(thing.f8_mapWhoNodeY); }
    // The head of a tile's thing list (00500A7E, an unsigned word) and the next object of the same owner
    // (CThing +0x10, 005005AA, an unsigned word).
    inline dk2::CThing *firstOnTile(const dk2::MyMapElement &element) { return thing(element.sceneObjIdx); }
    inline dk2::CObject *nextOwnedObject(const dk2::CThing &thing) {
        return static_cast<dk2::CObject *>(dk2::sceneObjects[uint16_t(thing.fC_playerNodeY)]);
    }
    // The owner of a map tile: the low 12 bits of the word at MyMapElement +8 (00500584 "and eax, 0xfff", compared as
    // a word with the player's tag).
    inline uint16_t tileOwner(const dk2::MyMapElement &element) { return uint16_t(uint16_t(element._playerIdFFF) & 0xFFF); }

    // ---------------------------------------------------------------------------------------------------------------
    // Objects (CObject): what the specials step 00500520 reads.

    // +0x12C: the object's type byte (0050059A, the index of the switch at 005005C8).
    inline uint8_t objectType(const dk2::CObject &object) { return object.typeId; }
    // +0x12D: the object's data record (an unaligned dword, 00500556), and the byte +0xF4 of that record (0050055C
    // tests bit 4).
    inline const uint8_t *objectData(const dk2::CObject &object) {
        const uint8_t *data;
        std::memcpy(&data, reinterpret_cast<const uint8_t *>(&object) + 0x12D, sizeof(data));
        return data;
    }
    inline uint8_t objectDataFlags(const dk2::CObject &object) { return objectData(object)[0xF4]; }

    // The Call to Arms banner and whether a call stands (docs/NATIVE_ENGINE_RESEARCH.md, "The
    // Call to Arms banner and its removal"). A call stands while bit 0x4 of CPlayer +0x76 is set; the tag CPlayer +0x138
    // names the last banner and is never cleared by the engine. The banner is an object of type 10 (+0x12C) of the
    // player. Its state is the dword +0x13A (CObject::getStateId 0049EF80); the slap 0049C582 sets state 15 and the byte
    // +0x14F to 1, and does nothing to a banner in state 12, 15, 19 or 20 or with the byte set. States 15, 19 and 20 are
    // the banner going away.
    constexpr uint32_t playerCallToArmsStands = 0x4;
    inline bool callToArmsStands(const dk2::CPlayer &player) { return (player.playerFlags & playerCallToArmsStands) != 0; }
    constexpr uint8_t callToArmsBannerType = 10;
    constexpr uint32_t bannerSlappedState = 15, bannerGoingStateA = 19, bannerGoingStateB = 20;
    inline uint32_t objectState(const dk2::CObject &object) { return object.stateId; }
    inline uint8_t bannerSlapped(const dk2::CObject &object) { return reinterpret_cast<const uint8_t *>(&object)[0x14F]; }

    // ---------------------------------------------------------------------------------------------------------------
    // The creature.

    inline dk2::MyCreatureDataObj *definition(const dk2::CCreature &creature) { return creature.creatureData; } // +0x370
    inline uint8_t level(const dk2::CCreature &creature) { return creature.level; }                    // +0x403
    inline int32_t health(const dk2::CCreature &creature) { return creature.f3C_health; }             // +0x40, signed
    // +0x3FF: the original compares it unsigned (004FF6E0 "ja").
    inline uint32_t experience(const dk2::CCreature &creature) { return uint32_t(creature.experiencePoints); }
    inline uint32_t stateFlags(const dk2::CCreature &creature) { return creature.stateFlags; }         // +0x3E6
    // +0x3E6 bit 0x100000: set by the Call to Arms recruit walk 004BDDA0 for a creature it sent to the flag (004BDF79,
    // after set-state 190 succeeded) and cleared by the release 004BDFC0 (004BE04B).
    constexpr uint32_t answersCallToArms = 0x100000;
    // +0x3E6 bit 0x8000 (Flame's StateFlags1_CombatPitFighter): a fighter of the Combat Pit, a pending one included.
    // While it spars the creature's battle flag (+0x37A) is set as in a battle.
    constexpr uint32_t combatPitFighter = 0x8000;
    // +0x3F9: the tag of the thing the creature attacks (Flame's attackingId); a sparring fighter holds its partner's.
    // Tags have 12 bits (the map element stores a tag in 12).
    inline uint16_t attackTarget(const dk2::CCreature &creature) { return uint16_t(creature.attackingId & 0xFFF); }
    // The state group (MyStateEntry2 +0x17) of the states of a Call to Arms answer, 190 to 192 (0047EE9F, 0047EECB,
    // 0047EEF7).
    constexpr uint32_t callToArmsStateGroup = 0x19;
    // 0047F0EB: the states of a fight, 199 to 203, are state group 0x16 (the group the pick-up routines of the keeper
    // leave alone, 004FF790). A fighter of the Combat Pit is in them while it spars, without the battle flag: the
    // battle list 00504F00 takes no creature with the state flag 0x8000 (00504F6B).
    constexpr uint32_t fightStateGroup = 0x16;
    // The captor word +0x3CB names the player whose room took the creature in. The entry of a Combat Pit writes the Pit's
    // owner there for every fighter (00457B1B..00457B1F), so a fighter that spars in its own keeper's Pit carries its own
    // keeper's tag, and keeps it after a pick-up (which clears only the flag 0x8000) until it is next idle (00477482). The
    // pick-up permission 0048E6A0 does not read the word for a creature of the player who asks; for any other creature it
    // allows the lift when the word names that player (0048E7E0). Held by a captor is therefore a creature whose word names
    // somebody else than its owner.
    inline bool heldByCaptor(const dk2::CCreature &creature) {
        return creature.prisonOwner != 0 && creature.prisonOwner != owner(creature);
    }
    inline uint16_t droppedCounter(const dk2::CCreature &creature) { return creature.lastDroppedCounter; } // +0x46D
    inline uint16_t roomTag(const dk2::CCreature &creature) { return creature.roomId; }                // +0x3B9
    // The word +0x3F7 (Flame's highPriorityBody), one bit per player number: 004F9C5E and 004F9C87 set and
    // clear the bit (number - 1) of the keeper that draws whether it would imprison the creature.
    inline uint16_t &imprisonMarks(dk2::CCreature &creature) { return creature.highPriorityBody; }
    inline const dk2::CState &state(const dk2::CCreature &creature) { return creature.cstate; }        // +0x24E
    inline dk2::CState &state(dk2::CCreature &creature) { return creature.cstate; }
    inline uint32_t stateId(const dk2::CCreature &creature) { return creature.cstate.currentStateId; } // +0x25E
    // +0x2BC (CState +0x6E): non-zero while the creature was dropped to do a job; the pick-up routines skip it.
    inline int32_t droppedToDoJob(const dk2::CCreature &creature) { return creature.cstate.droppedToDoJobId; }

    // The rescue of an unconscious creature (docs/NATIVE_ENGINE_RESEARCH.md, "How an Imp rescues an
    // unconscious creature"). +0x3B7: the tag of its Lair object; +0x3C5: the tag of the thing a worker drags
    // (0048B4A0, 0048B500); the dword +0x3C7: the creature is being dragged (its virtual slots 0x6C, 0x70 and 0x74).
    inline uint16_t lairTag(const dk2::CCreature &creature) {
        uint16_t tag;
        std::memcpy(&tag, reinterpret_cast<const uint8_t *>(&creature) + 0x3B7, sizeof(tag));
        return tag;
    }
    inline uint16_t draggedThing(const dk2::CCreature &creature) {
        uint16_t tag;
        std::memcpy(&tag, reinterpret_cast<const uint8_t *>(&creature) + 0x3C5, sizeof(tag));
        return tag;
    }
    inline bool isDragged(const dk2::CCreature &creature) {
        uint32_t dragged;
        std::memcpy(&dragged, reinterpret_cast<const uint8_t *>(&creature) + 0x3C7, sizeof(dragged));
        return dragged != 0;
    }
    // The worker's job (CState +0x98: its kind, 0xD the rescue or capture of a creature; +0x8C, +0x90: its tile).
    constexpr uint8_t workerDragJob = 0xD;
    inline uint8_t workerJob(const dk2::CCreature &creature) {
        return reinterpret_cast<const uint8_t *>(&creature.cstate)[0x98];
    }
    inline void workerJobTile(const dk2::CCreature &creature, int &x, int &y) {
        int32_t tile[2];
        std::memcpy(tile, reinterpret_cast<const uint8_t *>(&creature.cstate) + 0x8C, sizeof(tile));
        x = tile[0];
        y = tile[1];
    }
    // The kinds of a worker's job that its evaluators write: 1 a dig (0046AACA), 3 a claim (0046AE79). Each writes the
    // job's tile beside it (0046AA95, 0046AE46).
    constexpr uint8_t workerDigJob = 1, workerClaimJob = 3;
    inline bool workerDigsOrClaims(uint32_t workerStateId) { return workerStateId >= 13 && workerStateId <= 20; }
    inline bool workerReinforces(uint32_t workerStateId) { return workerStateId == 21 || workerStateId == 22; }
    inline bool workerMines(uint32_t workerStateId) { return workerStateId == 25 || workerStateId == 26; }
    // The idle states of a worker (ImpState_idle_10_463DF0, ImpState_idle_12_464240).
    inline bool workerIdle(const dk2::CCreature &creature) { return stateId(creature) == 10 || stateId(creature) == 12; }

    // ---------------------------------------------------------------------------------------------------------------
    // The creature definition (MyCreatureDataObj).

    inline uint8_t definitionFlags(const dk2::MyCreatureDataObj &definition) {  // +0x686, the byte the original tests
        return uint8_t(definition.flags);
    }
    inline bool isWorker(const dk2::MyCreatureDataObj &definition) {
        return (definitionFlags(definition) & definitionWorker) != 0;
    }
    inline uint16_t baseHealth(const dk2::MyCreatureDataObj &definition) { return definition.health; }       // +0x692
    inline uint16_t baseThreat(const dk2::MyCreatureDataObj &definition) { return definition._threatLevel; } // +0x698
    // +0x6B5: Flame declares it signed; the original reads it zero-extended (004FF68A "xor edx, edx; mov dx").
    inline uint16_t baseExperience(const dk2::MyCreatureDataObj &definition) { return uint16_t(definition.f6B5); }
    // +0x787: 004FA95F compares it to find the creature to give up for a researcher (the lowest goes).
    inline uint8_t field787(const dk2::MyCreatureDataObj &definition) { return definition.f787; }
    // The jobs of a creature type: count +0x78B, entries of 6 bytes from +0x628, the job class at +5 of an entry
    // (sub_4944D0, 00494514 to 00494521; 00503726 reads the class). The original bounds the index with the count.
    inline uint8_t jobSlots(const dk2::MyCreatureDataObj &definition) { return definition.f78B; }
    inline const uint8_t *jobSlot(const dk2::MyCreatureDataObj &definition, unsigned index) {
        return reinterpret_cast<const uint8_t *>(&definition) + 0x628 + index * 6u;
    }
    inline uint8_t jobClass(const uint8_t *slot) { return slot[5]; }

    // ---------------------------------------------------------------------------------------------------------------
    // Level tables. The original sequence, identical at every site (004FBDC4, 004FF2BB, 004FF8A5, 0048B176 ...):
    //   level 1:  the base value, zero-extended
    //   else:     movsx table word ; imul by the zero-extended base ; signed division by 100 (0x51EB851F, sar 5,
    //             plus the sign bit): the quotient truncated toward zero.
    // |table * base| is below 2^31 for every pair of a signed and an unsigned word, so the product does not wrap.

    inline int32_t levelTableWord(unsigned table, uint8_t level) {
        int16_t word;
        std::memcpy(&word, reinterpret_cast<const uint8_t *>(dk2::g_pObj6F2550) + table + unsigned(level) * 2u,
            sizeof(word));
        return word;
    }
    inline int32_t scaledByLevel(unsigned table, uint8_t level, uint16_t base) {
        if (level == 1) return int32_t(base);
        return levelTableWord(table, level) * int32_t(base) / 100;
    }
    // 004FBDB0 (a thiscall of the definition): the threat of a creature type at a level.
    inline int32_t threatAtLevel(const dk2::MyCreatureDataObj &definition, uint8_t level) {
        return scaledByLevel(threatByLevel, level, baseThreat(definition));
    }
    // The full health of a creature at its level, as 004FF260 and 004FF5C0 compute it before taking a share of it.
    inline int32_t fullHealth(const dk2::CCreature &creature) {
        return scaledByLevel(healthByLevel, level(creature), baseHealth(*definition(creature)));
    }

    // ---------------------------------------------------------------------------------------------------------------
    // The keeper's profile fields the creature functions read (MyComputerPlayer).

    // +0x4B2 bits 19 to 22: the level a creature has to reach (004FAB43, 004FF6FB, 004FF478).
    inline uint32_t skillLevel(const dk2::MyComputerPlayer &computer) { return (computer.buildFlags >> 19) & 0xF; }
    // +0x4B6 bits 28 and 29: what is done with a prisoner (00500787).
    inline uint32_t prisonerHandling(const dk2::MyComputerPlayer &computer) { return (computer.flags2 >> 28) & 3; }

    // ---------------------------------------------------------------------------------------------------------------
    // The hand (CPlayer). The engine's own readers are CPlayer::hasThingInHand 004BCAE0 and CPlayer::fun_4BCAB0
    // 004BCAB0; these two functions are their reconstruction, compared with them by the contract phases.

    inline unsigned handCount(const dk2::CPlayer &player) { return player.thingsInHand_count; }          // +0x1BF
    inline unsigned handCapacity(const dk2::CPlayer &player) { return player.maxNumberOfThingsInHand; }  // +0x1C0
    inline bool handHolds(const dk2::CPlayer &player, uint16_t tag) {   // 004BCAE0
        for (unsigned i = 0; i < handCount(player); ++i)
            if (player.thingsInHand[i] == tag) return true;
        return false;
    }
    inline bool handItem(const dk2::CPlayer &player, uint32_t index, uint16_t *out) {  // 004BCAB0
        if (index >= handCount(player)) return false;
        *out = player.thingsInHand[index];
        return true;
    }

    // ---------------------------------------------------------------------------------------------------------------
    // Rooms (the list of a player is CPlayer +0x36, then CRoom +0x08; used since the pilot).

    inline dk2::CRoom *firstRoom(const dk2::CPlayer &player) { return room(player.roomList); }
    inline dk2::CRoom *nextRoom(const dk2::CRoom &room) { return model::room(room.playerRoomListNodeY); }
    inline uint8_t roomType(const dk2::CRoom &room) { return room.typeId; }                              // +0x18
    // +0x9A: the room list readers of the engine skip a room with bit 0 set (004C6480, 004DC779 does not).
    inline bool roomDestroyed(const dk2::CRoom &room) { return (uint8_t(room.destroyed) & 1) != 0; }

    // The devices of a Torture Chamber, as the engine's search for a free one reads them (004F2180): the objects the room
    // placed itself (CRoom +0x0E, then CObject +0x12A), a Torture Wheel (type 8) or an Electric Chair (0x3D). A creature
    // on the device's tile in the state 0x83 or 0x88 takes it.
    constexpr uint8_t tortureWheelType = 8, electricChairType = 0x3D;
    constexpr uint32_t stateTortured = 0x83, stateOnDevice = 0x88;
    inline const dk2::CObject *firstPlacedObject(const dk2::CRoom &room) {
        return static_cast<const dk2::CObject *>(dk2::sceneObjects[room.autoPlacedObjectList]);
    }
    inline const dk2::CObject *nextPlacedObject(const dk2::CObject &object) {
        return static_cast<const dk2::CObject *>(dk2::sceneObjects[object.autoPlacedObjectNode.y]);
    }

    // The drop point at a tile, as every AI drop computes it: the tile centre (004FBD80) plus 0x100 in x and y.
    inline void tileCentre(dk2::Vec3i &out, uint32_t x, uint32_t y) {   // 004FBD80
        out.x = int32_t((x << 12) + 0x800);
        out.y = int32_t((y << 12) + 0x800);
        out.z = 0;
    }

    // ---------------------------------------------------------------------------------------------------------------
    // States. g_stateEntries (006DA8B0, 281 entries of 25 bytes) is written by the static initialiser 0047BBE0.
    // The original indexes it with the state id without a bound.

    // MyStateEntry2 +0x16: 7 marks the states every pick-up routine skips (004FF780, 005038BC).
    inline uint8_t stateKind(uint32_t stateId) { return uint8_t(dk2::g_stateEntries[stateId].f16); }
    inline uint8_t stateGroupOf(uint32_t stateId) { return dk2::g_stateEntries[stateId].stateGroupIdx; }  // +0x17
    // CState::fun_478050 (00478050): the group of the current state; for group 2 the group of the state at +0xDF.
    inline uint32_t stateGroup(const dk2::CState &state) {
        const uint32_t group = stateGroupOf(state.currentStateId);
        return group == 2 ? stateGroupOf(uint32_t(state.utilityNewState)) : group;
    }
    // The state that counts for what a worker does: on a walk (state group 2) the state the walk leads to. 13 and 14
    // are the digs, 15 to 20 the claims, 21 and 22 the reinforcement of a wall.
    inline uint32_t workerState(const dk2::CCreature &creature) {
        const dk2::CState &its = state(creature);
        return stateGroupOf(its.currentStateId) == 2 ? uint32_t(its.utilityNewState) : its.currentStateId;
    }

    // ---------------------------------------------------------------------------------------------------------------
    // The needs of a creature, read where the engine's own routines read them (static analysis of the pinned EXE,
    // docs/NATIVE_ENGINE_RESEARCH.md). Raw offsets: Flame names none of them reliably.
    inline uint32_t rawDword(const void *object, size_t offset) {
        uint32_t value;
        std::memcpy(&value, static_cast<const uint8_t *>(object) + offset, sizeof(value));
        return value;
    }
    // CState +0x4C (creature +0x29A): the hunger need. The needs routine 00477C20 adds the type's fill (the byte +0x66D
    // of the definition, scaled by the level) every hunger period and wants to eat once the need is at least the fill
    // (00477D35); eating takes one off per chicken (state 93, 00463953) and goes on while it is not 0. A type whose
    // fill is 0 never gets hungry (00477CC7).
    inline uint32_t hungerNeed(const dk2::CCreature &creature) { return rawDword(&creature, 0x29A); }
    inline uint8_t hungerFill(const dk2::MyCreatureDataObj &definition) {
        return static_cast<const uint8_t *>(static_cast<const void *>(&definition))[0x66D];
    }
    // Creature +0x470: the pay the creature is owed, an amount. The payday 004BE1A0 adds the wage; state 189 takes it
    // off as the gold is taken (0048E810). +0x474: the takes that failed since the payday; from 2 on the creature stops
    // trying until the next payday (00472320 "cmp byte [eax+0x474], 2; jae"), the debt and its anger stay.
    inline uint32_t payOwed(const dk2::CCreature &creature) { return rawDword(&creature, 0x470); }
    inline uint8_t payAttempts(const dk2::CCreature &creature) {
        return static_cast<const uint8_t *>(static_cast<const void *>(&creature))[0x474];
    }
    // The anger record at creature +0x26E: six buckets (ints, 0 .. 0xFFFD), the threshold at +0x18 and the mood at +0x1C
    // (creature +0x28A): 0 content, 1 unhappy (the largest bucket has reached the threshold), 2 angry (above 0x7FFF)
    // (00487098..004870C4). The buckets the need anger 00478D00 feeds: 1 hunger, 2 no Lair, 4 no pay.
    constexpr unsigned angerHunger = 1, angerNoLair = 2, angerNoPay = 4, angerBuckets = 6;
    inline uint32_t mood(const dk2::CCreature &creature) { return rawDword(&creature, 0x28A); }
    inline int32_t angerBucket(const dk2::CCreature &creature, unsigned bucket) {
        return int32_t(rawDword(&creature, 0x26E + 4 * size_t(bucket)));
    }
    // 004871B0: the largest bucket, the first of equals.
    inline unsigned greatestAnger(const dk2::CCreature &creature) {
        unsigned greatest = 0;
        for (unsigned bucket = 1; bucket < angerBuckets; ++bucket)
            if (angerBucket(creature, bucket) > angerBucket(creature, greatest)) greatest = bucket;
        return greatest;
    }
    // State flags +0x3E6 bit 14: set by the leaving state 194 (00459DF7); the creature walks to the Portal and is gone.
    constexpr uint32_t flagLeaving = 0x4000;
    // The state groups (00478050) of a creature that eats or is on its way to food (8) and that collects its pay or is
    // on its way to it (20); the walk to either is group 2 with the resume state of that group.
    constexpr uint32_t eatStateGroup = 8, payStateGroup = 20;
    // Creature +0x3B7 (a word): the creature's bed object, 0 without one. While it is 0 and the type has a bed (the byte
    // +0x771 of its definition), the need anger 00478D00 feeds bucket 2 every tick (00478D9D..00478DE5), whether a Lair
    // has room or not. Making a home (state 80, 0046F77D) and sleeping in the bed (state 83, 0046FB19) set the bucket
    // to 0.
    inline uint16_t lairBed(const dk2::CCreature &creature) {
        uint16_t value;
        std::memcpy(&value, static_cast<const uint8_t *>(static_cast<const void *>(&creature)) + 0x3B7, sizeof(value));
        return value;
    }
    inline bool hasBedType(const dk2::MyCreatureDataObj &definition) {
        return static_cast<const uint8_t *>(static_cast<const void *>(&definition))[0x771] != 0;
    }
    // The state group (00478050) of a creature that makes its home or goes to bed.
    constexpr uint32_t homeStateGroup = 6;
    // A Lair holds one bed per tile: its capacity CRoom +0x67 is its tile count (004E3ED0) and a bed takes one unit
    // (004E5FF0). The home finder 004E0470 and the Lair's drop state 79 (0046F4F0, through 004E0140) need one free unit
    // (004E53B0: used + 1 <= capacity).
    inline bool lairHasRoom(const dk2::CRoom &room) {
        return uint32_t(room.usedCapacity) + 1 <= uint32_t(room.totalCapacity);
    }
    // CRoom +0xC: the room's object list; a Hatchery has food while it is not 0 (004DED00, the eat job's room search).
    inline bool hatcheryHasFood(const dk2::CRoom &room) { return room.objectList != 0; }
    // CRoom +0x49: the gold a Treasury or the Heart holds (the pay state 187 takes a room with more than 0, 00472390).
    inline uint32_t roomGold(const dk2::CRoom &room) { return rawDword(&room, 0x49); }

    // ---------------------------------------------------------------------------------------------------------------
    // The job table.

    inline const uint8_t *jobEntry(unsigned jobClass) { return &dk2::g_jobRooms + jobClass * jobEntrySize; }
    // 00503736: the room type a job class needs, 0 for a class of 10 and above.
    inline uint8_t jobRoomType(unsigned jobClass) { return jobClass < jobCount ? *jobEntry(jobClass) : uint8_t(0); }
}

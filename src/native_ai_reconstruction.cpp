// Created and maintained by GeroyAnekdotov.
// Copyright (c) 2026 GeroyAnekdotov.
// AAO native AI reconstruction. See native_ai_reconstruction.h.
//
// Source of every statement: the machine code of the pinned DK2 1.7 GOG DKII-DX.exe, read with Capstone
// (tools/native-research/reconstruction/disasm_fn.py). The addresses in the comments are the original instructions.
// Cross-checked against the saved Ghidra pseudocode, upstream Flame's fun_4F93B0 and the Netherhold function records.
//
// Rules of this file:
//   - the order of engine calls, of random draws and of writes around a call is the order of the original;
//   - a value the original reads again from memory after a call is read again here (a callee may have changed it);
//   - 32-bit wrap-around arithmetic of the original is written with unsigned types, so it is defined in C++;
//   - no decision, constant or call is added or removed. Defects of the original are kept and marked DEFECT.

#include "native_ai_reconstruction.h"

#include "native_ai_model.h"

#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <dk2/CWorld.h>
#include <dk2/GameAction.h>
#include <dk2/MyComputerPlayer.h>
#include <dk2/PlayerList.h>
#include <dk2/entities/CPlayer.h>
#include <dk2/entities/CRoom.h>
#include <dk2/entities/data/MyKeeperSpellDataObj.h>
#include <dk2/entities/data/MyRoomDataObj.h>
#include <dk2/entities/data/MyTerrainDataObj.h>
#include <dk2/entities/player/MyTaskStack.h>
#include <dk2/utils/Pos2i.h>
#include <dk2/world/MyPlayerMessage.h>
#include <dk2/world/map/MyMapElement.h>
#include <dk2_functions.h>
#include <dk2_globals.h>

uintptr_t aao::recon::imageDelta = 0;

namespace {
    using dk2::CPlayer;
    bool battleHealsPit = true; // [training] combat_pit_heal, set by stepBattle for its call
    using dk2::CRoom;
    using dk2::MyComputerPlayer;

    // Data of the executable that has no symbol in Flame. Read in place, so the reconstruction sees the bytes the
    // original code sees.
    //   006A3088  the "ideal neighbour" room type per room type (27 meaningful bytes, indexed by the build token)
    //   006A32A8  four search directions, four signed bytes each: step x, step y, room extent sign x, sign y
    //   006A3348  "D:\Dev\DK2\Projects\Source\Game\ComputerPlayer.cpp", the file argument of the random draws
    constexpr uintptr_t idealNeighbourTable = 0x006A3088;
    constexpr uintptr_t searchDirectionTable = 0x006A32A8;
    constexpr uintptr_t sourceFileName = 0x006A3348;

    const uint8_t *imageBytes(uintptr_t address) {
        return reinterpret_cast<const uint8_t *>(address + aao::recon::imageDelta);
    }

    // Keeper flag fields (MyComputerPlayer +0): bits 8-9 current search direction, 10-11 and 12-13 the two start
    // directions, 22-25 the task phase, 26-29 the next task phase.
    constexpr uint32_t nextRoomSet = 0x10, allRoomsBuilt = 0x20;

    uint32_t load32(const void *address) {
        uint32_t value;
        std::memcpy(&value, address, sizeof(value));
        return value;
    }

    void store32(void *address, uint32_t value) { std::memcpy(address, &value, sizeof(value)); }

    uint8_t *raw(MyComputerPlayer &computer) { return reinterpret_cast<uint8_t *>(&computer); }

    // cdq / xor / sub
    int absolute(int value) {
        const uint32_t sign = uint32_t(value >> 31);
        return int((uint32_t(value) ^ sign) - sign);
    }

    // imul r32 ; shrd eax, edx, 12: the low 32 bits of the 20.12 fixed-point square.
    uint32_t fixedSquare(int value) { return uint32_t(uint64_t(int64_t(value) * int64_t(value)) >> 12); }

    uint32_t tileCentre(uint32_t tile) { return (tile << 12) + 0x800; }

    CRoom *roomObject(unsigned id) { return static_cast<CRoom *>(dk2::sceneObjects[id]); }

    // The rooms the original selection never chooses: Wooden Bridge 8, Stone Bridge 17, type 22, Dungeon Heart 5,
    // Guard Post 9, Portal 3 (in the order of the original comparisons).
    bool neverSelected(uint8_t room) {
        return room == 8 || room == 0x11 || room == 0x16 || room == 5 || room == 9 || room == 3;
    }

    // Policy Use::guardInOrder: the Guard Room of the room order is chosen like the other rooms
    // of the order while fewer Guard Rooms than [defence.guard_room] maximum stand (a destroyed room does not count).
    // Natively, and without the policy, neverSelected passes it over. True: the selection passes it over now.
    bool guardRoomPassedOver(MyComputerPlayer &computer, const aao::recon::Use &use) {
        unsigned standing = 0, walked = 0;
        for (CRoom *room = roomObject(computer.cplayer->roomList); room && walked < 512; // roomWalkLimit (below)
             room = roomObject(room->playerRoomListNodeY), ++walked)
            standing += room->typeId == 9 && !aao::model::roomDestroyed(*room);
        return standing >= use.guardMaximum;
    }

    // 004FCB15, 004FCB54, 004FCBA6: the keeper's Heart tile, x from the second getter call and y from the first.
    void searchFromHeart(MyComputerPlayer &computer) {
        dk2::Pos2us *const first = computer.cplayer->getDungeonHeartPosition();
        dk2::Pos2us *const second = computer.cplayer->getDungeonHeartPosition();
        dk2::Pos2us tile;
        tile.x = second->x;
        tile.y = first->y;
        store32(&computer.digRoomAtCurrentX, load32(&tile));
    }

    // The nearest room of the keeper to a tile: plain squared tile distance, the first of equals (004FC853, 004FCD1F).
    CRoom *nearestOwnRoom(MyComputerPlayer &computer, int x, int y) {
        CRoom *nearest = nullptr;
        int best = 0x7FFFFFFF;
        for (CRoom *room = roomObject(computer.cplayer->roomList); room;
             room = roomObject(room->playerRoomListNodeY)) {
            const uint32_t position = load32(&room->centrePos);
            const uint32_t dx = uint32_t(x) - (position & 0xFFFF);
            const uint32_t dy = uint32_t(y) - (position >> 16);
            const int distance = int(dx * dx + dy * dy);
            if (distance < best) {
                nearest = room;
                best = distance;
            }
        }
        return nearest;
    }

    bool insideBuildArea(const MyComputerPlayer &computer, int x, int y) {
        return x >= computer.maxBuildArea.minX && x <= computer.maxBuildArea.maxX &&
               y <= computer.maxBuildArea.maxY && y >= computer.maxBuildArea.minY;
    }

    // Policy Use::failedGoldSites. The deposit slot the gold search 004FD590 and the price
    // branch of room planning 004FC965 read (+0x2E + 8 x +0x9A). Under the policy a slot that holds a site the memory
    // remembers as failed is not taken: the deposits are scanned again (the scan ranks failed sites last) and the
    // nearest slot is read instead; when every known seam has failed, that is the nearest failed one, retried.
    const uint8_t *goldDepositSlot(MyComputerPlayer &computer, const aao::recon::Use &use, bool &passedOver) {
        const uint8_t *deposit = raw(computer) + 0x2E + unsigned(computer.currentGoldArea) * 8;
        passedOver = false;
        if (!use.failedGoldSites || !use.memory || load32(deposit + 4) == 0) return deposit;
        uint16_t x, y;
        std::memcpy(&x, deposit, 2);
        std::memcpy(&y, deposit + 2, 2);
        if (!use.memory->goldSiteFailed(computer, x, y)) return deposit;
        computer.currentGoldArea = 0;
        aao::recon::scanGoldDeposits(computer, use);
        passedOver = true;
        return raw(computer) + 0x2E;
    }

    void goldTargetTaken(MyComputerPlayer &computer, const aao::recon::Use &use, bool passedOver, char reader) {
        if (use.failedGoldSites && use.memory)
            use.memory->goldTargetTaken(computer, computer.digRoomAtX, computer.digRoomAtY, passedOver, reader);
    }

    // The price of one tile of a room type: the word +0x43F of its room data, the value the
    // single-tile placement 004C5B40 compares with the keeper's gold (cmp / ja: a tile is built free when its price is
    // above the gold, unsigned).
    uint32_t tilePrice(MyComputerPlayer &computer, uint8_t token) {
        return uint32_t(computer.world->v_f98_50D0B0_getMyRoomDataObj(token & 0x7F)->moneyCost);
    }

    bool tileUnpaid(MyComputerPlayer &computer, uint8_t token) {
        return tilePrice(computer, token) > uint32_t(computer.cplayer->money);
    }

    // The tiles of the price test under the initial-share policy: ceil(area x percent / 100), at least one tile. An area
    // of 0 (a profile without a room size; the native price is then 0) stays 0: the share never asks more than the whole.
    uint32_t initialTiles(uint32_t area, unsigned percent) {
        const uint32_t tiles = (area * percent + 99) / 100;
        return tiles == 0 && area != 0 ? 1 : tiles;
    }

    // [economy] gold_mark_batch_tiles: does the keeper's dig list hold the gold work the native gold
    // triggers wait for. Natively any dig task (the list is not empty, numberInTaskList[2]); under the policy at least
    // the batch of marked finite gold tiles. Defined with the other gold helpers below.
    bool goldTasksPending(MyComputerPlayer &computer, const aao::recon::Use &use);

    // The policy branches of controlled expansion and dungeon development, defined at the end of this file.
    // Staged Portals: with the next-room slot free and a Portal waiting for a room of its stage, that room becomes the
    // next room to build. True when it did.
    bool stageRoomFirst(MyComputerPlayer &computer, const aao::recon::Use &use);
    // Heart-centred placement: the keeper's room of a type whose centre is nearest the Heart (null without one), and
    // the site search phase under the policy.
    CRoom *roomNearestHeart(MyComputerPlayer &computer, uint8_t type);
    char heartCentredSiteSelection(MyComputerPlayer &computer, char actionsLeft, const aao::recon::Use &use);
    // Local Treasuries: starts the tile build of one beside a distant deposit. True when it did.
    bool startLocalTreasury(MyComputerPlayer &computer, const aao::recon::Use &use);
    // The rooms a keeper has (not destroyed), one bit per room type, and the rooms of a stage it may build now.
    uint32_t ownRoomTypes(MyComputerPlayer &computer);
    uint32_t availableStageRooms(MyComputerPlayer &computer, const aao::recon::Use::PortalStage &stage);
    // [expansion.requirements]: may objectives of the kind be judged now (else reported); are the guards
    // of an objective judged at all: the guarded objective policy, or an objective taken only unguarded.
    bool requirementMet(MyComputerPlayer &computer, const aao::recon::Use &use, unsigned kind);
    bool guardsJudged(const aao::recon::Use &use, unsigned kind);
    // Guarded objectives: hostile forces guard the objective at the tile (kind 0: the target of
    // a gold route), or with `path` the path the planner made last, and the keeper is not ready for them.
    // `spared`, the attacked keeper's player tag on an attack route (0: none): its creatures and devices
    // guard nothing, since the attack's own readiness answers for them.
    bool guardedBlocked(MyComputerPlayer &computer, const aao::recon::Use &use, unsigned kind, unsigned x, unsigned y,
                        bool path, uint16_t spared = 0);
    // Portal ownership validation: is a neutral Portal (centre on the tile) still standing there, owned by nobody.
    bool neutralPortalAt(unsigned x, unsigned y);

    // The gold tile lies inside the reach of a hostile ranged device (reported).
    bool miningThreatened(MyComputerPlayer &computer, const aao::recon::Use &use, int x, int y);
    // [economy.infinite_gold_cover], defined with the devices below. R1 and R2: the tile is kept
    // as cover or the gem is held (reported). R3 and R6: the tile lies under fire. The survey's sites, and R7's count of
    // the seam dig. A route the planner makes next is a route to a gem seam (R4).
    bool coverRefuses(MyComputerPlayer &computer, const aao::recon::Use &use, int x, int y);
    bool coverExposed(MyComputerPlayer &computer, const aao::recon::Use &use, int x, int y, bool removable = true);
    void reportFire(MyComputerPlayer &computer, const aao::recon::Use &use, int x, int y);
    void coverSurveyBegins(MyComputerPlayer &computer, const aao::recon::Use &use);
    void coverSite(MyComputerPlayer &computer, const aao::recon::Use &use, bool chosen, const uint32_t *seam,
                   size_t seamSize);
    void coverSurveyEnds(MyComputerPlayer &computer, const aao::recon::Use &use, bool moreWanted);
    void coverSeamBegins(MyComputerPlayer &computer, const aao::recon::Use &use);
    void coverSeamTally(MyComputerPlayer &computer, const aao::recon::Use &use, bool marked);
    void coverSeamEnds(MyComputerPlayer &computer, const aao::recon::Use &use);
    void setPlanGemRoute(bool gemRoute);
    // A creature of the neutral player stands within a few tiles of the tile; an unclaimed
    // special object lies on it.
    bool neutralCreatureNear(MyComputerPlayer &computer, int x, int y);
    bool unclaimedSpecialOn(MyComputerPlayer &computer, int x, int y);
    // The route planner and the door breach of the route dig, defined at the end of this file.
    // The route state of a route the planner serves (null: the line walker digs this route), settled for this call.
    aao::recon::Memory::RouteState *plannedRouteState(MyComputerPlayer &computer, const aao::recon::Use &use,
                                                      bool objective);
    // The path from the cursor to the target is there (made now when it was not), there is none, or the path made now is
    // guarded and the keeper is not ready for a guarded objective.
    enum class RoutePlanned : uint8_t { Ready, NoPath, Guarded };
    RoutePlanned routePlanFor(MyComputerPlayer &computer, const aao::recon::Use &use, bool objective,
                              aao::recon::Memory::RouteState &route);
    // Does the rest of the path hold a tile to dig, a liquid or a hostile door.
    bool workOnPlan(MyComputerPlayer &computer, const aao::recon::Use &use, bool objective,
                    const aao::recon::Memory::RouteState &route);
    enum class PlanMove : uint8_t { Moved, Waits, Ended };
    PlanMove planMove(MyComputerPlayer &computer, const aao::recon::Use &use, bool objective,
                      aao::recon::Memory::RouteState &route);
    void markPlanAhead(MyComputerPlayer &computer, const aao::recon::Use &use,
                       const aao::recon::Memory::RouteState &route);
    void settleRoute(MyComputerPlayer &computer, const aao::recon::Use &use, bool routeRuns);
    // A breach whose door no longer stands is over: reported as destroyed, its Call to Arms removed.
    void closeFallenBreach(MyComputerPlayer &computer, const aao::recon::Use &use, aao::recon::Memory::RouteState &route);
    bool hostileKeeperLand(MyComputerPlayer &computer, int x, int y);

    // The roster the readiness test's dispatcher reports under the separated levels, defined
    // with the readiness test below.
    struct DevelopmentRoster {
        unsigned attackLevel = 0, trainingLevel = 0, grantLevel = 0;
        unsigned fighters = 0, belowTraining = 0, belowGrant = 0, levelSum = 0;
    };
    void developmentRoster(MyComputerPlayer &computer, const aao::recon::Use &use, DevelopmentRoster &roster);
    bool plannedEligible(MyComputerPlayer &computer, const aao::recon::Use &use, int fromX, int fromY, int toX, int toY,
                         aao::recon::Memory::Ineligible &why);

    // The keeper's non-workers by the army definition of the guarded readiness, at a
    // level: `creatures` (with `levelSum`) are at `level` or above and available; of the others, `expelPending` an expel
    // rule names, `unavailable` are unconscious, held by a captor or in another player's Prison, `belowLevel` are below
    // the level. Defined with the guarded readiness below.
    struct ArmyCount {
        unsigned creatures = 0, levelSum = 0, belowLevel = 0, unavailable = 0, expelPending = 0;
    };
    // `levels`, when given, receives the levels of the counted creatures (at most armyLevelLimit).
    constexpr unsigned armyLevelLimit = 256;
    void countArmy(MyComputerPlayer &computer, const aao::recon::Use &use, unsigned level, ArmyCount &army,
                   uint8_t *levels = nullptr);
    // keep_ready: would the keeper be ready for a guarded objective of the kind now.
    bool guardedReadyNow(MyComputerPlayer &computer, const aao::recon::Use &use, unsigned kind);
    // Is the running route the attack route the planner handed over (the memory's
    // record, task phase 7 with next phase 4 and its target); and its end, defined with the attack planner below.
    bool attackRouteNow(MyComputerPlayer &computer, const aao::recon::Use &use);
    void endAttackRoute(MyComputerPlayer &computer, const aao::recon::Use &use, aao::recon::Memory::AttackEnd end);
    // The tag of the player with a player number, from the keeper's player list (0: none).
    uint16_t playerTagOfNumber(MyComputerPlayer &computer, unsigned number);
    // [attack.army], defined beside the retreat of an operation at the end of this file: the attack
    // management under the army policy; the hold of the native removal timer; is the creature a fighter the hand has
    // just carried for the army; would the army take it (or has it) while it is gathered or fights.
    char armyAttack(MyComputerPlayer &computer, char actionsLeft, const aao::recon::Use &use);
    void armyHoldsCall(MyComputerPlayer &computer, const aao::recon::Use &use);
    // The army keeps or moves its own call before the native removal test judges it; true: the native test does not run
    // this time.
    bool armyKeepsCall(MyComputerPlayer &computer, const aao::recon::Use &use);
    bool armySent(MyComputerPlayer &computer, const aao::recon::Use &use, uint16_t tag);
    bool armyNeeds(MyComputerPlayer &computer, const aao::recon::Use &use, const dk2::CCreature &creature);
    // An offensive retreated less than retreat_hold_ticks ago: no new offensive starts (the planner launches none, the
    // army musters none); the keeper's defence is not held.
    bool attackHeld(MyComputerPlayer &computer, const aao::recon::Use &use);
    // Writes a record of a policy branch (Memory::event) from a format of key=value fields.
    void report(MyComputerPlayer &computer, const aao::recon::Use &use, const char *record, const char *reason,
                bool limited, unsigned key, const char *format, ...);
    // [expansion] yield_ticks: room planning had the task slot at this tick (`started`: with a task).
    void developmentRan(MyComputerPlayer &computer, const aao::recon::Use &use, bool started);
    // Is it time for room planning's turn; developmentTurn begins and ends the turn (the task slot is free).
    bool developmentOverdue(MyComputerPlayer &computer, const aao::recon::Use &use);
    bool developmentTurn(MyComputerPlayer &computer, const aao::recon::Use &use);
    bool developmentWaits(MyComputerPlayer &computer, const aao::recon::Use &use);
    // [rooms.placement]: the native room expansion 004FBE00, its plan taken back when a tile of it can
    // never become a tile of the room.
    bool expandRoomChecked(MyComputerPlayer &computer, CRoom *room, const aao::recon::Use &use);
    // The tile build waits at the cursor's tile, which is solid or not the keeper's: wait on (and dig), pass the tile
    // over, or give the plot up (the room is planned again).
    enum class PlotCheck { Wait, Skip, Replan };
    PlotCheck plotCheck(MyComputerPlayer &computer, const aao::recon::Use &use);
    // The passage to a site of the extended search runs now (task phase 7, next 2); its cursor stopped moving.
    bool joiningRoute(MyComputerPlayer &computer, const aao::recon::Use &use);
    bool joiningStalled(MyComputerPlayer &computer, const aao::recon::Use &use);
    // [economy] remark_infinite_gold: the gem tiles of a worked seam beside the keeper's own open ground.
    void remarkGems(MyComputerPlayer &computer, const aao::recon::Use &use, const uint32_t *seam, size_t seamSize,
                    unsigned &marks);
    bool besideOwnHeart(MyComputerPlayer &computer, unsigned tag, int x, int y);
    bool attackedLandBeside(MyComputerPlayer &computer, unsigned attacked, int x, int y);
    bool hostileWallAt(MyComputerPlayer &computer, int x, int y);
    void watchHostileWall(MyComputerPlayer &computer, const aao::recon::Use &use, bool dug);
    void hostileWallStalled(MyComputerPlayer &computer, const aao::recon::Use &use);
    // [attack] use_open_route: the native attack front finds a way to the enemy now.
    bool attackWayOpen(MyComputerPlayer &computer, const aao::recon::Use &use);
    bool attackWorkPending(MyComputerPlayer &computer, const aao::recon::Use &use); // the last route's work is unfinished
    // Diagnostics only: the readiness for the guarded objectives during an attack route.
    void guardedSample(MyComputerPlayer &computer, const aao::recon::Use &use);
    // [attack.army]: the army is gathered or fights.
    bool armyActive(const aao::recon::Memory::ArmyOperation &army);
    // [expansion.route] guarded_tile and [rooms.placement] passage_hero_land: the tiles within `reach` tiles of a hostile
    // fighter are marked; is the tile one of them.
    void surveyGuards(MyComputerPlayer &computer, unsigned reach);
    bool guardNearTile(int x, int y);
    // [economy.local_treasury]: starts a local Treasury (the task slot is free), or (`probe`) only says whether one would
    // start now.
    bool startLocalTreasury(MyComputerPlayer &computer, const aao::recon::Use &use, bool probe);
    // [defence.guard_room]: the Lair and Hatchery beside a distant Guard Room, and the strategic site of a Guard Room the
    // room planning builds.
    bool startGuardSupport(MyComputerPlayer &computer, const aao::recon::Use &use);
    bool guardRoomSite(MyComputerPlayer &computer, const aao::recon::Use &use, int heartX, int heartY);
    // The keeper's hand takes the creature and drops it on the point; the point of a tile.
    bool carry(MyComputerPlayer &computer, dk2::CCreature &creature, dk2::Vec3i point);
    dk2::Vec3i tilePoint(int x, int y);
    // Gameplay stabilization policies, defined at the end of this file.
    // [rooms.placement] neutral_room_claim_ticks: has room planning given up claiming a neutral room of the type it is
    // to build. `wanted`: the claim would be made now, so its clock starts or runs on; false only reads.
    bool neutralClaimGivenUp(MyComputerPlayer &computer, const aao::recon::Use &use, bool wanted);
    // [rooms.upkeep]: starts the completion of a room that lost tiles or is smaller than configured (the task slot is
    // free). True when it did.
    bool startRoomUpkeep(MyComputerPlayer &computer, const aao::recon::Use &use);
    // [rooms.placement] clear_own_devices: sells a door or trap of the keeper on the tile build's cursor tile. True
    // when a sale was handed to the engine.
    bool clearOwnDevice(MyComputerPlayer &computer, const aao::recon::Use &use);
    uint32_t ownDeviceOn(MyComputerPlayer &computer, int x, int y); // a door (4) or trap (3) of the keeper on the tile
    // [economy.mining_relief]: the gem tile is not to be marked now.
    bool miningRelieved(MyComputerPlayer &computer, const aao::recon::Use &use, int x, int y);
    // [creatures.welfare]: the creature has a need the keeper lets it see to; the moves pass it over (reported).
    bool heldForWelfare(MyComputerPlayer &computer, const dk2::CCreature &creature, const aao::recon::Use &use);
    // The disposal of an angry creature whose greatest grievance is hunger or pay: carried to its remedy instead.
    bool angryRemedy(MyComputerPlayer &computer, uint16_t tag, const aao::recon::Use &use);
}

int aao::recon::selectRoom(MyComputerPlayer &computer, const Use &use) {
    // Staged Portals: the room a waiting Portal needs goes before the configured order. The answer 1 is
    // the selection's own answer for a room it set.
    if (stageRoomFirst(computer, use)) return 1;
    return use.roomSelection ? roomSelection(computer, use) : computer.fun_4F93B0();
}

void aao::recon::planRoom(MyComputerPlayer &computer, const Use &use) {
    if (use.roomPlanning) {
        roomPlanning(computer, use);
        developmentRan(computer, use, ((computer.flags >> 22) & 0xF) != 0); // [expansion] yield_ticks
        return;
    }
    if (use.roomSelection) {
        // Native planning with the reconstructed selection. 004FC690 starts with "current build token = 0" (004FC6F1)
        // and the selection call (004FC6F7); nothing before them changes state or draws a random number. Running the
        // two steps here moves the one execution of the selection in front of the native call: the selection inside
        // 004FC690 then returns at once, because the selection always leaves the "next room set" flag set.
        computer.currentRoomToBuild = 0;
        roomSelection(computer, use);
    }
    computer.fun_4FC690();
}

char aao::recon::selectRoomSite(MyComputerPlayer &computer, char actionsLeft, const Use &use) {
    // [rooms.placement] heart_centred: the site nearest the Heart of those the native search finds.
    if (use.heartCentred && use.roomSiteSelection) return heartCentredSiteSelection(computer, actionsLeft, use);
    return use.roomSiteSelection ? roomSiteSelection(computer, actionsLeft) : computer.fun_4FCE70(actionsLeft);
}

void aao::recon::searchGold(MyComputerPlayer &computer, const Use &use) {
    if (use.goldSearch) goldSearch(computer, use);
    else computer.fun_4FD590();
}

char aao::recon::digRoomPlot(MyComputerPlayer &computer, char actionsLeft, const Use &use) {
    developmentRan(computer, use, false); // a room task runs
    return use.roomPlotDig ? roomPlotDig(computer, actionsLeft, &use) : computer.fun_4FD030(actionsLeft);
}

char aao::recon::buildRoomTiles(MyComputerPlayer &computer, char actionsLeft, const Use &use) {
    developmentRan(computer, use, false); // a room task runs
    return use.roomTileBuild ? roomTileBuild(computer, actionsLeft, use) : computer.fun_4FD2B0(actionsLeft);
}

// The two callees of room planning. Only roomPlanning calls these dispatchers; the original planning calls the
// original callees.
int aao::recon::expandRoom(MyComputerPlayer &computer, CRoom *room, const Use &use) {
    return use.roomExpansion ? roomExpansion(computer, room)
                             : computer.fun_4FBE00(int(reinterpret_cast<intptr_t>(room)));
}

int aao::recon::findClaimRouteTile(MyComputerPlayer &computer, int position, int size, uint16_t *tile, const Use &use) {
    return use.claimRouteTile ? claimRouteTile(computer, position, size, tile) : computer.fun_4FC3B0(position, size, tile);
}

// The message handler (called by the tick) and its gold untag. Only messageHandling calls untagGold; the original
// handler calls the original 004FA7C0.
dk2::MyPlayerMessage *aao::recon::handleMessages(MyComputerPlayer &computer, const Use &use) {
    return use.messageHandling ? messageHandling(computer, use) : computer.handlePlayerMessages_4FA400();
}

int aao::recon::untagGold(MyComputerPlayer &computer, const Use &use) {
    return use.goldUntag ? goldUntag(computer) : computer.fun_4FA7C0();
}

// Task phases 5 and 6 (called by the tick) and the deposit scan. Only roomPlanning and goldSearch call
// scanGoldDeposits; the original planning and gold search call the original 00501C10.
char aao::recon::startGoldRoute(MyComputerPlayer &computer, char actionsLeft, const Use &use) {
    return use.goldRouteStart ? goldRouteStart(computer, actionsLeft, use) : computer.fun_4FD660(actionsLeft);
}

char aao::recon::digGoldSeam(MyComputerPlayer &computer, char actionsLeft, const Use &use) {
    return use.goldSeamDig ? goldSeamDig(computer, actionsLeft, use) : computer.fun_4FD750(actionsLeft);
}

void aao::recon::scanGoldDeposits(MyComputerPlayer &computer, const Use &use) {
    if (use.goldDepositScan) goldDepositScan(computer, use);
    else computer.fun_501C10();
}

// Task phase 7 (called by the tick) and its enemy-land test. Only routeDig calls testEnemyLand; the original
// route dig calls the original 004FDB90.
char aao::recon::digRoute(MyComputerPlayer &computer, char actionsLeft, const Use &use) {
    return use.routeDig ? routeDig(computer, actionsLeft, use) : computer.fun_4FDC50(actionsLeft);
}

int aao::recon::testEnemyLand(MyComputerPlayer &computer, int position, const Use &use) {
    return use.enemyLandTest ? enemyLandTest(computer, position) : computer.fun_4FDB90(position);
}

// The tick's army readiness test and its training moves. The level grant control reaches only the
// reconstruction: the original 004FAB10 always makes the grant.
//
// Under the separated levels the dispatcher also reports what the test found (the roster
// before the call, the levels granted by the sum of the levels after it). Nothing of it under the native policy.
int aao::recon::checkArmyReadiness(MyComputerPlayer &computer, const Use &use) {
    if (!use.armyReadiness) return computer.fun_4FAB10();
    if (!use.memory || (!use.trainToLevel && !use.levelGrantToLevel)) return armyReadiness(computer, use);
    DevelopmentRoster before, after;
    developmentRoster(computer, use, before);
    const int ready = armyReadiness(computer, use);
    developmentRoster(computer, use, after);
    use.memory->developmentCheck(computer, before.attackLevel, before.trainingLevel, before.grantLevel, before.fighters,
        before.belowTraining, before.belowGrant, after.levelSum - before.levelSum, ready == 0);
    return ready;
}

char aao::recon::moveToTraining(MyComputerPlayer &computer, char actionsLeft, const Use &use) {
    return use.trainingMoves ? trainingMoves(computer, actionsLeft, use) : computer.fun_4FF5C0_drop1_1(actionsLeft);
}

// The tick's job moves and researcher room. The two job tests are reached only by the reconstructed job moves
// (through the job table); the researcher room also by the reconstructed research job test. The original callers call
// the originals. The training job test passes the Use on to the readiness test, its level grant control included.
int aao::recon::moveToJobs(MyComputerPlayer &computer, int actionsLeft, const Use &use) {
    return use.jobMoves ? jobMoves(computer, actionsLeft, use) : computer.fun_503690(actionsLeft);
}

int aao::recon::testResearchJob(MyComputerPlayer &computer, const Use &use) {
    return use.researchJobTest ? researchJobTest(computer, use) : computer.sub_502E90();
}

int aao::recon::testTrainingJob(MyComputerPlayer &computer, const Use &use) {
    return use.trainingJobTest ? trainingJobTest(computer, use) : computer.sub_502EF0();
}

void aao::recon::makeRoomForResearcher(MyComputerPlayer &computer, const Use &use) {
    if (use.researcherRoom) researcherRoom(computer, use);
    else computer.fun_4FA8D0();
}

// The message handler's disposal of an angry creature (reached by the reconstructed handler only; the original handler
// calls the original), and the tick's specials and prisoner moves.
int aao::recon::disposeOfAngryCreature(MyComputerPlayer &computer, uint16_t tag, const Use &use) {
    // [creatures.welfare] keep_angry_with_remedy (never under the native policy): a creature angry for
    // want of food or pay goes to the Hatchery or the Treasury; the answer is the disposal's own for a drop.
    if (use.welfareKeepAngry && use.memory && angryRemedy(computer, tag, use)) return 1;
    return use.angryCreatureDisposal ? angryCreatureDisposal(computer, tag) : computer.fun_4F9520(tag);
}

void aao::recon::activateSpecials(MyComputerPlayer &computer, const Use &use) {
    if (use.specialActivation) specials(computer);
    else computer.fun_500520();
}

char aao::recon::movePrisoners(MyComputerPlayer &computer, char actionsLeft, const Use &use) {
    // [prisoners] heal_tortured: a dying prisoner first; the moves get what is left. Never under the
    // native policy, where prisonerHealing is false and the budget passes unchanged.
    if (use.prisonerHealing) {
        actionsLeft = healPrisoners(computer, actionsLeft, use);
        if (!actionsLeft) return actionsLeft;
    }
    return use.prisonerMoves ? prisonerMoves(computer, actionsLeft, use) : computer.fun_5006D0(actionsLeft);
}

// The tick's retreat of the wounded.
char aao::recon::retreatWounded(MyComputerPlayer &computer, char actionsLeft, const Use &use) {
    return use.woundedRetreat ? woundedRetreat(computer, actionsLeft, use) : computer.fun_4FF260(actionsLeft);
}

// The tick's attack response. The replaced function is Flame's C++ of 004FE0B0 (the original is not in the process:
// Flame's linker put its own in the place of it).
char aao::recon::respondToAttack(MyComputerPlayer &computer, char actionsLeft, const Use &use) {
    return use.attackResponse ? attackResponse(computer, actionsLeft, use) : computer.tickRespondToAttack(actionsLeft);
}

// The tick's attack management and Call to Arms removal test, and the attack front. The attack front is reached
// only through the reconstructed attack management; the removal test also by the tick. The original 004FECE0 calls the
// original callees.
namespace {
    char attackManagementOnce(MyComputerPlayer &computer, char actionsLeft, const aao::recon::Use &use) {
        using namespace aao::recon;
        return use.attackManagement ? attackManagement(computer, actionsLeft, use) : computer.fun_4FECE0(actionsLeft);
    }
}

char aao::recon::manageAttack(MyComputerPlayer &computer, char actionsLeft, const Use &use) {
    if (use.army && use.memory) return armyAttack(computer, actionsLeft, use); // [attack.army]
    return attackManagementOnce(computer, actionsLeft, use);
}

// Diagnostics only: see FrontProbe in the header. The reconstruction writes it; the original leaves NotRun.
namespace aao::recon {
    namespace {
        FrontProbe frontProbe;
    }
    const FrontProbe &lastFront() { return frontProbe; }
}

int aao::recon::findAttackFront(MyComputerPlayer &computer, const Use &use) {
    frontProbe = {};
    return use.attackFront ? attackFront(computer) : computer.fun_4FE9C0();
}

// The removal test 004FEFC0 as the configuration selects it: the one place that names the original (the dispatcher).
namespace aao::recon {
    namespace {
        int callToArmsRemovalOnce(MyComputerPlayer &computer, const Use &use) {
            return use.callToArmsRemoval ? callToArmsRemoval(computer) : computer.fun_4FEFC0();
        }
    }
}

// A call stands while bit 0x4 of CPlayer +0x76 is set; the tag +0x138 names the last banner and is never cleared by
// the engine, so AAO never reads the tag alone as "a call stands". The
// banner a tag names is the player's object of type 10; it is going once the slap 0049C582 took (state 15 and the byte
// +0x14F) or it is being destroyed (states 19 and 20). A tag without such an object names no banner.
namespace {
    namespace model = aao::model;

    // Use::armyCastAtFront: the point the reconstructed attack management
    // 004FECE0 casts the army's Call to Arms at, in place of the attack front's point, when the army step sets it for one
    // call (armyAttack). Null, always under the native policy: the attack front's point.
    const dk2::Vec3i *castPointOverride = nullptr;

    bool callStands(const MyComputerPlayer &computer) { return model::callToArmsStands(*computer.cplayer); }

    const dk2::CObject *callBanner(const MyComputerPlayer &computer, uint16_t tag) {
        if (!tag || tag >= sizeof(dk2::sceneObjects) / sizeof(dk2::sceneObjects[0])) return nullptr;
        const auto *const thing = static_cast<const dk2::CThing *>(dk2::sceneObjects[tag]);
        if (!thing || model::thingType(*thing) != model::thingIsObject || model::owner(*thing) != computer.cplayer->f0_tagId)
            return nullptr;
        const auto *const banner = static_cast<const dk2::CObject *>(thing);
        return model::objectType(*banner) == model::callToArmsBannerType ? banner : nullptr;
    }

    bool bannerGoing(const dk2::CObject &banner) {
        const uint32_t state = model::objectState(banner);
        return model::bannerSlapped(banner) != 0 || state == model::bannerSlappedState ||
            state == model::bannerGoingStateA || state == model::bannerGoingStateB;
    }

    // An operation's removal of its own call has worked: the call no longer stands, another banner took the tag, or
    // the banner is going. A tag that names no banner is not going.
    bool callRemoved(const MyComputerPlayer &computer, uint16_t tag) {
        if (!callStands(computer) || computer.cplayer->callToArmsTag != tag) return true;
        const dk2::CObject *const banner = callBanner(computer, tag);
        return banner && bannerGoing(*banner);
    }

    constexpr uint32_t noBannerState = 0xFFFFFFFFu;
    constexpr uint32_t keeperCallToArmsFlag = 0x80; // the keeper's flag of its own Call to Arms (004FEFC0 clears it)
    uint32_t bannerState(const MyComputerPlayer &computer, uint16_t tag) {
        const dk2::CObject *const banner = callBanner(computer, tag);
        return banner ? model::objectState(*banner) : noBannerState;
    }

    // The removal 004FEFC0 decided (it cleared the flag 0x80) but the call still stands and its banner is untouched
    // by the slap: the removal is lost. Within the window the flag is set again and the cooldown +0x4F3 restored, so
    // that the native function judges the call again at its next run and, if it still wants it gone, slaps again. Once
    // per tick at most: a call of the same tick after a repetition (the attack management 004FECE0 and the tick both
    // call the removal) does not run the function, as natively the cleared flag would have kept the second call away.
    int confirmedCallToArmsRemoval(MyComputerPlayer &computer, const aao::recon::Use &use) {
        using Memory = aao::recon::Memory;
        Memory::CallToArmsWatch &watch = use.memory->callToArmsWatch(computer);
        const uint32_t now = computer.world->getGameTick();
        if (watch.repeated && watch.lastRepeatTick == now) return 0; // both callers discard the answer
        const uint16_t tag = computer.cplayer->callToArmsTag;
        const uint32_t before = bannerState(computer, tag);
        const int cooldown = computer.cannotAttackCounter;
        const bool held = (computer.flags & keeperCallToArmsFlag) != 0;
        const int answer = aao::recon::callToArmsRemovalOnce(computer, use);
        if (!held || (computer.flags & keeperCallToArmsFlag)) return answer; // the native function kept the call
        const dk2::CObject *const banner = callBanner(computer, tag);
        const uint32_t after = banner ? model::objectState(*banner) : noBannerState;
        const bool slapped = banner && model::bannerSlapped(*banner) != 0;
        if (!callStands(computer) || !banner || bannerGoing(*banner)) {
            use.memory->callToArmsRemoval(computer, tag, before, after, slapped, Memory::CallRemoval::Taken, watch.repeats);
            watch = {};
            return answer;
        }
        if (!watch.lost || watch.tag != tag) {
            watch = {};
            watch.lost = true;
            watch.tag = tag;
            watch.firstLostTick = now;
        }
        if (now >= watch.firstLostTick && now - watch.firstLostTick < use.callToArmsConfirmTicks) {
            computer.flags |= keeperCallToArmsFlag;
            computer.cannotAttackCounter = cooldown;
            ++watch.repeats;
            watch.repeated = true;
            watch.lastRepeatTick = now;
            use.memory->callToArmsRemoval(computer, tag, before, after, slapped, Memory::CallRemoval::Repeated,
                watch.repeats);
        } else if (!watch.orphanReported) {
            watch.orphanReported = true;
            use.memory->callToArmsRemoval(computer, tag, before, after, slapped, Memory::CallRemoval::Orphaned,
                watch.repeats);
        }
        return answer;
    }
}

int aao::recon::testCallToArmsRemoval(MyComputerPlayer &computer, const Use &use) {
    if (use.army && use.memory) armyHoldsCall(computer, use); // [attack.army]
    if (use.armyCastAtFront && use.memory && armyKeepsCall(computer, use)) return 0; // both callers discard it
    if (use.callToArmsConfirmTicks && use.memory) return confirmedCallToArmsRemoval(computer, use);
    return callToArmsRemovalOnce(computer, use);
}

// The tick's attack planning and its four helpers. The helpers are reached only through the reconstructed
// planner; the original 004FAEF0 calls the original helpers. 004FADF0, 004FBD80 and 004FBDB0 have no C++ declaration in
// Flame and are called at their image address (imageDelta is 0 in the game) through a pointer of the listing's
// signature; 004FAC40 is Flame's free function CPlayer_4FAC40 (stdcall, six arguments; it returns the sum, not a player).
namespace {
    CRoom *exeFurthestRoom(MyComputerPlayer &computer) { // 004FADF0: a thiscall of the keeper without stack arguments
        using Furthest = CRoom *(__fastcall *)(MyComputerPlayer *, void *);
        return reinterpret_cast<Furthest>(0x004FADF0 + aao::recon::imageDelta)(&computer, nullptr);
    }
    void exeTilePosition(dk2::Vec3i &out, uint32_t x, uint32_t y) { // 004FBD80: a thiscall of the output, ret 8
        using Centre = void(__fastcall *)(dk2::Vec3i *, void *, uint32_t, uint32_t);
        reinterpret_cast<Centre>(0x004FBD80 + aao::recon::imageDelta)(&out, nullptr, x, y);
    }
    int32_t exeLevelThreat(const dk2::MyCreatureDataObj &definition, uint32_t level) { // 004FBDB0: of the definition
        using Threat = int32_t(__fastcall *)(const dk2::MyCreatureDataObj *, void *, uint32_t);
        return reinterpret_cast<Threat>(0x004FBDB0 + aao::recon::imageDelta)(&definition, nullptr, level);
    }
}

// The attack route is the route the planner handed to the route dig (task phase 7, next phase 4). The memory keeps which one it is
// (launched or resumed, the attacked player's number, the target), so the route dig can serve a launched route with the
// route planner, and the end of the route, wherever it happens (the route dig, the tick's task timeout), can return a
// tunnel that stored nothing.
namespace {
    using AttackEnd = aao::recon::Memory::AttackEnd;
    // The task phase bits of the keeper's flags (22 to 25) and the next phase (26 to 29); the route dig is phase 7, the
    // planner's routes go on to phase 4.
    constexpr unsigned taskShift = 22, nextTaskShift = 26, taskMask = 0xF, routeTask = 7, attackNextTask = 4;
    // +0x4B6 bits 11 to 14: the profile's BreachAtXPoints, the tunnels a keeper may dig to each player.
    constexpr unsigned breachPointsShift = 11, breachPointsMask = 0xF;
    // +0x4BA bits 0 to 3: the planner's nibble, the attacked player's number plus one of a launched tunnel.
    constexpr uint32_t attackNibble = 0xF;
    constexpr unsigned attackPlayers = 16, attackSlots = 8;

    void noteTunnelSlots(MyComputerPlayer &computer, uint16_t (&slots)[attackPlayers][attackSlots]) {
        for (unsigned number = 0; number < attackPlayers; ++number)
            for (unsigned slot = 0; slot < attackSlots; ++slot)
                slots[number][slot] = uint16_t(computer.enemyBreaches[number].tunnels[slot].startX);
    }

    void noteAttackRoute(MyComputerPlayer &computer, const aao::recon::Use &use,
                         const uint16_t (&slots)[attackPlayers][attackSlots]) {
        const uint32_t flags = computer.flags;
        if (((flags >> taskShift) & taskMask) != routeTask || ((flags >> nextTaskShift) & taskMask) != attackNextTask)
            return;
        aao::recon::Memory::AttackRoute route;
        const uint32_t nibble = uint32_t(computer.blibBlubBlob) & attackNibble;
        if (nibble) {
            route.launched = true;
            route.number = uint8_t(nibble - 1);
        } else {
            bool found = false;
            for (unsigned number = 0; number < attackPlayers && !found; ++number)
                for (unsigned slot = 0; slot < attackSlots && !found; ++slot)
                    if (slots[number][slot] != 0 && computer.enemyBreaches[number].tunnels[slot].startX == 0) {
                        route.number = uint8_t(number);
                        found = true;
                    }
            if (!found) return;
        }
        route.active = true;
        route.targetX = computer.digRoomAtX;
        route.targetY = computer.digRoomAtY;
        route.startX = computer.digRoomAtCurrentX;
        route.startY = computer.digRoomAtCurrentY;
        route.startTick = computer.world->getGameTick();
        use.memory->attackRoute(computer) = route;
        use.memory->attackRouteStarted(computer, route, computer.enemyBreaches[route.number].tunnelsLeft);
    }

    bool attackRouteNow(MyComputerPlayer &computer, const aao::recon::Use &use) {
        if (!use.memory || !(use.attackRoutePlanner || use.attackRefund)) return false;
        const aao::recon::Memory::AttackRoute &route = use.memory->attackRoute(computer);
        const uint32_t flags = computer.flags;
        return route.active && ((flags >> taskShift) & taskMask) == routeTask &&
            ((flags >> nextTaskShift) & taskMask) == attackNextTask && computer.digRoomAtX == route.targetX &&
            computer.digRoomAtY == route.targetY;
    }

    // The end of the attack route. Success: a launched route stored its tunnel; a resumed tunnel arrived at its target.
    // Any other end with failed_route_refund returns one tunnel to the attacked player's budget (never above the
    // profile's BreachAtXPoints), clears the planner's nibble of a launched route (the native route dig leaves it set)
    // and sets the attack pause: the native pause times the failed routes in a row against that player (the back-off,
    // at most attackBackoffLimit times). A stored tunnel or an arrival resets the count, so the enemy is never given up.
    void endAttackRoute(MyComputerPlayer &computer, const aao::recon::Use &use, AttackEnd end) {
        aao::recon::Memory::AttackRoute &record = use.memory->attackRoute(computer);
        if (!record.active) return;
        const aao::recon::Memory::AttackRoute route = record;
        record = {};
        const bool success = route.launched ? end == AttackEnd::TunnelStored : end == AttackEnd::Arrived;
        unsigned &failures = use.memory->attackFailures(computer, route.number);
        if (end == AttackEnd::TunnelStored || end == AttackEnd::Arrived) failures = 0;
        uint8_t &left = computer.enemyBreaches[route.number & attackNibble].tunnelsLeft;
        bool refunded = false;
        unsigned pause = 0;
        if (!success && use.attackRefund) {
            // A route given up for guards is no failure of the route (no back-off), as an objective's is not.
            if (end != AttackEnd::Arrived && end != AttackEnd::Guarded) ++failures;
            const unsigned after = aao::recon::attackRefundBudget(left, (computer.flags2 >> breachPointsShift) & breachPointsMask);
            refunded = after != left;
            left = uint8_t(after);
            if (route.launched) computer.blibBlubBlob = int(uint32_t(computer.blibBlubBlob) & ~attackNibble);
            pause = aao::recon::attackRetryPause(computer.waitBeforeAttackingAgain, failures);
            // [attack] use_open_route: a launched route that arrived found the way open. The tunnel is returned, but
            // nothing failed: the army may go at once.
            if (use.attackOpenRoute && route.launched && end == AttackEnd::Arrived) {
                pause = 0;
                auto &state = use.memory->development(computer);
                // Under the frontline rule an arrived route is no open way by itself (its ground may be
                // unclaimed, its bridges unfinished): the front test decides (attackWayOpen).
                if (!use.armyDropInSight) {
                    state.frontKnown = true;
                    state.frontTick = computer.world->getGameTick();
                    report(computer, use, "MILITARY_POLICY", "ATTACK_WAY_OPEN", true, route.number,
                        "policy=use_open_route source=route attacked_player=%u target_x=%u target_y=%u",
                        unsigned(route.number), unsigned(route.targetX), unsigned(route.targetY));
                }
            }
            computer.cannotAttackCounter = int(pause);
        }
        // The route's cursor arrived; until the keeper has a frontline its work is unfinished.
        if (end == AttackEnd::Arrived && use.attackResumeFirst && use.armyDropInSight) {
            auto &work = use.memory->development(computer).attackWork;
            const uint32_t now = computer.world->getGameTick();
            if (!work.active) {
                work = {};
                work.active = true;
                work.tick = work.progressTick = now;
            }
            work.number = route.number;
            report(computer, use, "MILITARY_POLICY", "ATTACK_ROUTE_WORK_PENDING", false, 0,
                "policy=resume_first_tunnel attacked_player=%u kind=%s target_x=%u target_y=%u stall_ticks=%u",
                unsigned(route.number), route.launched ? "launch" : "resume", unsigned(route.targetX),
                unsigned(route.targetY), use.expansionStallTicks);
        }
        use.memory->attackRouteEnded(computer, route, end, refunded, left, failures, pause);
    }

    uint16_t playerTagOfNumber(MyComputerPlayer &computer, unsigned number) {
        unsigned walked = 0;
        for (CPlayer *player = static_cast<CPlayer *>(dk2::sceneObjects[computer.cplayer->plist->allocatedList]);
             player && walked < 32; player = static_cast<CPlayer *>(dk2::sceneObjects[player->nextIdx]), ++walked)
            if (player->playerNumber == number) return player->f0_tagId;
        return 0;
    }
}

unsigned aao::recon::attackRetryPause(unsigned waitBeforeAttackingAgain, unsigned failures) {
    const unsigned factor = failures < 1 ? 1 : failures > attackBackoffLimit ? attackBackoffLimit : failures;
    return (waitBeforeAttackingAgain << 2) * factor;
}

unsigned aao::recon::attackRefundBudget(unsigned left, unsigned profile) {
    return left < profile ? left + 1 : left;
}

void aao::recon::attackRouteTimedOut(MyComputerPlayer &computer, const Use &use) {
    if (attackRouteNow(computer, use)) endAttackRoute(computer, use, AttackEnd::TimedOut);
}

int aao::recon::planAttack(MyComputerPlayer &computer, const Use &use) {
    // The route the planner hands to the route dig is noted, launched (its nibble
    // set) or resumed. A resumed tunnel is told by the slot the planner cleared: the tunnel slots are looked at before.
    // [attack] use_open_route: while a way to the enemy is open no other route is dug.
    if (use.attackOpenRoute && attackWayOpen(computer, use)) return 0;
    if (attackWorkPending(computer, use)) return 0; // the last route's work is finished first
    const bool watch = use.memory && (use.attackRoutePlanner || use.attackRefund);
    uint16_t slots[16][8] = {};
    if (watch) noteTunnelSlots(computer, slots);
    const int answer = use.attackPlanning ? attackPlanning(computer, use) : computer.fun_4FAEF0();
    if (watch && answer) noteAttackRoute(computer, use, slots);
    // The next attack is preceded by a check of the objectives ranked before it (expansionBeforeAttack).
    if (answer && use.memory && use.attackRank) use.memory->attackOrder(computer).assessed = false;
    return answer;
}

CRoom *aao::recon::findFurthestRoom(MyComputerPlayer &computer, const Use &use) {
    return use.furthestRoom ? furthestRoom(computer) : exeFurthestRoom(computer);
}

void aao::recon::positionOfTile(dk2::Vec3i &out, uint32_t x, uint32_t y, const Use &use) {
    if (use.tilePosition) tilePosition(out, x, y);
    else exeTilePosition(out, x, y);
}

int32_t aao::recon::threatOfLevel(const dk2::MyCreatureDataObj &definition, uint32_t level, const Use &use) {
    return use.levelThreat ? levelThreat(definition, level) : exeLevelThreat(definition, level);
}

int32_t aao::recon::measureLocalStrength(CPlayer *player, int32_t x, int32_t y, int32_t z, int32_t radius, int32_t traps,
                                         const Use &use) {
    if (use.localStrength) return localStrength(player, x, y, z, radius, traps);
    return int32_t(reinterpret_cast<uintptr_t>(dk2::CPlayer_4FAC40(player, x, y, z, radius, traps)));
}

// Every behaviour control and policy value keeps its default (the native policy), so the readiness test 004FAB10 and
// the researcher room 004FA8D0 decide for the planner as the originals do under the native planner; only their choice
// of implementation is passed on. They
// read no other entry: 004FAB10 calls only the level grant 0048B120, and 004FA8D0 no reconstructed function.
aao::recon::Use aao::recon::plannerCallees(const Use &use) {
    Use callees;
    callees.armyReadiness = use.armyReadiness;
    callees.researcherRoom = use.researcherRoom;
    callees.levelGrant = use.levelGrant;               // the level grant controls
    callees.levelGrantToLevel = use.levelGrantToLevel; // the level grant controls
    return callees;
}

aao::recon::Use aao::recon::plannerResearcher(const Use &use) {
    Use callees = plannerCallees(use);
    if (!use.memory || !(use.trainToLevel || use.army)) return callees; // the native policy holds nobody
    callees.memory = use.memory;
    callees.trainToLevel = use.trainToLevel;
    callees.army = use.army;
    callees.armyMinimumLevel = use.armyMinimumLevel;
    callees.armyMinimumHealthPercent = use.armyMinimumHealthPercent;
    callees.armyRedeployTicks = use.armyRedeployTicks;
    callees.armyHandRedeployTicks = use.armyHandRedeployTicks;
    return callees;
}

// The message handler's two threat readers. They are reached only through the reconstructed handler (the
// original 004FA400 calls the originals); 004FA000 takes the message pointer as a dword (Flame declares an int).
int aao::recon::readPositionThreat(MyComputerPlayer &computer, dk2::MyPlayerMessage *message, const Use &use) {
    return use.positionThreat ? positionThreat(computer, message, use) : computer.calcThreatLevel(message);
}

int aao::recon::readRoomThreat(MyComputerPlayer &computer, dk2::MyPlayerMessage *message, const Use &use) {
    return use.roomThreat ? roomThreat(computer, message, use)
                          : computer.fun_4FA000(int(reinterpret_cast<intptr_t>(message)));
}

// The tick's battle step. The tick pushes its budget as a dword and keeps the low byte of the answer.
int aao::recon::stepBattle(MyComputerPlayer &computer, int actionsLeft, const Use &use) {
    battleHealsPit = use.pitHeal; // [training] combat_pit_heal: read by the Heal target walk
    return use.battleStep ? battleStep(computer, actionsLeft, use) : computer.def_503060(actionsLeft);
}

// 004F93B0. Chooses the next room: the first room of the profile's order that is available to build (availability 3)
// and that the keeper does not have; otherwise the special token 0xE5 when some room is in availability state 2;
// otherwise the Portal token 3 with "all rooms built". Positions 16..26 of the scan are the room types 16..26.
//
// DEFECT kept: the two scans read the room order at different offsets. The first reads +0x4C5+i (order entries
// 0..14), the second +0x4C6+i (entries 1..14, then the byte after the order, the "special find chance").
//
// Policy Use::guardInOrder: a Guard Room of the order is chosen in either scan like any room
// while fewer Guard Rooms than the maximum stand (guardRoomPassedOver), in place of the two tests "the keeper has one" and
// "never selected" (the positions 16..26 stand for the types 16..26, never for the Guard Room). Without the policy the
// selection is the original.
int aao::recon::roomSelection(MyComputerPlayer &computer, const Use &use) {
    if (computer.flags & nextRoomSet) return 0;

    const uint8_t *const profile = raw(computer);
    for (uint8_t index = 1; index <= 26; ++index) {
        const uint8_t room = index <= 15 ? profile[0x4C5 + index] : index;
        if (!room) continue;
        if (computer.cplayer->fun_4BAB20(room) != 3) continue;
        CRoom *existing;
        if (use.guardInOrder && room == 9) {
            if (guardRoomPassedOver(computer, use)) continue;
        } else {
            if (computer.cplayer->findRoomOfType(char(room), &existing)) continue;
            if (neverSelected(room)) continue;
        }
        if (room == (computer.currentRoomToBuild & 0x7F)) continue;
        computer.nextRoomToBuild = room;
        computer.flags |= nextRoomSet;
        break;
    }

    if (!(computer.flags & nextRoomSet)) {
        for (uint8_t index = 1; index <= 26; ++index) {
            const uint8_t room = index <= 15 ? profile[0x4C6 + index] : index;
            if (!room) continue;
            if (computer.cplayer->fun_4BAB20(room) != 2) continue;
            CRoom *existing;
            if (use.guardInOrder && room == 9) { // the Guard Room of the order: as in the first scan
                if (guardRoomPassedOver(computer, use)) continue;
            } else {
                if (computer.cplayer->findRoomOfType(char(room), &existing)) continue;
                if (neverSelected(room)) continue;
            }
            if (room == (computer.currentRoomToBuild & 0x7F)) continue;
            computer.nextRoomToBuild = 0xE5;
            computer.flags |= nextRoomSet;
            break;
        }
    }

    if (!(computer.flags & nextRoomSet)) {
        computer.nextRoomToBuild = 3;
        computer.flags |= nextRoomSet | allRoomsBuilt;
        return 0;
    }
    return 1;
}

// 004FC690. Takes the selected room and starts its task:
//   - Portal tokens (3, 0x19): the nearest neutral Portal inside the build area, claimed from the keeper's nearest
//     room (task phase 7) when it is in range of the Heart or 004FC3B0 accepts it;
//   - any other room: first a neutral room of that type that can be claimed the same way; otherwise the price test
//     (room price x room area against the keeper's gold; too expensive starts the gold dig, task phase 5); otherwise
//     the site search (task phase 1) from the "ideal neighbour" room, a random room or the Heart.
//
// DEFECTS kept:
//   - the ideal neighbour table is indexed by the whole build token. An expansion token (bit 0x80) and the special
//     token 0xE5 index past its 27 entries into the data that follows (004FCA9A);
//   - the neutral room search receives the whole token as the room type, including bit 0x80 (004FC784).
void aao::recon::roomPlanning(MyComputerPlayer &computer, const Use &use) {
    const uint32_t heartRange =
        (uint32_t(computer.neutralRoomRangeFromHeart) * uint32_t(computer.neutralRoomRangeFromHeart)) << 12;

    dk2::Vec3i from;
    from.x = 0;
    from.y = 0;
    from.z = 0;
    {
        dk2::Pos2us *const first = computer.cplayer->getDungeonHeartPosition();
        dk2::Pos2us *const second = computer.cplayer->getDungeonHeartPosition();
        from.y = int(tileCentre(first->y));
        from.x = int(tileCentre(second->x));
        from.z = 0;
    }

    // Policy Use::freeRoomTiles = false. A plot whose tile build stopped at a tile the keeper could not pay is resumed
    // before anything new is planned. A room request (message 41 or 42) that occupies the next-room slot and the Portal
    // check the slot holds after every plan go first (permitted requests, then an unfinished plot, then the configured
    // order). The plot resumes when the keeper holds
    // the price of its next tile; until then the planning behaves as its price test does for a room it cannot pay.
    if (!use.freeRoomTiles && use.memory && !(computer.flags & nextRoomSet)) {
        Memory::Plot &plot = use.memory->plot(computer);
        if (plot.held) {
            const uint32_t price = tilePrice(computer, plot.token);
            if (price <= uint32_t(computer.cplayer->money)) {
                computer.currentRoomToBuild = plot.token;
                computer.digRoomAtX = plot.startX;
                computer.digRoomAtY = plot.startY;
                computer.digRoomAtCurrentX = plot.cursorX;
                computer.digRoomAtCurrentY = plot.cursorY;
                computer.digDX = char(plot.stepX);
                computer.digDY = char(plot.stepY);
                computer.innerLoopXOrY = plot.rowFirst;
                computer.maxX = char(plot.extentX);
                computer.maxY = char(plot.extentY);
                plot.held = false;
                use.memory->plotEvent(computer, Memory::PlotEvent::Resumed, plot, price);
                computer.taskTimeCounter = 0;
                computer.flags = (computer.flags & 0xFC3FFFFF) | 0xC00000; // phase 3, the tile build
                return;
            }
            use.memory->plotEvent(computer, Memory::PlotEvent::Waiting, plot, price);
            if (goldTasksPending(computer, use)) { // the batch, when gold_mark_batch_tiles is set
                if (use.reportPriceBlock) use.memory->roomPriceBlocked(computer);
                return;
            }
            bool passedOver;
            const uint8_t *const deposit = goldDepositSlot(computer, use, passedOver);
            std::memcpy(&computer.digRoomAtX, deposit, 2);
            std::memcpy(&computer.digRoomAtY, deposit + 2, 2);
            computer.currentGoldArea = 0;
            scanGoldDeposits(computer, use);
            goldTargetTaken(computer, use, passedOver, 'P');
            computer.taskTimeCounter = 0;
            computer.flags = (computer.flags & 0xFD7FFFFF) | 0x1400000;
            return;
        }
    }

    computer.currentRoomToBuild = 0;
    selectRoom(computer, use);
    if (!(computer.flags & nextRoomSet)) {
        // 004FCE4A. Not reachable with the original selection, which always leaves the flag set.
        selectRoom(computer, use);
        computer.taskTimeCounter = 0;
        computer.flags &= 0xFC3FFFFF;
        return;
    }

    computer.currentRoomToBuild = computer.nextRoomToBuild;
    if (computer.nextRoomToBuild == 3) computer.flags &= ~nextRoomSet;
    else computer.nextRoomToBuild = 3;

    const uint8_t type = computer.currentRoomToBuild & 0x7F;
    // [rooms.construction] guard_room = false: a Guard Room token (scheduled before the switch acted, or
    // by a saved game) lapses; the slot keeps the Portal token the lines above left in it.
    if (!use.guardRoomConstruction && type == 9) {
        if (use.memory)
            use.memory->roomRequest(computer, 0, computer.currentRoomToBuild, Memory::Request::GuardRoomDisabled);
        computer.currentRoomToBuild = 0;
        computer.taskTimeCounter = 0;
        return;
    }
    if (type == 3 || type == 0x19) {
        // Under the expansion step the Portals are its objective, and only it decides on them: the token lapses as it
        // does natively when the neutral player has no Portal.
        if (use.expansion) {
            computer.taskTimeCounter = 0;
            computer.flags &= 0xFC3FFFEF;
            return;
        }
        // 004FCBD8: a neutral Portal.
        CPlayer *const neutral = static_cast<CPlayer *>(dk2::sceneObjects[dk2::g_neutralPlayerId]);
        CRoom *target = nullptr;
        neutral->fun_4C61C0(3, &from, reinterpret_cast<void ***>(&target), 0);
        if (!target) neutral->fun_4C61C0(0x19, &from, reinterpret_cast<void ***>(&target), 0);
        if (!target) {
            computer.taskTimeCounter = 0;
            computer.flags &= 0xFC3FFFEF;
            return;
        }
        const uint32_t targetTile = load32(&target->centrePos);
        if (!insideBuildArea(computer, int(targetTile & 0xFFFF), int(targetTile >> 16))) return;

        computer.taskTimeCounter = 0;
        const uint32_t claiming = (computer.flags & 0xD1FFFFFD) | 0x11C00000;
        computer.flags = claiming;
        store32(&computer.digRoomAtX, load32(&target->centrePos));
        from.z = 0;
        from.x = int(tileCentre(target->firstSlab.x));
        from.y = int(tileCentre(target->firstSlab.y));

        const uint32_t tile = load32(&target->centrePos);
        CRoom *const nearest = nearestOwnRoom(computer, int(tile & 0xFFFF), int(tile >> 16));
        if (!nearest) {
            computer.flags = claiming & 0xFC3FFFEF;
            computer.taskTimeCounter = 0;
            return;
        }
        store32(&computer.digRoomAtCurrentX, load32(&nearest->centrePos));
        const uint32_t start = load32(&nearest->centrePos);
        const int dx = absolute(int(uint32_t(from.x) - tileCentre(start & 0xFFFF)));
        const int dy = absolute(int(uint32_t(from.y) - tileCentre(start >> 16)));
        if (fixedSquare(dy) + fixedSquare(dx) <= heartRange) return;
        if (findClaimRouteTile(computer, int(load32(&computer.digRoomAtX)),
                2 * int(computer.neutralRoomRangeFromClaimedArea) + 3, &computer.digRoomAtCurrentX, use))
            return;
        computer.flags &= 0xFC3FFFEF;
        computer.taskTimeCounter = 0;
        return;
    }

    // 004FC742: a neutral room of the type to claim.
    {
        dk2::Pos2us *const first = computer.cplayer->getDungeonHeartPosition();
        dk2::Pos2us *const second = computer.cplayer->getDungeonHeartPosition();
        from.y = int(tileCentre(first->y));
        from.x = int(tileCentre(second->x));
        from.z = 0;
    }
    CPlayer *const neutral = static_cast<CPlayer *>(dk2::sceneObjects[dk2::g_neutralPlayerId]);
    CRoom *found;
    // [rooms.placement] neutral_room_claim_ticks: a claim given up is not asked again.
    if (!neutralClaimGivenUp(computer, use, false) &&
        neutral->fun_4C61C0(computer.currentRoomToBuild, &from, reinterpret_cast<void ***>(&found), 0)) {
        const uint32_t foundTile = load32(&found->centrePos);
        const int x = int(foundTile & 0xFFFF), y = int(foundTile >> 16);
        if (insideBuildArea(computer, x, y)) {
            CRoom *const nearest = nearestOwnRoom(computer, x, y);
            if (nearest) {
                dk2::Pos2us start;
                store32(&start, load32(&nearest->centrePos));
                const int range = 2 * int(computer.neutralRoomRangeFromClaimedArea) + 3;
                const int dx = absolute(int(uint32_t(from.x) - tileCentre(uint32_t(x))));
                const int dy = absolute(int(uint32_t(from.y) - tileCentre(uint32_t(y))));
                if ((fixedSquare(dy) + fixedSquare(dx) < heartRange ||
                     findClaimRouteTile(computer, int(load32(&found->centrePos)), range, &start.x, use)) &&
                    !neutralClaimGivenUp(computer, use, true)) { // the claim is wanted: its clock runs
                    if (computer.cplayer->taskStack->numberInTaskList[1] != 0) return;
                    computer.flags = (computer.flags & 0xD1FFFFFD) | 0x11C00000;
                    computer.taskTimeCounter = 0;
                    store32(&computer.digRoomAtX, foundTile);
                    store32(&computer.digRoomAtCurrentX, load32(&start));
                    return;
                }
            }
        }
    }

    // 004FC965: the price test.
    uint32_t price = 0;
    if (computer.currentRoomToBuild != 0xE5) {
        dk2::MyRoomDataObj *const data =
            computer.world->v_f98_50D0B0_getMyRoomDataObj(computer.currentRoomToBuild & 0x7F);
        if (use.initialTilesPercent >= 100) {
            price = uint32_t(data->moneyCost) * uint32_t(computer.defaultRoomSize);
        } else { // the initial share of the room's tiles
            const uint32_t tiles = initialTiles(uint32_t(computer.defaultRoomSize), use.initialTilesPercent);
            price = uint32_t(data->moneyCost) * tiles;
            const uint32_t full = uint32_t(data->moneyCost) * uint32_t(computer.defaultRoomSize);
            if (use.memory && price <= uint32_t(computer.cplayer->money) && full > uint32_t(computer.cplayer->money))
                use.memory->initialShareAdmitted(computer, full, price, tiles);
        }
    }
    if (price > uint32_t(computer.cplayer->money)) {
        if (goldTasksPending(computer, use)) { // the batch, when gold_mark_batch_tiles is set
            if (use.reportPriceBlock && use.memory) use.memory->roomPriceBlocked(computer); // reported
            return;
        }
        bool passedOver; // the native slot under the native policy
        const uint8_t *const deposit = goldDepositSlot(computer, use, passedOver);
        std::memcpy(&computer.digRoomAtX, deposit, 2);
        std::memcpy(&computer.digRoomAtY, deposit + 2, 2);
        computer.currentGoldArea = 0;
        scanGoldDeposits(computer, use); // 004FC9D1: 00501C10
        goldTargetTaken(computer, use, passedOver, 'P');
        computer.taskTimeCounter = 0;
        computer.flags = (computer.flags & 0xFD7FFFFF) | 0x1400000;
        return;
    }

    // 004FC9F0: an expansion needs an existing room of the type that 004FBE00 accepts.
    if (computer.currentRoomToBuild != 0xE5 && (computer.currentRoomToBuild & 0x80)) {
        CRoom *existing;
        if (use.heartCentred || (use.localTreasury && (computer.currentRoomToBuild & 0x7F) == 1)) {
            // The expansion goes to the room of the type nearest the Heart (the main room; never a local
            // Treasury), not to a random one. A room that cannot grow leaves the new-room search below, as natively.
            existing = roomNearestHeart(computer, uint8_t(computer.currentRoomToBuild & 0x7F));
            if (!existing || !expandRoomChecked(computer, existing, use)) {
                computer.currentRoomToBuild &= 0x7F;
            } else if (use.memory) {
                const uint32_t centre = load32(&existing->centrePos);
                use.memory->placement(computer, Memory::Placement::ExpansionNearest, computer.currentRoomToBuild,
                    centre & 0xFFFF, centre >> 16, 0, 0, 0);
            }
        } else if (!computer.cplayer->findRoomOfType(char(computer.currentRoomToBuild & 0x7F), &existing) ||
            !expandRoomChecked(computer, existing, use))
            computer.currentRoomToBuild &= 0x7F;
    }

    // 004FCA24: start the site search unless a task is running.
    if (computer.flags & 0x3C00000) return;
    computer.flags = (computer.flags & 0xFC7FFFFF) | 0x400000;
    computer.taskTimeCounter = 0;
    // [rooms.placement] heart_centred: the site search phase looks from every room of the keeper in
    // every direction, so no start room or direction is drawn here; the cursor holds the Heart tile until then.
    if (use.heartCentred && use.roomSiteSelection) {
        searchFromHeart(computer);
        return;
    }
    uint32_t direction;
    if (computer.currentRoomToBuild > 5) {
        const uint32_t roll = dk2::randomInt(3, &computer.world->gameSeed,
            reinterpret_cast<const char *>(imageBytes(sourceFileName)), 0xCBE);
        direction = roll + ((computer.flags >> 12) & 3) - 1;
    } else {
        direction = (computer.flags >> 10) & 3;
    }
    computer.flags = (computer.flags & ~0x300u) | ((direction & 3) << 8);

    const uint8_t ideal = *imageBytes(idealNeighbourTable + computer.currentRoomToBuild);
    CRoom *room;
    if (!(computer.buildFlags & 0x40) && ideal != 0) {
        if (computer.cplayer->findRoomOfType(char(ideal), &room)) {
            store32(&computer.digRoomAtCurrentX, load32(&room->centrePos));
            return;
        }
        if (!computer.cplayer->fun_4C63D0(reinterpret_cast<dk2::CTag **>(&room))) {
            searchFromHeart(computer);
            return;
        }
        if (room->typeId == 8) {
            // 004FCAF7: up to ten more draws while the drawn room is a Wooden Bridge.
            for (int retries = 10; retries != 0;) {
                computer.cplayer->fun_4C63D0(reinterpret_cast<dk2::CTag **>(&room));
                --retries;
                if (room->typeId != 8) break;
            }
            if (room->typeId == 8) {
                searchFromHeart(computer);
                return;
            }
        }
        store32(&computer.digRoomAtCurrentX, load32(&room->centrePos));
        return;
    }
    if (computer.cplayer->fun_4C63D0(reinterpret_cast<dk2::CTag **>(&room))) {
        store32(&computer.digRoomAtCurrentX, load32(&room->centrePos));
        return;
    }
    searchFromHeart(computer);
}

// 005012A0. Looks for a room site from a tile, in the keeper's current search direction:
//   1. walks forward over tiles that carry a dig or claim task (task lists 1, 2) or a room, at most 2 x side steps;
//   2. requires the tile reached to be in the map and not solid rock, and steps over the configured gap;
//   3. tests a side x side square beside that tile (free terrain, or own unroomed ground) and the "openness" of
//      its border;
//   4. when side x side is smaller than the area asked for, tests one more row or column.
// On success it writes the dig plan (+0x72, +0x76, +0x82, +0x86, +0x8F..+0x95) and tests it against the build area.
//
// DEFECTS kept:
//   - the sideways shift before the square adds the y step to x and the x step to y (005014DE);
//   - with no gap configured (build flags & 0x3C == 0) the extra row is tested but never recorded (00501934);
//   - a failed extra row repeats the whole search from the shifted tile with the same direction (00501B1F);
//   - the extra row's openness divides by the side, which the original does not guard against zero.
int aao::recon::roomSiteSearch(MyComputerPlayer &computer, int position, int area, char sideArgument) {
    int x = position & 0xFFFF;
    int y = int((uint32_t(position) >> 16) & 0xFFFF);
    const uint32_t direction = (computer.flags >> 8) & 3;
    dk2::Pos2us tile;

    // 1 when the tile counts as open ground for the border: a dig or claim task, or 00509200 returns 0.
    const auto open = [&](int tileX, int tileY) -> int {
        tile.x = uint16_t(tileX);
        tile.y = uint16_t(tileY);
        const uint8_t task = computer.cplayer->taskStack->sub_508290(&tile.x);
        if (task == 1 || task == 2) return 1;
        return computer.world->v_sub_509200(tileX, tileY) == 0;
    };
    // Solid rock for the search: terrain flag 1 without flag 8 (the getter is called for each test).
    const auto solid = [&](int tileX, int tileY) -> bool {
        if (!(computer.world->v_sub_509450(tileX, tileY)->_flags & 1)) return false;
        return !(computer.world->v_sub_509450(tileX, tileY)->_flags & 8);
    };

    for (;;) { // 005012D7
        if (direction >= 4) return 0;
        const int8_t *const step = reinterpret_cast<const int8_t *>(imageBytes(searchDirectionTable)) + direction * 4;
        const int stepX = step[0], stepY = step[1], signX = step[2], signY = step[3];
        const int side = sideArgument;
        int steps = side * 2;

        int walkX = x, walkY = y;
        tile.x = uint16_t(walkX);
        tile.y = uint16_t(walkY);
        uint8_t task = computer.cplayer->taskStack->sub_508290(&tile.x);
        if (computer.world->v_testCoordsInBounds_509090(uint32_t(walkX), uint32_t(walkY))) {
            for (;;) { // 0050135A
                if (steps == 0) break;
                if (task != 1 && task != 2 &&
                    (computer.world->v_getMapElem(walkX, walkY)->_roomIdFFF & 0xFFF) == 0)
                    break;
                --steps;
                walkX += stepX;
                tile.x = uint16_t(walkX);
                walkY += stepY;
                tile.y = uint16_t(walkY);
                task = computer.cplayer->taskStack->sub_508290(&tile.x);
                if (!computer.world->v_testCoordsInBounds_509090(uint32_t(walkX), uint32_t(walkY))) break;
            }
            x = walkX;
            y = walkY;
        }
        if (steps == 0) return 0;
        if (!computer.world->v_testCoordsInBounds_509090(uint32_t(x), uint32_t(y))) return 0;
        walkX = x;
        walkY = y;
        if (solid(walkX, walkY)) return 0;

        store32(&computer.joinPathEndX, uint32_t(position));
        if (computer.buildFlags & 0x3C) { // 0050143E: the gap between rooms
            int gap = 0;
            if (int8_t((computer.buildFlags >> 2) & 0xF) > 0) {
                do {
                    walkY += stepY;
                    walkX += stepX;
                    if (!computer.world->v_testCoordsInBounds_509090(uint32_t(walkX), uint32_t(walkY))) return 0;
                    if (solid(walkX, walkY)) return 0;
                    ++gap;
                } while (gap < int((computer.buildFlags >> 2) & 0xF));
            }
        }
        tile.x = uint16_t(walkX);
        tile.y = uint16_t(walkY);
        store32(&computer.joinPathStartX, load32(&tile));
        computer.squaresCurrent = 0;
        const int half = side / 2;
        walkX += stepY * half;
        walkY += stepX * half;
        x = walkX;
        y = walkY;

        bool blocked = false;
        // 0050150E: the square itself.
        if (side > 0) {
            int row = 0;
            do {
                if (blocked) break;
                int columnX = x;
                int column = 0;
                if (side > 0) {
                    for (;;) { // 00501532
                        bool usable = computer.world->v_testCoordsInBounds_509090(uint32_t(columnX),
                            uint32_t(walkY)) != 0;
                        if (usable) {
                            tile.x = uint16_t(columnX);
                            tile.y = uint16_t(walkY);
                            computer.cplayer->taskStack->sub_508290(&tile.x);
                            const dk2::CMap &map = computer.world->cmap;
                            const dk2::MyMapElement *const element = map.mapElements + (map.width * walkY + columnX);
                            const dk2::MyTerrainDataObj *const terrain =
                                dk2::g_MyTerrainDataObj_arr[element->arr6DA4A8_idx];
                            if (!(terrain->_flags & 8) && (terrain->f1CB & 1) != 1)
                                usable = (uint16_t(element->_playerIdFFF) & 0xFFF) == computer.cplayer->f0_tagId &&
                                         (element->_roomIdFFF & 0xFFF) == 0;
                        }
                        if (!usable) { // 005015D5
                            row = side;
                            blocked = true;
                            break;
                        }
                        columnX += signX;
                        ++column;
                        if (!(column < side)) break;
                    }
                }
                walkY += signY;
                ++row;
            } while (row < side);
        }

        if (!blocked) { // 00501605: the border of the square
            const int left = x - signX;
            int total = 0, openTiles = 0;
            if (side > 0) {
                total = side;
                int tileY = y;
                for (int count = side; count != 0; --count) {
                    openTiles += open(left, tileY);
                    tileY += signY;
                }
            }
            if (side > 0) {
                const int right = signX * side + x;
                total += side;
                int tileY = y;
                for (int count = side; count != 0; --count) {
                    openTiles += open(right, tileY);
                    tileY += signY;
                }
            }
            const int wide = side + 2;
            if (wide > 0) {
                const int top = y - signY;
                total += wide;
                int tileX = left;
                for (int count = wide; count != 0; --count) {
                    openTiles += open(tileX, top);
                    tileX += signX;
                }
            }
            if (wide > 0) {
                const int bottom = signY * side + y;
                total += wide;
                int tileX = left;
                for (int count = wide; count != 0; --count) {
                    openTiles += open(tileX, bottom);
                    tileX += signX;
                }
            }
            if (total == 0) blocked = true;
            else if ((computer.buildFlags & 0x3C) && openTiles * 100 / total > int(computer.openness)) blocked = true;
        }
        if (blocked) return 0;

        // 00501803: the plan.
        const int8_t sideByte = int8_t(sideArgument);
        const int8_t squares = int8_t(sideByte * sideByte);
        tile.x = uint16_t(x);
        tile.y = uint16_t(y);
        computer.squaresCurrent = squares;
        store32(&computer.digRoomAtX, load32(&tile));
        if (int(squares) >= area) { // 00501B2B
            computer.squaresTarget = squares;
            computer.squaresCurrent = 0;
            store32(&computer.digRoomAtCurrentX, 0);
            computer.digDX = char(signX);
            computer.digDY = char(signY);
            computer.maxX = sideByte;
            computer.maxY = sideByte;
            computer.innerLoopXOrY = 1;
            break;
        }

        // 0050183D: one more row or column.
        int8_t extraX = 0, extraY = 0;
        if (stepX != 0) {
            const int edgeX = signX * side + x;
            int tileY = y;
            if (side > 0) {
                for (int count = side; count != 0; --count) {
                    tile.x = uint16_t(edgeX);
                    tile.y = uint16_t(tileY);
                    const uint8_t edgeTask = computer.cplayer->taskStack->sub_508290(&tile.x);
                    if (edgeTask == 1 || edgeTask == 2) blocked = true;
                    else if (!(computer.world->v_sub_509450(edgeX, tileY)->_flags & 8)) blocked = true;
                    tileY += signY;
                }
            }
            if (!blocked) {
                const int borderX = (side + 1) * signX + x;
                int count = 0, openTiles = 0;
                tileY = y;
                if (side > 0) {
                    count = side;
                    for (int left = side; left != 0; --left) {
                        openTiles += open(borderX, tileY);
                        tileY += signY;
                    }
                }
                if (computer.buildFlags & 0x3C) {
                    if (openTiles * 100 / count > int(computer.openness)) blocked = true;
                    computer.squaresCurrent = char(computer.squaresCurrent + sideByte);
                    extraX = 1;
                }
            }
        } else {
            const int edgeY = signY * side + y;
            int tileX = x;
            if (side > 0) {
                for (int count = side; count != 0; --count) {
                    tile.x = uint16_t(tileX);
                    tile.y = uint16_t(edgeY);
                    const uint8_t edgeTask = computer.cplayer->taskStack->sub_508290(&tile.x);
                    if (edgeTask == 1 || edgeTask == 2) blocked = true;
                    else if (!(computer.world->v_sub_509450(tileX, edgeY)->_flags & 8)) blocked = true;
                    tileX += signX;
                }
            }
            if (!blocked) {
                const int borderY = (side + 1) * signY + y;
                int count = 0, openTiles = 0;
                tileX = x;
                if (side > 0) {
                    count = side;
                    for (int left = side; left != 0; --left) {
                        openTiles += open(tileX, borderY);
                        tileX += signX;
                    }
                }
                if (computer.buildFlags & 0x3C) {
                    if (openTiles * 100 / count > int(computer.openness)) blocked = true;
                    computer.squaresCurrent = char(computer.squaresCurrent + sideByte);
                    extraY = 1;
                }
            }
        }
        if (!blocked) { // 00501ABA
            computer.squaresTarget = computer.squaresCurrent;
            store32(&computer.digRoomAtCurrentX, 0);
            computer.digDX = char(signX);
            computer.digDY = char(signY);
            computer.maxX = char(extraX + sideByte);
            computer.squaresCurrent = 0;
            computer.maxY = char(extraY + sideByte);
            computer.innerLoopXOrY = 1;
            break;
        }
        // 00501B1F: search again from the tile reached.
    }

    // 00501B81: both corners of the plan must lie inside the build area.
    const int farX = int(computer.digDX) * int(computer.maxX) + int(computer.digRoomAtX);
    const int farY = int(computer.digDY) * int(computer.maxY) + int(computer.digRoomAtY);
    if (!insideBuildArea(computer, int(computer.digRoomAtX), int(computer.digRoomAtY))) return 0;
    if (farX < computer.maxBuildArea.minX || farX > computer.maxBuildArea.maxX ||
        farY > computer.maxBuildArea.maxY || farY < computer.maxBuildArea.minY)
        return 0;
    return 1;
}

// 004FCE70. One step of the site search (task phase 1). Returns the action budget that is left: the budget minus one
// when a site was found, 0 otherwise. Without a site it turns the search direction (start, +1, -1, -2 relative to the
// start direction) and after the last one either gives the room up (5 in 100) or restarts from a random room.
char aao::recon::roomSiteSelection(MyComputerPlayer &computer, char actionsLeft) {
    const char left = char(actionsLeft - 1);
    const uint32_t from = load32(&computer.digRoomAtCurrentX);
    const uint32_t side = dk2::asm_fast_sqrt(computer.defaultRoomSize);
    if (roomSiteSearch(computer, int(load32(&computer.digRoomAtCurrentX)), int(computer.defaultRoomSize),
            char(side))) {
        computer.taskTimeCounter = 0;
        computer.flags = (computer.flags & 0xFCBFFFFF) | 0x800000;
        return left;
    }

    const uint8_t token = computer.currentRoomToBuild;
    const uint32_t flags = computer.flags;
    store32(&computer.digRoomAtCurrentX, from);
    const uint32_t start = (token > 5 ? flags >> 12 : flags >> 10) & 3;
    const uint32_t current = (flags >> 8) & 3;
    if (current == start) {
        computer.flags = (flags & ~0x300u) | (((current + 1) & 3) << 8);
        return 0;
    }
    if (current == ((start + 1) & 3)) {
        computer.flags = (flags & ~0x300u) | (((current - 2) & 3) << 8);
        return 0;
    }
    if (current == ((start - 1) & 3)) {
        computer.flags = (flags & ~0x300u) | (((current - 1) & 3) << 8);
        return 0;
    }
    if (current != ((start - 2) & 3)) return 0;

    if (dk2::randomInt(100, &computer.world->gameSeed,
            reinterpret_cast<const char *>(imageBytes(sourceFileName)), 0xD1E) >= 5) {
        const uint32_t restart = (computer.currentRoomToBuild > 5 ? computer.flags >> 12 : computer.flags >> 10) & 3;
        computer.flags = (computer.flags & ~0x300u) | (restart << 8);
        CRoom *room;
        if (computer.cplayer->fun_4C63D0(reinterpret_cast<dk2::CTag **>(&room))) {
            store32(&computer.digRoomAtCurrentX, load32(&room->centrePos));
            return 0;
        }
    }
    computer.taskTimeCounter = 0;
    computer.flags &= 0xFC3FFFFF;
    return 0;
}

// 004FD590. Starts the dig to the keeper's current gold deposit (task phase 5). Without a deposit it resets the dig
// state and, when keeper spell 13 is available (state 3), casts it one tile below the Heart.
//
// DEFECT kept: the deposit index is a byte and the table has four entries; a larger index reads the fields behind it.
// Both rescans (004FD5C2, 004FD5E7) go through scanGoldDeposits.
void aao::recon::goldSearch(MyComputerPlayer &computer, const Use &use) {
    bool passedOver; // the native slot under the native policy
    const uint8_t *const deposit = goldDepositSlot(computer, use, passedOver);
    if (load32(deposit + 4) != 0) {
        std::memcpy(&computer.digRoomAtX, deposit, 2);
        std::memcpy(&computer.digRoomAtY, deposit + 2, 2);
        computer.currentGoldArea = 0;
        scanGoldDeposits(computer, use);
        goldTargetTaken(computer, use, passedOver, 'S');
        computer.taskTimeCounter = 0;
        computer.flags = (computer.flags & 0xFD7FFFFF) | 0x1400000;
        return;
    }
    computer.currentGoldArea = 0;
    scanGoldDeposits(computer, use);
    if (computer.cplayer->fun_4BAFA0(13) != 3) return;
    dk2::Vec3i target;
    target.x = 0;
    target.y = 0;
    target.z = 0;
    dk2::Pos2us *const first = computer.cplayer->getDungeonHeartPosition();
    dk2::Pos2us *const second = computer.cplayer->getDungeonHeartPosition();
    target.y = int(((uint32_t(first->y) + 1) << 12) + 0x800);
    target.x = int((uint32_t(second->x) << 12) + 0x1800);
    target.z = 0;
    computer.cplayer->fun_4BBD30(13, &target, nullptr);
}

namespace {
    // The dig action both construction phases hand to CWorld::callActionHandler (0050E5C0): the tile twice, 0, action
    // id 0x28 and the keeper's player tag (004FD0B2..004FD0C6, 004FD3EE..004FD402). The original builds it in a stack
    // object and fills these five fields only; its other bytes are never written (and never read by the engine for
    // this action, as far as the equivalence test can tell). Returns the handler's answer.
    int issueDig(dk2::CWorld *world, uint32_t position, uint16_t playerTag) {
        dk2::GameAction action{};
        action.data1 = position;
        action.data2 = position;
        action.data3 = 0;
        action.actionKind = 0x28;
        action.playerTagId = playerTag;
        return world->callActionHandler(&action);
    }

    // The plot rectangle walk shared by both construction phases (004FD0F6..004FD1DE, 004FD437..004FD51A): one step of
    // the cursor (+0x76, +0x78) through the rectangle that starts at (+0x72, +0x74), with the signed steps +0x8F, +0x90
    // and the signed extents +0x92, +0x93. +0x91 equal to 1 walks a row first, any other value a column first.
    // Returns true when the step left the last row (column): the cursor then stands on the start of the inner
    // coordinate and on the end of the outer one. The cursor words wrap at 16 bits; the end test compares the
    // zero-extended word with the 32-bit sum extent * step + start, as the original does.
    //
    // DEFECT kept (latent): a rectangle walked in the negative direction down to coordinate 0 has the end sum -1, which
    // the cursor never equals (it wraps to 65535), so that walk does not end there. Coordinate 0 is the map's border
    // rock, where no plot lies. The equivalence test cannot run such a state (both sides would loop, or 004FD2B0 would
    // read outside the map), so no mutation covers this line; docs/NATIVE_AI_RECONSTRUCTION.md lists it.
    bool stepPlotCursor(MyComputerPlayer &computer) {
        if (computer.innerLoopXOrY == 1) {
            const int8_t stepX = int8_t(computer.digDX);
            computer.digRoomAtCurrentX = uint16_t(computer.digRoomAtCurrentX + uint16_t(int16_t(stepX)));
            const uint16_t startX = computer.digRoomAtX;
            if (int(computer.digRoomAtCurrentX) != int(int8_t(computer.maxX)) * int(stepX) + int(startX)) return false;
            computer.digRoomAtCurrentX = startX;
            const int8_t stepY = int8_t(computer.digDY);
            computer.digRoomAtCurrentY = uint16_t(computer.digRoomAtCurrentY + uint16_t(int16_t(stepY)));
            return int(computer.digRoomAtCurrentY) == int(int8_t(computer.maxY)) * int(stepY) + int(computer.digRoomAtY);
        }
        const int8_t stepY = int8_t(computer.digDY);
        computer.digRoomAtCurrentY = uint16_t(computer.digRoomAtCurrentY + uint16_t(int16_t(stepY)));
        const uint16_t startY = computer.digRoomAtY;
        if (int(computer.digRoomAtCurrentY) != int(int8_t(computer.maxY)) * int(stepY) + int(startY)) return false;
        computer.digRoomAtCurrentY = startY;
        const int8_t stepX = int8_t(computer.digDX);
        computer.digRoomAtCurrentX = uint16_t(computer.digRoomAtCurrentX + uint16_t(int16_t(stepX)));
        return int(computer.digRoomAtCurrentX) == int(int8_t(computer.maxX)) * int(stepX) + int(computer.digRoomAtX);
    }
}

// 004FD030. Task phase 2: dig the plot. Walks the plot rectangle from the cursor and, while the task list has room,
// issues one dig action per tile; leaves early, with the budget unchanged, when the action handler refuses (returns 0).
// The walk itself spends no budget: one unit is spent when the rectangle is finished, which starts phase 3 (or ends the
// task for the build token 0xE5). The join-path block runs first: with +0x82 equal to 0 the cursor and the rectangle
// start are set to the join path's end (+0x86). A cursor x of 0 swaps the plot and the join path and hands over to
// phase 7 (dig the joining route), again with the budget unchanged.
//
// [rooms.placement] validate_plots: a tile the handler refuses is passed over instead; the tile build
// judges it (plotCheck).
char aao::recon::roomPlotDig(MyComputerPlayer &computer, char actionsLeft, const Use *use) {
    if (actionsLeft == 0) return actionsLeft; // 004FD056
    for (;;) {
        if (computer.joinPathStartX == 0) { // 004FD05F
            const uint32_t end = load32(&computer.joinPathEndX);
            computer.joinPathStartX = 1;
            store32(&computer.digRoomAtX, end);
            store32(&computer.digRoomAtCurrentX, end);
        }
        const uint16_t x = computer.digRoomAtCurrentX; // 004FD07D
        if (x == 0) {
            // 004FD257: exchange the plot (+0x72), the join path's start (+0x82) and end (+0x86); phase 7, next 2.
            const uint32_t plot = load32(&computer.digRoomAtX);
            const uint32_t end = load32(&computer.joinPathEndX);
            const uint32_t start = load32(&computer.joinPathStartX);
            store32(&computer.joinPathEndX, plot);
            store32(&computer.digRoomAtX, start);
            store32(&computer.digRoomAtCurrentX, end);
            computer.joinPathStartX = 0;
            computer.taskTimeCounter = 0;
            computer.flags = (computer.flags & 0xC9FFFFFD) | 0x09C00000;
            return actionsLeft;
        }
        const uint32_t position = uint32_t(computer.digRoomAtCurrentY) << 16 | x;
        CPlayer *const player = computer.cplayer;
        // 004FD0A4: more than 20 free entries in the task list (word +0x4650 of player +0x1105, unsigned).
        if (player->taskStack->numberOfFreeTasks > 0x14) {
            // 004FD0DC..004FD0E7: neg / sbb / inc tests the whole 32-bit answer for 0.
            if (issueDig(computer.world, position, player->f0_tagId) != 0) computer.untagGoldCounter = 0xF0; // 004FD0ED
            else if (!use || !use->validatePlots) return actionsLeft;
        }
        if (!stepPlotCursor(computer)) continue; // 004FD0F6
        // 004FD1E5 / 004FD211: the rectangle is finished.
        if (computer.currentRoomToBuild == 0xE5) { // 004FD23F: the task ends, the cursor stays where it is
            computer.taskTimeCounter = 0;
            computer.flags &= 0xFC3FFFFF;
            return char(actionsLeft - 1);
        }
        store32(&computer.digRoomAtCurrentX, load32(&computer.digRoomAtX));
        computer.flags = (computer.flags & 0xFCFFFFFF) | 0xC00000; // phase 3
        computer.taskTimeCounter = 0;
        return char(actionsLeft - 1);
    }
}

namespace {
    // Is the plot the tile build works on the plot of the remembered irregular local Treasury: the Treasury token and
    // the shape's bounding rectangle, walked as startLocalTreasury hands it over (row first, steps +1).
    bool shapePlot(const MyComputerPlayer &computer, const aao::recon::Memory::TreasuryShape &shape) {
        return (computer.currentRoomToBuild & 0x7F) == 1 && computer.digRoomAtX == shape.x &&
            computer.digRoomAtY == shape.y && uint8_t(computer.maxX) == shape.width &&
            uint8_t(computer.maxY) == shape.height && int8_t(computer.digDX) == 1 && int8_t(computer.digDY) == 1;
    }
}

bool aao::recon::treasuryShapeHolds(const Memory::TreasuryShape &shape, unsigned x, unsigned y) {
    return x < shape.width && y < shape.height && y < treasuryShapeSide && ((shape.rows[y] >> x) & 1) != 0;
}

// 004FD2B0. Task phase 3: build the room tiles. One pass per unit of budget, the unit spent at the top of the pass.
// When the world says the room can be placed on the cursor tile (slot 0x22C), the keeper builds it there
// (CPlayer::fun_4C5B40) and the function returns; the cursor does not move. Otherwise a tile that is solid (slot 0x208)
// or not the keeper's own is "held": a dig action is issued for it when it is not already a dig or claim task, its
// terrain is diggable and the task list has room, and the next pass looks at the same tile. An own, open tile moves the
// cursor. At the end of the rectangle the cursor returns to its start and phase 4 begins (return 0).
//
// The dig action takes the cursor as it was at the start of the pass (the original keeps it in ebp across the world
// calls), while every other use reads the cursor again from memory after a call.
char aao::recon::roomTileBuild(MyComputerPlayer &computer, char actionsLeft, const Use &use) {
    if (actionsLeft == 0) return actionsLeft; // 004FD2D6
    char remaining = actionsLeft;
    for (;;) {
        remaining = char(remaining - 1); // 004FD2E6
        const uint16_t x = computer.digRoomAtCurrentX, y = computer.digRoomAtCurrentY;
        const uint32_t position = uint32_t(y) << 16 | x;
        // Policy Use::localTreasury: the plot of a local Treasury may be an
        // irregular shape inside its rectangle. A tile of the rectangle that is no part of it is passed over as an own
        // open tile is: the cursor moves, nothing is built and nothing is dug.
        if (use.localTreasury && use.memory) {
            Memory::TreasuryShape &shape = use.memory->treasuryShape(computer);
            if (shape.active && shapePlot(computer, shape)) {
                if (!treasuryShapeHolds(shape, unsigned(x - shape.x), unsigned(y - shape.y))) {
                    if (stepPlotCursor(computer)) {
                        shape.active = false;
                        store32(&computer.digRoomAtCurrentX, load32(&computer.digRoomAtX));
                        computer.taskTimeCounter = 0;
                        computer.flags = (computer.flags & 0xFD3FFFFF) | 0x1000000;
                        return 0;
                    }
                    if (remaining == 0) return remaining;
                    continue;
                }
            }
        }
        // 004FD31C. The tag is pushed with the high word of the player pointer and the type with the upper bytes of
        // the world pointer; the callee (00509280 -> 0044F630) reads them as a word and a byte.
        if (computer.world->v_sub_509280(x, y, int16_t(computer.cplayer->f0_tagId),
                int(computer.currentRoomToBuild & 0x7F))) {
            // Policy Use::freeRoomTiles = false: a tile the keeper cannot pay is not built free.
            // The plot is remembered with the cursor on that tile and the task ends as the tile build ends a finished
            // plot (phase 4, budget 0); room planning resumes it. A second unpaid plot replaces the first.
            if (!use.freeRoomTiles && use.memory && tileUnpaid(computer, computer.currentRoomToBuild)) {
                Memory::Plot &plot = use.memory->plot(computer);
                plot.held = true;
                plot.token = computer.currentRoomToBuild;
                plot.startX = computer.digRoomAtX;
                plot.startY = computer.digRoomAtY;
                plot.cursorX = computer.digRoomAtCurrentX;
                plot.cursorY = computer.digRoomAtCurrentY;
                plot.stepX = uint8_t(computer.digDX);
                plot.stepY = uint8_t(computer.digDY);
                plot.rowFirst = computer.innerLoopXOrY;
                plot.extentX = uint8_t(computer.maxX);
                plot.extentY = uint8_t(computer.maxY);
                use.memory->plotEvent(computer, Memory::PlotEvent::Stopped, plot, tilePrice(computer, plot.token));
                computer.taskTimeCounter = 0;
                computer.flags = (computer.flags & 0xFD3FFFFF) | 0x1000000;
                return 0;
            }
            // 004FD550. The type argument carries the bytes the callee left in ecx above its low byte in the original;
            // here they are zero (see the reconstruction record).
            computer.cplayer->fun_4C5B40(computer.digRoomAtCurrentX, computer.digRoomAtCurrentY,
                int(computer.currentRoomToBuild & 0x7F), 0, 0);
            return remaining;
        }
        bool held = computer.world->v_sub_509200(computer.digRoomAtCurrentX, computer.digRoomAtCurrentY) != 0;
        if (!held) { // 004FD344
            const dk2::MyMapElement *const element =
                computer.world->v_getMapElem(computer.digRoomAtCurrentX, computer.digRoomAtCurrentY);
            held = uint16_t(uint16_t(element->_playerIdFFF) & 0xFFF) != computer.cplayer->f0_tagId;
        }
        // [rooms.placement] clear_own_devices (never under the native policy): the keeper's own open
        // tile the engine refuses because a door or a trap of the keeper stands on it. The sale costs the pass; the next
        // pass builds the tile.
        if (!held && use.clearDevices && clearOwnDevice(computer, use)) return remaining;
        // [rooms.placement] validate_plots, plot_stall_ticks (never under the native policy).
        const PlotCheck check = held ? plotCheck(computer, use) : PlotCheck::Wait;
        if (check == PlotCheck::Replan) { // the task ends as the site search gives a room up
            computer.taskTimeCounter = 0;
            computer.flags &= 0xFC3FFFFF;
            return 0;
        }
        if (held && check == PlotCheck::Wait) { // 004FD371
            const uint8_t task = computer.cplayer->taskStack->sub_508290(&computer.digRoomAtCurrentX);
            if (task != 1 && task != 2) { // 004FD39D: the terrain read straight from the map
                // DEFECT kept (latent): no bounds test on this read; see stepPlotCursor.
                const dk2::CWorld *const world = computer.world;
                const uint32_t offset =
                    (uint32_t(world->cmap.width) * computer.digRoomAtCurrentY + computer.digRoomAtCurrentX) << 4;
                const uint8_t terrain = *reinterpret_cast<const uint8_t *>(
                    uintptr_t(world->cmap.mapElements) + offset + 0xA);
                // 004FD3CC, 004FD3DE: diggable terrain, and more than 20 free entries in the task list.
                if ((dk2::g_MyTerrainDataObj_arr[terrain]->_flags & 8) &&
                    computer.cplayer->taskStack->numberOfFreeTasks > 0x14) {
                    issueDig(computer.world, position, computer.cplayer->f0_tagId); // 004FD410, answer ignored
                    computer.untagGoldCounter = 0xF0;
                }
            }
        } else if (stepPlotCursor(computer)) { // 004FD437
            // The irregular plot of a local Treasury is finished with its rectangle.
            if (use.localTreasury && use.memory) {
                Memory::TreasuryShape &shape = use.memory->treasuryShape(computer);
                if (shape.active && shapePlot(computer, shape)) shape.active = false;
            }
            // 004FD4AB / 004FD51C: back to the start, phase 4.
            store32(&computer.digRoomAtCurrentX, load32(&computer.digRoomAtX));
            computer.taskTimeCounter = 0;
            computer.flags = (computer.flags & 0xFD3FFFFF) | 0x1000000;
            return 0;
        }
        if (remaining == 0) return remaining; // 004FD546
    }
}

namespace {
    // The map element of a tile, read straight from the world's map (+0x9E6 width, +0x9EE elements, 16 bytes each),
    // without a bounds test, as 004FBE00 and 004FC3B0 do.
    const dk2::MyMapElement *mapElementAt(const dk2::CWorld *world, uint32_t x, uint32_t y) {
        const uint32_t offset = (uint32_t(world->cmap.width) * y + x) << 4;
        return reinterpret_cast<const dk2::MyMapElement *>(uintptr_t(world->cmap.mapElements) + offset);
    }

    // Helpers of the policy branches of the scattered gold and of the expansion objectives. They only read.
    //
    // Terrain ids are the map element's terrain index (+0xA; Terrain.kwd: id = record index + 1): Gold 6 (3,000 gold a
    // tile, removed when mined), Gems 7 (3,000 a tile, never removed; terrain flags 0x1100000B carry flag 2, so the
    // native deposit scan never takes a gem tile as a site), Mana Vault 31 (flags 0x10008000, those of Dirt Path) and
    // Claimed Vault 32 (0x10008024: Dirt Path's flags with the claimed bits 0x24 of Claimed Path).
    constexpr uint8_t finiteGoldTerrain = 6, gemTerrain = 7, manaVaultTerrain = 31, claimedVaultTerrain = 32;

    uint8_t terrainAt(const dk2::CWorld *world, uint32_t x, uint32_t y) { return mapElementAt(world, x, y)->arr6DA4A8_idx; }

    unsigned ownerAt(const dk2::CWorld *world, uint32_t x, uint32_t y) {
        return unsigned(uint16_t(mapElementAt(world, x, y)->_playerIdFFF) & 0xFFF);
    }

    bool inMap(MyComputerPlayer &computer, int x, int y) {
        return x >= 0 && y >= 0 && computer.world->v_testCoordsInBounds_509090(uint32_t(x), uint32_t(y));
    }

    // The terrain flags of a tile through world slot 0x6C, as the seam dig and the route dig read them.
    uint32_t terrainFlags(MyComputerPlayer &computer, int x, int y) {
        return uint32_t(computer.world->v_sub_509450(x, y)->_flags);
    }

    // A dig or claim task of the keeper on the tile: the lookup 00508290 answers 1 or 2 (as at 004FDE91).
    bool taskOn(MyComputerPlayer &computer, int x, int y) {
        dk2::Pos2us tile;
        tile.x = uint16_t(x);
        tile.y = uint16_t(y);
        const uint8_t task = computer.cplayer->taskStack->sub_508290(&tile.x);
        return task == 1 || task == 2;
    }

    // The rooms a route starts from. The native paths start a route at the centre of the keeper's room nearest to the
    // target (004FD660, 004FCBD8) and judge a gold seam by its distance to that room (00501C10), whatever the room. A
    // map can give a keeper the heroes' gate its invaders come through: Onslaught gives keeper 5 a Hero Gate [ 2x2 ]
    // (room type 20 on four tiles of terrain 33, Rooms.kwd and Terrain.kwd) inside the heroes' base at (43,73). The
    // gate is in the keeper's room list, but no part of its dungeon: walled in by the heroes, never functional (CRoom
    // +0xA3 is 0 in the match logs) and of a type the keeper cannot build. Taken as the room nearest to a Portal, it
    // became the start of an expansion route that dug into the heroes' walls and held the task slot from tick 1.
    // A dungeon room is one the keeper can build (room data +0x43D bit 0x80, Buildable, the flag the native room sale
    // reads), its Dungeon Heart, or a Portal of the two types the native Portal paths ask for (3 and 0x19). The map's
    // other special rooms are not: the Hero Gates (types 18 to 21 and 23), the Hero Stone Bridge (22), the Mercenary
    // Gate (24) and the Crypt (26). The expansion step always starts its routes at a dungeon room; the gold route start
    // and the deposit scan do so under the route planner ([expansion.route] planner), and natively take any room.
    constexpr uint8_t originHeartType = 5, originPortalType = 3, originHeroPortalType = 0x19;
    constexpr uint8_t originBuildableFlag = 0x80; // room data +0x43D

    bool dungeonRoom(MyComputerPlayer &computer, const CRoom &room) {
        const uint8_t type = room.typeId;
        if (type == originHeartType || type == originPortalType || type == originHeroPortalType) return true;
        const auto *const data = computer.world->v_f98_50D0B0_getMyRoomDataObj(type);
        return data && (uint8_t(data->f43D) & originBuildableFlag) != 0;
    }

    // The keeper's dungeon room nearest to a tile: the rule of nearestOwnRoom (plain squared tile distance, the first of
    // equals) over the dungeon rooms only; null when the keeper has none.
    CRoom *nearestDungeonRoom(MyComputerPlayer &computer, int x, int y) {
        CRoom *nearest = nullptr;
        int best = 0x7FFFFFFF;
        for (CRoom *room = roomObject(computer.cplayer->roomList); room;
             room = roomObject(room->playerRoomListNodeY)) {
            if (!dungeonRoom(computer, *room)) continue;
            const uint32_t position = load32(&room->centrePos);
            const uint32_t dx = uint32_t(x) - (position & 0xFFFF);
            const uint32_t dy = uint32_t(y) - (position >> 16);
            const int distance = int(dx * dx + dy * dy);
            if (distance >= best) continue; // the first of equals
            nearest = room;
            best = distance;
        }
        return nearest;
    }

    // [economy] gold_mark_batch_tiles: the finite gold tiles (terrain 6) among the keeper's dig tasks (list 2, the list
    // both native gold triggers test), counted up to `limit`. Gem marks are not counted: a gem is never mined out.
    unsigned markedFiniteGold(MyComputerPlayer &computer, unsigned limit) {
        dk2::MyTaskStack &tasks = *computer.cplayer->taskStack;
        dk2::MyTask task;
        unsigned count = 0, walked = 0;
        if (!tasks.getTaskByListHeadIdx(2, reinterpret_cast<char *>(&task))) return 0;
        do {
            if (computer.world->v_testCoordsInBounds_509090(task.positionX, task.positionY) &&
                terrainAt(computer.world, task.positionX, task.positionY) == finiteGoldTerrain && ++count >= limit)
                break;
        } while (++walked < 500 && tasks.getTaskByIdx(task.id, &task));
        return count;
    }

    // [economy] gold_marks_by_demand: the gold the keeper has, what its Imps carry (+0x3FB) and what its
    // marks of finite gold hold cover the threshold of the gold search ([profile] gold_search_threshold) and the price of
    // the room that is planned. Gold that lies on the ground is not counted.
    bool goldDemandCovered(MyComputerPlayer &computer, const aao::recon::Use &use) {
        if (!use.goldMarksByDemand) return false;
        uint64_t demand = uint32_t(computer.tendancyMoney);
        const uint8_t token = computer.currentRoomToBuild;
        if ((token & 0x7F) != 0 && token != 0xE5)
            demand += uint64_t(uint32_t(computer.world->v_f98_50D0B0_getMyRoomDataObj(token & 0x7F)->moneyCost)) *
                uint32_t(computer.defaultRoomSize);
        uint64_t supply = computer.cplayer->money > 0 ? uint32_t(computer.cplayer->money) : 0;
        unsigned walked = 0;
        for (const dk2::CCreature *creature = aao::model::firstCreature(*computer.cplayer); creature && walked < 2048;
             creature = aao::model::nextOwned(*creature), ++walked)
            if (aao::model::isWorker(*aao::model::definition(*creature)) && creature->goldHeld > 0)
                supply += uint32_t(creature->goldHeld);
        if (supply >= demand) return true;
        const uint32_t tileGold = uint32_t(dk2::g_MyTerrainDataObj_arr[finiteGoldTerrain]->f185);
        return tileGold != 0 && supply + uint64_t(markedFiniteGold(computer, 500)) * tileGold >= demand;
    }

    // The policy branches of the seam dig other than the access check.
    bool miningPolicy(const aao::recon::Use &use) {
        return use.goldMarkBatchTiles != 0 || use.miningRadius != 3 || use.seamTilesPerAction != 1 ||
            use.connectingEarthTiles != 0;
    }

    // One tile of a strip of 004FBE00 (the first strip: 004FBEE2..004FBFC6; the other three are the same code with
    // other coordinates). (x, y) is the strip tile, (outerX, outerY) the tile one step further out. Returns false when
    // the strip fails at this tile. `gap` is the strip's one tolerated outer tile that is a dig or claim task or not
    // diggable terrain.
    bool expansionStripTile(MyComputerPlayer &computer, uint32_t x, uint32_t y, uint32_t outerX, uint32_t outerY,
                            bool &gap) {
        if (!computer.world->v_testCoordsInBounds_509090(x, y)) return false; // world slot 0x1FC
        // 004FBEF7: the strip tile itself, read in place. Taggable and not impenetrable (terrain flags 8 without 2),
        // or terrain byte +0x1CB bit 0, or else the keeper's own tile without a room.
        const dk2::MyMapElement *const element = mapElementAt(computer.world, x, y);
        const dk2::MyTerrainDataObj *const terrain = dk2::g_MyTerrainDataObj_arr[element->arr6DA4A8_idx];
        const uint32_t flags = uint32_t(terrain->_flags);
        if (!((flags & 8) && !(flags & 2)) && (terrain->f1CB & 1) != 1) {
            if (uint16_t(uint16_t(element->_playerIdFFF) & 0xFFF) != computer.cplayer->f0_tagId) return false;
            if (element->_roomIdFFF & 0xFFF) return false;
        }
        if (!computer.world->v_testCoordsInBounds_509090(outerX, outerY)) return false; // 004FBF5C
        // 004FBF66: the outer tile. A dig or claim task there, or terrain without flag 8 (world slot 0x6C), uses the gap.
        dk2::Pos2us tile;
        tile.x = uint16_t(outerX);
        tile.y = uint16_t(outerY);
        const uint8_t task = computer.cplayer->taskStack->sub_508290(&tile.x);
        if (task != 1 && task != 2) { // 004FBF96
            if (computer.world->v_sub_509450(int(outerX), int(outerY))->_flags & 8) return true;
        }
        if (gap) return false; // 004FBFA9
        gap = true;
        return true;
    }
}

// 004FBE00. Room expansion, asked by room planning for an expansion token (bit 0x80). Finds the room's corners by
// walking its slab chain from the first slab (+0x2D) through each element's next-slab link (+4, +5) while the tile has
// a room: the first tile with the smallest x + y and the first with the largest. Then tests one strip of tiles beyond
// each side, north, south, west and east; a strip passes when every tile of it does (expansionStripTile). The west and
// east strips span the rows from the north to the south edge as the first two strips left them. When any strip passed,
// it starts task phase 2 over the combined rectangle (start at the north-west corner, steps +1, row first) and returns
// 1; otherwise 0.
//
// DEFECTS kept:
//   - the north and south strips test the columns from the smaller corner's x up to but not including the larger
//     corner's x (004FBFBE, 004FC0DA: jb), and a strip whose loop does not run at all counts as passed. A room whose two
//     corners share their x passes north and south without a test;
//   - a room whose first slab has no room (+2 & 0xFFF of its map element is 0) keeps the start values 0x3FFFFFFF and 0
//     as its corners, and "passes" with a rectangle made of them (004FBE4C).
// The slab chain is read without a bounds test; it ends only at a tile without a room (as in the original).
int aao::recon::roomExpansion(MyComputerPlayer &computer, CRoom *room) {
    const dk2::CWorld *const world = computer.world; // edi, 004FBE1C: no call before the corners are known
    uint32_t x = room->firstSlab.x, y = room->firstSlab.y;
    uint32_t minX = 0x3FFFFFFF, minY = 0x3FFFFFFF, maxX = 0, maxY = 0;
    if (mapElementAt(world, x, y)->_roomIdFFF & 0xFFF) {
        do { // 004FBE4E
            const dk2::MyMapElement *const element = mapElementAt(world, x, y);
            if (x + y < minX + minY) { // unsigned (jae)
                minX = x;
                minY = y;
            }
            if (x + y > maxX + maxY) { // unsigned (jbe)
                maxX = x;
                maxY = y;
            }
            x = element->nextSlab.x;
            y = element->nextSlab.y;
        } while (mapElementAt(world, x, y)->_roomIdFFF & 0xFFF);
    }

    bool grown = false; // [esp + 0x28]
    bool gap = false;   // [esp + 0x30]
    // 004FBEBD: north, the row above the smaller corner.
    uint32_t north = minY - 1;
    for (uint32_t column = minX; column < maxX; ++column)
        if (!expansionStripTile(computer, column, north, column, north - 1, gap)) {
            ++north; // 004FBFC8
            break;
        }
    if (north != minY) grown = true;
    // 004FBFDB: south, the row below the larger corner.
    gap = false;
    uint32_t south = maxY + 1;
    for (uint32_t column = minX; column < maxX; ++column)
        if (!expansionStripTile(computer, column, south, column, south + 1, gap)) {
            --south; // 004FC0E4
            break;
        }
    if (south != maxY) grown = true;
    // 004FC0F7: west, the column left of the smaller corner, over the rows north .. south - 1.
    gap = false;
    uint32_t west = minX - 1;
    for (uint32_t row = north; row < south; ++row)
        if (!expansionStripTile(computer, west, row, west - 1, row, gap)) {
            ++west; // 004FC200
            break;
        }
    if (west != minX) grown = true;
    // 004FC213: east, the column right of the larger corner.
    gap = false;
    uint32_t east = maxX + 1;
    for (uint32_t row = north; row < south; ++row)
        if (!expansionStripTile(computer, east, row, east + 1, row, gap)) {
            --east; // 004FC318
            break;
        }
    if (east == maxX && !grown) return 0; // 004FC319

    // 004FC32E: phase 2 over the rectangle west .. east, north .. south.
    computer.digRoomAtY = uint16_t(north);
    computer.taskTimeCounter = 0;
    computer.flags = (computer.flags & 0xFCBFFFFF) | 0x800000;
    computer.digRoomAtX = uint16_t(west);
    store32(&computer.digRoomAtCurrentX, load32(&computer.digRoomAtX));
    computer.maxY = char(uint8_t(uint8_t(south) - uint8_t(north) + 1));
    computer.digDX = 1;
    computer.digDY = 1;
    computer.innerLoopXOrY = 1;
    computer.maxX = char(uint8_t(uint8_t(east) - uint8_t(west) + 1));
    return 1;
}

// 004FC3B0. The keeper's own tile nearest to a tile (position: x in the low word, y in the high word) on the ring of a
// square of the given size around it: the left column, the right column, the top row and the bottom row, in that
// order, each of size + 1 tiles, nearest by squared tile distance, the first of equals. Every tile is tested against
// the map's bounds and read in place (owner +8 & 0xFFF against the player tag). With a tile found and an output
// pointer, writes the tile there and returns 1; otherwise 0. Room planning calls it as the claim-route test of a
// neutral room or Portal, with 2 x (neutral room range from the claimed area) + 3 as the size.
//
// The half size is size / 2 rounded toward zero and each column and row has size + 1 tiles, so for an odd size (room
// planning always passes one) the columns run one tile below the bottom row and the rows one tile right of the right
// column (kept: that is the original's ring).
int aao::recon::claimRouteTile(MyComputerPlayer &computer, int position, int size, uint16_t *tile) {
    const uint32_t x = uint32_t(position) & 0xFFFF, y = (uint32_t(position) >> 16) & 0xFFFF;
    const uint32_t half = uint32_t(size / 2); // cdq / sub / sar
    const uint32_t left = x - half, top = y - half;
    int best = 0x7FFFFFFF;
    uint32_t bestX = 0, bestY = 0;
    const auto consider = [&](uint32_t tileX, uint32_t tileY) {
        const dk2::CWorld *const world = computer.world;
        if (tileX >= uint32_t(world->cmap.width) || tileY >= uint32_t(world->cmap.height)) return;
        if (uint16_t(uint16_t(mapElementAt(world, tileX, tileY)->_playerIdFFF) & 0xFFF) != computer.cplayer->f0_tagId)
            return;
        const uint32_t dx = x - tileX, dy = y - tileY;
        const int distance = int(dx * dx + dy * dy);
        if (distance >= best) return; // signed (jge)
        bestX = tileX;
        bestY = tileY;
        best = distance;
    };
    if (size >= 0) { // 004FC40A: the left column, top to bottom
        uint32_t count = uint32_t(size) + 1, row = top;
        do consider(left, row++);
        while (--count);
    }
    if (size >= 0) { // 004FC4A8: the right column
        uint32_t count = uint32_t(size) + 1, row = top;
        do consider(half + x, row++);
        while (--count);
    }
    if (size >= 0) { // 004FC52B: the top row, left to right
        uint32_t count = uint32_t(size) + 1, column = left;
        do consider(column++, top);
        while (--count);
    }
    if (size >= 0) { // 004FC5CF: the bottom row
        uint32_t count = uint32_t(size) + 1, column = left;
        do consider(column++, half + y);
        while (--count);
    }
    if (!tile || best == 0x7FFFFFFF) return 0; // 004FC648
    tile[0] = uint16_t(bestX);
    tile[1] = uint16_t(bestY);
    return 1;
}

namespace {
    // 004FA52B, 004FA5B8, 004FA646: the start of the reactions to messages 35, 41 and 42. A pending Portal token (the
    // "next room set" flag with the next build token 3) is given up, so the message's room can take its place.
    void releasePortalToken(MyComputerPlayer &computer) {
        const uint32_t flags = computer.flags;
        if ((flags >> 4) & 1 && computer.nextRoomToBuild == 3) computer.flags = flags & 0xFFFFFFEF;
    }

    // The room request shared by the reactions to messages 32, 41 and 42 (004FA495..004FA4DE with 004FA72C,
    // 004FA5DF..004FA63C, 004FA6A8..004FA6F3). `room` is the room type the availability is asked for (the token's low
    // seven bits; the original pushes it with stale upper bytes, the callee reads one byte), `token` the build token the
    // reaction schedules. Returns whether the message is handled (the original's eax before 004FA4EB / 004FA6FF):
    //   - the room is not available (availability other than 3): handled, nothing scheduled;
    //   - the next build token is already set: not handled (the message is looked at again next tick);
    //   - still available when asked again: the token becomes the next build token unless it is the room being built
    //     (compared in the low seven bits); handled;
    //   - otherwise, unless a next token was set meanwhile, the original room selection 004F93B0 decides.
    // The keeper's flags and build tokens are read again after every call.
    int requestRoom(MyComputerPlayer &computer, uint8_t room, uint8_t token, const aao::recon::Use &use) {
        if (computer.cplayer->fun_4BAB20(room) != 3) return 1;
        if ((computer.flags >> 4) & 1) return 0;
        if (computer.cplayer->fun_4BAB20(room) == 3) {
            if ((computer.currentRoomToBuild ^ token) & 0x7F) {
                computer.nextRoomToBuild = token;
                computer.flags |= 0x10;
            }
            return 1;
        }
        if (computer.flags & 0x10) return 1; // 004FA72C, 004FA631, 004FA6EC: a byte test of the flags
        return aao::recon::selectRoom(computer, use);
    }

    // Room lists of the policy, one bit per room type; allRooms holds every type.
    bool inRooms(uint32_t rooms, uint8_t room) {
        return rooms == aao::recon::allRooms || (room < 32 && ((rooms >> room) & 1));
    }

    // A basic room of the policy that the map allows (availability 3, the selection's own test) and the keeper does not
    // have. With such a room missing, a permitted request for a room that is not basic waits. The keeper's rooms are
    // walked through its room list, as nearestOwnRoom does: findRoomOfType (004C6460) would
    // draw from the world's random sequence, which the policy must not touch.
    bool basicRoomMissing(MyComputerPlayer &computer, const aao::recon::Use &use) {
        uint32_t owned = 0;
        for (CRoom *room = roomObject(computer.cplayer->roomList); room; room = roomObject(room->playerRoomListNodeY))
            if (room->typeId < 32) owned |= 1u << room->typeId;
        for (uint8_t room = 1; room < 32; ++room) {
            if (!((use.basicRooms >> room) & 1) || ((owned >> room) & 1)) continue;
            if (computer.cplayer->fun_4BAB20(room) == 3) return true;
        }
        return false;
    }

    // What the policy does with a room request of message 41 (`rooms` = the creature request list) or 42 (the expansion
    // request list) before the native reaction runs. Native policy: Pass.
    enum class RequestGate { Pass, MarkHandled, Wait };
    RequestGate gateRoomRequest(MyComputerPlayer &computer, const aao::recon::Use &use, uint32_t rooms, unsigned type,
                                uint8_t token) {
        using Request = aao::recon::Memory::Request;
        const uint8_t room = token & 0x7F;
        // [rooms.construction] guard_room = false: no new Guard Room, whatever the lists say.
        if (!use.guardRoomConstruction && room == 9) {
            if (use.memory) use.memory->roomRequest(computer, type, token, Request::GuardRoomDisabled);
            return RequestGate::MarkHandled;
        }
        if (!inRooms(rooms, room)) {
            if (use.memory) use.memory->roomRequest(computer, type, token, Request::NotPermitted);
            return RequestGate::MarkHandled;
        }
        if (use.basicRooms != 0 && !inRooms(use.basicRooms, room) && basicRoomMissing(computer, use)) {
            if (use.memory) use.memory->roomRequest(computer, type, token, Request::WaitsForBasicRooms);
            return RequestGate::Wait;
        }
        return RequestGate::Pass;
    }
}

// 004FA400. The message handler. Walks the messages the world keeps for the keeper's player (world slot 0x280 gives the
// first message whose player word is the keeper's tag, slot 0x284 the next one) and reacts to each message that is not
// yet handled (bit 0 of the word +0x28). A reaction that succeeds marks the message handled; a message that is not
// marked is looked at again on the next tick. By type (+3):
//   1, 6, 12, 47  with flag 8 of byte +0x96: the threat reader 004F9B90 (native); then flag 8 of the keeper's flags
//   34            the same with 004FA000 (native)
//   35            give up a pending Portal token, then the original room selection 004F93B0
//   17            with flag 0x8000 of +0x4B6: 004F9710 (native); without it the message is marked at once
//   18            with flag 0x20000 of +0x4B6: 004F9520 (through disposeOfAngryCreature) with the message's second
//                 datum; otherwise as 17, gated by flag 0x10000
//   32            with flag 2 of +0x4B2 and the first datum 3 or 25: schedule the room 2 (Lair), as an expansion token
//                 0x82 when bits 0x180 of +0x4B2 are clear, not at all (marked) when they are 0x100
//   41            give up a pending Portal token; schedule the room of the first datum's low byte
//   42            give up a pending Portal token; untag the gold digs (004FA7C0); unless that failed for the datum 1,
//                 schedule the first datum's low byte as an expansion (bit 0x80) when bits 0x180 of +0x4B2 are clear;
//                 bits 0x180 equal to 0x100 mark the message without scheduling
//   0, 13, 22, 26 nothing, never marked
//   other types up to 47, and every type above 47: marked at once
// The dispatch is the original's switch (004FA43F: byte index table 004FA78C, jump table 004FA744; types above 47 do
// not reach the table), written as a C++ switch. Returns the world's last answer, which is always null.
//
// The message pointer and the flags word read at the top of an iteration are kept across the reaction (edi, ax): the
// "marked at once" write stores that word with bit 0 set (004FA709, a word write; no call comes before it). The other
// marks set bit 0 of the byte in memory (004FA4EB and others). The first datum of messages 41 and 42 is read before
// the calls and kept.
dk2::MyPlayerMessage *aao::recon::messageHandling(MyComputerPlayer &computer, const Use &use) {
    // 004FA407: the argument is the player pointer's high word above the player's tag word; the callee (005095B0 ->
    // 004C4B70) compares only the tag word with the messages' player word.
    const uintptr_t player = reinterpret_cast<uintptr_t>(computer.cplayer);
    dk2::MyPlayerMessage *message = computer.world->v_getFirstMessage_5095B0(
        reinterpret_cast<CPlayer *>((player & 0xFFFF0000u) | computer.cplayer->f0_tagId));
    for (; message; message = computer.world->v_findNextMessageByPlayer_5095D0(message)) {
        const uint16_t flags = message->computerPlayerFlags; // 004FA425
        if (flags & 1) continue;
        bool markAtOnce = false;
        int handled = 0; // the reaction's answer; nonzero marks the message
        switch (uint32_t(message->messageId)) {
            case 0: case 13: case 22: case 26: // 004FA70F
                continue;
            case 1: case 6: case 12: case 47: // 004FA507
                if (computer.flagsFFFF & 8) handled = readPositionThreat(computer, message, use);
                if (handled) message->computerPlayerFlags |= 1;
                computer.flags |= 8; // 004FA520
                continue;
            case 34: // 004FA4F4
                if (computer.flagsFFFF & 8) handled = readRoomThreat(computer, message, use);
                if (handled) message->computerPlayerFlags |= 1;
                computer.flags |= 8;
                continue;
            case 35: // 004FA52B
                releasePortalToken(computer);
                handled = selectRoom(computer, use);
                break;
            case 18: // 004FA55C
                if ((computer.flags2 >> 17) & 1) {
                    // The callee reads the low word of the pushed second datum.
                    handled = disposeOfAngryCreature(computer, uint16_t(message->data2), use);
                    break;
                }
                if (!((computer.flags2 >> 16) & 1) || !use.makeHappy) markAtOnce = true;
                else handled = computer.handle_0x12_4F9710(message);
                break;
            case 17: // 004FA58D
                if (!((computer.flags2 >> 15) & 1) || !use.makeHappy) markAtOnce = true;
                else handled = computer.handle_0x12_4F9710(message);
                break;
            case 32: { // 004FA44C
                const uint32_t build = computer.buildFlags;
                if (!(build & 2)) continue;
                if (message->data1 != 3 && message->data1 != 0x19) continue;
                const uint32_t mode = build & 0x180;
                const uint8_t token = mode == 0 ? 0x82 : 2;
                if (mode == 0x100) {
                    markAtOnce = true;
                    break;
                }
                handled = requestRoom(computer, uint8_t(token & 0x7F), token, use);
                break;
            }
            case 41: { // 004FA5B8
                // A request for a room that is not permitted is marked handled and changes
                // nothing (the Portal token stays); a permitted one that waits for the basic rooms stays unhandled.
                const RequestGate gate =
                    gateRoomRequest(computer, use, use.creatureRequestRooms, 41, uint8_t(message->data1));
                if (gate == RequestGate::MarkHandled) {
                    message->computerPlayerFlags |= 1;
                    continue;
                }
                if (gate == RequestGate::Wait) continue;
                releasePortalToken(computer);
                const uint8_t token = uint8_t(message->data1); // [esp + 0x10], kept across the calls
                handled = requestRoom(computer, uint8_t(token & 0x7F), token, use);
                break;
            }
            case 42: { // 004FA646
                // As message 41, with the expansion request list. And the native defect that
                // every request removes all gold dig marks is corrected: only a room of the untag list removes them;
                // for any other room the reaction goes on as after a successful untag.
                const RequestGate gate =
                    gateRoomRequest(computer, use, use.expansionRequestRooms, 42, uint8_t(message->data1));
                if (gate == RequestGate::MarkHandled) {
                    message->computerPlayerFlags |= 1;
                    continue;
                }
                if (gate == RequestGate::Wait) continue;
                releasePortalToken(computer);
                uint8_t token = uint8_t(message->data1); // bl, kept across the call
                const bool untag = inRooms(use.capacityUntagRooms, uint8_t(token & 0x7F));
                if (!untag && use.memory) use.memory->roomRequest(computer, 42, token, Memory::Request::UntagSkipped);
                if (untag && untagGold(computer, use) == 0 && token == 1) { // 004FA66D: the whole answer, then the low byte
                    message->computerPlayerFlags |= 1;
                    continue;
                }
                const uint32_t mode = computer.buildFlags & 0x180; // read after the call
                if (mode == 0) token |= 0x80;
                if (mode == 0x100) { // 004FA697 -> 004FA4EB
                    message->computerPlayerFlags |= 1;
                    continue;
                }
                handled = requestRoom(computer, uint8_t(token & 0x7F), token, use);
                break;
            }
            default: // 004FA709: every other type, including those above 47 (004FA437)
                markAtOnce = true;
                break;
        }
        if (markAtOnce) message->computerPlayerFlags = uint16_t(flags | 1);
        else if (handled) message->computerPlayerFlags |= 1;
    }
    return message;
}

// 004FA7C0. Gold untag for message 42: for every task of the keeper's task list 2 (gold digs; MyTaskStack 00507E40 for
// the list head, 00507E90 for the next task by the copied task's index +0x21), hands action 41 for the task's tile to
// the action handler (the tile twice, 0, action id 0x29 and the keeper's player tag). When the handler refuses (returns
// 0) and the tile's terrain (world slot 0x6C) has flag 2, the untag counts as failed. Returns 1 when no refused tile had
// that flag (also for an empty list), otherwise 0. Every task is visited either way.
//
// The task is copied by the engine into a stack buffer (rep movsd, 0x24 bytes); the action is a stack object of which
// the original fills the same five fields as the dig action of the construction phases. The original's C++ exception
// frame (0064D058) is the compiler's bookkeeping for that object and is not reproduced.
int aao::recon::goldUntag(MyComputerPlayer &computer) {
    bool refusedOnFlaggedTerrain = false; // [esp + 8]
    dk2::MyTask task;
    if (computer.cplayer->taskStack->getTaskByListHeadIdx(2, reinterpret_cast<char *>(&task))) {
        do {
            // 004FA809: the position is the task's two words, the tag the player's word +4.
            const uint32_t tile = load32(&task.positionX);
            dk2::GameAction untag{};
            untag.data1 = tile;
            untag.data2 = tile;
            untag.data3 = 0;
            untag.actionKind = 0x29;
            untag.playerTagId = computer.cplayer->f0_tagId;
            // 004FA84E: neg / sbb / inc tests the whole 32-bit answer for 0.
            if (computer.world->callActionHandler(&untag) == 0) {
                const dk2::MyTerrainDataObj *const terrain =
                    computer.world->v_sub_509450(int(task.positionX), int(task.positionY));
                if (terrain->_flags & 2) refusedOnFlaggedTerrain = true;
            }
            // 004FA88A: the copied task's index word (the original pushes the dword at +0x21; the callee reads a word).
        } while (computer.cplayer->taskStack->getTaskByIdx(task.id, &task));
    }
    return refusedOnFlaggedTerrain ? 0 : 1;
}

// 004FD660. Task phase 5: the start of the route to a gold deposit. The route starts at the centre tile of the keeper's
// room nearest to the target (+0x72, +0x74), or at the Heart when the keeper has no room; then task phase 7 (dig the
// route, 004FDC50) with phase 6 (dig the seam, 004FD750) as the next phase. Spends one unit of the budget.
// [expansion.route] planner: the nearest dungeon room (dungeonRoom), not a Hero Gate the map gave the keeper.
char aao::recon::goldRouteStart(MyComputerPlayer &computer, char actionsLeft, const Use &use) {
    CRoom *const nearest = use.routePlanner ? nearestDungeonRoom(computer, computer.digRoomAtX, computer.digRoomAtY)
                                            : nearestOwnRoom(computer, computer.digRoomAtX, computer.digRoomAtY); // 004FD66B..004FD6E6
    if (nearest) store32(&computer.digRoomAtCurrentX, load32(&nearest->centrePos)); // 004FD6F4
    else searchFromHeart(computer); // 004FD6FC
    computer.taskTimeCounter = 0; // 004FD738
    computer.flags = (computer.flags & 0xD9FFFFFD) | 0x19C00000; // 004FD72A: phase 7, next phase 6, bit 1 cleared
    return char(actionsLeft - 1);
}

namespace {
    // 004FD750's test and dig of the cursor tile (+0x76, +0x78; read from memory again for every call, as the original
    // pushes it afresh): in the map (world slot 0x1FC), terrain with a gold value (word +0x185 of the terrain, slot
    // 0x6C) and diggable (flag 8 of +0x17B, the terrain asked again), and more than 20 free entries in the task list.
    // Then the dig action of the construction phases (issueDig). Returns -1 when no action was handed over, 0 when the
    // handler refused it, 1 when it took it (the original then sets the untag counter +0x4F7 to 0xF0).
    // Policy Use::goldSeamAccessCheck. A gold tile an Imp can approach:
    // one of its four orthogonal neighbours inside the map is ground the keeper's creatures stand on (terrain +0x17B
    // bit 0 "solid" and 0x100 "lava" clear, and the tile is the keeper's own or neutral), or carries a dig or claim task
    // of this keeper (00508290 answers 1 or 2, the native lookup the route dig makes at 004FDE91). A local test with no
    // state and no search (no wider connectivity algorithm); the stall release frees what it lets through.
    bool goldTileApproachable(MyComputerPlayer &computer, int x, int y) {
        static constexpr int steps[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
        const unsigned tag = computer.cplayer->f0_tagId;
        for (const auto &step : steps) {
            const int nx = x + step[0], ny = y + step[1];
            if (nx < 0 || ny < 0 || !computer.world->v_testCoordsInBounds_509090(uint32_t(nx), uint32_t(ny))) continue;
            const uint32_t terrain = uint32_t(computer.world->v_sub_509450(nx, ny)->_flags);
            if (!(terrain & 1) && !(terrain & 0x100)) {
                const unsigned owner = unsigned(uint16_t(computer.world->v_getMapElem(nx, ny)->_playerIdFFF) & 0xFFF);
                if (owner == tag || owner == unsigned(dk2::g_neutralPlayerId)) return true;
            }
            dk2::Pos2us tile;
            tile.x = uint16_t(nx);
            tile.y = uint16_t(ny);
            const uint8_t task = computer.cplayer->taskStack->sub_508290(&tile.x);
            if (task == 1 || task == 2) return true;
        }
        return false;
    }

    // [economy] connecting_earth_tiles. A gold tile the access check refuses is connected when one of
    // the four straight orthogonal lines from it reaches, within `connectingEarthTiles` diggable tiles, ground an Imp
    // stands on (non-solid, not lava, the keeper's own or neutral) or a tile with a dig or claim task of the keeper. The
    // shortest such line (the first of equals in the order of goldTileApproachable) is taken: its diggable tiles are
    // marked, then the gold tile. Impenetrable rock, gems, water and lava (terrain flag 2, or no flag 8) end a line.
    // Returns -1 when no line connects or the task list has no room for the marks (nothing marked), 0 when the action
    // handler refused a mark (the seam dig then ends its call, as for a refused gold tile), 1 when everything was marked.
    int connectGoldTile(MyComputerPlayer &computer, const aao::recon::Use &use, int x, int y) {
        static constexpr int steps[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
        const unsigned tag = computer.cplayer->f0_tagId;
        int bestStep = -1, bestLength = 0;
        for (int s = 0; s < 4; ++s) {
            for (int k = 1; k <= int(use.connectingEarthTiles) + 1; ++k) {
                const int nx = x + steps[s][0] * k, ny = y + steps[s][1] * k;
                if (!inMap(computer, nx, ny)) break;
                const uint32_t flags = terrainFlags(computer, nx, ny);
                const unsigned owner = ownerAt(computer.world, uint32_t(nx), uint32_t(ny));
                if (k > 1 && ((!(flags & 1) && !(flags & 0x100) && (owner == tag || owner == unsigned(dk2::g_neutralPlayerId))) ||
                              taskOn(computer, nx, ny))) {
                    if (bestStep < 0 || k - 1 < bestLength) {
                        bestStep = s;
                        bestLength = k - 1;
                    }
                    break;
                }
                if (!(flags & 8) || (flags & 2) || k > int(use.connectingEarthTiles)) break;
                // R1: a line through the cover of an infinite gold site connects nothing.
                if (coverRefuses(computer, use, nx, ny)) break;
            }
        }
        if (bestStep < 0) return -1;
        CPlayer *const player = computer.cplayer;
        if (player->taskStack->numberOfFreeTasks <= 0x14 + bestLength) return -1;
        for (int k = bestLength; k >= 1; --k) { // from the reached ground towards the gold tile
            const int nx = x + steps[bestStep][0] * k, ny = y + steps[bestStep][1] * k;
            if (taskOn(computer, nx, ny)) continue;
            if (issueDig(computer.world, uint32_t(ny) << 16 | uint32_t(nx), player->f0_tagId) == 0) return 0;
            computer.untagGoldCounter = 0xF0;
        }
        if (issueDig(computer.world, uint32_t(y) << 16 | uint32_t(x), player->f0_tagId) == 0) return 0;
        computer.untagGoldCounter = 0xF0;
        if (use.memory) use.memory->seamTileConnected(computer, unsigned(x), unsigned(y), unsigned(bestLength));
        return 1;
    }

    int seamDigAtCursor(MyComputerPlayer &computer, const aao::recon::Use &use) {
        if (!computer.world->v_testCoordsInBounds_509090(computer.digRoomAtCurrentX, computer.digRoomAtCurrentY))
            return -1;
        if (computer.world->v_sub_509450(computer.digRoomAtCurrentX, computer.digRoomAtCurrentY)->f185 == 0) return -1;
        if (!(computer.world->v_sub_509450(computer.digRoomAtCurrentX, computer.digRoomAtCurrentY)->_flags & 8))
            return -1;
        // [economy] gold_marks_by_demand: finite gold the keeper has no use for yet stays unmarked; the tile costs its
        // unit of the budget, as a tile without gold. Infinite gold is never left out.
        if (use.goldMarksByDemand &&
            terrainAt(computer.world, computer.digRoomAtCurrentX, computer.digRoomAtCurrentY) == finiteGoldTerrain &&
            !taskOn(computer, computer.digRoomAtCurrentX, computer.digRoomAtCurrentY) && goldDemandCovered(computer, use))
            return -1;
        // Under the mining policy a tile that already carries a dig or claim task of the keeper (another
        // deposit's mark, or an earlier pass over the same area) is not handed to the action handler again.
        // R7: a tile marked already counts as a mark of the seam.
        if (use.infiniteGoldCover && miningPolicy(use) &&
            taskOn(computer, computer.digRoomAtCurrentX, computer.digRoomAtCurrentY))
            coverSeamTally(computer, use, true);
        if (miningPolicy(use) && taskOn(computer, computer.digRoomAtCurrentX, computer.digRoomAtCurrentY)) return -1;
        // [economy.mining_relief]: while the relief holds no gem is marked; the tile costs its unit of
        // the budget, as a tile without gold.
        if (miningRelieved(computer, use, computer.digRoomAtCurrentX, computer.digRoomAtCurrentY)) return -1;
        // [expansion.devices] suspend_mining: no gold tile inside the reach of a hostile ranged device is marked; the
        // tile costs its unit of the budget, as a tile without gold. Marks made before the device was seen are released
        // by the stall release.
        if (use.devicesSuspendMining && use.memory &&
            miningThreatened(computer, use, computer.digRoomAtCurrentX, computer.digRoomAtCurrentY))
            return -1;
        // [economy.infinite_gold_cover]: R1, a tile that is cover of an infinite gold site is not
        // marked; R2, a gem tile whose open side lies under fire is not marked. The tile costs its unit of the budget, as
        // a tile without gold; R7 counts it.
        if (coverRefuses(computer, use, computer.digRoomAtCurrentX, computer.digRoomAtCurrentY)) {
            coverSeamTally(computer, use, false);
            return -1;
        }
        if (use.goldSeamAccessCheck && // the tile costs its unit of the budget, as a tile without gold
            !goldTileApproachable(computer, computer.digRoomAtCurrentX, computer.digRoomAtCurrentY)) {
            if (use.connectingEarthTiles) { // [economy] connecting_earth_tiles
                const int connected =
                    connectGoldTile(computer, use, computer.digRoomAtCurrentX, computer.digRoomAtCurrentY);
                if (connected > 0) coverSeamTally(computer, use, true);
                if (connected >= 0) return connected;
            }
            if (use.memory) use.memory->seamTileRejected(computer, computer.digRoomAtCurrentX, computer.digRoomAtCurrentY);
            return -1;
        }
        const uint32_t position = uint32_t(computer.digRoomAtCurrentY) << 16 | computer.digRoomAtCurrentX;
        CPlayer *const player = computer.cplayer;
        if (player->taskStack->numberOfFreeTasks <= 0x14) return -1; // unsigned (jbe)
        // neg / sbb / inc tests the whole 32-bit answer for 0.
        if (issueDig(computer.world, position, player->f0_tagId) == 0) return 0;
        coverSeamTally(computer, use, true); // R7
        computer.untagGoldCounter = 0xF0;
        return 1;
    }
}

// 004FD750. Task phase 6: dig the seam around the target (+0x72, +0x74) on a square spiral, one tile per unit of the
// budget. On the target tile itself it digs, steps x by one and starts the spiral (+0x8F = 0, +0x90 = 1, +0x92 =
// +0x93 = 1, +0x91 = 2). Then legs alternate: +0x91 equal to 2 is a column (y steps by +0x90 for +0x93 tiles; at its
// end +0x92 grows by one, +0x93 takes it, +0x8F = -(+0x90), +0x91 = 1), any other value a row (x steps by +0x8F for
// +0x92 tiles; at its end +0x92 = +0x93, +0x90 = +0x8F, +0x91 = 2, and a column length of 7 or more ends the task). A
// tile is dug when seamDigAtCursor hands the action over; a refusal by the handler ends the call (on the target tile
// with the budget already spent, on the spiral with budget 0). The task phase is tested at the start and before each
// leg, not between the tiles of a leg.
//
// The original's C++ exception frame (0064D0C8) is the compiler's bookkeeping for the action objects and is not
// reproduced.
char aao::recon::goldSeamDig(MyComputerPlayer &computer, char actionsLeft, const Use &use) {
    char left = actionsLeft; // [esp + 0x5C]
    if (left == 0) return left; // 004FD776
    const auto seamPhase = [&] { return (computer.flags & 0x3C00000) == 0x1800000; };
    // [economy] seam_tiles_per_action and mining_area_radius. A unit of the budget is spent at the
    // first of every `perAction` tiles, and the spiral ends at a column length of 2 x radius + 1. Under the native
    // policy (1 and 3) `credit` is 0 after every spend, so each test below is the original's test of `left`, and the
    // end is the original length 7.
    const unsigned perAction = use.seamTilesPerAction ? use.seamTilesPerAction : 1;
    const int spiralEnd = 2 * int(use.miningRadius) + 1;
    unsigned credit = 0;
    const auto spend = [&] {
        if (credit == 0) {
            left = char(left - 1);
            credit = perAction;
        }
        --credit;
    };
    const auto spent = [&] { return left == 0 && credit == 0; };
    for (;;) {
        if (!seamPhase()) return left; // 004FD784
        if (computer.digRoomAtX == computer.digRoomAtCurrentX && computer.digRoomAtY == computer.digRoomAtCurrentY) {
            coverSeamBegins(computer, use); // R7; nothing without the cover
            spend(); // 004FD7B4
            if (seamDigAtCursor(computer, use) == 0) return left;
            ++computer.digRoomAtCurrentX; // 004FD885
            computer.digDX = 0;
            computer.digDY = 1;
            computer.maxY = 1;
            computer.maxX = 1;
            computer.innerLoopXOrY = 2;
            if (spent()) return left; // 004FDB5F
            continue;
        }
        do { // 004FD8B8
            if (!seamPhase()) break;
            if (computer.innerLoopXOrY == 2) { // 004FD8CC: a column
                for (;;) {
                    if (seamDigAtCursor(computer, use) == 0) { // 004FD9A1 -> 004FDB1E: refused, budget 0
                        left = 0;
                        credit = 0;
                        break;
                    }
                    computer.digRoomAtCurrentY =
                        uint16_t(computer.digRoomAtCurrentY + uint16_t(int16_t(int8_t(computer.digDY)))); // 004FD9B0
                    const char tiles = char(computer.maxY - 1);
                    spend();
                    computer.maxY = tiles;
                    if (tiles == 0) { // 004FD9E7
                        const char length = char(computer.maxX + 1);
                        computer.innerLoopXOrY = 1;
                        computer.maxX = length;
                        computer.maxY = length;
                        computer.digDX = char(-computer.digDY);
                        break;
                    }
                    if (spent()) break;
                }
            } else { // 004FDA1F: a row
                for (;;) {
                    if (seamDigAtCursor(computer, use) == 0) { // 004FDADF -> 004FDB1E: refused, budget 0
                        left = 0;
                        credit = 0;
                        break;
                    }
                    computer.digRoomAtCurrentX =
                        uint16_t(computer.digRoomAtCurrentX + uint16_t(int16_t(int8_t(computer.digDX)))); // 004FDAEA
                    const char tiles = char(computer.maxX - 1);
                    spend();
                    computer.maxX = tiles;
                    if (tiles == 0) { // 004FDB24
                        const char length = computer.maxY;
                        computer.maxX = length;
                        computer.digDY = computer.digDX;
                        computer.innerLoopXOrY = 2;
                        if (int8_t(length) >= spiralEnd) { // signed (jl): the seam is done
                            computer.taskTimeCounter = 0;
                            computer.flags &= 0xFC3FFFFF;
                            coverSeamEnds(computer, use); // R7; nothing without the cover
                        }
                        break;
                    }
                    if (spent()) break;
                }
            }
        } while (!spent()); // 004FDB53
        if (spent()) return left; // 004FDB5F
    }
}

namespace {
    // 00634E80 (operator new: __nh_malloc(size, 1)) and 006341B0 (operator delete: _free) of the executable, which the
    // deposit scan calls for its two work buffers. Flame has no symbol for these two entries; they are called at their
    // image address (imageDelta is 0 in the game), so the reconstruction allocates from the same heap through the same
    // code as the original, and the equivalence test reaches its stubs of them at the same place.
    void *exeOperatorNew(uint32_t size) {
        return reinterpret_cast<void *(__cdecl *)(uint32_t)>(0x00634E80 + aao::recon::imageDelta)(size);
    }

    void exeOperatorDelete(void *block) {
        reinterpret_cast<void(__cdecl *)(void *)>(0x006341B0 + aao::recon::imageDelta)(block);
    }

    // The scan's tile marks: two bits per tile, four tiles per byte (tile index = y * width + x): 2 = looked at,
    // 1 = gold. The index is unsigned and not bounded, as in the original.
    uint8_t tileMarks(const uint8_t *marks, uint32_t tile) { return uint8_t(marks[tile >> 2] >> ((tile & 3) * 2)); }

    void markTile(uint8_t *marks, uint32_t tile, uint8_t bits) {
        marks[tile >> 2] = uint8_t(marks[tile >> 2] | uint8_t(bits << ((tile & 3) * 2)));
    }

    // Flag 2 of a tile's terrain, read straight from the map (004FBF89 and others; no bounds test here, the callers
    // test the bounds through world slot 0x1FC first).
    bool terrainFlag2(const dk2::CWorld *world, uint32_t x, uint32_t y) {
        return (dk2::g_MyTerrainDataObj_arr[mapElementAt(world, x, y)->arr6DA4A8_idx]->_flags & 2) != 0;
    }
}

// 00501C10. Rescans the map's gold into the keeper's four deposit slots (+0x2E, eight bytes each: x, y, gold value).
// Clears the slots, then for every tile with a gold value (terrain word +0x185 through world slot 0x6C) not yet looked
// at, collects its seam by a flood over the four neighbours of g_deltaLocs, reading the map in place. A seam's gold
// value is the sum of its tiles' words; its site is its mean tile when that is in the map and without terrain flag 2,
// else the first such tile on a square spiral around the mean, which gives up after a leg of 2 x max(map width,
// height) tiles. The seam's distance is the squared tile distance from the site to the centre of the keeper's nearest
// room. The slots keep the four nearest seams by that distance, nearest first; the first of equals stays in front.
//
// DEFECTS kept:
//   - a spiral that gives up leaves the site at x 0 and y equal to the SUM of the seam's y coordinates (00502095:
//     only x is reset, and the y slot still holds the sum);
//   - the distance limit for a fifth and later seam is the largest distance ever inserted, never lowered after a
//     nearer seam pushed the farthest out (00502165), so a seam between the current fourth and that maximum is
//     still inserted (evicting the fourth);
//   - no test for a keeper without rooms: the nearest room is then a null pointer and its centre is read from address
//     0x27 (00502127; latent, the Heart is a room);
//   - the tile marks have (width x height) / 4 bytes, so a map whose tile count is not a multiple of 4 has its last
//     tiles' marks beyond the block (latent: those are border rock);
//   - the flood reads its neighbours without a bounds test (a gold tile on the map's border would read outside the
//     map; latent: the border is rock).
void aao::recon::goldDepositScan(MyComputerPlayer &computer, const Use &use) {
    int32_t distances[4] = {0, 0, 0, 0}; // [esp + 0x6C]
    int32_t largest = 0;                 // [esp + 0x38]
    int32_t inserted = 0;                // [esp + 0x4C]
    for (dk2::MyGoldDeposits &deposit : computer.goldDeposits) { // 00501C3D
        deposit.x = 0;
        deposit.y = 0;
        deposit.f4 = 0;
    }
    const int32_t width = computer.world->cmap.width;   // [esp + 0x50]
    const int32_t height = computer.world->cmap.height; // [esp + 0x54]
    auto *const stack = static_cast<uint8_t *>(exeOperatorNew((uint32_t(height) * uint32_t(width)) << 2));
    if (!stack) return; // 00501C7D
    auto *const marks = static_cast<uint8_t *>(
        exeOperatorNew((uint32_t(computer.world->cmap.height) * uint32_t(computer.world->cmap.width)) >> 2));
    if (!marks) { // 00501CA5
        exeOperatorDelete(stack);
        return;
    }
    // 00501CB6: both blocks cleared (rep stosd / stosb), their sizes read from the world again.
    std::memset(stack, 0, (uint32_t(computer.world->cmap.height) * uint32_t(computer.world->cmap.width)) << 2);
    std::memset(marks, 0, (uint32_t(computer.world->cmap.height) * uint32_t(computer.world->cmap.width)) >> 2);

    int32_t rowStart = 0; // [esp + 0x40]
    for (int32_t y = 0; y < height; ++y, rowStart += width) {
        for (int32_t x = 0; x < width; ++x) {
            if (computer.world->v_sub_509450(x, y)->f185 == 0) continue; // 00501D30
            const uint32_t seed = uint32_t(x) + uint32_t(rowStart);
            if (tileMarks(marks, seed) & 2) continue;

            // 00501D63: the flood. The stack holds tiles (x, y words); `top` counts them ([esp + 0x1C]).
            int32_t tiles = 1;          // [esp + 0x24]
            int32_t sumX = x, sumY = y; // [esp + 0x14], [esp + 0x18]; later the seam's site
            uint32_t gold = uint16_t(computer.world->v_sub_509450(x, y)->f185); // [esp + 0x3C]
            uint32_t top = 0;
            store32(stack + top * 4, uint32_t(uint16_t(x)) | uint32_t(uint16_t(y)) << 16);
            markTile(marks, seed, 3);
            ++top;
            // [economy] gold_mark_batch_tiles: does a tile of the seam carry a task of the keeper.
            bool marked = use.goldMarkBatchTiles != 0 && taskOn(computer, x, y);
            do { // 00501DCE
                --top;
                uint8_t *push = stack + top * 4; // [esp + 0x34]: the next push overwrites the tile taken
                const uint32_t fromX = load32(push) & 0xFFFF, fromY = load32(push) >> 16;
                for (const dk2::Pos2i &delta : dk2::g_deltaLocs) { // 006BC350, four entries
                    const uint32_t nextX = fromX + uint32_t(delta.x), nextY = fromY + uint32_t(delta.y);
                    const uint32_t tile = nextY * uint32_t(width) + nextX; // the width read at the start
                    if (tileMarks(marks, tile) & 2) continue;
                    // 00501E34: the terrain read in place, the map's width read from the world again.
                    const dk2::MyMapElement *const element = mapElementAt(computer.world, nextX, nextY);
                    const uint8_t found = dk2::g_MyTerrainDataObj_arr[element->arr6DA4A8_idx]->f185 != 0;
                    markTile(marks, tile, uint8_t(found | 2));
                    if (!found) continue;
                    store32(push, (nextX & 0xFFFF) | nextY << 16);
                    push += 4;
                    ++top;
                    ++tiles;
                    sumX = int32_t(uint32_t(sumX) + nextX);
                    sumY = int32_t(uint32_t(sumY) + nextY);
                    gold += uint16_t(computer.world->v_sub_509450(int(nextX), int(nextY))->f185); // 00501EC6
                    if (use.goldMarkBatchTiles && !marked) marked = taskOn(computer, int(nextX), int(nextY));
                }
            } while (top != 0);

            // 00501EFE: the site. The mean tile, else the spiral around it.
            const int32_t meanX = sumX / tiles, meanY = sumY / tiles; // idiv
            bool searching = true; // [esp + 0x13]
            dk2::CWorld *const world = computer.world; // ebx for the first two calls
            const uint32_t mapHeight = uint32_t(world->v_getCMapHeight_508FB0());
            const uint32_t larger = uint32_t(world->v_getCMapWidth_508FA0()) > mapHeight // unsigned (jbe)
                ? uint32_t(computer.world->v_getCMapWidth_508FA0())
                : uint32_t(computer.world->v_getCMapHeight_508FB0());
            const int32_t limit = int32_t(larger * 2); // [esp + 0x58]
            if (computer.world->v_testCoordsInBounds_509090(uint32_t(meanX), uint32_t(meanY)) &&
                !terrainFlag2(computer.world, uint32_t(meanX), uint32_t(meanY))) {
                sumX = meanX;
                sumY = meanY;
                searching = false;
            }
            // 00501FAA: the spiral starts one tile right of the mean, with a column (y) leg of one tile.
            int32_t spiralX = meanX + 1, spiralY = meanY;
            int32_t step = 1;      // [esp + 0x48]: the column leg's y step
            int32_t legLeft = 1;   // [esp + 0x30]: tiles left in the column leg
            int32_t length = 1;    // [esp + 0x24]: tiles left in the row leg, and the leg length
            int32_t across = 0;    // ebx: the row leg's x step
            bool row = false;      // [esp + 0x34]
            const auto siteAt = [&](int32_t tileX, int32_t tileY) {
                return computer.world->v_testCoordsInBounds_509090(uint32_t(tileX), uint32_t(tileY)) &&
                       !terrainFlag2(computer.world, uint32_t(tileX), uint32_t(tileY));
            };
            while (searching) {
                if (!row) { // 00501FD6
                    for (;;) {
                        if (siteAt(spiralX, spiralY)) { // 0050208B
                            sumX = spiralX;
                            sumY = spiralY;
                            searching = false;
                            break;
                        }
                        spiralY += step; // 00502013
                        if (--legLeft != 0) continue;
                        length += 1; // 00502024
                        row = true;
                        legLeft = length;
                        across = -step;
                        break;
                    }
                } else { // 0050203F
                    for (;;) {
                        if (siteAt(spiralX, spiralY)) {
                            sumX = spiralX;
                            sumY = spiralY;
                            searching = false;
                            break;
                        }
                        spiralX += across; // 0050207C
                        if (--length != 0) continue;
                        length = legLeft; // 00502095
                        step = across;
                        row = false;
                        if (legLeft >= limit) { // signed (jl): give up
                            sumX = 0; // DEFECT kept: y stays the sum
                            searching = false;
                        }
                        break;
                    }
                }
            }

            // 005020C4: the distance to the keeper's nearest room; the room's centre is read again (00502127).
            // [expansion.route] planner: the nearest dungeon room (dungeonRoom), the room the seam's route would start
            // from; a keeper without one keeps the native nearest room.
            CRoom *nearest = use.routePlanner ? nearestDungeonRoom(computer, sumX, sumY) : nullptr;
            if (!nearest) nearest = nearestOwnRoom(computer, sumX, sumY);
            const uint32_t centre = load32(reinterpret_cast<const uint8_t *>(nearest) + 0x27); // DEFECT kept: no null test
            const uint32_t dx = uint32_t(sumX) - (centre & 0xFFFF), dy = uint32_t(sumY) - (centre >> 16);
            int32_t distance = int32_t(dx * dx + dy * dy);
            // [economy] deposit_size_weight: the gold tiles of the seam's mining area (the square of
            // mining_area_radius around its site, other seams' tiles included, at most 10) shorten its distance.
            if (use.depositSizeWeight && distance >= 0 && distance < 0x01000000) {
                unsigned tiles = 0;
                const int reach = int(use.miningRadius);
                for (int ay = sumY - reach; ay <= sumY + reach && tiles < 10; ++ay)
                    for (int ax = sumX - reach; ax <= sumX + reach && tiles < 10; ++ax)
                        if (inMap(computer, ax, ay) && computer.world->v_sub_509450(ax, ay)->f185 != 0) ++tiles;
                if (tiles == 0) tiles = 1;
                distance = int32_t(uint32_t(distance) * 100u / (100u + use.depositSizeWeight * (tiles - 1)));
            }
            // [economy] gold_mark_batch_tiles: a seam that is being mined is ranked behind every seam that is not, so
            // the next gold search takes the next deposit; before the failed sites.
            if (marked && distance >= 0 && distance < 0x20000000) distance += 0x20000000;
            // Policy Use::failedGoldSites: a site the memory remembers as failed is ranked
            // behind every seam that is not (a map's squared distance is far below 2^30); with four failed seams the
            // nearest of them is still found, and retried.
            if (use.failedGoldSites && use.memory && distance >= 0 && distance < 0x40000000 &&
                use.memory->goldSiteFailed(computer, uint32_t(sumX) & 0xFFFF, uint32_t(sumY) & 0xFFFF))
                distance += 0x40000000;
            if (inserted >= 4 && distance >= largest) continue; // 0050215A
            ++inserted;
            if (distance > largest) largest = distance; // 0050216A
            int32_t slot = inserted >= 4 ? 3 : inserted - 1;
            // 0050218F: insertion, the nearer seams in front. The shifted slots are read from the keeper's memory.
            while (slot != 0 && distance < distances[slot - 1]) { // signed (jge)
                distances[slot] = distances[slot - 1];
                std::memcpy(&computer.goldDeposits[slot], &computer.goldDeposits[slot - 1], 8);
                --slot;
            }
            distances[slot] = distance; // 005021B4
            computer.goldDeposits[slot].x = uint16_t(sumX);
            computer.goldDeposits[slot].y = uint16_t(sumY);
            computer.goldDeposits[slot].f4 = int(gold);
        }
    }
    exeOperatorDelete(stack); // 0050220C
    exeOperatorDelete(marks);
}

// ---------------------------------------------------------------------------------------------------------------------
// Economy: task phase 7, the route dig 004FDC50, and its enemy-land test 004FDB90.

namespace {
    // 006BC3B0: nine (x, y) steps of two dwords each: the eight neighbours, from north clockwise, and the tile itself
    // (0, 0). Flame has no symbol for it (g_aroundDeltaLocs, 006BC370, ends where it begins).
    constexpr uintptr_t enemyLandSteps = 0x006BC3B0;

    // 00452970 (MyGlobNav_route4_452970): asks the world's map (CWorld +0x9DA) for a route between the centres of two
    // tiles. The listing shows a thiscall of the map (ecx is the map, read at +0x18) with seven stack arguments, which
    // it pops (ret 0x1C). Flame declares it as a free function without the map, which cannot make this call, so it is
    // called at its image address (imageDelta is 0 in the game) through a pointer of the listing's signature: a
    // thiscall is entered like a fastcall whose second (edx) argument is unused. The game runs the same code as the
    // original call, and the equivalence test reaches its stub at the same entry.
    BOOL exeNavigationRoute(dk2::CMap *map, int *from, int *to, uint32_t tag, int a, int b, int c, int d) {
        using Route = BOOL(__fastcall *)(dk2::CMap *, void *, int *, int *, uint32_t, int, int, int, int);
        return reinterpret_cast<Route>(0x00452970 + aao::recon::imageDelta)(map, nullptr, from, to, tag, a, b, c, d);
    }

    // 004FE026, 004FE04D, 004FE074: the end of the route task. The task phase (bits 22-25) takes the next phase
    // (bits 26-29), the next phase becomes 4 (bit 28 set, bits 26, 27 and 29 cleared) and the task's time counter 0.
    // The three places are the same code; the flags are read once, before both writes.
    void endRouteTask(MyComputerPlayer &computer) {
        const uint32_t flags = computer.flags;
        computer.taskTimeCounter = 0;
        computer.flags = (flags & 0xD03FFFFF) | ((((flags >> 26) & 0xF) | 0x40) << 22);
    }

    // 004FDFB8. The cursor met enemy land during an attack: the low nibble of +0x4BA (the attacked player's index plus
    // one) is decremented, and the first of that player's eight tunnel slots (MyComputerPlayer +0x9F, 0x41 bytes per
    // player, eight bytes per slot) whose first word is 0 receives the cursor (+0x76) and the target (+0x72). No free
    // slot: nothing is recorded. The nibble is cleared either way.
    void recordEnemyTunnel(MyComputerPlayer &computer) {
        const uint32_t old = uint32_t(computer.blibBlubBlob);
        const uint32_t value = ((((old - 1) ^ old) & 0xF) ^ old); // only the low nibble changes, and wraps
        computer.blibBlubBlob = int(value);
        dk2::MyEnemyBreache &breach = computer.enemyBreaches[value & 0xF];
        for (dk2::AABBs &tunnel : breach.tunnels) { // 004FDFE1
            if (tunnel.startX != 0) continue;
            store32(&tunnel.endX, load32(&computer.digRoomAtX));          // 004FDFFC
            store32(&tunnel.startX, load32(&computer.digRoomAtCurrentX)); // 004FE018
            break;
        }
        computer.blibBlubBlob = int(uint32_t(computer.blibBlubBlob) & 0xFFFFFFF0); // 004FE01F
    }

    // 004FDD39..004FDD95 (Wooden Bridge 8 on water) and 004FDDAD..004FDE5A (Stone Bridge 17 on water or lava): the
    // world says whether a bridge of the type can be placed on the cursor tile (slot 0x22C), the player builds it
    // (004C5B40), and the line walker 00502230, which stays native, moves the cursor on. Returns true when the walker
    // answered 0 (the task ends); false when the world or the build refused (the same tile is tried again) or the walker
    // moved on. The cursor and the player are read again from memory for each call, as the original does.
    //
    // The tag is pushed with the high word of the player pointer above it; the callee reads it as a word.
    bool bridgeBuilt(MyComputerPlayer &computer, uint8_t bridge) {
        if (!computer.world->v_sub_509280(computer.digRoomAtCurrentX, computer.digRoomAtCurrentY,
                int16_t(computer.cplayer->f0_tagId), bridge))
            return false;
        return computer.cplayer->fun_4C5B40(computer.digRoomAtCurrentX, computer.digRoomAtCurrentY, bridge, 0, 0) != 0;
    }

    bool bridgeStep(MyComputerPlayer &computer, uint8_t bridge) {
        if (!bridgeBuilt(computer, bridge)) return false;
        return computer.fun_502230() == 0;
    }

    // 004FDF1B..004FDF8D: the arrival query of the route dig on open ground. The navigation query 00452970 is asked for
    // a route between the centres of the target and the cursor.
    bool arrivalByNavigation(MyComputerPlayer &computer) {
        int target[3] = {int(tileCentre(computer.digRoomAtX)), int(tileCentre(computer.digRoomAtY)), 0};
        int cursor[3] = {int(tileCentre(computer.digRoomAtCurrentX)), int(tileCentre(computer.digRoomAtCurrentY)), 0};
        // 004FDF71: the tag is pushed in the low word of the register that holds the cursor's x centre, whose high
        // word is still that centre's.
        const uint32_t tag = (uint32_t(cursor[0]) & 0xFFFF0000) | computer.cplayer->f0_tagId;
        return exeNavigationRoute(&computer.world->cmap, target, cursor, tag, 1, 0, 0, 0) != 0; // 004FDF8D
    }

    // Policy Use::goldRouteFailure. A gold route is task phase 7 with the
    // seam dig (6) as its next phase (004FD72A). For such a route the enhanced policy makes the route dig decide how a
    // route that did not reach its target ended; every other route (a Portal claim, a plot's joining route) and the
    // native policy keep the original ends.
    bool goldRoutePolicy(const MyComputerPlayer &computer, const aao::recon::Use &use) {
        return use.goldRouteFailure && ((computer.flags >> 26) & 0xF) == 6;
    }

    // The route of an expansion objective, which the memory names, gets the same classification of its ends as a gold
    // route under the gold route failure policy, whatever its next phase.
    bool routePolicy(const MyComputerPlayer &computer, const aao::recon::Use &use, bool objective) {
        return objective || goldRoutePolicy(computer, use);
    }

    // A failed route is given up with the state the route dig itself writes for a target outside the build area
    // (004FDCA8): task phase 4, next phase 4, time counter 0. The seam dig does not run; the memory decides what to
    // remember (not enemy land). The gold memory hears a gold route, the objective memory an objective route.
    void giveUpRoute(MyComputerPlayer &computer, const aao::recon::Use &use, bool objective,
                     aao::recon::Memory::RouteEnd end) {
        const bool gold = goldRoutePolicy(computer, use); // before the flags change
        computer.taskTimeCounter = 0;
        computer.flags = (computer.flags & 0xD13FFFFF) | 0x11000000;
        if (gold && use.memory) use.memory->goldRouteEnded(computer, end);
        // [expansion.guarded_objectives] retry_ticks: an unready keeper is no failure of the route; the
        // objective keeps its rank and is judged again soon.
        if (objective && end == aao::recon::Memory::RouteEnd::Guarded && use.guardedRetryTicks)
            use.memory->holdTarget(computer, use.guardedRetryTicks);
        if (objective) use.memory->objectiveRouteEnded(computer, end);
    }

    // The route met water or lava for which no bridge is available (004FE074).
    void endRouteWithoutBridge(MyComputerPlayer &computer, const aao::recon::Use &use, bool objective,
                               aao::recon::Memory::RouteEnd end) {
        if (routePolicy(computer, use, objective)) giveUpRoute(computer, use, objective, end);
        else endRouteTask(computer);
    }

    // The line walker 00502230 answered 0 (004FE074; 004FE026 after a bridge): natively the task ends. Under the policy,
    // for a gold route, the walker's wall-hug bit (bit 1 of +0x00: set when a wall walk starts, 00502420, and cleared
    // only on reaching the walk's exit, 005027A1, which answers 1) tells its two answers 0 apart. Clear: the straight
    // line from the cursor to the target, the target included, is open ground (0050225E); this is an arrival, and the
    // cursor takes the target as at 004FE04D, so the seam dig runs at the target. Set: the wall walk came back to its
    // start (00502710); the route failed. The same for an objective route.
    void walkerAnsweredZero(MyComputerPlayer &computer, const aao::recon::Use &use, bool objective) {
        if (!routePolicy(computer, use, objective)) {
            endRouteTask(computer);
            return;
        }
        if (computer.flags & 2) {
            giveUpRoute(computer, use, objective, aao::recon::Memory::RouteEnd::WalkGaveUp);
            return;
        }
        const bool gold = goldRoutePolicy(computer, use);
        endRouteTask(computer);
        store32(&computer.digRoomAtCurrentX, load32(&computer.digRoomAtX));
        if (gold && use.memory) use.memory->goldRouteEnded(computer, aao::recon::Memory::RouteEnd::OpenLine);
        if (objective) use.memory->objectiveRouteEnded(computer, aao::recon::Memory::RouteEnd::OpenLine);
    }

    // An objective route that reached its target marks the target when it is diggable and not
    // yet a task of the keeper (the tile beside a gem seam, which the native route stops in front of), with the route's
    // own capacity rule (at least 51 free task entries). A refusal changes nothing else.
    void markObjectiveTarget(MyComputerPlayer &computer) {
        const int x = computer.digRoomAtX, y = computer.digRoomAtY;
        if (!inMap(computer, x, y) || !(terrainFlags(computer, x, y) & 8) || taskOn(computer, x, y)) return;
        CPlayer *const player = computer.cplayer;
        if (uint32_t(0x1F4u - player->taskStack->numberOfFreeTasks) >= 0x1C2u) return;
        if (issueDig(computer.world, uint32_t(y) << 16 | uint32_t(x), player->f0_tagId) != 0)
            computer.untagGoldCounter = 0xF0;
    }

    // [economy] route_dig_ahead: after the cursor tile is marked, the next tiles of the straight line
    // from the cursor to the target (a Bresenham line; the native walker 00502230 is not modelled, so its path may leave
    // this line around rock) are marked too, up to route_dig_ahead tiles counting the cursor's. The run stops before the
    // target, at a tile that is not taggable (flag 8 without flag 2), at the capacity rule of the route dig, or at a
    // refusal of the action handler. A tile that already carries a task of the keeper is passed over and counted.
    void markRouteAhead(MyComputerPlayer &computer, const aao::recon::Use &use) {
        int x = computer.digRoomAtCurrentX, y = computer.digRoomAtCurrentY;
        const int toX = computer.digRoomAtX, toY = computer.digRoomAtY;
        const int dx = absolute(toX - x), dy = -absolute(toY - y);
        const int sx = x < toX ? 1 : -1, sy = y < toY ? 1 : -1;
        int error = dx + dy;
        CPlayer *const player = computer.cplayer;
        for (unsigned ahead = 1; ahead < use.routeDigAhead; ++ahead) {
            const int doubled = 2 * error;
            if (doubled >= dy) {
                error += dy;
                x += sx;
            }
            if (doubled <= dx) {
                error += dx;
                y += sy;
            }
            if (x == toX && y == toY) return;
            if (!inMap(computer, x, y)) return;
            const uint32_t flags = terrainFlags(computer, x, y);
            if (!(flags & 8) || (flags & 2)) return;
            if (taskOn(computer, x, y)) continue;
            if (uint32_t(0x1F4u - player->taskStack->numberOfFreeTasks) >= 0x1C2u) return;
            if (issueDig(computer.world, uint32_t(y) << 16 | uint32_t(x), player->f0_tagId) == 0) return;
            computer.untagGoldCounter = 0xF0;
        }
    }
}

// 004FDB90. True (1) when a tile of the 3 x 3 square around a tile (position: x in the low word, y in the high word)
// belongs to a player the keeper's player is hostile to (CPlayer::fun_4BF390 with the tile's owner tag, the low 12
// bits of word +8 of the map element). The nine tiles are taken in the order of the step table 006BC3B0. A tile is
// looked at only when x is below the map width (world slot 0x1CC) and then y below the map height (slot 0x1D0), both
// asked afresh for each tile and compared unsigned, so a step to -1 is out of the map. The map is read in place.
int aao::recon::enemyLandTest(MyComputerPlayer &computer, int position) {
    const uint32_t x = uint32_t(position) & 0xFFFF, y = uint32_t(position) >> 16;
    for (uint8_t step = 0; step < 9; ++step) { // byte counter, unsigned (jb)
        const uint8_t *const delta = imageBytes(enemyLandSteps + uint32_t(step) * 8);
        const uint32_t tileY = load32(delta + 4) + y;
        const uint32_t tileX = load32(delta) + x;
        if (tileX >= uint32_t(computer.world->v_getCMapWidth_508FA0())) continue;  // 004FDBE3 (jae)
        if (tileY >= uint32_t(computer.world->v_getCMapHeight_508FB0())) continue; // 004FDBF2 (jae)
        const uint16_t owner = uint16_t(uint16_t(mapElementAt(computer.world, tileX, tileY)->_playerIdFFF) & 0xFFF);
        if (computer.cplayer->fun_4BF390(owner)) return 1; // 004FDC1D: the whole answer
    }
    return 0;
}

// 004FDC50. Task phase 7: dig the route from the cursor (+0x76, +0x78) to the target (+0x72, +0x74), one pass per unit
// of the budget, the unit spent at the top of the pass. Returns the budget that is left.
//
// First, a target outside the build area (+0x12..+0x1E, signed) ends the task at once with budget 0 (phase 4, next 4),
// unless the next phase is 0 or 4. Then each pass:
//   - cursor on the target: the task ends (endRouteTask);
//   - during an attack (low nibble of +0x4BA) a cursor with enemy land in its 3 x 3 square (004FDB90) records the
//     tunnel (recordEnemyTunnel) and ends the task;
//   - otherwise by the terrain flags of the cursor tile (dword +0x17B of world slot 0x6C, asked once):
//       0x80 (water): a Wooden Bridge when its availability (004BAB20) is 3, else a Stone Bridge when its availability
//            is 3, else the task ends; a refused bridge is tried again (as the same type) on the next pass;
//       0x100 (lava): a Stone Bridge when its availability is 3, else the task ends;
//       8 (diggable): unless the tile is already a dig or claim task (00508290 answers 1 or 2), a dig action needs at
//            least 51 free task entries (500 - free below 450, unsigned) and the handler's acceptance, or the call ends
//            with budget 0 and the task goes on; the cursor does not move (the next pass looks at the same tile);
//       else (open ground): when the navigation query 00452970 finds a route between the centres of the target and the
//            cursor, the cursor jumps to the target and the task ends; else the line walker moves the cursor, and its
//            answer 0 ends the task.
// The function stops when the budget is spent.
//
// The original's C++ exception frame (0064D0E8) is the compiler's bookkeeping for the action object and is not
// reproduced.
//
// [expansion.route] and [expansion.door_breach]: for a route the planner serves (`route` is its
// state: an objective route or a gold route, never under the native policy) the pass differs in three places.
//   - The cursor's next tile comes from the least-cost path (planMove) instead of the line walker, after a bridge and on
//     open ground. Without a path the route is given up (NoRoute) when its ends are classified; a gold route whose ends
//     are not keeps the walker.
//   - The arrival query ends the route only when the rest of the path needs no digging, no bridge and no door: the
//     planner chose to dig where digging is the cheaper way, and a route never "arrives" in front of a hostile door.
//   - A hostile door on the next tile holds the cursor while the breach runs (breachDoor); the call then ends.
namespace {
    // How the attack route ended, judged after the route dig left the route phase: the
    // planner found no path; the native enemy-land test stored the tunnel (it cleared the planner's nibble); the cursor
    // is on the target (the walk or the navigation arrival); the line walker's wall walk came back (bit 1); the cursor
    // stands on water or lava (no bridge); else another end of the task. `guarded`: the route was given up for guards it
    // was not ready for.
    aao::recon::Memory::AttackEnd attackEnd(MyComputerPlayer &computer, const aao::recon::Memory::AttackRoute &route,
                                            uint32_t nibbleBefore, bool noPath, bool guarded, bool stalled = false) {
        using AttackEnd = aao::recon::Memory::AttackEnd;
        if (noPath) return AttackEnd::NoRoute;
        if (guarded) return AttackEnd::Guarded;
        if (stalled) return AttackEnd::Stalled; // no progress for [expansion] stall_ticks
        if (route.launched && nibbleBefore && !(uint32_t(computer.blibBlubBlob) & 0xF)) return AttackEnd::TunnelStored;
        if (computer.digRoomAtX == computer.digRoomAtCurrentX && computer.digRoomAtY == computer.digRoomAtCurrentY)
            return AttackEnd::Arrived;
        if (computer.flags & 2) return AttackEnd::WalkGaveUp;
        const uint32_t terrain = terrainFlags(computer, computer.digRoomAtCurrentX, computer.digRoomAtCurrentY);
        if (terrain & 0x80) return AttackEnd::WaterWithoutBridge;
        if (terrain & 0x100) return AttackEnd::LavaWithoutBridge;
        return AttackEnd::Ended;
    }

    char routePasses(MyComputerPlayer &computer, char budget, const aao::recon::Use &use, bool objective,
                     aao::recon::Memory::RouteState *route) {
        using Memory = aao::recon::Memory;
        for (;;) {
            budget = char(budget - 1); // 004FDCD0
            // The door of a running breach is looked at first, so that its fall is seen before anything
            // can end the route.
            if (route && route->breach.active) closeFallenBreach(computer, use, *route);
            if (computer.digRoomAtX == computer.digRoomAtCurrentX && computer.digRoomAtY == computer.digRoomAtCurrentY) {
                if (objective) markObjectiveTarget(computer);
                endRouteTask(computer); // 004FE026
                if (objective) use.memory->objectiveRouteEnded(computer, Memory::RouteEnd::OpenLine);
                return budget;
            }
            // [attack] route_hero_land: a planned attack route that may cross the heroes' land ends at the attacked
            // keeper's border only.
            const bool attackedOnly = route && route->attack && use.attackHeroLand;
            if ((computer.blibBlubBlob & 0xF) && // 004FDCEA
                (attackedOnly ? attackedLandBeside(computer, route->attackedTag, computer.digRoomAtCurrentX,
                                    computer.digRoomAtCurrentY)
                              : aao::recon::testEnemyLand(computer, int(load32(&computer.digRoomAtCurrentX)), use) != 0)) {
                recordEnemyTunnel(computer); // 004FDFB8
                if (routePolicy(computer, use, objective)) giveUpRoute(computer, use, objective, Memory::RouteEnd::EnemyLand);
                else endRouteTask(computer);
                return budget;
            }
            // The planner's path from the cursor.
            const RoutePlanned planned = route ? routePlanFor(computer, use, objective, *route) : RoutePlanned::Ready;
            if (planned == RoutePlanned::Guarded) { // given up, whatever the route's kind
                giveUpRoute(computer, use, objective, Memory::RouteEnd::Guarded);
                return budget;
            }
            if (planned == RoutePlanned::NoPath) {
                // A resumed tunnel without a path is dug along the line, as by the original.
                const bool resumed = route->attack && route->resumed;
                if (route->attack && !resumed) { // no path to the border; it ends (endAttackRoute)
                    use.memory->attackRoute(computer).noPath = true;
                    endRouteTask(computer);
                    return budget;
                }
                if (!resumed && routePolicy(computer, use, objective)) {
                    giveUpRoute(computer, use, objective, Memory::RouteEnd::NoRoute);
                    return budget;
                }
                route->walker = true; // a gold route whose ends are not classified: the line walker digs it
                route->walkerX = computer.digRoomAtX;
                route->walkerY = computer.digRoomAtY;
                route = nullptr;
            }
            const uint32_t terrain = uint32_t(
                computer.world->v_sub_509450(computer.digRoomAtCurrentX, computer.digRoomAtCurrentY)->_flags); // 004FDD19
            if (terrain & 0x80) { // water
                if (route) { // the bridge the original would build, then the path's next tile
                    const uint8_t bridge = computer.cplayer->fun_4BAB20(8) == 3 ? 8
                        : computer.cplayer->fun_4BAB20(0x11) == 3 ? 0x11 : 0;
                    if (!bridge) {
                        endRouteWithoutBridge(computer, use, objective, Memory::RouteEnd::WaterWithoutBridge);
                        return budget;
                    }
                    if (bridgeBuilt(computer, bridge) && planMove(computer, use, objective, *route) != PlanMove::Moved)
                        return budget;
                } else if (computer.cplayer->fun_4BAB20(8) == 3) { // 004FDD2F
                    if (bridgeStep(computer, 8)) {
                        walkerAnsweredZero(computer, use, objective); // 004FE074
                        return budget;
                    }
                } else if (computer.cplayer->fun_4BAB20(0x11) == 3) { // 004FDD9F
                    if (bridgeStep(computer, 0x11)) {
                        walkerAnsweredZero(computer, use, objective); // 004FE026
                        return budget;
                    }
                } else {
                    endRouteWithoutBridge(computer, use, objective, Memory::RouteEnd::WaterWithoutBridge); // 004FE074
                    return budget;
                }
            } else if (terrain & 0x100) { // 004FDDEC: lava
                if (route) {
                    if (computer.cplayer->fun_4BAB20(0x11) != 3) {
                        endRouteWithoutBridge(computer, use, objective, Memory::RouteEnd::LavaWithoutBridge);
                        return budget;
                    }
                    if (bridgeBuilt(computer, 0x11) && planMove(computer, use, objective, *route) != PlanMove::Moved)
                        return budget;
                } else if (routePolicy(computer, use, objective)) { // the two ends told apart (one availability call)
                    if (computer.cplayer->fun_4BAB20(0x11) != 3) {
                        endRouteWithoutBridge(computer, use, objective, Memory::RouteEnd::LavaWithoutBridge);
                        return budget;
                    }
                    if (bridgeStep(computer, 0x11)) {
                        walkerAnsweredZero(computer, use, objective);
                        return budget;
                    }
                } else if (computer.cplayer->fun_4BAB20(0x11) != 3 || bridgeStep(computer, 0x11)) {
                    endRouteTask(computer); // 004FE074, 004FE026
                    return budget;
                }
            } else if (terrain & 8) { // 004FDE65: diggable
                if (route) watchHostileWall(computer, use, false); // the hostile wall watch
                // The action takes the cursor as it was before the task lookup (edi), the player is read again after it.
                const uint32_t position = uint32_t(computer.digRoomAtCurrentY) << 16 | computer.digRoomAtCurrentX;
                const uint8_t task = computer.cplayer->taskStack->sub_508290(&computer.digRoomAtCurrentX);
                if (task != 1 && task != 2) { // 004FDE91
                    CPlayer *const player = computer.cplayer;
                    if (uint32_t(0x1F4u - player->taskStack->numberOfFreeTasks) >= 0x1C2u) return 0; // 004FDEBE -> 004FE047
                    // 004FDEF3; neg / sbb / inc tests the whole 32-bit answer for 0.
                    if (issueDig(computer.world, position, player->f0_tagId) == 0) return 0; // 004FE047
                    computer.untagGoldCounter = 0xF0; // 004FDF0D
                }
                // [economy] route_dig_ahead, outside an attack; along the planner's path when there is one.
                if (use.routeDigAhead > 1 && !(computer.blibBlubBlob & 0xF)) {
                    if (route) markPlanAhead(computer, use, *route);
                    else markRouteAhead(computer, use);
                }
            } else if (route) { // open ground under the planner
                watchHostileWall(computer, use, true); // the hostile wall watch
                if (!workOnPlan(computer, use, objective, *route) && arrivalByNavigation(computer)) {
                    endRouteTask(computer); // as 004FE04D: and the cursor jumps to the target
                    store32(&computer.digRoomAtCurrentX, load32(&computer.digRoomAtX));
                    if (objective) use.memory->objectiveRouteEnded(computer, Memory::RouteEnd::OpenLine);
                    return budget;
                }
                if (planMove(computer, use, objective, *route) != PlanMove::Moved) return budget;
            } else { // 004FDF1B: open ground
                if (arrivalByNavigation(computer)) { // 004FDF8D
                    endRouteTask(computer); // 004FE04D: and the cursor jumps to the target
                    store32(&computer.digRoomAtCurrentX, load32(&computer.digRoomAtX));
                    if (objective) use.memory->objectiveRouteEnded(computer, Memory::RouteEnd::OpenLine);
                    return budget;
                }
                if (computer.fun_502230() == 0) { // 004FDF9C
                    walkerAnsweredZero(computer, use, objective); // 004FE074
                    return budget;
                }
            }
            if (budget == 0) return budget; // 004FDFA9
        }
    }
}

char aao::recon::routeDig(MyComputerPlayer &computer, char actionsLeft, const Use &use) {
    char budget = actionsLeft; // [esp + 0x4C]
    // Is this the route of an expansion objective (never under the native policy).
    const bool objective = use.expansion && use.memory && use.memory->objectiveRoute(computer);
    // The attack route the planner handed over, noted before anything of this call
    // can end it (the build area test below included). A launched one is served by the planner with [attack]
    // route_planner; how it ends (any end, the native ones included) is judged when the call leaves the route phase.
    const bool attack = !objective && attackRouteNow(computer, use);
    if (attack) guardedSample(computer, use); // diagnostics only
    const Memory::AttackRoute attackBefore = attack ? use.memory->attackRoute(computer) : Memory::AttackRoute{};
    const uint32_t nibbleBefore = uint32_t(computer.blibBlubBlob) & 0xF;
    if (!insideBuildArea(computer, computer.digRoomAtX, computer.digRoomAtY)) { // 004FDC72
        const uint32_t flags = computer.flags;
        const uint32_t next = flags & 0x3C000000;
        if (next != 0 && next != 0x10000000) { // 004FDCA8
            computer.taskTimeCounter = 0;
            budget = 0;
            computer.flags = (flags & 0xD13FFFFF) | 0x11000000;
        }
    }
    // The planner's state for an objective route and for a gold route (next phase 6, 004FD72A);
    // null for every other route, for a route the walker digs, and under the native policy. When the call leaves the
    // route phase, whatever ended the route, the state is settled: a breach ends and the path is forgotten.
    // [attack] plan_resumed_tunnels: a resumed tunnel too; its path goes through the enemy's land.
    const bool attackPlanned = attack && use.attackRoutePlanner && (attackBefore.launched || use.attackPlanResumed);
    Memory::RouteState *route = nullptr;
    const bool joining = !objective && !attack && joiningRoute(computer, use); // the extended site search
    if (use.routePlanner && use.memory && (objective || ((computer.flags >> 26) & 0xF) == 6 || attackPlanned || joining))
        route = plannedRouteState(computer, use, objective);
    if (route) {
        route->joining = joining;
        route->joiningHero = joining && use.memory->development(computer).joinHeroLand; // the passage over the heroes' land
        route->resumed = attackPlanned && !attackBefore.launched;
        route->attack = attackPlanned;
        route->attackedTag = attackPlanned ? playerTagOfNumber(computer, attackBefore.number) : uint16_t(0);
    }
    const auto left = [&](char answer) {
        if (attack && ((computer.flags >> 22) & 0xF) != 7)
            endAttackRoute(computer, use, attackEnd(computer, attackBefore, nibbleBefore,
                use.memory->attackRoute(computer).noPath, use.memory->attackRoute(computer).guarded,
                use.memory->attackRoute(computer).stalled));
        if (use.routePlanner && use.memory && ((computer.flags >> 22) & 0xF) != 7) settleRoute(computer, use, false);
        return answer;
    };
    if (budget == 0) return left(budget); // 004FDCBB
    // Portal ownership validation: the Portal of an objective route is looked at again at
    // every call. Once it is no neutral Portal any more (another keeper took it, or this one), the route is given up for
    // one unit, nothing more is dug towards it, and the memory lets the step choose another objective at once. Taking a
    // Portal from a keeper belongs to the attack, not to the expansion.
    // The same for a neutral creature (none stands near the target any more: it joined a keeper, went
    // away or is gone; a creature that only moved is chosen again at its new tile at once) and for a magic item (no
    // unclaimed special lies on the tile any more).
    bool targetThere = true;
    if (objective) {
        const Memory::Objective kind = use.memory->objectiveKind(computer);
        if (kind == Memory::Objective::Portal) targetThere = neutralPortalAt(computer.digRoomAtX, computer.digRoomAtY);
        else if (kind == Memory::Objective::NeutralCreature)
            targetThere = neutralCreatureNear(computer, computer.digRoomAtX, computer.digRoomAtY);
        else if (kind == Memory::Objective::MagicItem)
            targetThere = unclaimedSpecialOn(computer, computer.digRoomAtX, computer.digRoomAtY);
    }
    if (!targetThere) {
        giveUpRoute(computer, use, true, Memory::RouteEnd::TargetTaken);
        return left(char(budget - 1));
    }
    // An objective route whose cursor has not moved for stall_ticks is given up and remembered (one unit).
    // Not while a door breach runs, which holds the cursor on purpose and has its own limit.
    if (objective && !(route && route->breach.active) &&
        use.memory->objectiveStalled(computer, use.expansionStallTicks)) {
        hostileWallStalled(computer, use); // the hostile wall watch
        giveUpRoute(computer, use, true, Memory::RouteEnd::Stalled);
        return left(char(budget - 1));
    }
    // A planned attack route is judged by its progress, not by the native task timeout (1680 ticks), which can end a
    // route while its bridges wait for actions.
    // The cursor moves on only once its tile is open, so the fewest path tiles left fall only by digging, bridging or
    // walking; each new least starts the native task clock again. Without one for [expansion] stall_ticks the route
    // ends (AttackEnd::Stalled). A door breach holds the cursor on purpose and has its own limit.
    if (attackPlanned && route && use.memory && use.memory->attackRoute(computer).active) {
        Memory::AttackRoute &record = use.memory->attackRoute(computer);
        const uint32_t now = computer.world->getGameTick();
        const Memory::RoutePlan &plan = route->plan;
        const unsigned tilesLeft = plan.valid && plan.length > plan.index ? plan.length - 1u - plan.index : 0xFFFFu;
        if (route->breach.active || !record.progressKnown || (plan.valid && tilesLeft < record.bestLeft)) {
            const bool gained = record.progressKnown && plan.valid && tilesLeft < record.bestLeft;
            if (!record.progressKnown || gained) record.bestLeft = uint16_t(tilesLeft);
            record.progressKnown = true;
            record.progressTick = now;
            computer.taskTimeCounter = 0;
            if (gained && (now < record.progressReportTick || now - record.progressReportTick >= 600)) {
                record.progressReportTick = now;
                const unsigned next = plan.index + 1u;
                const uint32_t ground = next < plan.length && inMap(computer, plan.x[next], plan.y[next])
                    ? terrainFlags(computer, plan.x[next], plan.y[next]) : 0;
                report(computer, use, "MILITARY_POLICY", "ATTACK_ROUTE_PROGRESS", false, 0,
                    "policy=attack_route attacked_player=%u tiles_left=%u cursor_x=%u cursor_y=%u next=%s ticks=%u",
                    unsigned(record.number), tilesLeft, unsigned(computer.digRoomAtCurrentX),
                    unsigned(computer.digRoomAtCurrentY), (ground & 1) ? "dig" : (ground & 0x180) ? "bridge" : "walk",
                    unsigned(now - record.startTick));
            }
        } else if (now >= record.progressTick && now - record.progressTick >= use.expansionStallTicks) {
            record.stalled = true;
            report(computer, use, "MILITARY_POLICY", "ATTACK_ROUTE_STALLED", false, 0,
                "policy=attack_route attacked_player=%u tiles_left=%u cursor_x=%u cursor_y=%u stall_ticks=%u",
                unsigned(record.number), unsigned(record.bestLeft), unsigned(computer.digRoomAtCurrentX),
                unsigned(computer.digRoomAtCurrentY), use.expansionStallTicks);
            endRouteTask(computer);
            return left(char(budget - 1));
        }
    }
    // [rooms.placement] plot_stall_ticks: the passage to a construction site stopped; the room is planned again.
    if (joining) {
        developmentRan(computer, use, false);
        if (!(route && route->breach.active) && joiningStalled(computer, use)) {
            computer.taskTimeCounter = 0;
            computer.flags &= 0xFC3FFFFF;
            return left(char(budget - 1));
        }
    }
    // [economy.local_treasury] before_objectives: a Treasury that could be built now beside gold the keeper works does
    // not wait for the end of the route, which is no failure and is taken up again afterwards.
    if (objective && use.treasuryFirst && !(route && route->breach.active && route->breach.fighterCount)) {
        auto &state = use.memory->development(computer);
        const uint32_t now = computer.world->getGameTick();
        if (now < state.treasuryTick || now - state.treasuryTick >= use.expansionCheckTicks) {
            state.treasuryTick = now;
            if (startLocalTreasury(computer, use, true)) {
                giveUpRoute(computer, use, true, Memory::RouteEnd::Yielded);
                computer.flags &= 0xC03FFFFF; // no task, no next task
                startLocalTreasury(computer, use, false);
                return left(char(budget - 1));
            }
        }
    }
    // [expansion] yield_ticks: room planning has waited long enough; the route is no failure and is taken up again after its turn (what was dug and bridged stays). Not while fighters are out at a door or device.
    if (objective && !(route && route->breach.active && route->breach.fighterCount) && developmentOverdue(computer, use) &&
        !developmentWaits(computer, use)) {
        auto &state = use.memory->development(computer);
        state.obstacleTicks = route && route->breach.active ? computer.world->getGameTick() - route->breach.startTick : 0;
        state.obstacleX = route ? route->breach.x : 0;
        state.obstacleY = route ? route->breach.y : 0;
        giveUpRoute(computer, use, true, Memory::RouteEnd::Yielded);
        state.due = false;
        developmentTurn(computer, use);
        return left(char(budget - 1));
    }
    return left(routePasses(computer, budget, use, objective, route));
}

// ---------------------------------------------------------------------------------------------------------------------
// Policy branches of the reconstructed tick 00500C20, task phase 0: the gold gate ([economy] gold_mark_batch_tiles,
// the scattered finite gold) and the expansion step ([expansion]). The step chooses a target and starts the native route that already exists for its kind; the route
// dig, the gold route, the seam dig and the Imps' native claiming and mining do the work.

namespace {
    using Objective = aao::recon::Memory::Objective;
    using Ineligible = aao::recon::Memory::Ineligible;

    bool goldTasksPending(MyComputerPlayer &computer, const aao::recon::Use &use) {
        if (goldDemandCovered(computer, use)) return true; // the marks in work are enough
        if (!use.goldMarkBatchTiles) return computer.cplayer->taskStack->numberInTaskList[2] != 0;
        return markedFiniteGold(computer, use.goldMarkBatchTiles) >= use.goldMarkBatchTiles;
    }

    bool listed(const aao::recon::Use &use, Objective kind) {
        for (unsigned i = 0; i < use.objectiveCount && i < aao::recon::Memory::objectiveKinds; ++i)
            if (use.objectives[i] == uint8_t(kind)) return true;
        return false;
    }

    // A candidate target and the route start the native paths would use for it: the centre of the keeper's room nearest
    // to the target (004FD660, 004FCBD8), of the keeper's dungeon rooms (dungeonRoom): a Hero Gate the map gave the
    // keeper is no start. The distance limits of the objectives are measured from that room as well.
    struct Candidate {
        uint16_t x = 0, y = 0, fromX = 0, fromY = 0;
        uint32_t distance = 0; // squared tiles from the route start
        uint8_t level = 0;     // a neutral creature's level (the higher goes first); 0 for every other
    };

    // The route start for a tile and its squared distance; false when the keeper has no room.
    // Diagnostics only: the keeper's rooms that are no dungeon rooms (dungeonRoom), which no route starts from
    // (ROUTE_ORIGIN_PASSED_OVER, an ongoing record: at most once per window in STANDARD). The first such room is named.
    void reportPassedOverRooms(MyComputerPlayer &computer, const aao::recon::Use &use) {
        unsigned rooms = 0, passed = 0, walked = 0;
        const CRoom *first = nullptr;
        for (CRoom *room = roomObject(computer.cplayer->roomList); room && walked < 512;
             room = roomObject(room->playerRoomListNodeY), ++walked) {
            ++rooms;
            if (dungeonRoom(computer, *room)) continue;
            if (!passed++) first = room;
        }
        if (!first) return;
        const uint32_t centre = load32(&first->centrePos);
        report(computer, use, "EXPANSION_OBJECTIVE", "ROUTE_ORIGIN_PASSED_OVER", true, 0,
            "policy=route_origin rooms=%u passed_over=%u room_type=%u room_x=%u room_y=%u", rooms, passed,
            unsigned(first->typeId), unsigned(centre & 0xFFFF), unsigned(centre >> 16));
    }

    bool routeStart(MyComputerPlayer &computer, int x, int y, Candidate &candidate) {
        CRoom *const nearest = nearestDungeonRoom(computer, x, y);
        if (!nearest) return false;
        const uint32_t centre = load32(&nearest->centrePos);
        candidate.x = uint16_t(x);
        candidate.y = uint16_t(y);
        candidate.fromX = uint16_t(centre & 0xFFFF);
        candidate.fromY = uint16_t(centre >> 16);
        const int dx = x - int(candidate.fromX), dy = y - int(candidate.fromY);
        candidate.distance = uint32_t(dx * dx + dy * dy);
        return true;
    }

    // The bridge verdict of the route dig (004FDD2F, 004FDD9F, 004FDDEC) for a liquid tile: available when one of the
    // bridge types has availability 3 (004BAB20); a type with availability 2 is not yet available (research); else the
    // map does not allow it.
    bool bridgeAvailable(MyComputerPlayer &computer, bool water, Ineligible &why) {
        const int wooden = water ? computer.cplayer->fun_4BAB20(8) : 0;
        const int stone = computer.cplayer->fun_4BAB20(0x11);
        if (wooden == 3 || stone == 3) return true;
        why = wooden == 2 || stone == 2 ? Ineligible::BridgeNotResearched : Ineligible::BridgesProhibited;
        return false;
    }

    bool lineEligible(MyComputerPlayer &computer, const Candidate &candidate, Ineligible &why);

    // Eligibility before selection. The build area (the route dig ends at once outside it), the retry memory, enemy
    // land around the target (004FDB90, the test the route dig makes during an attack), then a read-only probe of the
    // straight line from the route start to the target: water needs the Wooden or the Stone Bridge, lava the Stone
    // Bridge, by the route dig's rule. Rock is not judged: the native walker goes around it, and the classified
    // route end catches a failure. Last, the guarded objective policy, for every kind of objective: when hostile forces
    // guard the target or the path just found, the keeper must be ready ([expansion.guarded_objectives]).
    bool eligible(MyComputerPlayer &computer, const aao::recon::Use &use, Objective kind, const Candidate &candidate,
                  Ineligible &why) {
        if (!insideBuildArea(computer, candidate.x, candidate.y)) {
            why = Ineligible::OutOfRange;
            return false;
        }
        if (use.memory->objectiveFailed(computer, kind, candidate.x, candidate.y, use.expansionRetryTicks)) {
            why = Ineligible::RetryPending;
            return false;
        }
        // With door breaching the hero player's land around a target no longer
        // makes it ineligible (the planner's path decides, below); another hostile keeper's land still does.
        if (use.routePlanner && use.doorBreach ? hostileKeeperLand(computer, candidate.x, candidate.y)
                : aao::recon::testEnemyLand(computer, int(uint32_t(candidate.y) << 16 | candidate.x), use) != 0) {
            why = Ineligible::EnemyLand;
            return false;
        }
        // Under the route planner a path from the route's start decides, not the straight line.
        setPlanGemRoute(kind == Objective::InfiniteGold); // R4
        if (use.routePlanner
                ? !plannedEligible(computer, use, candidate.fromX, candidate.fromY, candidate.x, candidate.y, why)
                : !lineEligible(computer, candidate, why)) {
            setPlanGemRoute(false);
            return false;
        }
        setPlanGemRoute(false);
        if (guardsJudged(use, unsigned(kind)) &&
            guardedBlocked(computer, use, unsigned(kind), candidate.x, candidate.y, use.routePlanner)) {
            why = Ineligible::GuardedNotReady;
            return false;
        }
        return true;
    }

    bool lineEligible(MyComputerPlayer &computer, const Candidate &candidate, Ineligible &why) {
        int x = candidate.fromX, y = candidate.fromY;
        const int toX = candidate.x, toY = candidate.y;
        const int dx = absolute(toX - x), dy = -absolute(toY - y);
        const int sx = x < toX ? 1 : -1, sy = y < toY ? 1 : -1;
        int error = dx + dy;
        for (unsigned steps = 0; steps < 2048 && (x != toX || y != toY); ++steps) {
            const int doubled = 2 * error;
            if (doubled >= dy) {
                error += dy;
                x += sx;
            }
            if (doubled <= dx) {
                error += dx;
                y += sy;
            }
            if (!inMap(computer, x, y)) {
                why = Ineligible::OutOfRange;
                return false;
            }
            const uint32_t flags = terrainFlags(computer, x, y);
            if ((flags & 0x80) && !bridgeAvailable(computer, true, why)) return false;
            if (!(flags & 0x80) && (flags & 0x100) && !bridgeAvailable(computer, false, why)) return false;
        }
        return true;
    }

    // The order candidates of one objective are tried in: the higher level first (neutral creatures; every other
    // candidate has level 0), then the nearer.
    bool candidateBefore(const Candidate &a, const Candidate &b) {
        if (a.level != b.level) return a.level > b.level;
        return a.distance < b.distance;
    }

    // The nearest eligible candidate (the first of equals in the order found). Each ineligible one is reported.
    // Diagnostics only: `nearestWhy` receives the reason of the nearest ineligible one.
    bool takeNearest(MyComputerPlayer &computer, const aao::recon::Use &use, Objective kind, Candidate *candidates,
                     unsigned count, Candidate &taken, Ineligible *nearestWhy = nullptr) {
        for (unsigned i = 1; i < count; ++i) // insertion sort: a few candidates
            for (unsigned j = i; j > 0 && candidateBefore(candidates[j], candidates[j - 1]); --j) {
                const Candidate swap = candidates[j];
                candidates[j] = candidates[j - 1];
                candidates[j - 1] = swap;
            }
        for (unsigned i = 0; i < count; ++i) {
            Ineligible why = Ineligible::OutOfRange;
            if (eligible(computer, use, kind, candidates[i], why)) {
                taken = candidates[i];
                return true;
            }
            if (nearestWhy && i == 0) *nearestWhy = why;
            use.memory->objectiveIneligible(computer, kind, candidates[i].x, candidates[i].y, why);
        }
        return false;
    }

    constexpr unsigned candidateLimit = 32;

    // The neutral player's room, if it is a Portal nobody owns: one of the two types the native Portal path asks
    // 004C61C0 for (3 and 0x19), not destroyed, and its owner word (CRoom +0x1D) the neutral player's. The owner word is
    // asked as well as the list, so a Portal a keeper has taken is never a target whichever of the two the engine
    // changes first.
    bool neutralPortal(const CRoom &room) {
        const uint8_t type = aao::model::roomType(room);
        return (type == 3 || type == 0x19) && !aao::model::roomDestroyed(room) &&
            room.playerId == dk2::g_neutralPlayerId;
    }

    bool neutralPortalAt(unsigned x, unsigned y) {
        const auto *const neutral = static_cast<const CPlayer *>(dk2::sceneObjects[dk2::g_neutralPlayerId]);
        if (!neutral) return false;
        unsigned walked = 0;
        for (CRoom *room = aao::model::firstRoom(*neutral); room && walked < 256;
             room = aao::model::nextRoom(*room), ++walked)
            if (neutralPortal(*room) && load32(&room->centrePos) == (uint32_t(y) << 16 | uint32_t(x))) return true;
        return false;
    }

    // Neutral Portals: the rooms of the neutral player (its room list, walked as the keeper's own) of the two types the
    // native Portal path asks 004C61C0 for, 3 and 0x19, within portal_max_distance of the keeper's nearest room.
    // Only Portals nobody owns (neutralPortal); a Portal of this keeper or of another is never a target.
    unsigned portalCandidates(MyComputerPlayer &computer, const aao::recon::Use &use, Candidate *out) {
        const auto *const neutral = static_cast<const CPlayer *>(dk2::sceneObjects[dk2::g_neutralPlayerId]);
        if (!neutral) return 0;
        unsigned count = 0;
        const uint32_t limit = use.portalMaxDistance * use.portalMaxDistance;
        unsigned walked = 0;
        for (CRoom *room = aao::model::firstRoom(*neutral); room && count < candidateLimit && walked < 256;
             room = aao::model::nextRoom(*room), ++walked) {
            if (!neutralPortal(*room)) continue;
            const uint32_t centre = load32(&room->centrePos);
            Candidate candidate;
            if (!routeStart(computer, int(centre & 0xFFFF), int(centre >> 16), candidate)) continue;
            if (candidate.distance <= limit) out[count++] = candidate;
        }
        return count;
    }

    struct Survey {
        unsigned gemFaces = 0;       // gem seams the keeper works
        unsigned gemCandidates = 0;  // gem seams it does not, with an access tile in range
        Candidate gems[candidateLimit];
        unsigned vaultTiles = 0;     // claimed vault tiles of the keeper
        unsigned vaultCandidates = 0;
        Candidate vaults[candidateLimit];
        unsigned itemCandidates = 0; // special objects on ground that is not the keeper's
        Candidate items[candidateLimit];
        uint32_t goldDistance = 0xFFFFFFFFu; // the finite gold tile nearest one of the keeper's rooms (squared tiles)
        unsigned gemMarks = 0; // gem tiles this survey marked again
    };

    // finite_gold shares its rank with another listed objective: the distance of the nearest finite gold then decides
    // among the equals, and the map is surveyed for it.
    bool goldSharesRank(const aao::recon::Use &use) {
        const unsigned rank = use.objectiveRank[unsigned(Objective::FiniteGold)];
        if (!rank || !listed(use, Objective::FiniteGold)) return false;
        for (unsigned kind = 1; kind <= aao::recon::Memory::objectiveKinds; ++kind)
            if (kind != unsigned(Objective::FiniteGold) && use.objectiveRank[kind] == rank && listed(use, Objective(kind)))
                return true;
        return false;
    }

    // 00500520 (005005C8): the special objects the native activation uses, by object type.
    bool activatedSpecial(uint8_t type) {
        return type == 0x08 || (type >= 0x75 && type <= 0x7E) || type == 0x80 || type == 0x81;
    }
    constexpr uint8_t surveySpecialFlag = 4; // 0050055C: the object data flag of a special

    // Magic items: a special object of a type the native activation uses lies on the tile and
    // is not the keeper's.
    bool unclaimedSpecialOn(MyComputerPlayer &computer, int x, int y) {
        const dk2::MyMapElement *const element = mapElementAt(computer.world, uint32_t(x), uint32_t(y));
        unsigned things = 0;
        for (dk2::CThing *thing = aao::model::firstOnTile(*element); thing && things < 64;
             thing = aao::model::nextOnTile(*thing), ++things) {
            if (aao::model::thingType(*thing) != aao::model::thingIsObject) continue;
            const auto *const object = static_cast<const dk2::CObject *>(thing);
            if (!(aao::model::objectDataFlags(*object) & surveySpecialFlag)) continue;
            if (!activatedSpecial(aao::model::objectType(*object))) continue;
            if (aao::model::owner(*thing) != computer.cplayer->f0_tagId) return true;
        }
        return false;
    }

    // The keeper's special objects (its object list, the flag of 0050055C): a rise is an acquisition.
    unsigned ownSpecials(MyComputerPlayer &computer) {
        unsigned count = 0, walked = 0;
        for (dk2::CObject *object = aao::model::firstObject(*computer.cplayer); object && walked < 4096;
             object = aao::model::nextOwnedObject(*object), ++walked)
            count += (aao::model::objectDataFlags(*object) & surveySpecialFlag) != 0;
        return count;
    }

    // Neutral creatures: the creatures of the neutral player (its creature list) within
    // neutral_creature_max_distance of the keeper's nearest room. A free creature joins the keeper whose creature comes
    // near it (the engine's own conversion), so the route's Imps take it; one held in a Prison stands on a tile of that
    // Prison, and the route goes to that tile: the Imps' claiming of the Prison releases it. A creature within
    // conversionReach tiles of the keeper's own ground is left to the engine, and an unconscious one is no target.
    constexpr int conversionReach = 3;
    constexpr int neutralFollowTiles = 4;
    bool neutralCreatureNear(MyComputerPlayer &computer, int x, int y) {
        const auto *const neutral = static_cast<const CPlayer *>(dk2::sceneObjects[dk2::g_neutralPlayerId]);
        if (!neutral) return false;
        unsigned walked = 0;
        for (dk2::CCreature *creature = aao::model::firstCreature(*neutral); creature && walked < 1024;
             creature = aao::model::nextOwned(*creature), ++walked) {
            if (aao::model::stateFlags(*creature) & aao::model::flagNeverPicked) continue;
            const dk2::Vec3i &position = aao::model::position(*creature);
            if (absolute((position.x >> 12) - x) <= neutralFollowTiles && absolute((position.y >> 12) - y) <= neutralFollowTiles)
                return true;
        }
        return false;
    }

    unsigned neutralCreatureCandidates(MyComputerPlayer &computer, const aao::recon::Use &use, Candidate *out) {
        const auto *const neutral = static_cast<const CPlayer *>(dk2::sceneObjects[dk2::g_neutralPlayerId]);
        if (!neutral) return 0;
        const unsigned tag = computer.cplayer->f0_tagId;
        const uint32_t limit = use.neutralCreatureMaxDistance * use.neutralCreatureMaxDistance;
        unsigned count = 0, walked = 0;
        for (dk2::CCreature *creature = aao::model::firstCreature(*neutral); creature && count < candidateLimit &&
             walked < 1024; creature = aao::model::nextOwned(*creature), ++walked) {
            if (aao::model::stateFlags(*creature) & aao::model::flagNeverPicked) continue; // unconscious
            const dk2::Vec3i &position = aao::model::position(*creature);
            const int x = position.x >> 12, y = position.y >> 12;
            if (!inMap(computer, x, y)) continue;
            bool reached = false;
            for (int dy = -conversionReach; dy <= conversionReach && !reached; ++dy)
                for (int dx = -conversionReach; dx <= conversionReach && !reached; ++dx)
                    reached = inMap(computer, x + dx, y + dy) && !(terrainFlags(computer, x + dx, y + dy) & 1) &&
                        ownerAt(computer.world, uint32_t(x + dx), uint32_t(y + dy)) == tag;
            if (reached) continue;
            Candidate candidate;
            if (!routeStart(computer, x, y, candidate) || candidate.distance > limit) continue;
            candidate.level = aao::model::level(*creature);
            out[count++] = candidate;
        }
        return count;
    }

    // A gem seam is worked when one of its tiles carries the keeper's dig mark or has an orthogonal neighbour that is
    // the keeper's own ground (non-solid, not lava) or carries one of its tasks. Its access tile is the orthogonal
    // neighbour of one of its tiles that is not a gem and has no terrain flag 2 (not impenetrable, water or lava), with
    // the nearest route start: the native scan likewise never takes a flag-2 tile as a site.
    void surveyMap(MyComputerPlayer &computer, const aao::recon::Use &use, Survey &survey) {
        const int width = computer.world->cmap.width, height = computer.world->cmap.height;
        if (width <= 0 || height <= 0 || width > 512 || height > 512) return;
        const unsigned tag = computer.cplayer->f0_tagId;
        const bool gems = listed(use, Objective::InfiniteGold), vaults = listed(use, Objective::ManaVault);
        // Magic items, and the nearest finite gold while finite_gold shares its rank with another
        // objective (the distance decides among equals).
        const bool items = listed(use, Objective::MagicItem);
        const bool goldRanked = goldSharesRank(use);
        const uint32_t itemLimit = use.magicItemMaxDistance * use.magicItemMaxDistance;
        const uint32_t gemLimit = use.infiniteGoldMaxDistance * use.infiniteGoldMaxDistance;
        const uint32_t vaultLimit = use.manaVaultMaxDistance * use.manaVaultMaxDistance;
        static constexpr int steps[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
        // Fixed buffers (the reconstruction allocates nothing): the visited tiles and one seam of at most 256 tiles.
        static uint8_t seen[512 * 512];
        std::memset(seen, 0, size_t(width) * size_t(height));
        uint32_t seam[256];
        size_t seamSize = 0;
        if (gems) coverSurveyBegins(computer, use); // the protected sites are found afresh
        for (int y = 0; y < height; ++y) {
            for (int x = 0; x < width; ++x) {
                const uint8_t terrain = terrainAt(computer.world, uint32_t(x), uint32_t(y));
                if (terrain == claimedVaultTerrain && ownerAt(computer.world, uint32_t(x), uint32_t(y)) == tag)
                    ++survey.vaultTiles;
                if (vaults && terrain == manaVaultTerrain && survey.vaultCandidates < candidateLimit) {
                    Candidate candidate;
                    if (routeStart(computer, x, y, candidate) && candidate.distance <= vaultLimit)
                        survey.vaults[survey.vaultCandidates++] = candidate;
                }
                if (items && survey.itemCandidates < candidateLimit &&
                    ownerAt(computer.world, uint32_t(x), uint32_t(y)) != tag && unclaimedSpecialOn(computer, x, y)) {
                    Candidate candidate;
                    if (routeStart(computer, x, y, candidate) && candidate.distance <= itemLimit)
                        survey.items[survey.itemCandidates++] = candidate;
                }
                if (goldRanked && terrain == finiteGoldTerrain) {
                    Candidate candidate;
                    if (routeStart(computer, x, y, candidate) && candidate.distance < survey.goldDistance)
                        survey.goldDistance = candidate.distance;
                }
                if (!gems || terrain != gemTerrain || seen[size_t(y) * size_t(width) + size_t(x)]) continue;
                // The seam: a flood over the four neighbours.
                seamSize = 0;
                seam[seamSize++] = uint32_t(y) << 16 | uint32_t(x);
                seen[size_t(y) * size_t(width) + size_t(x)] = 1;
                for (size_t next = 0; next < seamSize && seamSize < 256; ++next) {
                    const int sx = int(seam[next] & 0xFFFF), sy = int(seam[next] >> 16);
                    for (const auto &step : steps) {
                        const int nx = sx + step[0], ny = sy + step[1];
                        if (nx < 0 || ny < 0 || nx >= width || ny >= height) continue;
                        uint8_t &mark = seen[size_t(ny) * size_t(width) + size_t(nx)];
                        if (mark || terrainAt(computer.world, uint32_t(nx), uint32_t(ny)) != gemTerrain) continue;
                        mark = 1;
                        seam[seamSize++] = uint32_t(ny) << 16 | uint32_t(nx);
                        if (seamSize == 256) break;
                    }
                }
                bool worked = false, found = false, exposed = false;
                Candidate access;
                for (size_t index = 0; index < seamSize; ++index) {
                    const int sx = int(seam[index] & 0xFFFF), sy = int(seam[index] >> 16);
                    if (taskOn(computer, sx, sy)) worked = true;
                    for (const auto &step : steps) {
                        const int nx = sx + step[0], ny = sy + step[1];
                        if (!inMap(computer, nx, ny)) continue;
                        const uint32_t flags = terrainFlags(computer, nx, ny);
                        if ((!(flags & 1) && !(flags & 0x100) && ownerAt(computer.world, uint32_t(nx), uint32_t(ny)) == tag) ||
                            taskOn(computer, nx, ny))
                            worked = true;
                        if ((flags & 2) || terrainAt(computer.world, uint32_t(nx), uint32_t(ny)) == gemTerrain) continue;
                        // R3: the access tile is a side that is not under fire once opened.
                        if (coverExposed(computer, use, nx, ny, false)) {
                            if (!found) {
                                exposed = routeStart(computer, nx, ny, access) || exposed;
                            }
                            continue;
                        }
                        Candidate candidate;
                        if (routeStart(computer, nx, ny, candidate) && (!found || candidate.distance < access.distance)) {
                            access = candidate;
                            found = true;
                        }
                    }
                }
                if (worked) {
                    ++survey.gemFaces;
                    coverSite(computer, use, true, seam, seamSize);
                    remarkGems(computer, use, seam, seamSize, survey.gemMarks); // [economy] remark_infinite_gold
                } else if (found && access.distance <= gemLimit && survey.gemCandidates < candidateLimit) {
                    survey.gems[survey.gemCandidates++] = access;
                    // An eligible seam not chosen yet is protected; one the
                    // retry memory holds is not.
                    if (use.infiniteGoldCover && use.memory &&
                        !use.memory->objectiveFailed(computer, Objective::InfiniteGold, access.x, access.y,
                            use.expansionRetryTicks))
                        coverSite(computer, use, false, seam, seamSize);
                } else if (!found && exposed && access.distance <= gemLimit) { // R3: every side lies under fire
                    use.memory->objectiveIneligible(computer, Objective::InfiniteGold, access.x, access.y,
                        Ineligible::NoSafeSide);
                    reportFire(computer, use, access.x, access.y); // from where
                }
            }
        }
        if (gems) coverSurveyEnds(computer, use, use.infiniteGoldDeposits == 0 || survey.gemFaces < use.infiniteGoldDeposits);
    }

    unsigned ownPortals(MyComputerPlayer &computer) {
        unsigned count = 0, walked = 0;
        for (CRoom *room = roomObject(computer.cplayer->roomList); room && walked < 512;
             room = roomObject(room->playerRoomListNodeY), ++walked)
            count += room->typeId == 3 || room->typeId == 0x19;
        return count;
    }

    unsigned tiles(uint32_t squared) { // a whole number of tiles for the record
        unsigned root = 0;
        while ((root + 1) * (root + 1) <= squared) ++root;
        return root;
    }
}

bool aao::recon::goldGateOpen(MyComputerPlayer &computer, const Use &use) {
    if (use.expansion && !listed(use, Objective::FiniteGold)) return false; // finite gold is not an objective
    return !goldTasksPending(computer, use);
}

int aao::recon::rankObjective(const uint8_t *objectives, const uint8_t *ranks, unsigned count, const bool *wanted,
                              const bool *found, const uint32_t *distance) {
    if (count > Memory::objectiveKinds) count = Memory::objectiveKinds;
    int best = -1;
    unsigned bestRank = 0;
    for (unsigned i = 0; i < count; ++i) {
        if (!wanted[i]) continue;
        if (!found[i] && objectives[i] != uint8_t(Objective::FiniteGold)) continue; // finite gold needs no candidate
        const unsigned rank = ranks && ranks[i] ? ranks[i] : i + 1;
        if (best < 0 || rank < bestRank || (rank == bestRank && distance[i] < distance[best])) {
            best = int(i);
            bestRank = rank;
        }
    }
    return best;
}

int aao::recon::chooseObjective(const uint8_t *objectives, unsigned count, const bool *wanted, const bool *found) {
    static constexpr uint32_t none[Memory::objectiveKinds] = {};
    const int index = rankObjective(objectives, nullptr, count, wanted, found, none);
    if (index >= 0 && objectives[index] == uint8_t(Objective::FiniteGold)) return -1; // the native gold search serves it
    return index;
}

// [expansion] yield_ticks. An eligible objective takes the free task slot before room planning, and its route holds it
// until it ends, so without this rule a keeper with objectives left could build no rooms at all. When room planning was
// kept from the slot for yield_ticks, the running route gives it up and room planning has one turn: until it started a task, or found nothing to start for
// developmentTurnTicks. Turns without a task in a row double the time to the next one (at most eight times).
namespace {
    constexpr unsigned developmentTurnTicks = 60;
    constexpr uint8_t developmentIdleLimit = 3;

    void developmentRan(MyComputerPlayer &computer, const aao::recon::Use &use, bool started) {
        if (!use.memory || !use.expansionYieldTicks) return;
        auto &turn = use.memory->development(computer);
        turn.known = true;
        turn.lastTick = computer.world->getGameTick();
        if (started && turn.due) turn.ran = true;
    }

    bool developmentOverdue(MyComputerPlayer &computer, const aao::recon::Use &use) {
        if (!use.memory || !use.expansionYieldTicks) return false;
        auto &turn = use.memory->development(computer);
        const uint32_t now = computer.world->getGameTick();
        if (!turn.known || now < turn.lastTick) {
            turn.known = true;
            turn.lastTick = now;
            return false;
        }
        return now - turn.lastTick >= use.expansionYieldTicks << turn.idle;
    }

    // [expansion] yield_after_wall: the turn waits while the route's cursor stands on a hostile wall that is being dug,
    // at most as long again as yield_ticks.
    bool developmentWaits(MyComputerPlayer &computer, const aao::recon::Use &use) {
        if (!use.yieldAfterWall) return false;
        const auto &turn = use.memory->development(computer);
        if (computer.world->getGameTick() - turn.lastTick >= (use.expansionYieldTicks << turn.idle) * 2) return false;
        return turn.wallMarked && turn.wallX == computer.digRoomAtCurrentX && turn.wallY == computer.digRoomAtCurrentY &&
            hostileWallAt(computer, turn.wallX, turn.wallY);
    }

    bool developmentTurn(MyComputerPlayer &computer, const aao::recon::Use &use) {
        if (!use.memory || !use.expansionYieldTicks) return false;
        auto &turn = use.memory->development(computer);
        const uint32_t now = computer.world->getGameTick();
        if (turn.due) {
            if (!turn.ran && now >= turn.turnTick && now - turn.turnTick < developmentTurnTicks) return true;
            report(computer, use, "EXPANSION_OBJECTIVE", "DEVELOPMENT_TURN_ENDED", false, 0,
                "policy=yield_ticks started=%u turn_ticks=%u", unsigned(turn.ran), unsigned(now - turn.turnTick));
            turn.idle = turn.ran ? uint8_t(0) : turn.idle < developmentIdleLimit ? uint8_t(turn.idle + 1) : turn.idle;
            turn.due = turn.ran = false;
            turn.lastTick = now;
            return false;
        }
        if (!developmentOverdue(computer, use)) return false;
        report(computer, use, "EXPANSION_OBJECTIVE", "DEVELOPMENT_TURN", false, 0,
            "policy=yield_ticks waited_ticks=%u idle_turns=%u", unsigned(now - turn.lastTick), unsigned(turn.idle));
        turn.due = true;
        turn.ran = false;
        turn.turnTick = now;
        return true;
    }
}

// The objectives in the configured order: the first wanted one with an eligible candidate starts
// its route, as the native paths start theirs.
//   - portal: always wanted (under staged_portals an additional Portal only while the rooms of its stage are there); the nearest eligible neutral Portal. The Portal route of 004FCBD8: task phase 7 with next
//     phase 4, the Portal's centre the target, the centre of the keeper's room nearest to it the cursor.
//   - infinite_gold: wanted while fewer gem seams are worked than infinite_gold_deposits (0: every one in range); the
//     nearest eligible access tile of a seam not worked. The gold route of 004FD590: task phase 5 (004FD660 then starts
//     the route, phase 7 with the seam dig 6 next). The route marks the access tile on arrival and the seam dig the gems.
//   - finite_gold: wanted while the native gold gate is open (money below the threshold, flag 2 of +0x4BE, the gate of
//     goldGateOpen); served by the native gold search after room planning, so the walk ends here.
//   - mana_vault: always wanted; the nearest eligible unclaimed vault tile. A route like the Portal's (phase 7, next 4);
//     the Imps' native claiming takes the vault, whose terrain is claimable floor.
//
// `below` (not 0): only the objectives of a rank below it, no local Treasury; `gold` is set when the one
// to take is finite gold, which the native gold search serves.
namespace {
    bool pursue(MyComputerPlayer &computer, const aao::recon::Use &use, unsigned below, bool &gold);
}

bool aao::recon::pursueObjective(MyComputerPlayer &computer, const Use &use) {
    const bool objectives = use.expansion && use.objectiveCount != 0;
    // [economy.local_treasury]: the same check starts a local Treasury, through the tile build.
    const bool treasuries = use.localTreasury && use.roomTileBuild;
    const bool upkeep = use.restoreRooms || use.expandRooms; // [rooms.upkeep]
    if (!use.memory || (!objectives && !treasuries && !use.guardRooms && !upkeep)) return false;
    if (((computer.flags >> 22) & 0xF) != 0) return false; // the task slot is busy
    // No route runs. A door breach whose route was reset from outside (the tick's task timeout) ends
    // here, and a Call to Arms a breach left standing is removed.
    if (use.routePlanner) settleRoute(computer, use, false);
    if (startGuardSupport(computer, use)) return true; // a room, so room planning's turn serves it too
    if (upkeep && startRoomUpkeep(computer, use)) return true; // likewise
    if (objectives && developmentTurn(computer, use)) return false; // [expansion] yield_ticks
    if (!objectives && !treasuries) return false;
    bool again = false; // this check was begun before the attack planner
    if (objectives && use.attackRank) {
        auto &order = use.memory->attackOrder(computer);
        again = order.again;
        order.again = false;
    }
    if (!again && !use.memory->expansionDue(computer, use.expansionCheckTicks)) return false;
    if (treasuries && startLocalTreasury(computer, use, false)) return true;
    bool gold = false;
    return objectives && pursue(computer, use, 0, gold);
}

aao::recon::BeforeAttack aao::recon::expansionBeforeAttack(MyComputerPlayer &computer, const Use &use) {
    if (!use.memory || !use.attackRank || !use.expansion || use.objectiveCount == 0) return BeforeAttack::Nothing;
    if (((computer.flags >> 22) & 0xF) != 0) return BeforeAttack::Nothing; // the task slot is busy
    auto &order = use.memory->attackOrder(computer);
    if (developmentTurn(computer, use)) return BeforeAttack::Held; // room planning's turn
    // Before a new attack the objectives ranked before it are judged
    // again. While the attack could start (attackMayLaunch) and they have not been judged since it could, they are judged
    // now, the check due or not; a due check serves as well. Without the count of combat-ready creatures ([attack]
    // readiness) the planner's own readiness test cannot be asked beforehand, and the check keeps its interval.
    const bool mayLaunch = attackMayLaunch(computer, use);
    if (!mayLaunch) order.assessed = false;
    bool forced = false;
    if (!use.memory->expansionDue(computer, use.expansionCheckTicks)) {
        if (!mayLaunch || order.assessed) return order.held ? BeforeAttack::Held : BeforeAttack::Nothing;
        forced = true;
    }
    order.assessed = mayLaunch;
    order.forced = forced;
    order.held = order.again = false;
    if (use.routePlanner) settleRoute(computer, use, false);
    // [economy.local_treasury] before_objectives: as in pursueObjective, the Treasury goes first. Without it an eligible
    // objective of a rank before the attack's would keep every local Treasury waiting.
    if (use.treasuryFirst && startLocalTreasury(computer, use, false)) {
        order.held = true;
        return BeforeAttack::Started;
    }
    bool gold = false;
    if (pursue(computer, use, use.attackRank, gold)) {
        order.held = true;
        return BeforeAttack::Started;
    }
    order.again = true;
    return gold ? BeforeAttack::Held : BeforeAttack::Nothing; // the gold search has this tick's turn, not the next
}

namespace {
bool pursue(MyComputerPlayer &computer, const aao::recon::Use &use, unsigned below, bool &gold) {
    using aao::recon::Use;
    using aao::recon::Memory;
    using aao::recon::rankObjective;
    using aao::recon::portalStageFor;
    using aao::recon::portalStageRoom;
    using aao::recon::goldGateOpen;
    static Survey survey; // fixed storage (the reconstruction allocates nothing); filled afresh at every check
    survey = {};
    reportPassedOverRooms(computer, use); // diagnostics only
    if (listed(use, Objective::InfiniteGold) || listed(use, Objective::ManaVault) || listed(use, Objective::MagicItem) ||
        goldSharesRank(use))
        surveyMap(computer, use, survey);
    use.memory->expansionHoldings(computer, ownPortals(computer), survey.vaultTiles, survey.gemFaces,
        ownSpecials(computer));

    // [expansion.priority]: the objectives are judged rank by rank, the lowest number first; a
    // rank without a ranked objective is the objective's position in the list. Of the wanted objectives of one rank
    // that have a candidate the nearest is taken (rankObjective); a rank that gives none is passed over.
    constexpr unsigned kinds = Memory::objectiveKinds;
    const unsigned count = use.objectiveCount < kinds ? use.objectiveCount : kinds;
    uint8_t ranks[kinds] = {};
    for (unsigned i = 0; i < count; ++i) {
        const unsigned kind = use.objectives[i];
        ranks[i] = kind <= kinds && use.objectiveRank[kind] ? use.objectiveRank[kind] : uint8_t(i + 1);
    }
    unsigned order[kinds] = {}; // the list's positions by rank, the earlier position first among equals
    for (unsigned i = 0; i < count; ++i) {
        unsigned at = i;
        for (; at > 0 && ranks[order[at - 1]] > ranks[i]; --at) order[at] = order[at - 1];
        order[at] = i;
    }
    bool wanted[kinds] = {}, found[kinds] = {};
    uint32_t distance[kinds] = {};
    Candidate taken[kinds];
    // Diagnostics only: each objective's verdict, for the record of the next attack route.
    using Verdict = Memory::ObjectiveVerdict;
    unsigned judged[kinds] = {}; // its candidates
    Memory::Ineligible nearest[kinds] = {};
    Memory::AttackOrder *const verdicts = below ? &use.memory->attackOrder(computer) : nullptr;
    if (verdicts) {
        verdicts->checked = true;
        verdicts->checkTick = computer.world->getGameTick();
        for (auto &verdict : verdicts->verdict) verdict = uint8_t(Verdict::NotJudged);
        for (auto &why : verdicts->why) why = 0;
    }
    int index = -1;
    for (unsigned at = 0; at < count; ++at) {
        const unsigned i = order[at];
        const auto kind = Objective(use.objectives[i]);
        if (below && ranks[i] >= below) break; // the attack planner's turn
        const bool met = kind == Objective::FiniteGold || requirementMet(computer, use, unsigned(kind));
        bool staged = false; // diagnostics only: an additional Portal waits for its stage's rooms
        switch (kind) {
            case Objective::Portal: {
                Candidate candidates[candidateLimit];
                const unsigned portals = portalCandidates(computer, use, candidates);
                judged[i] = portals;
                const bool there = takeNearest(computer, use, kind, candidates, portals, taken[i], &nearest[i]);
                // Staged Portals: an additional Portal is wanted only while the rooms of the stage
                // are there. The first Portal (the keeper owns none) is always wanted.
                unsigned waitsFor = 0;
                if (use.stagedPortals) {
                    const unsigned owned = ownPortals(computer);
                    if (const Use::PortalStage *const stage = portalStageFor(use, owned))
                        waitsFor = portalStageRoom(*stage, ownRoomTypes(computer), availableStageRooms(computer, *stage));
                    use.memory->portalStage(computer, owned, waitsFor, there);
                }
                wanted[i] = waitsFor == 0 && met;
                found[i] = wanted[i] && there;
                staged = waitsFor != 0;
                break;
            }
            case Objective::InfiniteGold:
                wanted[i] = met && (use.infiniteGoldDeposits == 0 || survey.gemFaces < use.infiniteGoldDeposits);
                judged[i] = survey.gemCandidates;
                if (wanted[i])
                    found[i] = takeNearest(computer, use, kind, survey.gems, survey.gemCandidates, taken[i], &nearest[i]);
                break;
            case Objective::FiniteGold:
                wanted[i] = uint32_t(computer.cplayer->money) < uint32_t(computer.tendancyMoney) &&
                    (computer.flagsFFFF & 2) != 0 && goldGateOpen(computer, use);
                break;
            case Objective::ManaVault:
                wanted[i] = met;
                judged[i] = survey.vaultCandidates;
                if (met)
                    found[i] = takeNearest(computer, use, kind, survey.vaults, survey.vaultCandidates, taken[i],
                        &nearest[i]);
                break;
            case Objective::NeutralCreature: {
                Candidate candidates[candidateLimit];
                const unsigned creatures = neutralCreatureCandidates(computer, use, candidates);
                wanted[i] = met;
                judged[i] = creatures;
                if (met) found[i] = takeNearest(computer, use, kind, candidates, creatures, taken[i], &nearest[i]);
                break;
            }
            case Objective::MagicItem: // wanted while the keeper has a Library (room type 6)
                wanted[i] = met && ((ownRoomTypes(computer) >> 6) & 1) != 0;
                judged[i] = survey.itemCandidates;
                if (wanted[i])
                    found[i] = takeNearest(computer, use, kind, survey.items, survey.itemCandidates, taken[i],
                        &nearest[i]);
                break;
        }
        if (verdicts && unsigned(kind) <= kinds) {
            const Verdict verdict = !met ? Verdict::RequirementsWait
                : !wanted[i] || staged      ? Verdict::NotWanted
                : found[i] || kind == Objective::FiniteGold ? Verdict::Taken
                : judged[i] == 0            ? Verdict::NoCandidate
                                            : Verdict::Ineligible;
            verdicts->verdict[unsigned(kind)] = uint8_t(verdict);
            verdicts->why[unsigned(kind)] = uint8_t(nearest[i]);
        }
        distance[i] = found[i] ? taken[i].distance : kind == Objective::FiniteGold ? survey.goldDistance : 0xFFFFFFFFu;
        if (at + 1 < count && ranks[order[at + 1]] == ranks[i]) continue; // the rank has another objective to judge
        index = rankObjective(use.objectives, ranks, count, wanted, found, distance);
        if (index >= 0) break;
    }
    if (index < 0) return false;
    const auto kind = Objective(use.objectives[index]);
    if (kind == Objective::FiniteGold) { // the native gold search after room planning serves it
        gold = true;
        return false;
    }
    const Candidate &target = taken[index];
    computer.taskTimeCounter = 0;
    computer.digRoomAtX = target.x;
    computer.digRoomAtY = target.y;
    if (kind == Objective::InfiniteGold) {
        computer.flags = (computer.flags & 0xFD7FFFFF) | 0x1400000; // as 004FD590: task phase 5
    } else {
        computer.flags = (computer.flags & 0xD1FFFFFD) | 0x11C00000; // as 004FCBD8: phase 7, next phase 4
        computer.digRoomAtCurrentX = target.fromX;
        computer.digRoomAtCurrentY = target.fromY;
    }
    use.memory->objectiveStarted(computer, kind, target.x, target.y, tiles(target.distance));
    if (use.guardedKeepReady) // keep_ready
        use.memory->development(computer).startedReady = guardedReadyNow(computer, use, unsigned(kind));
    return true;
}
}

// ---------------------------------------------------------------------------------------------------------------------
// Creature development: the army readiness test 004FAB10 and the training moves 004FF5C0, on the shared creature model
// (native_ai_model.h).

namespace {
    using dk2::CCreature;
    namespace model = aao::model;

    // 004FF6E8: a level byte of the engine's tables, read in place at its absolute address (Obj6F2550 instance
    // +0x3AC; the original does not go through the pointer 006E4154). A creature below it is a candidate for the
    // Training Room on the experience path.
    constexpr uintptr_t trainingLevelLimit = 0x006F28FC;
    // 004FF731, 004FF8E7: the anti-thrash rule of the pick-up routines (model::droppedCounterLimit).
    // 004FF75E, 004FF916: the state group that keeps a creature where it is on each path (0xD on the Training Room
    // path, 0x10 on the Combat Pit path); 004FF795, 004FF94B: group 0x16 keeps it on both.
    constexpr int trainingStayGroup = 0xD, combatPitStayGroup = 0x10, workerStayGroup = 0x16;
    // 004FF6B7: the experience a level needs is clamped to 0xFFFE before three quarters of it are taken.
    constexpr int32_t experienceCap = 0xFFFE;
    // 004FF5D3, 004FF5EE: the room types searched (7 the Training Room, 0x10 the Combat Pit).
    constexpr char trainingRoomType = 7, combatPitType = 0x10;

    // 004E8210 (Room_cpp_4E8210): a random slab of the room that an engine predicate accepts, its tile centre written
    // to the third argument. A thiscall of the room with four stack arguments (ret 0x10); Flame has no C++ declaration,
    // so it is called at its image address (imageDelta is 0 in the game) through a pointer of the listing's signature.
    int exeRoomSlot(dk2::CRoom *room, int first, int second, dk2::Vec3i *out, uint8_t *outByte) {
        using Slot = int(__fastcall *)(dk2::CRoom *, void *, int, int, dk2::Vec3i *, uint8_t *);
        return reinterpret_cast<Slot>(0x004E8210 + aao::recon::imageDelta)(room, nullptr, first, second, out, outByte);
    }

    // 004FF731..004FF74B and 004FF8E7..004FF903: a creature whose dropped counter (+0x46D, unsigned word) is at most
    // 0x12C is left alone once the game tick (asked only then) is above 0x12C. Both compared unsigned (ja).
    bool heldByAntiThrash(MyComputerPlayer &computer, const CCreature &creature) {
        if (model::droppedCounter(creature) > model::droppedCounterLimit) return false;
        return computer.world->getGameTick() > model::droppedCounterLimit;
    }

    // The tests both paths of 004FF5C0 make before a pick-up, in the original order (the state group asked twice).
    // stayGroup: the group 00478050 answers for a creature that stays.
    bool mayBeMoved(MyComputerPlayer &computer, CCreature &creature, int stayGroup) {
        if (model::state(creature).fun_478050() == stayGroup) return false;                 // 004FF759, 004FF911
        if (model::droppedToDoJob(creature) != 0) return false;                             // 004FF767, 004FF91F
        if (model::stateKind(model::stateId(creature)) == 7) return false;                  // 004FF780, 004FF936
        if (model::state(creature).fun_478050() == workerStayGroup) return false;           // 004FF790, 004FF946
        if (computer.cplayer->hasThingInHand(int16_t(model::tag(creature)))) return false;  // 004FF7A6, 004FF960
        if (model::stateId(creature) == model::stateDropped) return false;                  // 004FF7B3, 004FF96D
        return !creature.fun_48F350();                                                      // 004FF7C2, 004FF97C
    }

    // 004FF810..004FF866 and 004FF9C8..004FFA1A: prepare the pick-up (004BFBD0, its answer unused), take the creature
    // into the hand (its answer unused) and, when the hand then holds it, drop it 0x100 right and down of the slab's
    // centre with the angle word 0. The player is read again for every call. Returns whether the drop was made (the
    // original keeps no answer; only the policy branch combat_pit_first reads it, for its record).
    bool liftAndDrop(MyComputerPlayer &computer, CCreature &creature, dk2::Vec3i &slot) {
        computer.cplayer->fun_4BFBD0(&creature);
        computer.cplayer->takeThingInHand(model::tag(creature));
        if (!computer.cplayer->hasThingInHand(int16_t(model::tag(creature)))) return false;
        slot.x = int32_t(uint32_t(slot.x) + 0x100u);
        slot.y = int32_t(uint32_t(slot.y) + 0x100u);
        uint16_t angle = 0;
        computer.cplayer->dropThingFromHand(&slot, &angle);
        return true;
    }

    // The policy branch combat_pit_first of 004FF5C0. Called for a fighter the original sends to the Training Room path, while a Combat Pit is available
    // (one exists and it is not the room being built: the original's own test of the Combat Pit path). It adds no
    // level, health or creature-type condition of its own; it reuses the tests of the two native paths:
    //   - the pick-up tests of the original Training Room path (anti-thrash, mayBeMoved with the Training Room's stay
    //     group), and a fighter already in the Combat Pit's stay group stays where it is as well (the original would
    //     lift it into the Training Room);
    //   - the Combat Pit takes it when the room slot search finds a slab of the Pit (then the pick-up permission, the
    //     Combat Pit path's order). The Combat Pit path's own health test (above three quarters of the full health,
    //     004FF8D9) does not apply here. What stays is the native rescue of the
    //     wounded (004FF260): a fighter that rule calls wounded (health below the retreat percentage +0x4C4 of its full
    //     health) is not sent to the Pit (a retreating one, state group 6 and kind 7, is not moved at all);
    //   - otherwise the Training Room takes it, by the Training Room path's permission and slot search, when one exists
    //     and it is not the room being built (the original Training Room path, which has no health test either).
    // Engine restrictions stay with the engine: the permission 0048E6A0, the slot search 004E8210 (a slab its predicate
    // accepts) and the hand. One action of the budget is spent per fighter that passes the pick-up tests, as on either
    // original path. Returns false when the pick-up tests leave the fighter alone (no action spent).
    bool combatPitFirstMove(MyComputerPlayer &computer, CCreature &creature, dk2::CRoom *pit, dk2::CRoom *trainingRoom,
                            const aao::recon::Use &use) {
        if (heldByAntiThrash(computer, creature)) return false;
        if (model::state(creature).fun_478050() == combatPitStayGroup) return false; // sparring: it stays
        if (!mayBeMoved(computer, creature, trainingStayGroup)) return false;
        using Training = aao::recon::Memory::Training;
        // The wounded by the rule of 004FF260 (its threshold expression, see retreatThreshold). Its retreat states
        // (group 6) are all of state kind 7, which mayBeMoved above already leaves alone.
        const int32_t woundedBelow = int32_t(uint32_t(computer.bARetreatHealth) * uint32_t(model::fullHealth(creature)) / 100u);
        const bool wounded = model::health(creature) < woundedBelow;
        dk2::Vec3i drop{0, 0, 0};
        uint8_t dropByte = 0;
        Training where = wounded ? Training::RoomWounded : Training::CombatPit;
        if (!wounded && !exeRoomSlot(pit, 1, 0, &drop, &dropByte)) where = Training::RoomPitFull;
        bool dropped = false;
        const int16_t keeper = int16_t(computer.cplayer->f0_tagId);
        if (where == Training::CombatPit) {
            if (creature._belongsTo(keeper)) dropped = liftAndDrop(computer, creature, drop);
        } else if (trainingRoom && (computer.currentRoomToBuild & 0x7F) != uint8_t(trainingRoomType) &&
                   creature._belongsTo(keeper) && exeRoomSlot(trainingRoom, 1, 0, &drop, &dropByte)) {
            dropped = liftAndDrop(computer, creature, drop);
        }
        if (use.memory) use.memory->trainingChoice(computer, model::tag(creature), where, dropped);
        return true;
    }

    // The two levels that take the place of the profile's
    // skill level inside the reconstructed readers. Under the native policy (0) each is the skill level, read from the
    // profile at every use as the machine code reads it.
    uint32_t trainingLevel(const MyComputerPlayer &computer, const aao::recon::Use &use) {
        return use.trainToLevel ? use.trainToLevel : model::skillLevel(computer);
    }
    uint32_t grantLevel(const MyComputerPlayer &computer, const aao::recon::Use &use) {
        return use.levelGrantToLevel ? use.levelGrantToLevel : model::skillLevel(computer);
    }

    // The one classification of a creature's combat state. Every AAO mechanism that has to leave a fighting creature
    // alone, or may take a creature that only spars, asks it (the training hold, the expulsion, the choice of an operation's fighters, the retreat);
    // none reads the battle flag or the keeper's fight flag by itself. In the order asked:
    //   - Operation: a fighter the keeper's running operation dropped (a door breach or a device removal: its tag is in
    //     the operation's list, RouteState::breach), on its way to the objective as well as at it;
    //   - Hostile: the creature fights (the battle flag, CCreature +0x37A, or a state of the fight group 0x16) and the
    //     fight is no sparring;
    //   - CallToArms: the creature answers the keeper's Call to Arms. While a call stands (bit
    //     0x4 of CPlayer +0x76, whoever cast it: the native attack 004FECE0, the fight branch 00503060 or an operation;
    //     the tag +0x138 is never cleared by the engine and outlives its call) the
    //     engine's own marks tell the answering creatures apart: the recruit walk 004BDDA0 sets state 190 and the state
    //     flag 0x100000 (004BDF79), and the states of the answer (190 to 192) are state group 0x19 (0047EE9F). The flag
    //     is read only while a call stands, because the release 004BDFC0 clears it only for a creature that is not in a
    //     hand, not in state 0xC1 and accepts state 1 (004BE029..004BE04B), so a flag can outlive its call;
    //   - Sparring: a fight among the keeper's own creatures;
    //   - None.
    // Neither sign of a fight tells sparring from a battle. The engine's battle list (00504F00, which sets the battle
    // flag) takes no fighter of the Combat Pit (state flag 0x8000, 00504F6B), whoever it fights, and a sparring creature
    // is in the same fight states (199, 200) as one in a battle, with its partner's tag as the attack target (+0x3F9,
    // 0048F390). The target tells the two apart: a creature of the keeper itself is a sparring partner, a creature of
    // any other player an enemy, wherever the fight is, the Combat Pit included (the Pit prefers a hostile creature on
    // its floor as the opponent, 004D81F0). Without a readable target a fighter of the Combat Pit spars and any other
    // creature is in a battle.
    enum class Combat : uint8_t { None, Sparring, Hostile, Operation, CallToArms };

    bool sparringFight(const MyComputerPlayer &computer, const CCreature &creature) {
        const uint16_t target = model::attackTarget(creature);
        const dk2::CThing *const other = target ? static_cast<const dk2::CThing *>(dk2::sceneObjects[target]) : nullptr;
        if (other && model::thingType(*other) == model::thingIsCreature)
            return model::owner(*other) == computer.cplayer->f0_tagId;
        return (model::stateFlags(creature) & model::combatPitFighter) != 0;
    }

    // `operation` false: the caller knows the creature is the operation's and asks what it does there.
    Combat combatState(MyComputerPlayer &computer, const CCreature &creature, const aao::recon::Use &use,
                       bool operation = true) {
        if (operation && use.memory) {
            const aao::recon::Memory::RouteState &route = use.memory->routeState(computer);
            const aao::recon::Memory::DoorBreach &breach = route.breach;
            if (breach.active)
                for (unsigned i = 0; i < breach.fighterCount && i < aao::recon::Memory::DoorBreach::fighterSlots; ++i)
                    if (breach.fighters[i] == model::tag(creature)) return Combat::Operation;
            // A fighter of an operation in retreat that is still to be brought home.
            const aao::recon::Memory::DoorBreach &retreat = route.retreat;
            if (retreat.active)
                for (unsigned i = 0; i < retreat.fighterCount && i < aao::recon::Memory::DoorBreach::fighterSlots; ++i)
                    if (retreat.fighters[i] == model::tag(creature) && retreat.fighterState[i] == 0)
                        return Combat::Operation;
            // [attack.army]: a fighter the hand has just carried to the front.
            if (armySent(computer, use, model::tag(creature))) return Combat::Operation;
        }
        const bool fights = creature.isInBattleFlag != 0 ||
            model::stateGroup(model::state(creature)) == model::fightStateGroup;
        const bool spars = fights && sparringFight(computer, creature);
        if (fights && !spars) return Combat::Hostile;
        if (callStands(computer) && // the call stands, whatever the tag says
            ((model::stateFlags(creature) & model::answersCallToArms) != 0 ||
             model::stateGroup(model::state(creature)) == model::callToArmsStateGroup))
            return Combat::CallToArms;
        return spars ? Combat::Sparring : Combat::None;
    }

    // A creature that conflicting actions of the keeper's hand leave alone: it fights an enemy, answers the Call to
    // Arms or belongs to the running operation. A sparring creature is not one.
    bool combatEngaged(Combat state) {
        return state == Combat::Operation || state == Combat::Hostile || state == Combat::CallToArms;
    }

    // A safeguard: with a training level, training goes on while the army is ready to attack, so a
    // fighter that takes part in a combat operation (combatState) is not sent to train. Every other fighter goes on
    // training, a sparring one by the native rules of the training moves. Always None under the native policy.
    aao::recon::Memory::Participant combatParticipant(MyComputerPlayer &computer, const CCreature &creature,
                                                      const aao::recon::Use &use) {
        using Participant = aao::recon::Memory::Participant;
        if (!use.trainToLevel && !use.army) return Participant::None;
        switch (combatState(computer, creature, use)) {
            case Combat::Operation: return Participant::DoorBreach;
            case Combat::Hostile: return Participant::Battle;
            case Combat::CallToArms: return Participant::CallToArms;
            // [attack.army]: every fighter the army would take stays available while it is gathered or fights.
            default: return armyNeeds(computer, use, creature) ? Participant::Army : Participant::None;
        }
    }

    // A creature an expel rule names now is passed
    // over by the training moves and the job moves: every drop of the keeper's hand starts the creature's 300 ticks of
    // the native anti-thrash rule again, during which no pick-up routine takes it, the expulsion included, and trains a
    // creature that is to leave. The keeper's rooms are read once per call of the moves, and only with a rule. Never
    // under the native policy (no rule).
    // Population limits: is the creature one of those to leave: as many of its type as may stay come
    // before it, the higher level first, of one level the earlier in the keeper's list. Every reader of the expel rules
    // asks this, so a creature that stays is trained, works and fights like any other.
    bool expulsionPending(MyComputerPlayer &computer, const CCreature &creature, const aao::recon::Use &use, uint32_t owned,
                          uint32_t &rooms, unsigned *keep = nullptr, unsigned *population = nullptr) {
        const unsigned limit = aao::recon::populationLimit(use, creature.typeId, owned, rooms);
        if (limit == aao::recon::populationUnlimited) return false;
        unsigned before = 0, all = 0, walked = 0;
        bool passed = false;
        if (limit != 0 || population)
            for (const CCreature *other = model::firstCreature(*computer.cplayer); other && walked < 2048;
                 other = model::nextOwned(*other), ++walked) {
                if (other == &creature) passed = true;
                if (other->typeId != creature.typeId || model::isWorker(*model::definition(*other))) continue;
                ++all;
                if (other == &creature) continue;
                const uint8_t level = model::level(*other), own = model::level(creature);
                before += level > own || (level == own && !passed);
            }
        if (keep) *keep = limit;
        if (population) *population = all;
        return before >= limit;
    }

    struct ExpelWatch {
        bool known = false;
        uint32_t owned = 0;
    };
    bool heldForExpulsion(MyComputerPlayer &computer, const CCreature &creature, const aao::recon::Use &use,
                          ExpelWatch &watch) {
        if (!use.memory || !use.expels()) return false;
        if (!watch.known) {
            watch.owned = ownRoomTypes(computer);
            watch.known = true;
        }
        uint32_t rooms = 0;
        if (!expulsionPending(computer, creature, use, watch.owned, rooms)) return false;
        use.memory->trainingHeld(computer, model::tag(creature), aao::recon::Memory::Participant::ExpelPending);
        return true;
    }

    // [training.research]. The states of research are group 4 of the
    // state table (53 to 59), those of the Training Room group 13, those of the Combat Pit groups 16 and 31 (142, 143),
    // read from the static initialiser 0047BBE0.
    constexpr uint32_t researchStateGroup = 4, trainingStateGroup = 0xD, pitStateGroup = 0x10, pitWaitStateGroup = 0x1F;
    constexpr int researchable = 2, researched = 3; // the states 004BAB20 and 004BAFA0 answer

    struct ResearchWatch {
        bool known = false, wanted = false;
    };
    bool researchWanted(MyComputerPlayer &computer, const aao::recon::Use &use, ResearchWatch &watch) {
        if (!use.research || !use.memory) return false;
        if (watch.known) return watch.wanted;
        watch.known = true;
        uint32_t spells = 0, upgrades = 0, rooms = 0;
        const int count = computer.world->v_getAvailableSpellCount();
        for (int spell = 1; spell <= count && spell < 32; ++spell) {
            const bool base = (use.researchSpells >> spell) & 1, upgrade = (use.researchUpgrades >> spell) & 1;
            if (!base && !upgrade) continue;
            const int state = computer.cplayer->fun_4BAFA0(uint8_t(spell));
            if (state == researchable) (base ? spells : upgrades) |= 1u << spell;
            // An upgrade is open while the spell is there, the keeper lacks it and the spell has one (004C30F0).
            else if (upgrade && state == researched && computer.cplayer->fun_4BB0D0(uint8_t(spell)) == 0) {
                const auto *const data =
                    reinterpret_cast<const dk2::MyKeeperSpellDataObj *>(computer.world->v_fun_50DD60(uint8_t(spell)));
                if (data && data->f4B) upgrades |= 1u << spell;
            }
        }
        for (uint8_t room = 1; room < 32; ++room)
            if (((use.researchRooms >> room) & 1) && computer.cplayer->fun_4BAB20(room) == researchable) rooms |= 1u << room;
        const bool library = (ownRoomTypes(computer) >> 6) & 1;
        auto &state = use.memory->development(computer).research;
        if (!state.known || state.spells != spells || state.upgrades != upgrades || state.rooms != rooms ||
            state.wanted != (library && (spells | upgrades | rooms))) {
            state.known = true;
            state.spells = spells;
            state.upgrades = upgrades;
            state.rooms = rooms;
            state.wanted = library && (spells | upgrades | rooms);
            report(computer, use, "TRAINING_POLICY", !(spells | upgrades | rooms) ? "REQUIRED_RESEARCH_DONE"
                    : library ? "REQUIRED_RESEARCH_OPEN" : "WAITS_FOR_LIBRARY", false, 0,
                "policy=research_first open_spells=0x%x open_upgrades=0x%x open_rooms=0x%x library=%u", spells, upgrades,
                rooms, unsigned(library));
        }
        if (!state.wanted) state.watching = state.stalled = false;
        else if (state.watching) {
            const bool before = state.stalled;
            aao::recon::researchStalled(state, computer.cplayer->researchPoint, computer.world->getGameTick(),
                use.researchStallTicks);
            if (state.stalled != before)
                report(computer, use, "TRAINING_POLICY", state.stalled ? "RESEARCH_STALLED" : "RESEARCH_RESUMED", false, 0,
                    "policy=research_first research_point=%d stall_ticks=%u", int(computer.cplayer->researchPoint),
                    use.researchStallTicks);
        }
        return watch.wanted = state.wanted && !state.stalled;
    }

    // A creature of the policy at its initial level: research comes before its training.
    bool researcherReady(const CCreature &creature, const aao::recon::Use &use) {
        if (!use.research || creature.typeId >= 64 || !((use.researchCreatures >> creature.typeId) & 1)) return false;
        return unsigned(model::level(creature)) >= use.researchLevel;
    }

    bool heldForResearch(MyComputerPlayer &computer, const CCreature &creature, const aao::recon::Use &use,
                         ResearchWatch &watch) {
        if (!researcherReady(creature, use) || !researchWanted(computer, use, watch)) return false;
        auto &state = use.memory->development(computer).research;
        if (!state.watching) { // the clock of the progress runs from the first researcher kept
            state.watching = true;
            state.point = computer.cplayer->researchPoint;
            state.tick = computer.world->getGameTick();
        }
        report(computer, use, "TRAINING_POLICY", "RESEARCHER_KEPT", true, model::tag(creature),
            "policy=research_first creature=%u creature_type=%u level=%u state=%u", unsigned(model::tag(creature)),
            unsigned(creature.typeId), unsigned(model::level(creature)), unsigned(model::stateId(creature)));
        return true;
    }

    // True (and reported) when the fighter is passed over for training because it takes part in a combat operation.
    bool heldForCombat(MyComputerPlayer &computer, const CCreature &creature, const aao::recon::Use &use) {
        const aao::recon::Memory::Participant why = combatParticipant(computer, creature, use);
        if (why == aao::recon::Memory::Participant::None) return false;
        if (use.memory) use.memory->trainingHeld(computer, model::tag(creature), why);
        return true;
    }

    void developmentRoster(MyComputerPlayer &computer, const aao::recon::Use &use, DevelopmentRoster &roster) {
        roster = {};
        roster.attackLevel = model::skillLevel(computer);
        roster.trainingLevel = trainingLevel(computer, use);
        roster.grantLevel = grantLevel(computer, use);
        for (const CCreature *fighter = model::firstCreature(*computer.cplayer); fighter;
             fighter = model::nextOwned(*fighter)) {
            if (model::isWorker(*model::definition(*fighter))) continue;
            const unsigned level = model::level(*fighter);
            ++roster.fighters;
            roster.levelSum += level;
            roster.belowTraining += level < roster.trainingLevel;
            roster.belowGrant += level < roster.grantLevel;
        }
    }
}

// 004FAB10. Is the keeper's army ready: 1 when the player has more non-workers (definition flag 1 clear) than the
// minimum army (+0x4D7, unsigned byte; the count is compared signed, jg) and every non-worker is at least at the skill
// level (+0x4B2 bits 19 to 22, compared unsigned with the level byte), else 0.
//
// Between the counting walk and the final walk, when the number of non-workers below the skill level is at most the
// skill level itself (signed, jg) and below the number of non-workers (jge), each non-worker below the skill level is
// given one level by the engine's level grant 0048B120 (the native AI advantage; its answer is not used). The final
// walk reads the levels again, so a grant can make the army ready in the same call.
//
// DEFECT kept: the grant's condition compares a COUNT of creatures with the skill LEVEL (004FAB92 "cmp ebp, edx").
//
// The walks: the first and the grant walk start from the creature the function looked up first (esi, kept); the final
// walk reads the player (+0xE) and its first creature again (004FABDC). The skill level is read again for every
// creature after a grant; the next creature is read after the grant call. The final walk ends with 1 also when it
// finds no creature at all (004FAC35), which needs the player's list to have become empty during the grants.
//
// use.levelGrant (behaviour control [advantages] level_grant, default true = the original): false skips the call and
// nothing else. The original has no such path.
//
// The skill level has two jobs here, and each has its own value under the
// policy (trainingLevel and grantLevel above; both are the profile's skill level under the native policy, where this is
// the translation of the machine code):
//   - the counting walk, the grant condition (the DEFECT's shape kept: the count against the level) and the grant walk
//     read the grant ceiling ([advantages] level_grant_to_level);
//   - the final walk reads the training level ([training] train_to_level): the tick and the training job test 00502EF0
//     ask whether training is still wanted. Whether the army may attack is asked by the attack planner 004FAEF0 with the
//     profile's level: the original planner calls the original 004FAB10, its reconstruction this one under the native
//     policy (plannerCallees), so the training level does not reach it.
int aao::recon::armyReadiness(MyComputerPlayer &computer, const Use &use) {
    CCreature *const first = model::firstCreature(*computer.cplayer); // 004FAB24
    int fighters = 0, belowSkill = 0;                                  // ecx, ebp
    for (const CCreature *creature = first; creature; creature = model::nextOwned(*creature)) {
        if (model::isWorker(*model::definition(*creature))) continue; // 004FAB3B
        ++fighters;
        if (uint32_t(model::level(*creature)) < grantLevel(computer, use)) ++belowSkill; // 004FAB58 (jae)
    }
    if (fighters <= int(computer.iAMinimumCreatures)) return 0;        // 004FAB7B (jg)
    if (belowSkill <= int(grantLevel(computer, use)) && belowSkill < fighters) { // 004FAB92 (jg), 004FAB96 (jge)
        for (CCreature *creature = first; creature; creature = model::nextOwned(*creature)) { // 004FAB9A
            if (model::isWorker(*model::definition(*creature))) continue; // 004FABA4
            if (uint32_t(model::level(*creature)) >= grantLevel(computer, use)) continue; // 004FABC0 (jae)
            if (use.levelGrant) creature->fun_48B120(); // 004FABC6
        }
    }
    for (const CCreature *creature = model::firstCreature(*computer.cplayer); creature;
         creature = model::nextOwned(*creature)) { // 004FABDC
        if (model::isWorker(*model::definition(*creature))) continue; // 004FABF6
        if (uint32_t(model::level(*creature)) < trainingLevel(computer, use)) return 0; // 004FAC14 (jb)
    }
    return 1; // 004FAC27, 004FAC35
}

// 004FF5C0. Training moves: lifts not-ready fighters of the keeper into the Training Room (type 7) or onto the Combat Pit
// (type 0x10), one action of the budget per pick-up attempt. Returns the budget that is left.
//
// The two rooms are looked up once (004C6460 each, a random room of the type; the answer is the output, left null when
// there is none). Nothing is done unless a Combat Pit exists and the room being built (+0x98, low seven bits) is not a
// Combat Pit, or a Training Room exists and the room being built is not a Training Room. Then the keeper's creatures
// are walked while the budget lasts; workers are skipped. For each fighter:
//   - the experience its level needs (+0x6B5 of the definition at level 1, else scaled by the table at +0x1B9, clamped
//     to 0..0xFFFE), three quarters of it, against the creature's experience (+0x3FF, unsigned);
//   - experience at most three quarters (the Training Room path): below the level limit 006F28FC, or at it and at least
//     at the skill level (+0x4B2 bits 19 to 22), the creature goes to the Training Room when one exists and the room
//     being built is not a Training Room; at or above the limit and below the skill level it takes the Combat Pit path;
//   - experience above three quarters (the Combat Pit path): the creature goes to the Combat Pit when one exists, the
//     room being built is not a Combat Pit and its health (+0x40, signed) is above three quarters of its full health
//     (+0x692 at level 1, else scaled by the table at +0xE1; "lea; shr", unsigned).
// A move needs mayBeMoved; it then spends one action whatever follows: the pick-up permission (0048E6A0 with the
// player's tag) and a room slot (004E8210 with the arguments 1 and 0) in this order on the Training Room path and in
// the other order on the Combat Pit path, then liftAndDrop.
//
// With use.combatPitFirst, a fighter of the Training Room path goes through combatPitFirstMove while a
// Combat Pit is available (see there). The native policy is the original.
//
// The level of the Combat Pit path choice (004FF707) is the training level, and with a training
// level a fighter that takes part in a combat operation is passed over before anything else is asked of it (no action
// is spent on it). Under the native policy both are the original.
//
// [training.research]: a creature of the policy at its initial level is passed over while required research is open. Never under the native policy.
char aao::recon::trainingMoves(MyComputerPlayer &computer, char actionsLeft, const Use &use) {
    char movesLeft = actionsLeft; // [esp + 0x44], decremented in place
    ExpelWatch expelWatch;
    ResearchWatch researchWatch;
    dk2::CRoom *trainingRoom = nullptr, *combatPit = nullptr; // [esp + 0x18], [esp + 0x1C]
    computer.cplayer->findRoomOfType(trainingRoomType, &trainingRoom); // 004FF5E1
    computer.cplayer->findRoomOfType(combatPitType, &combatPit);       // 004FF5F0
    if (!combatPit || (computer.currentRoomToBuild & 0x7F) == uint8_t(combatPitType)) { // 004FF5F5
        if (!trainingRoom || (computer.currentRoomToBuild & 0x7F) == uint8_t(trainingRoomType)) return movesLeft; // 004FF609
    }
    for (CCreature *creature = model::firstCreature(*computer.cplayer); creature;
         creature = model::nextOwned(*creature)) { // 004FF623; the next creature is read after the calls (004FFA25)
        if (movesLeft == 0) return movesLeft; // 004FF63F
        const dk2::MyCreatureDataObj &definition = *model::definition(*creature); // edi
        if (model::isWorker(definition)) continue; // 004FF64D
        if (heldForExpulsion(computer, *creature, use, expelWatch)) continue; // never without a rule
        if (heldForCombat(computer, *creature, use)) continue; // never under the native policy
        if (heldForResearch(computer, *creature, use, researchWatch)) continue; // likewise
        if (heldForWelfare(computer, *creature, use)) continue; // [creatures.welfare]; likewise
        const uint8_t level = model::level(*creature);               // bl
        const uint32_t experience = model::experience(*creature);    // ebp
        uint32_t needed = model::baseExperience(definition);         // 004FF670: level 1, unclamped
        if (level != 1) {
            int32_t scaled = model::scaledByLevel(model::experienceByLevel, level, model::baseExperience(definition));
            if (scaled <= 0) scaled = 0;                              // 004FF6AF (setle; dec; and)
            if (scaled >= experienceCap) scaled = experienceCap;      // 004FF6B7 (jge)
            needed = uint32_t(scaled);
        }
        const int32_t threeQuarters = int32_t((needed & 0xFFFF) * 3u) / 4; // 004FF6CF (cdq; and edx, 3; sar 2)
        bool combatPitPath = experience > uint32_t(threeQuarters);        // 004FF6E0 (ja)
        if (!combatPitPath && level >= *imageBytes(trainingLevelLimit))   // 004FF6E8 (jb)
            combatPitPath = uint32_t(level) < trainingLevel(computer, use); // 004FF707 (jb)
        if (!combatPitPath && use.combatPitFirst && combatPit &&
            (computer.currentRoomToBuild & 0x7F) != uint8_t(combatPitType)) {
            // The policy branch combat_pit_first: the Combat Pit first.
            if (combatPitFirstMove(computer, *creature, combatPit, trainingRoom, use)) --movesLeft;
            continue;
        }
        if (!combatPitPath) {
            // The Training Room path (004FF70F).
            if (!trainingRoom || (computer.currentRoomToBuild & 0x7F) == uint8_t(trainingRoomType)) continue;
            if (heldByAntiThrash(computer, *creature)) continue;
            if (!mayBeMoved(computer, *creature, trainingStayGroup)) continue;
            dk2::Vec3i slot{0, 0, 0}; // 004FF7D2, before the permission
            uint8_t slotByte = 0;     // the fourth argument; the predicate of the first argument writes nothing to it
            if (creature->_belongsTo(int16_t(computer.cplayer->f0_tagId)) && // 004FF7E5
                exeRoomSlot(trainingRoom, 1, 0, &slot, &slotByte))           // 004FF803
                liftAndDrop(computer, *creature, slot);
            --movesLeft; // 004FFA1F
            continue;
        }
        // The Combat Pit path (004FF86B).
        if (!combatPit || (computer.currentRoomToBuild & 0x7F) == uint8_t(combatPitType)) continue;
        const int32_t health = model::health(*creature); // 004FF88D
        const uint32_t full = uint32_t(level == 1 ? int32_t(model::baseHealth(definition))
            : model::scaledByLevel(model::healthByLevel, level, model::baseHealth(definition)));
        if (health <= int32_t((full * 3u) >> 2)) continue; // 004FF8D9 (lea; shr), 004FF8DF (jle)
        if (heldByAntiThrash(computer, *creature)) continue;
        if (!mayBeMoved(computer, *creature, combatPitStayGroup)) continue;
        dk2::Vec3i slot{0, 0, 0}; // 004FF99C, before the room slot search
        uint8_t slotByte = 0;
        if (exeRoomSlot(combatPit, 1, 0, &slot, &slotByte) &&        // 004FF9A8
            creature->_belongsTo(int16_t(computer.cplayer->f0_tagId))) // 004FF9BF
            liftAndDrop(computer, *creature, slot);
        --movesLeft; // 004FFA1F
    }
    return movesLeft; // 004FFA38
}

// ---------------------------------------------------------------------------------------------------------------------
// Creature development: the job moves 00503690, the two job tests of the job table 00502E90 and 00502EF0, and the
// researcher room 004FA8D0, on the shared creature model.

namespace {
    // 0050381E (jae): the second part of 00503690 runs only when its draw of 100 (ComputerPlayer.cpp line 0x1D77,
    // 00503804..00503816) is below 10.
    constexpr uint32_t workerMoveDrawBelow = 10;
    // 00503868: the job class (00478A20) of a creature the second part may lift.
    constexpr int idleWorkerJobClass = 5;
    // 00503877, 00503880, 005038CA: states in which the second part leaves a creature alone (before the pick-up, dropped,
    // and 0xD1).
    constexpr uint32_t jobMoveSkipState = 0xD1;
    // 005038BC: the state kind (g_stateEntries +0x16) every pick-up routine skips.
    constexpr uint8_t stateKindNeverMoved = 7;
    // 004FA934: the job class of research; a non-worker with it in one of its job slots is a researcher.
    constexpr uint8_t researchJobClass = 3;
    // 004FA996: with this many researchers or more, nobody is given up.
    constexpr int researchersEnough = 2;
    // 004FA9B1, 004FA9CA: the rooms the creature given up is dropped at (Portal 3, then Hero Portal 0x19).
    constexpr char portalType = 3, heroPortalType = 0x19;
    // 004FAA28, 004FAA4A, 004FAA55: states in which the researcher room leaves the chosen creature alone.
    constexpr uint32_t researcherRoomSkipStateA = 0xC5, researcherRoomSkipStateB = 0xC4;
    // 00502E9B..00502EB5: the keeper spell state that means "awaits research"; 00502ECE: the Library, room type 6.
    constexpr int spellAwaitingResearch = 2;
    constexpr char libraryType = 6;
    // 004FAAE3, 004FAAEC, 005037B0, 005037B9: every AI drop lands 0x100 right and down of the tile centre.
    constexpr uint32_t dropOffset = 0x100;
    // The two job tests of the job table that are functions of the computer player (006ED490: job 3 and job 4).
    constexpr uintptr_t researchJobTestEntry = 0x00502E90, trainingJobTestEntry = 0x00502EF0;

    // 004944D0 (sub_4944D0): the job slot of a creature definition by index, or a static empty slot for an index at or
    // above the count. A thiscall of the definition with one stack argument (ret 4); Flame has no C++ declaration, so it
    // is called at its image address (imageDelta is 0 in the game) through a pointer of the listing's signature.
    const uint8_t *exeJobSlot(dk2::MyCreatureDataObj *definition, uint32_t index) {
        using JobSlot = const uint8_t *(__fastcall *)(dk2::MyCreatureDataObj *, void *, uint32_t);
        return reinterpret_cast<JobSlot>(0x004944D0 + aao::recon::imageDelta)(definition, nullptr, index);
    }

    // The drop point at a room's centre tile (+0x27 x, +0x29 y, read as one dword): the tile centre plus 0x100 in x and
    // y, z 0 (004FAAB8..004FAAF6, 00503784..005037C3). The original computes it after its last call before the drop.
    dk2::Vec3i dropPointAt(const dk2::CRoom &room) {
        const uint32_t centre = load32(&room.centrePos);
        dk2::Vec3i point{0, 0, 0};
        model::tileCentre(point, centre & 0xFFFF, centre >> 16);
        point.x = int32_t(uint32_t(point.x) + dropOffset);
        point.y = int32_t(uint32_t(point.y) + dropOffset);
        return point;
    }

    // 0050393F..00503966: the job test of a job class, as the original calls it: the 16-byte member function pointer at
    // +1 of the job's entry in the job table (006ED491 + 17 * job), its function at +0 and its this-adjustment at +4 (the
    // two words behind them are copied by the original but not used). A pointer to one of the two job tests of the
    // computer player goes to that test's dispatcher; any other is called through the pointer (a thiscall without stack
    // arguments, entered like a fastcall whose second argument is unused).
    int callJobTest(MyComputerPlayer &computer, unsigned job, const aao::recon::Use &use) {
        const uint8_t *const pointer = model::jobEntry(job) + 1;
        const uintptr_t function = load32(pointer);
        auto &self = *reinterpret_cast<MyComputerPlayer *>(raw(computer) + load32(pointer + 4));
        if (function == researchJobTestEntry + aao::recon::imageDelta) return aao::recon::testResearchJob(self, use);
        if (function == trainingJobTestEntry + aao::recon::imageDelta) return aao::recon::testTrainingJob(self, use);
        using JobTest = int(__fastcall *)(MyComputerPlayer *, void *);
        return reinterpret_cast<JobTest>(function)(&self, nullptr);
    }
}

namespace {
    // [training.research]: one creature of the policy at its initial level that trains, spars or stands
    // idle is carried into the keeper's Library (the hand and the slot search of the training moves), one action. The
    // pick-up tests are those of the training moves, except that a job it was dropped for (its training) does not hold it
    // and a sparring partner may be parted; a creature that fights, answers a call or belongs to an operation or the army,
    // eats, sleeps or does anything else is left alone.
    uint32_t sendResearcher(MyComputerPlayer &computer, uint32_t actionsLeft, const aao::recon::Use &use) {
        if (!use.research || actionsLeft == 0 || model::handCount(*computer.cplayer) != 0) return actionsLeft;
        ResearchWatch watch;
        if (!researchWanted(computer, use, watch)) return actionsLeft;
        CRoom *library = nullptr;
        unsigned walked = 0;
        for (CRoom *room = roomObject(computer.cplayer->roomList); room && walked < 512 && !library;
             room = roomObject(room->playerRoomListNodeY), ++walked)
            if (room->typeId == uint8_t(libraryType) && !model::roomDestroyed(*room)) library = room;
        if (!library) return actionsLeft;
        ExpelWatch expelWatch;
        walked = 0;
        for (CCreature *creature = model::firstCreature(*computer.cplayer); creature && walked < 2048;
             creature = model::nextOwned(*creature), ++walked) {
            if (!researcherReady(*creature, use)) continue;
            dk2::MyCreatureDataObj *const definition = model::definition(*creature);
            bool researches = false;
            for (uint32_t slot = 0; slot < model::jobSlots(*definition) && !researches; ++slot)
                researches = model::jobClass(model::jobSlot(*definition, slot)) == researchJobClass;
            if (!researches) continue;
            const uint32_t group = uint32_t(model::state(*creature).fun_478050());
            if (group == researchStateGroup) continue;
            const bool spars = combatState(computer, *creature, use) == Combat::Sparring;
            const bool trains = group == trainingStateGroup || group == pitStateGroup || group == pitWaitStateGroup || spars;
            if (!trains && model::state(*creature).sub_478A20() != idleWorkerJobClass) continue;
            if (heldForExpulsion(computer, *creature, use, expelWatch) || heldForCombat(computer, *creature, use)) continue;
            if (heldForWelfare(computer, *creature, use)) continue; // [creatures.welfare]
            if (heldByAntiThrash(computer, *creature)) continue;
            if (model::stateKind(model::stateId(*creature)) == stateKindNeverMoved) continue;
            if (computer.cplayer->hasThingInHand(int16_t(model::tag(*creature)))) continue;
            if (model::stateId(*creature) == model::stateDropped || creature->fun_48F350()) continue;
            if (!creature->_belongsTo(int16_t(computer.cplayer->f0_tagId))) continue;
            dk2::Vec3i slot{0, 0, 0};
            uint8_t slotByte = 0;
            if (!exeRoomSlot(library, 1, 0, &slot, &slotByte)) return actionsLeft;
            const bool dropped = liftAndDrop(computer, *creature, slot);
            report(computer, use, "TRAINING_POLICY", "RESEARCHER_TO_LIBRARY", false, 0,
                "policy=research_first creature=%u creature_type=%u level=%u from=%s dropped=%u",
                unsigned(model::tag(*creature)), unsigned(creature->typeId), unsigned(model::level(*creature)),
                trains ? "training" : "idle", unsigned(dropped));
            return actionsLeft - 1;
        }
        return actionsLeft;
    }
}

bool aao::recon::researchStalled(Memory::Development::Research &state, int32_t point, uint32_t now, unsigned limit) {
    if (point != state.point || now < state.tick) {
        state.point = point;
        state.tick = now;
        state.stalled = false;
    } else if (now - state.tick >= limit) {
        state.stalled = true;
    }
    return state.stalled;
}

// 00503690. Job moves; returns the budget that is left (the tick passes it zero-extended from a byte and keeps the low
// byte of the answer).
//
// First part: while the keeper's hand holds something and the budget lasts, the last thing taken into the hand (index
// count - 1, 004BCAB0) is looked at. A creature (thing type +0x12, the whole dword, 0) is dropped at a random room
// (004C6460) of the room type of the first of its job slots (in order, 004944D0) whose job class has one in the job
// table (classes of 10 and above have none); after a drop the hand count is read again. Every pass costs one action,
// whether something was dropped or not; a pass that drops nothing looks at the same thing again.
//
// Second part: when a draw of 100 is below 10, the budget lasts and the hand is not full, the keeper's creatures are
// walked. A creature whose job class (00478A20) is 5, not in state 0x4B or 0x4C, not held by the anti-thrash rule, not
// dropped for a job (+0x2BC), of a state kind other than 7 and not in state 0xD1, is lifted (004BFBD0, 004BC500; one
// action) for the first of its job slots whose room type exists (004C6460), whose job test from the job table answers
// non-zero and for which the keeper may pick it up (0048E6A0 with the player's tag). After each creature the walk ends
// when the budget is spent or the hand is full.
//
// With a training level ([training] train_to_level) the second part passes over a fighter that
// takes part in a combat operation (combatParticipant), before its job slots are walked. The native policy is the
// original.
//
// What is kept across calls, as in the original: the hand count of the first part between drops ([esp + 0x10]); the
// job slot count of each walk ([esp + 0x24]); the definition of the second part (ebx). Read again: the definition in the
// first part's slot walk (0050371A), the player for every call, the state id after the game tick (005038B3), the next
// creature after the calls (005039B3).
int aao::recon::jobMoves(MyComputerPlayer &computer, int actionsLeft, const Use &use) {
    uint32_t left = uint32_t(actionsLeft); // [esp + 0x48], decremented in place; compared with 0 as a dword
    uint32_t held = model::handCount(*computer.cplayer); // 005036A0
    if (held != 0) {
        while (left != 0) { // 005036C3
            uint16_t handTag = 0; // [esp + 0x1C]: 004BCAB0 writes its low word
            if (computer.cplayer->fun_4BCAB0(held - 1, &handTag)) { // 005036D5
                CCreature *const thing = model::creature(handTag); // 005036EC: no test of the object
                if (model::thingType(*thing) == model::thingIsCreature) { // 005036F3
                    const uint32_t slots = model::jobSlots(*model::definition(*thing)); // 00503706
                    for (uint32_t slot = 0; slot < slots; ++slot) { // 00503770 (jb)
                        const uint8_t job = model::jobClass(exeJobSlot(model::definition(*thing), slot)); // 0050371A
                        const uint8_t roomType = model::jobRoomType(job); // 00503736 (jae 10)
                        if (!roomType) continue;
                        dk2::CRoom *room = nullptr; // [esp + 0x28]
                        if (!computer.cplayer->findRoomOfType(char(roomType), &room)) continue; // 00503760
                        dk2::Vec3i point = dropPointAt(*room);
                        uint16_t angle = 0; // 005037CF: the low word of [esp + 0x10]
                        computer.cplayer->dropThingFromHand(&point, &angle); // 005037D4
                        held = model::handCount(*computer.cplayer);         // 005037DE
                        break;
                    }
                }
            }
            --left;                  // 005037F0
            if (held == 0) break;    // 005037F1
        }
    }
    left = sendResearcher(computer, left, use); // nothing under the native policy
    if (dk2::randomInt(100, &computer.world->gameSeed,
            reinterpret_cast<const char *>(imageBytes(sourceFileName)), 0x1D77) >= workerMoveDrawBelow) // 00503816
        return int(left);
    if (left == 0) return int(left); // 00503827
    if (model::handCount(*computer.cplayer) >= model::handCapacity(*computer.cplayer)) return int(left); // 00503840
    ExpelWatch expelWatch; // read only for a creature that would be lifted, and only with an expel rule
    ResearchWatch researchWatch; // likewise, and only with the research policy
    for (CCreature *creature = model::firstCreature(*computer.cplayer); creature;
         creature = model::nextOwned(*creature)) { // 0050384E; the next creature is read after the calls (005039B3)
        if (model::state(*creature).sub_478A20() != idleWorkerJobClass) continue; // 00503863
        const uint32_t state = model::stateId(*creature);                            // 00503871
        if (state == model::stateBeforePickUp || state == model::stateDropped) continue;
        if (heldByAntiThrash(computer, *creature)) continue;   // 00503889
        if (model::droppedToDoJob(*creature) != 0) continue;   // 005038A7
        const uint32_t current = model::stateId(*creature);    // 005038B3: read again after the game tick
        if (model::stateKind(current) == stateKindNeverMoved) continue; // 005038BC
        if (current == jobMoveSkipState) continue;                    // 005038CA
        dk2::MyCreatureDataObj *const definition = model::definition(*creature); // 005038D5 (ebx, kept)
        // A fighter of a combat operation is not lifted for a job. The first part drops a lifted
        // creature at the room of its first job slot, whatever job it was lifted for, so a lift for any job can end in
        // the Training Room. Never under the native policy.
        if (!model::isWorker(*definition) && heldForExpulsion(computer, *creature, use, expelWatch)) continue;
        if (!model::isWorker(*definition) && heldForCombat(computer, *creature, use)) continue;
        if (heldForResearch(computer, *creature, use, researchWatch)) continue; // sendResearcher's
        // [creatures.welfare] (never under the native policy): a creature with a need is given no job.
        if (!model::isWorker(*definition) && heldForWelfare(computer, *creature, use)) continue;
        const uint32_t slots = model::jobSlots(*definition);                    // 005038DD (kept)
        for (uint32_t slot = 0; slot < slots; ++slot) { // 00503986 (jb)
            const uint8_t job = model::jobClass(exeJobSlot(definition, slot)); // 005038F2
            const uint8_t roomType = model::jobRoomType(job);                   // 00503908 (jae 10)
            if (!roomType) continue;
            dk2::CRoom *jobRoom = nullptr; // [esp + 0x20]: written by the search, never read
            if (!computer.cplayer->findRoomOfType(char(roomType), &jobRoom)) continue; // 00503936
            if (!callJobTest(computer, job, use)) continue;                             // 00503966
            if (!creature->_belongsTo(int16_t(computer.cplayer->f0_tagId))) continue;  // 00503976
            computer.cplayer->fun_4BFBD0(creature);                 // 005039D8 (its answer unused)
            computer.cplayer->takeThingInHand(model::tag(*creature)); // 005039E5 (its answer unused)
            --left;                                                 // 005039EA
            break;
        }
        if (left == 0) return int(left); // 00503994
        if (model::handCount(*computer.cplayer) >= model::handCapacity(*computer.cplayer)) return int(left); // 005039A7
    }
    return int(left); // 005039C6
}

// 00502E90. The job test of research (job 3): 1 when a keeper spell awaits research. The world's number of keeper
// spells (virtual slot 0x114, signed) is asked once; the spell state (004BAFA0) of every number from 1 up to it is asked
// in order until one is 2. Then, when the keeper has a Library (004C6460, type 6), it first makes room for a researcher
// (004FA8D0 through its dispatcher). The answer is 1 whether or not there is a Library.
int aao::recon::researchJobTest(MyComputerPlayer &computer, const Use &use) {
    const int spells = computer.world->v_getAvailableSpellCount(); // 00502E9B
    for (int spell = 1; spell <= spells; ++spell) {                 // 00502EA8 (jl), 00502EBD (jle)
        if (computer.cplayer->fun_4BAFA0(uint8_t(spell)) != spellAwaitingResearch) continue; // 00502EB0
        dk2::CRoom *library = nullptr; // [esp + 0xC]
        if (computer.cplayer->findRoomOfType(libraryType, &library)) makeRoomForResearcher(computer, use); // 00502ED0
        return 1; // 00502EE2
    }
    return 0; // 00502EBF
}

// 00502EF0. The job test of training (job 4): 1 when the army is not ready (004FAB10 answers 0; "neg; sbb; inc"). The
// readiness test grants levels as it tests; its reconstruction is reached through its dispatcher with the same Use, so
// the level grant control acts here as at the tick.
int aao::recon::trainingJobTest(MyComputerPlayer &computer, const Use &use) {
    return checkArmyReadiness(computer, use) == 0 ? 1 : 0; // 00502EF0..00502EF9
}

// 004FA8D0. Making room for a researcher. The keeper's creatures are walked once; workers (definition flag 1) are
// skipped. A creature with the research job class 3 in one of its job slots (004944D0, in order) counts as a researcher;
// of the others the one with the lowest byte +0x787 of its definition is chosen (signed "jg": the last of equals). When
// there are fewer than two researchers and a creature was chosen, the keeper looks for a Portal (004C6460, type 3) and
// then a Hero Portal (type 0x19; the output is tested, not the answer), and acts only when the number of its creatures
// with state flag 2 (004DCCE0) is at least its portal capacity (004DC760, compared unsigned). The chosen creature is left
// alone when the anti-thrash rule holds it, when it is in the hand, in state 0x4C, in one of the states of 0048F350, in
// state 0xC5 or 0xC4 (the state id read again after 0048F350) or when the keeper may not pick it up (0048E6A0 with the
// player's tag). Otherwise the pick-up is prepared (004BFBD0) and made (004BC500), both answers unused, and when the hand
// then holds it, it is dropped on the portal's centre tile, where it leaves the dungeon.
//
// A creature of a combat operation is not reassigned: with the participant rule (combatParticipant, a training level
// set), a chosen creature that takes part in a combat operation
// is not dismissed; nothing else is chosen in its place at this call. Never under the native policy.
void aao::recon::researcherRoom(MyComputerPlayer &computer, const Use &use) {
    int researchers = 0;          // [esp + 0x14]
    int32_t lowest = 0x7FFFFFFF;  // [esp + 0x18]
    CCreature *chosen = nullptr;  // [esp + 0x1C]
    for (CCreature *creature = model::firstCreature(*computer.cplayer); creature;
         creature = model::nextOwned(*creature)) { // 004FA8FA; the next creature is read after the calls (004FA97B)
        dk2::MyCreatureDataObj *const definition = model::definition(*creature); // edi
        if (model::isWorker(*definition)) continue;                              // 004FA90F
        const uint32_t slots = model::jobSlots(*definition);                     // 004FA91C (ebp)
        bool researcher = false;                                                 // [esp + 0x10]
        for (uint32_t slot = 0; slot < slots; ++slot) // 004FA93B (jb)
            if (model::jobClass(exeJobSlot(definition, slot)) == researchJobClass) { // 004FA934
                researcher = true;
                break;
            }
        if (researcher) {
            ++researchers; // 004FA951
            continue;
        }
        const int32_t value = model::field787(*model::definition(*creature)); // 004FA957: the definition read again
        if (value > lowest) continue;                                          // 004FA96D (jg)
        lowest = value;
        chosen = creature;
    }
    if (researchers >= researchersEnough) return; // 004FA996 (jge)
    if (!chosen) return;                          // 004FA9A1
    if (heldForCombat(computer, *chosen, use)) return; // never under the native policy
    dk2::CRoom *portal = nullptr;                 // [esp + 0x14], cleared at 004FA9B3
    computer.cplayer->findRoomOfType(portalType, &portal); // 004FA9B7
    if (!portal) {                                         // 004FA9BC
        computer.cplayer->findRoomOfType(heroPortalType, &portal); // 004FA9CC
        if (!portal) return;                                        // 004FA9D1
    }
    const uint32_t capacity = uint32_t(computer.cplayer->fun_4DC760()); // 004FA9DE
    if (uint32_t(computer.cplayer->fun_4DCCE0()) < capacity) return;    // 004FA9E8, 004FA9EF (jb)
    if (heldByAntiThrash(computer, *chosen)) return;                     // 004FA9F5
    if (computer.cplayer->hasThingInHand(int16_t(model::tag(*chosen)))) return; // 004FAA1B
    if (model::stateId(*chosen) == model::stateDropped) return;                 // 004FAA28
    if (chosen->fun_48F350()) return;                                           // 004FAA37
    const uint32_t state = model::stateId(*chosen);                             // 004FAA44: read again
    if (state == researcherRoomSkipStateA || state == researcherRoomSkipStateB) return;
    if (!chosen->_belongsTo(int16_t(computer.cplayer->f0_tagId))) return;       // 004FAA76
    computer.cplayer->fun_4BFBD0(chosen);                                       // 004FAA87
    computer.cplayer->takeThingInHand(model::tag(*chosen));                     // 004FAA94
    if (!computer.cplayer->hasThingInHand(int16_t(model::tag(*chosen)))) return; // 004FAAA1
    dk2::Vec3i point = dropPointAt(*portal);
    uint16_t angle = 0; // 004FAAB3: the low word of [esp + 0x10]
    computer.cplayer->dropThingFromHand(&point, &angle); // 004FAAFE
}

// ---------------------------------------------------------------------------------------------------------------------
// Creature development: the disposal of an angry creature 004F9520 (called by the message handler), the specials step
// 00500520 and the prisoner moves 005006D0 (both called by the tick), on the shared creature model.

namespace {
    // 004F955A, 004F960F: the Temple, room type 0xD (also the prisoner destination of handling 3, 005007B3). The Portal
    // and the Hero Portal of 004F9622 and 004F9635 are portalType and heroPortalType (defined above).
    constexpr char templeType = 0xD;
    // 004F953A..004F954C: flag 0x40000 of +0x4B6 (Flame MCPF2_AngryDisposalMethod) sends the creature to a slab of a
    // Temple first.
    constexpr uint32_t disposalOnTempleSlab = 0x40000;
    // 0050055C: bit 4 of the byte +0xF4 of an object's data record marks an object the specials step may activate.
    constexpr uint8_t specialObjectFlag = 4;
    // 00500600: the action the specials step hands to the action handler.
    constexpr int specialActionKind = 0x58;
    // 005006E1: the prison, room type 0xB, whose occupants are moved. The destinations: 00500B03 the Lair 2 (a prisoner
    // that is not hostile); by the prisoner handling (+0x4B6 bits 28 and 29) 005009C7 the Torture Chamber 0xC (0),
    // 005008BD the Combat Pit 0x10 (2, combatPitType), 005007B3 the Temple 0xD (3); handling 1 moves nobody.
    constexpr char prisonType = 0xB, lairType = 2, tortureChamberType = 0xC;
    constexpr uint32_t prisonerToTortureChamber = 0, prisonerToCombatPit = 2, prisonerToTemple = 3;
    // 00500729..00500746: a hostile occupant is chosen when a draw of 100 (ComputerPlayer.cpp line 0x1531, written at
    // the call as the other draws are) is below 5.
    constexpr uint32_t hostilePrisonerDrawBelow = 5;

    // 004F95A2..004F95F4 and 004F9698..004F96EA: prepare the pick-up (004BFBD0, its answer unused), take the creature
    // into the hand (its answer unused) and, when the hand then holds it, drop it 0x100 right and down of the point with
    // the angle word 0. Answers whether it dropped. The player is read again for every call.
    bool liftAndDropAt(MyComputerPlayer &computer, CCreature &creature, dk2::Vec3i &point) {
        computer.cplayer->fun_4BFBD0(&creature);
        computer.cplayer->takeThingInHand(model::tag(creature));
        if (!computer.cplayer->hasThingInHand(int16_t(model::tag(creature)))) return false;
        point.x = int32_t(dropOffset + uint32_t(point.x)); // 004F95DA, 004F96D1
        point.y = int32_t(dropOffset + uint32_t(point.y));
        uint16_t angle = 0;
        computer.cplayer->dropThingFromHand(&point, &angle);
        return true;
    }

    // An object's virtual slot 0x74 (004B7250 for CObject: bit 1 of +0x146), called through the object's own table as
    // the original does (0050058F..00500593: call [edx + 0x74], a byte offset into the table). Flame declares no such
    // member; a thiscall without stack arguments is entered like a fastcall whose second argument is unused.
    int objectSlot74(dk2::CObject *object) {
        using Slot = int(__fastcall *)(dk2::CObject *, void *);
        const uint8_t *const table = *reinterpret_cast<const uint8_t *const *>(object);
        return (*reinterpret_cast<const Slot *>(table + 0x74))(object, nullptr);
    }

    // The tests every path of 005006D0 makes before it lifts the prisoner, in the original order (005007C2..00500822
    // and their copies): the anti-thrash rule, the hand, state 0x4C, the states of 0048F350, the pick-up permission
    // (0048E6A0 with the player's tag).
    bool prisonerMayBeLifted(MyComputerPlayer &computer, CCreature &prisoner) {
        if (heldByAntiThrash(computer, prisoner)) return false;
        if (computer.cplayer->hasThingInHand(int16_t(model::tag(prisoner)))) return false;
        if (model::stateId(prisoner) == model::stateDropped) return false;
        if (prisoner.fun_48F350()) return false;
        return prisoner._belongsTo(int16_t(computer.cplayer->f0_tagId)) != 0;
    }

    // The Lair, Combat Pit and Temple paths of 005006D0 (00500AFB, 005008B5, 005007AB): a random room of the type
    // (004C6460), the tests above, the pick-up, and when the hand holds the prisoner, a drop at the room's centre tile
    // plus 0x100 (the centre read after the calls, as at 00500BB9).
    void movePrisonerToRoom(MyComputerPlayer &computer, CCreature &prisoner, char type) {
        dk2::CRoom *room = nullptr; // [esp + 0x18]; the original reuses the prison's slot, written only when found
        if (!computer.cplayer->findRoomOfType(type, &room)) return;
        if (!prisonerMayBeLifted(computer, prisoner)) return;
        computer.cplayer->fun_4BFBD0(&prisoner);
        computer.cplayer->takeThingInHand(model::tag(prisoner));
        if (!computer.cplayer->hasThingInHand(int16_t(model::tag(prisoner)))) return;
        dk2::Vec3i point = dropPointAt(*room);
        uint16_t angle = 0;
        computer.cplayer->dropThingFromHand(&point, &angle);
    }

    // The Torture Chamber path of 005006D0 (005009BF): a random Torture Chamber, the tests above, then a slab of it from
    // the room slot search (004E8210 with the arguments 1 and 1). The things on that slab's tile (world slot 0x1D4 for
    // the slab's centre, then the tile's thing list) are looked at: the prisoner stays where it is when one of them is a
    // creature (thing type +0x12, the whole dword, 0) that 00485210 calls idle. Otherwise the pick-up, and when the hand
    // holds it, a drop at the slab's centre itself (no 0x100 here, 00500AE6).
    void movePrisonerToTortureChamber(MyComputerPlayer &computer, CCreature &prisoner) {
        dk2::CRoom *room = nullptr; // [esp + 0x18]
        if (!computer.cplayer->findRoomOfType(tortureChamberType, &room)) return;
        if (!prisonerMayBeLifted(computer, prisoner)) return;
        dk2::Vec3i slab{0, 0, 0}; // [esp + 0x24], cleared at 00500A4E
        uint8_t slabByte = 0;     // [esp + 0x11]: the fourth argument, never read here
        if (!exeRoomSlot(room, 1, 1, &slab, &slabByte)) return; // 00500A5A
        const dk2::MyMapElement *const tile = computer.world->v_getMapElem_2(&slab); // 00500A71
        for (dk2::CThing *thing = model::firstOnTile(*tile); thing; thing = model::nextOnTile(*thing)) { // 00500A7E
            if (model::thingType(*thing) != model::thingIsCreature) continue;         // 00500A8F
            if (static_cast<CCreature *>(thing)->fun_485210()) return;               // 00500A9C, 00500AB1
        }
        computer.cplayer->fun_4BFBD0(&prisoner);
        computer.cplayer->takeThingInHand(model::tag(prisoner));
        if (!computer.cplayer->hasThingInHand(int16_t(model::tag(prisoner)))) return;
        uint16_t angle = 0; // 00500AEA
        computer.cplayer->dropThingFromHand(&slab, &angle);
    }
}

// [prisoners]: the conversion category of a creature for the keeper's policy.
aao::recon::PrisonerCategory aao::recon::prisonerCategory(const Use &use, const CCreature &creature) {
    const unsigned type = creature.typeId;
    if (type >= sizeof(use.keeperCategory)) return PrisonerCategory::Unlisted;
    const uint8_t value = model::owner(creature) == dk2::g_goodPlayerId ? use.heroCategory[type] : use.keeperCategory[type];
    return value <= uint8_t(PrisonerCategory::VeryHigh) ? PrisonerCategory(value) : PrisonerCategory::Unlisted;
}

namespace {
    using aao::recon::PrisonerCategory;
    // The most occupants a walk of the policy looks at (a broken list never holds it).
    constexpr unsigned prisonerWalkLimit = 256;

    // [prisoners] conversion_priorities. 005006D0 chose `drawn`, a hostile prisoner of `prison`, for
    // the Torture Chamber: the hostile occupant of the same prison (004BF390 with its owner word) with the highest
    // prisonerRank that the keeper may lift (prisonerMayBeLifted) goes instead; on a tie the first in the prison's list.
    // A DoNotConvert type is never chosen. Null: none (nothing is moved; the budget is spent as the original spends it).
    CCreature *prisonerForTorture(MyComputerPlayer &computer, dk2::CRoom &prison, CCreature &drawn,
                                  const aao::recon::Use &use) {
        CCreature *best = nullptr;
        unsigned bestRank = 0, candidates = 0, walked = 0, excluded = 0;
        for (CCreature *occupant = model::creature(prison.creatureList); occupant && walked < prisonerWalkLimit;
             occupant = model::nextOccupant(*occupant), ++walked) {
            if (!computer.cplayer->fun_4BF390(model::owner(*occupant))) continue;
            const PrisonerCategory category = aao::recon::prisonerCategory(use, *occupant);
            if (category == PrisonerCategory::DoNotConvert) {
                ++excluded;
                continue;
            }
            if (!prisonerMayBeLifted(computer, *occupant)) continue;
            ++candidates;
            const unsigned rank = aao::recon::prisonerRank(category, model::level(*occupant));
            if (best && rank <= bestRank) continue;
            best = occupant;
            bestRank = rank;
        }
        const PrisonerCategory drawnCategory = aao::recon::prisonerCategory(use, drawn);
        if (!best) {
            report(computer, use, "PRISONER_POLICY", "NO_PRISONER_FOR_TORTURE", true, model::tag(drawn),
                "policy=prisoners.conversion_priorities native_function=005006D0 drawn=%u drawn_type=%u "
                "drawn_category=%s candidates=0 do_not_convert=%u",
                unsigned(model::tag(drawn)), unsigned(drawn.typeId), aao::recon::prisonerCategoryName(drawnCategory),
                excluded);
            return nullptr;
        }
        const PrisonerCategory category = aao::recon::prisonerCategory(use, *best);
        report(computer, use, "PRISONER_POLICY", best == &drawn ? "PRISONER_KEPT" : "PRISONER_CHOSEN", true,
            model::tag(*best),
            "policy=prisoners.conversion_priorities native_function=005006D0 prisoner=%u type=%u level=%u owner=%u "
            "hero=%u prisoner_category=%s rank=%u drawn=%u drawn_type=%u drawn_level=%u drawn_category=%s candidates=%u "
            "do_not_convert=%u",
            unsigned(model::tag(*best)), unsigned(best->typeId), unsigned(model::level(*best)),
            unsigned(model::owner(*best)), unsigned(model::owner(*best) == dk2::g_goodPlayerId),
            aao::recon::prisonerCategoryName(category), bestRank, unsigned(model::tag(drawn)), unsigned(drawn.typeId),
            unsigned(model::level(drawn)), aao::recon::prisonerCategoryName(drawnCategory), candidates, excluded);
        return best;
    }
}

// 004F9520. Disposal of an angry creature: the message handler's reaction to message 18 when flag 0x20000 of +0x4B6 is
// set. The argument is the creature's tag (the low word of the message's second datum); its object is taken without a
// test (004F9533). Returns 1 when the creature was dropped, else 0.
//   - With flag 0x40000 of +0x4B6 (the disposal method): when the keeper has a Temple (004C6460, type 0xD), the room slot
//     search finds a slab of it (004E8210 with the arguments 1 and 0) and the keeper may pick the creature up (0048E6A0
//     with the player's tag), the pick-up is prepared and made, and when the hand then holds the creature it is dropped
//     0x100 right and down of the slab's centre: 1.
//   - Otherwise, and after any refusal on that path: a Temple, else a Portal (3), else a Hero Portal (0x19), each asked
//     only when the one before is missing (none: 0); the drop point is the room's centre tile, read before the calls;
//     then the permission and the pick-up as above, and when the hand holds the creature, a drop 0x100 right and down of
//     that point: 1. A refusal: 0.
// The player is read again for every call.
int aao::recon::angryCreatureDisposal(MyComputerPlayer &computer, uint16_t tag) {
    CCreature *const creature = model::creature(tag); // 004F9533 (edi, kept)
    if ((computer.flags2 & disposalOnTempleSlab) == disposalOnTempleSlab) { // 004F954C
        dk2::CRoom *temple = nullptr; // [esp + 0x10]
        if (computer.cplayer->findRoomOfType(templeType, &temple)) { // 004F955C
            dk2::Vec3i slab{0, 0, 0}; // [esp + 0x18], cleared at 004F957A
            // The original passes the slot of its own argument ([esp + 0x28]) as the fourth argument; the predicate of
            // the first argument writes nothing to it, and the argument is not read again.
            uint8_t slabByte = 0;
            if (exeRoomSlot(temple, 1, 0, &slab, &slabByte) &&                    // 004F9586
                creature->_belongsTo(int16_t(computer.cplayer->f0_tagId)) &&     // 004F9599
                liftAndDropAt(computer, *creature, slab))                        // 004F95A6..004F95F4
                return 1;
        }
    }
    dk2::CRoom *room = nullptr; // [esp + 0xC]
    if (!computer.cplayer->findRoomOfType(templeType, &room) &&     // 004F9611
        !computer.cplayer->findRoomOfType(portalType, &room) &&     // 004F9624
        !computer.cplayer->findRoomOfType(heroPortalType, &room))   // 004F9637
        return 0;
    const uint32_t centre = load32(&room->centrePos); // 004F9654: before the calls
    dk2::Vec3i point{0, 0, 0};
    model::tileCentre(point, centre & 0xFFFF, centre >> 16);
    if (!creature->_belongsTo(int16_t(computer.cplayer->f0_tagId))) return 0; // 004F968F
    return liftAndDropAt(computer, *creature, point) ? 1 : 0;               // 004F969C..004F96EA
}

// 00500520. Specials: the keeper's objects (CPlayer +0xA, then +0x10) are walked; an object whose data record has bit 4
// of its byte +0xF4, that lies on a tile the keeper owns (world slot 0x1D8 for the object's tile, the low 12 bits of the
// element's word +8 against the player's tag) and whose virtual slot 0x74 answers 0, is remembered with its type byte
// (+0x12C); the last such object wins. When one was found (its tag word is not 0) and its type is 8, 0x75 to 0x7E, 0x80
// or 0x81 (the original's switch: index table 00500648, jump table 00500638), action 0x58 for its tag is handed to the
// action handler (the tag zero-extended, two zeros, the action id and the player's tag). Its answer is not used.
//
// The original returns whatever eax holds (Flame declares a CPlayer pointer: on the path without objects it is the
// player); the tick discards it (00500DF4 onward), so the reconstruction returns nothing. The C++ exception frame
// (0064D128) is the compiler's bookkeeping for the action, a stack object, and is not reproduced.
void aao::recon::specials(MyComputerPlayer &computer) {
    uint16_t chosenTag = 0; // bp
    uint8_t chosenType = 0; // [esp + 0x10]: the original writes it only together with the tag and reads it only after
    for (dk2::CObject *object = model::firstObject(*computer.cplayer); object;
         object = model::nextOwnedObject(*object)) { // 00500549; the next object is read after the calls (005005AA)
        if (!(model::objectDataFlags(*object) & specialObjectFlag)) continue; // 0050055C
        const dk2::Vec3i &position = model::position(*object);
        const dk2::MyMapElement *const tile = computer.world->v_getMapElem(position.x >> 12, position.y >> 12); // 00500577
        if (model::tileOwner(*tile) != computer.cplayer->f0_tagId) continue; // 00500589: the player read after the call
        if (objectSlot74(object)) continue;                                  // 00500593
        chosenType = model::objectType(*object); // 0050059A
        chosenTag = model::tag(*object);         // 005005A0
    }
    if (chosenTag == 0) return; // 005005BC
    switch (chosenType) {       // 005005C8: the index is the type minus 8, unsigned, up to 0x79
        case 0x08:
        case 0x75: case 0x76: case 0x77: case 0x78: case 0x79: case 0x7A: case 0x7B: case 0x7C: case 0x7D: case 0x7E:
        case 0x80: case 0x81:
            break; // 005005DF
        default:
            return; // 00500622
    }
    dk2::GameAction action{};
    action.data1 = chosenTag; // 005005E2 "and ebp, 0xffff"
    action.data2 = 0;
    action.data3 = 0;
    action.actionKind = specialActionKind;
    action.playerTagId = computer.cplayer->f0_tagId; // 005005E8
    computer.world->callActionHandler(&action);      // 0050061D
}

// 005006D0. Prisoner moves: one occupant of a random prison of the keeper (004C6460, type 0xB) is moved by the hand.
// Returns the budget, less one when an occupant was chosen (005006D0 decrements its argument byte in place, 00500776,
// whatever follows).
//
// The occupants (CRoom +0xA, then +0x238; nothing when the head word is 0) are walked: the first that is not hostile
// (004BF390 with its owner word) is chosen at once; a hostile one is chosen when a draw of 100 is below 5. With none
// chosen the budget is returned unchanged. For the chosen prisoner the hostility is asked again: not hostile, it goes to
// the Lair (type 2); hostile, the prisoner handling (+0x4B6 bits 28 and 29) decides: 0 the Torture Chamber, 2 the Combat
// Pit, 3 the Temple, 1 nothing.
//
// [prisoners] conversion_priorities (never under the native policy): on the Torture Chamber path the
// prisoner moved is the best-ranked one of the same prison (prisonerForTorture); with none, nothing is moved.
char aao::recon::prisonerMoves(MyComputerPlayer &computer, char actionsLeft, const Use &use) {
    char movesLeft = actionsLeft; // [esp + 0x34]
    dk2::CRoom *prison = nullptr; // [esp + 0x18]
    if (!computer.cplayer->findRoomOfType(prisonType, &prison)) return movesLeft; // 005006E3
    const uint16_t head = prison->creatureList; // 005006F6
    if (head == 0) return movesLeft;            // 005006FD
    CCreature *prisoner = nullptr;              // ebx
    for (CCreature *occupant = model::creature(head); occupant; occupant = model::nextOccupant(*occupant)) { // 0050074A
        if (!computer.cplayer->fun_4BF390(model::owner(*occupant))) { // 0050071D
            prisoner = occupant;
            break;
        }
        if (dk2::randomInt(100, &computer.world->gameSeed, reinterpret_cast<const char *>(imageBytes(sourceFileName)),
                0x1531) < hostilePrisonerDrawBelow) { // 00500743 (jb)
            prisoner = occupant;
            break;
        }
    }
    if (!prisoner) return movesLeft; // 00500760
    --movesLeft;                     // 00500773
    if (!computer.cplayer->fun_4BF390(model::owner(*prisoner))) { // 0050077A
        movePrisonerToRoom(computer, *prisoner, lairType);
        return movesLeft;
    }
    switch (model::prisonerHandling(computer)) { // 00500787
        case prisonerToTortureChamber:
            if (use.prisonerPriorities) prisoner = prisonerForTorture(computer, *prison, *prisoner, use);
            if (prisoner) movePrisonerToTortureChamber(computer, *prisoner);
            break;
        case prisonerToCombatPit: movePrisonerToRoom(computer, *prisoner, combatPitType); break;
        case prisonerToTemple: movePrisonerToRoom(computer, *prisoner, templeType); break;
        default: break; // 1: 005007A5
    }
    return movesLeft; // 00500C04
}

// [prisoners] heal_tortured. No native counterpart: the
// original computer player casts Heal only from the battle step 00503060, at its own creatures, and a prisoner stays its
// owner's. The cast is the battle step's (004BBA40, then 004BBF90 with the target's tag), so the engine's own tests of
// state, recharge, mana and target (rule 1 of 00517800 accepts a creature in a room of the caster) decide it; the policy
// only chooses the target and keeps the mana reserve. The prisoners are the occupants of the keeper's Torture Chambers
// (CRoom +0xA, then +0x238) that belong to a hostile player.
namespace {
    constexpr uint8_t healSpell = 10;           // Heal (KeeperSpells.kwd; the engine's id byte +0x75)
    constexpr int healSpellAvailable = 3;       // 004BAFA0: the spell can be cast
    constexpr uint32_t healFriendlyTarget = 8;  // spell data +0x54: a spell on a friendly creature
}

char aao::recon::healPrisoners(MyComputerPlayer &computer, char actionsLeft, const Use &use) {
    if (!use.prisonerHealing || !use.memory || actionsLeft == 0) return actionsLeft;
    Memory::PrisonerHeals &heals = use.memory->prisonerHeals(computer);
    const uint32_t now = computer.world->getGameTick();
    for (auto &entry : heals.entries) // another match's, or its wait is over
        if (entry.tag && (now < entry.tick || now - entry.tick >= use.healRepeatTicks)) entry = {};
    const auto healedRecently = [&](uint16_t tag) {
        for (const auto &entry : heals.entries)
            if (entry.tag == tag) return true;
        return false;
    };

    // The prisoner: the highest category order, then the lowest health share, then the highest level.
    CCreature *chosen = nullptr;
    unsigned chosenOrder = 0, chosenShare = 0, candidates = 0, waiting = 0, walked = 0;
    for (dk2::CRoom *room = model::firstRoom(*computer.cplayer); room && walked < prisonerWalkLimit;
         room = model::nextRoom(*room), ++walked) {
        if (model::roomType(*room) != tortureChamberType || model::roomDestroyed(*room)) continue;
        unsigned occupants = 0;
        for (CCreature *prisoner = model::creature(room->creatureList); prisoner && occupants < prisonerWalkLimit;
             prisoner = model::nextOccupant(*prisoner), ++occupants) {
            // The keeper's own creatures in the room fall out at the hostility test below (004BF390 is 0 for the
            // player's own tag).
            const int32_t health = model::health(*prisoner), full = model::fullHealth(*prisoner);
            if (health <= 0 || full <= 0 || (model::stateFlags(*prisoner) & model::flagNeverPicked)) continue;
            if (int64_t(health) * 100 >= int64_t(full) * use.healBelowPercent) continue;
            const unsigned order = prisonerCategoryOrder(prisonerCategory(use, *prisoner));
            if (order < use.healFromOrder) continue;
            if (!computer.cplayer->fun_4BF390(model::owner(*prisoner))) continue; // not a prisoner of a hostile player
            ++candidates;
            if (healedRecently(model::tag(*prisoner))) {
                ++waiting;
                continue;
            }
            const unsigned share = unsigned(int64_t(health) * 100 / full);
            if (chosen && (order < chosenOrder || (order == chosenOrder && (share > chosenShare ||
                (share == chosenShare && model::level(*prisoner) <= model::level(*chosen))))))
                continue;
            chosen = prisoner;
            chosenOrder = order;
            chosenShare = share;
        }
    }
    if (!chosen) {
        if (waiting)
            report(computer, use, "PRISONER_POLICY", "HEAL_WAITS", true, 1,
                "policy=prisoners.heal_tortured candidates=%u healed_recently=%u heal_repeat_ticks=%u", candidates,
                waiting, use.healRepeatTicks);
        return actionsLeft;
    }

    const CCreature &target = *chosen;
    const PrisonerCategory category = prisonerCategory(use, target);
    const int32_t health = model::health(target), full = model::fullHealth(target);
    const int mana = computer.cplayer->mana;
    const auto held = [&](const char *reason, const char *cause, int cost, int wait) {
        ++heals.held;
        report(computer, use, "PRISONER_POLICY", reason, true, model::tag(target),
            "policy=prisoners.heal_tortured cause=%s prisoner=%u type=%u level=%u prisoner_category=%s health=%d full_health=%d "
            "health_percent=%u mana=%d cost=%d mana_reserve=%u recharge_left=%d candidates=%u held=%u",
            cause, unsigned(model::tag(target)), unsigned(target.typeId), unsigned(model::level(target)),
            prisonerCategoryName(category), health, full, chosenShare, mana, cost, use.healManaReserve, wait,
            candidates, heals.held);
        return actionsLeft;
    };
    const int state = computer.cplayer->fun_4BAFA0(healSpell);
    if (state != healSpellAvailable)
        return held("HEAL_NOT_AVAILABLE", state == 2 ? "NOT_RESEARCHED" : "NOT_AVAILABLE", -1, 0);
    const int wait = computer.cplayer->sub_4BE390(int(healSpell));
    const auto *const data =
        reinterpret_cast<const dk2::MyKeeperSpellDataObj *>(computer.world->v_fun_50DD60(healSpell));
    if (!data || !(uint32_t(data->f54) & healFriendlyTarget)) return held("HEAL_NOT_AVAILABLE", "NO_HEAL_DATA", -1, wait);
    const int cost = int(data->f58);
    if (wait != 0) return held("HEAL_RECHARGING", "RECHARGING", cost, wait);
    if (int64_t(mana) - cost < int64_t(use.healManaReserve))
        return held("HEAL_HELD_FOR_MANA_RESERVE", mana < cost ? "INSUFFICIENT_MANA" : "MANA_RESERVE", cost, wait);
    if (!computer.cplayer->sub_4BBA40(healSpell, model::tag(target), 0)) {
        ++heals.refused;
        report(computer, use, "PRISONER_POLICY", "HEAL_REFUSED_BY_ENGINE", true, model::tag(target),
            "policy=prisoners.heal_tortured native_function=004BBA40 prisoner=%u type=%u level=%u prisoner_category=%s health=%d "
            "full_health=%d mana=%d cost=%d refused=%u",
            unsigned(model::tag(target)), unsigned(target.typeId), unsigned(model::level(target)),
            prisonerCategoryName(category), health, full, mana, cost, heals.refused);
        return actionsLeft;
    }
    computer.cplayer->sub_4BBF90(healSpell, model::tag(target), 0); // its answer is always 0 (as in 00503060)
    ++heals.casts;
    Memory::PrisonerHeals::Entry *slot = &heals.entries[0];
    for (auto &entry : heals.entries) {
        if (!entry.tag) { slot = &entry; break; }
        if (entry.tick < slot->tick) slot = &entry;
    }
    *slot = {model::tag(target), now, health};
    report(computer, use, "PRISONER_POLICY", "HEAL_CAST", false, 0,
        "policy=prisoners.heal_tortured native_function=004BBF90 prisoner=%u type=%u level=%u owner=%u hero=%u "
        "prisoner_category=%s health=%d full_health=%d health_percent=%u heal_below_percent=%u mana_before=%d mana_after=%d "
        "cost=%d mana_reserve=%u candidates=%u casts=%u",
        unsigned(model::tag(target)), unsigned(target.typeId), unsigned(model::level(target)),
        unsigned(model::owner(target)), unsigned(model::owner(target) == dk2::g_goodPlayerId),
        prisonerCategoryName(category), health, full, chosenShare, use.healBelowPercent, mana,
        int(computer.cplayer->mana), cost, use.healManaReserve, candidates, heals.casts);
    return char(actionsLeft - 1);
}

// ---------------------------------------------------------------------------------------------------------------------
// Creature development: the retreat of the wounded 004FF260 (called by the tick), on the shared creature model.

namespace {
    // 004FF49C: the room type 5, the Dungeon Heart. A creature is lifted only when the keeper has one (a random one is
    // drawn by 004C6460 and not used further). 004FF4F9: the Lair (lairType) is where it is dropped.
    constexpr char heartType = 5;
    // [rooms.captured]: the two bridges a keeper builds (Rooms.kwd: Wooden Bridge 8, Stone Bridge 17).
    constexpr unsigned capturedWoodenBridge = 8, capturedStoneBridge = 17;
    // 004FF42A: the state group 6 keeps a wounded creature where it is on the general path; 004FF376 and 004FF436: the
    // group 0x16 (workerStayGroup) sends it off on the first test and keeps it on the second.
    constexpr int retreatStayGroup = 6;
    // 004FF35F..004FF364 and 004FF411..004FF416: the share of the full health is a percentage ("mul" by 0x51EB851F,
    // "shr 5": an unsigned division by 100).
    constexpr uint32_t percent = 100;

    // The health below which 004FF260 calls a creature wounded: the retreat percentage (+0x4C4, an unsigned byte) times
    // the full health at the creature's level, the 32-bit product divided by 100 unsigned (004FF352..004FF364 and
    // 004FF404..004FF416). The percentage, the level, the definition and the health are read from memory each time.
    int32_t retreatThreshold(const MyComputerPlayer &computer, const CCreature &creature) {
        const uint32_t share = uint32_t(computer.bARetreatHealth) * uint32_t(model::fullHealth(creature));
        return int32_t(share / percent);
    }

    // 004FF28D..004FF48E: whether 004FF260 lifts the creature (true: 004FF494) or goes on to the next (false: 004FF592).
    //   - flag 0x8000 of +0x3E6: health below half its full health ("shr 1", unsigned; compared signed, jl): lifted;
    //   - health below the threshold and state group (00478050) 0x16: lifted;
    //   - unless the anti-thrash rule holds it: with flag 0x8000 the skill test below; else, health below the threshold
    //     (read again), state group neither 6 nor 0x16 (asked twice), not in the hand (004BCAE0), not in state 0x4C, not
    //     in a state of 0048F350 and in no room (+0x3B9 is 0): lifted;
    //   - otherwise (004FF469) a creature with flag 0x8000 (read again) is lifted when its level (+0x403) is at least the
    //     skill level (+0x4B2 bits 19 to 22; compared signed, jl).
    //
    // The level of the last two tests, the Combat Pit release, is the training level (the
    // profile's skill level under the native policy).
    //
    // [defence] evacuate_wounded_in_combat = false: a creature in combat (combatState: it fights an enemy, answers the
    // Call to Arms or belongs to an operation or the army) is left where it is; sparring is no combat.
    // Is a fighter of the Combat Pit below `percent` of its full health (64-bit: no overflow).
    bool pitFighterWounded(const CCreature &creature, unsigned percent) {
        const int64_t full = model::fullHealth(creature);
        return int64_t(model::health(creature)) * 100 < full * int64_t(percent);
    }

    bool chosenToRetreat(MyComputerPlayer &computer, CCreature &creature, const aao::recon::Use &use) {
        if (!use.evacuateWounded && combatEngaged(combatState(computer, creature, use))) return false;
        // [training] combat_pit_evacuate_below_percent: a fighter of the Combat Pit is judged by the
        // Pit's own share of its full health, in place of the original half and of the retreat health of real combat
        // (the test of 004FF369 would lift a sparring fighter at [defence] retreat_health: sparring is a fight state).
        // Its sparring still ends at the training level, as in the original (004FF48E).
        if (use.pitEvacuateBelowPercent && (model::stateFlags(creature) & model::flag8000))
            return pitFighterWounded(creature, use.pitEvacuateBelowPercent) ||
                   int(model::level(creature)) >= int(trainingLevel(computer, use));
        if (model::stateFlags(creature) & model::flag8000) { // 004FF293
            if (model::health(creature) < int32_t(uint32_t(model::fullHealth(creature)) >> 1)) return true; // 004FF2F4
        }
        if (model::health(creature) < retreatThreshold(computer, creature) &&    // 004FF369 (jge)
            model::state(creature).fun_478050() == workerStayGroup)              // 004FF376
            return true;
        if (!heldByAntiThrash(computer, creature)) {                              // 004FF37F..004FF397
            if (model::stateFlags(creature) & model::flag8000)                    // 004FF3A6
                return int(model::level(creature)) >= int(trainingLevel(computer, use)); // 004FF478..004FF48E
            if (model::health(creature) < retreatThreshold(computer, creature) &&  // 004FF41B (jge)
                model::state(creature).fun_478050() != retreatStayGroup &&          // 004FF42D
                model::state(creature).fun_478050() != workerStayGroup &&           // 004FF439
                !computer.cplayer->hasThingInHand(int16_t(model::tag(creature))) && // 004FF44A
                model::stateId(creature) != model::stateDropped &&                  // 004FF453
                !creature.fun_48F350() &&                                           // 004FF45E
                model::roomTag(creature) == 0)                                      // 004FF467
                return true;
        }
        if (!(model::stateFlags(creature) & model::flag8000)) return false;       // 004FF472
        return int(model::level(creature)) >= int(trainingLevel(computer, use));   // 004FF48E (jl)
    }
}

// 004FF260. Retreat of the wounded: walks the keeper's creatures (CPlayer +6, then +0x10; the next creature is read after
// the calls) while the budget lasts, workers included. For a creature chosenToRetreat: when the keeper has a Dungeon
// Heart room (004C6460, type 5; without one the creature is passed over and no action is spent), the keeper asks the
// pick-up permission (0048E6A0 with the player's tag), prepares the pick-up (004BFBD0, its answer unused), takes the
// creature into the hand (its answer unused) and, when the hand then holds it, drops it 0x100 right and down of the centre
// tile of a random Lair (004C6460, type 2; its centre +0x27, +0x29 read after the call), else of the Heart tile (the
// Heart getter called twice: x from the second answer, y from the first), z and the angle word 0. One action is spent
// whatever followed the Heart room search. Returns the budget that is left (the low byte of the dword the tick pushes).
// The player is read again for every call.
//
// Use::woundedPassUntakeable: the original spends the action for a creature the hand did not take, an unconscious one
// included, so every action of the tick can go to creatures the hand cannot lift while other work (an attack route)
// starves. The policy branch passes over an unconscious or
// captive creature before the pick-up, and over one the pick-up refused or the hand does not hold, and spends nothing.
char aao::recon::woundedRetreat(MyComputerPlayer &computer, char actionsLeft, const Use &use) {
    char movesLeft = actionsLeft; // [esp + 0x40], decremented in place (004FF58E)
    unsigned passed = 0;          // diagnostics only
    for (CCreature *creature = model::firstCreature(*computer.cplayer); creature;
         creature = model::nextOwned(*creature)) { // 004FF270, 004FF594
        if (movesLeft == 0) break; // 004FF283 (to 004FF5A7)
        if (!chosenToRetreat(computer, *creature, use)) continue;
        dk2::CRoom *heart = nullptr; // [esp + 0x24]: written only when found, never read
        if (!computer.cplayer->findRoomOfType(heartType, &heart)) continue; // 004FF4A5
        // A fighter of the Combat Pit is never passed over for its captor word (+0x3CB): a sparring fighter carries its
        // opponent's player there, so that test would pass over every fighter of the Pit. An own fighter in another
        // keeper's Pit is refused by the pick-up permission (the tile is not the keeper's) and passed below.
        if (use.woundedPassUntakeable &&
            ((model::stateFlags(*creature) & model::flagNeverPicked) ||
             (creature->prisonOwner != 0 && !(model::stateFlags(*creature) & model::flag8000)))) {
            ++passed;
            continue;
        }
        bool taken = false;
        if (creature->_belongsTo(int16_t(computer.cplayer->f0_tagId))) { // 004FF4BC
            computer.cplayer->fun_4BFBD0(creature);                  // 004FF4C6
            computer.cplayer->takeThingInHand(model::tag(*creature)); // 004FF4D3
            if (computer.cplayer->hasThingInHand(int16_t(model::tag(*creature)))) { // 004FF4E7
                taken = true;
                dk2::Vec3i point{0, 0, 0}; // [esp + 0x30], cleared at 004FF4F1..004FF4FF
                dk2::CRoom *lair = nullptr; // [esp + 0x20]
                if (computer.cplayer->findRoomOfType(lairType, &lair)) { // 004FF50A
                    point = dropPointAt(*lair); // 004FF50C..004FF56F
                } else {
                    dk2::Pos2us *const first = computer.cplayer->getDungeonHeartPosition();  // 004FF533
                    dk2::Pos2us *const second = computer.cplayer->getDungeonHeartPosition(); // 004FF53D
                    dk2::Vec3i atHeart{0, 0, 0};
                    model::tileCentre(atHeart, second->x, first->y);                       // 004FF546, 004FF549
                    atHeart.x = int32_t(uint32_t(atHeart.x) + dropOffset);                   // 004FF560
                    atHeart.y = int32_t(uint32_t(atHeart.y) + dropOffset);                   // 004FF565
                    point = atHeart;
                }
                uint16_t angle = 0; // [esp + 0x12], cleared at 004FF584
                computer.cplayer->dropThingFromHand(&point, &angle); // 004FF589
            }
        }
        if (use.woundedPassUntakeable && !taken) {
            ++passed;
            continue;
        }
        --movesLeft; // 004FF58E
    }
    if (passed && use.memory)
        report(computer, use, "MILITARY_POLICY", "WOUNDED_RETREAT_PASSED", true, 0,
            "policy=evacuate_wounded_in_combat native_function=004FF260 passed=%u actions_left=%d", passed,
            int(movesLeft));
    return movesLeft; // 004FF5A7
}

// [training] combat_pit_evacuate_below_percent. The Combat Pit's own
// evacuation, the tick's first use of the hand: before the attack response, the attack management and the army could take
// the tick's action, and whatever the keeper's fight flag says (it is not read). The first conscious fighter of the Pit
// (flag 0x8000) below the share of its full health is taken with the pick-up of the wounded retreat 004FF260 and dropped
// where that drops it (a Lair, else the Heart). One action per fighter taken; a fighter the hand does not take costs
// nothing and is reported with what refused it. An unconscious fighter is left to [creatures.rescue].
char aao::recon::evacuatePit(MyComputerPlayer &computer, char actionsLeft, const Use &use) {
    if (!use.pitEvacuateBelowPercent || !use.memory || actionsLeft <= 0) return actionsLeft;
    unsigned walked = 0;
    for (CCreature *creature = model::firstCreature(*computer.cplayer); creature && walked < 2048;
         creature = model::nextOwned(*creature), ++walked) {
        const uint32_t flags = model::stateFlags(*creature);
        if (!(flags & model::flag8000) || (flags & model::flagNeverPicked)) continue;
        if (model::health(*creature) <= 0 || !pitFighterWounded(*creature, use.pitEvacuateBelowPercent)) continue;
        if (computer.cplayer->hasThingInHand(int16_t(model::tag(*creature)))) continue;
        dk2::CRoom *heart = nullptr;
        if (!computer.cplayer->findRoomOfType(heartType, &heart)) return actionsLeft;
        const int health = model::health(*creature), full = model::fullHealth(*creature);
        const unsigned tag = model::tag(*creature), state = model::stateId(*creature);
        const char *refused = nullptr;
        if (!creature->_belongsTo(int16_t(computer.cplayer->f0_tagId))) {
            refused = "PICK_UP_NOT_PERMITTED";
        } else {
            dk2::CRoom *lair = nullptr;
            dk2::Vec3i point{0, 0, 0};
            if (computer.cplayer->findRoomOfType(lairType, &lair)) {
                point = dropPointAt(*lair);
            } else {
                const dk2::Pos2us *const at = computer.cplayer->getDungeonHeartPosition();
                model::tileCentre(point, at->x, at->y);
                point.x = int32_t(uint32_t(point.x) + dropOffset);
                point.y = int32_t(uint32_t(point.y) + dropOffset);
            }
            if (carry(computer, *creature, point)) {
                report(computer, use, "TRAINING_POLICY", "PIT_FIGHTER_EVACUATED", false, 0,
                    "policy=combat_pit_evacuate_below_percent creature=%u type=%u level=%u health=%d full_health=%d "
                    "below_percent=%u to=%s", tag, unsigned(creature->typeId), unsigned(model::level(*creature)), health,
                    full, use.pitEvacuateBelowPercent, lair ? "lair" : "heart");
                return char(actionsLeft - 1);
            }
            refused = "HAND_DID_NOT_TAKE";
        }
        report(computer, use, "TRAINING_POLICY", "PIT_EVACUATION_REFUSED", true, tag,
            "policy=combat_pit_evacuate_below_percent cause=%s creature=%u type=%u level=%u health=%d full_health=%d "
            "below_percent=%u state=%u state_flags=0x%X captor=%u hand=%u", refused, tag, unsigned(creature->typeId),
            unsigned(model::level(*creature)), health, full, use.pitEvacuateBelowPercent, state, unsigned(flags),
            unsigned(creature->prisonOwner), unsigned(model::handCount(*computer.cplayer)));
    }
    return actionsLeft;
}

// ---------------------------------------------------------------------------------------------------------------------
// Offence: the attack management 004FECE0 (called by the tick while a bit of the attacked
// players +0x9B is set), the attack front 004FE9C0 (called by 004FECE0 only) and the Call to Arms removal test 004FEFC0
// (called by the tick while the keeper's Call to Arms stands, and by 004FECE0).

namespace {
    // Keeper flags (+0): 0x80 the keeper's Call to Arms stands (Flame's MCPF_CallToArmsInUse; 004FECE9, 004FED6D,
    // 004FEB64, 004FF1F9); bits 14 to 17 the current event task and 18 to 21 the number of event tasks (the tick's
    // getCurrentEventTask and getNumberOfEventTasks).
    constexpr uint32_t attackCallToArmsInUse = 0x80;
    constexpr uint32_t eventTaskCountMask = 0x3C0000, eventTaskCountOne = 0x40000;
    constexpr unsigned eventTaskCountShift = 18, currentEventTaskShift = 14, eventTaskNibble = 0xF;
    // 004FEEB6: the event task slot is (current + count) modulo 3, the three entries of +0x22 and +0x5A.
    constexpr uint32_t eventTaskSlots = 3;
    // 004FED8C: a new event task only below three (count 3 = 0xC0000, compared unsigned).
    constexpr uint32_t eventTaskLimit = 0xC0000;
    // 004FEF98: the kind of the event task written (+0x22 + 4 x slot); the tick runs tickRespondToAttack 004FE0B0 for
    // kind 1.
    constexpr uint32_t eventTaskRespondToAttack = 1;
    // Profile field +0x4B6 bits 26 and 27 (the profile's use of the Call to Arms): 004FECEF and 004FEB54 test both
    // bits; 004FED76 adds the event task only when they are exactly 0x4000000.
    constexpr uint32_t callToArmsUseMask = 0xC000000, callToArmsUseAttackFront = 0x4000000;
    // 004FED2E, 004FED35: keeper spell 3 (the Call to Arms) and its state 3 (ready to cast).
    constexpr uint8_t attackCallToArmsSpell = 3;
    constexpr int callToArmsReady = 3;
    // 004FEDA5..004FEDCF: the square of 5 tiles each way around the Call to Arms that is searched for a tile of the
    // keeper; 004FEDC3: the bound of the distance (a tile at or beyond it is never taken).
    constexpr int frontSearchReach = 5;
    constexpr int32_t frontSearchLimit = 0x19000;
    // 004FE9D0..004FEC5F: one bit of +0x9B per player, 16 bits; the bit n names element n - 1 of the player array
    // (PlayerList +0xA), of 0x1125 bytes each (sizeof(CPlayer)).
    constexpr unsigned attackedPlayerBits = 16;
    constexpr uint32_t playerSize = 0x1125;
    // 004FEA5C..004FEA76 and 004FEA90..004FEAAD ("neg; sbb; and 0xfffffffc; add 2"): a draw of 1 is 2 tiles towards
    // the top or the left of the Heart's centre tile, a draw of 0 2 tiles towards the bottom or the right.
    constexpr int frontStep = 2;
    // 004FEAF1..004FEB02: definition flags (+0x686) 0x20 and 0x10; a creature with both is not the route's walker.
    constexpr uint8_t frontWalkerExcluded = 0x30;
    // 004FEB36: the flags argument of 004D0E60.
    constexpr char frontRouteFlags = 1;
    // 004FEBDE: a fighter is near the Call to Arms within this squared 20.12 distance (10 tiles; compared unsigned).
    constexpr uint32_t frontNearLimit = 0x64000;
    // 004FEC05: the last argument of the route query 004D0E10.
    constexpr int frontRouteMode = 0x2000;
    // 004FEC36..004FEC44: the Call to Arms moves when 5/4 of the fighters near it (integer, truncated) reach the number
    // of fighters.
    constexpr uint32_t frontNearNumerator = 5;
    constexpr int32_t frontNearDenominator = 4;
    // 004FEC24: the record 004D0E10 fills, 0x814 bytes on the original's stack ([ebp - 0x848]); +0x10 whether a route
    // was found, +0x14 and +0x18 its point (in 1/256 of a tile; shifted left by 4 into 20.12).
    constexpr unsigned routeRecordWords = 0x814 / 4;
    constexpr unsigned routeFound = 0x10 / 4, routePointX = 0x14 / 4, routePointY = 0x18 / 4;
    constexpr unsigned routeShift = 4;
    // 004FF217: the action that removes the keeper's Call to Arms (its object's tag, CPlayer +0x138, as data 1).
    constexpr int attackRemovalAction = 0x3F;
    // 004FF239: the wait before the next attack (+0x4F3) is the profile's byte +0x4EE times 4.
    constexpr unsigned attackWaitShift = 2;
    // 004FF01D..004FF043: the removal range is (byte +0x4EC squared) << 12, a squared distance in 20.12.
    constexpr unsigned rangeShift = 12;
}

// 004FECE0. Attack management, called by the tick (00500C20) while +0x9B holds an attacked player. Returns the budget
// (the low byte of the dword the tick pushes): unchanged when the Call to Arms stands with a use bit of +0x4B6 (then the
// removal test 004FEFC0 runs), when the wait +0x4F3 is not over, or when the attack front 004FE9C0 answers 0; one action
// less on every other path. Otherwise the Call to Arms (spell 3) is cast at +0x4E when its state is 3. After a cast the
// removal counter +0x4EF takes +0x4E9 and the flag 0x80 is set; with the use bits exactly 0x4000000 and fewer than three
// event tasks, the keeper's tile nearest the Call to Arms in a square of 5 tiles each way (world slot 0x1FC in bounds,
// slot 0x208 answering 0, the tile's owner the keeper) becomes a new event task of kind 1, "respond to attack", with half
// the threat of all the keeper's creatures.
//
// DEFECT kept: the distance of a tile (x, y) from the Call to Arms tile (cx, cy) is y * cy * (cy - y) + (cx - x)^2
// (004FEE07..004FEE1A: "imul esi, [cy]; imul esi, [cy - y]"), not (cy - y)^2 + (cx - x)^2; the 32-bit product wraps and
// is compared signed.
// DEFECT kept: a tile on row 0 or column 0 is taken for "no tile" (004FEF5B, 004FEF63) and no task is added.
char aao::recon::attackManagement(MyComputerPlayer &computer, char actionsLeft, const Use &use) {
    char movesLeft = actionsLeft; // [esp + 0x3c], decremented in place at 004FEFA0
    if ((computer.flags & attackCallToArmsInUse) && (computer.flags2 & callToArmsUseMask)) { // 004FECE9, 004FECEF
        testCallToArmsRemoval(computer, use); // 004FECFB: its answer is not used
        return movesLeft;
    }
    if (computer.cannotAttackCounter != 0) return movesLeft; // 004FED0E
    if (!findAttackFront(computer, use)) return movesLeft;   // 004FED1E
    // The army's engagement point; the front still decided that an attack can start.
    if (castPointOverride && (computer.flags2 & callToArmsUseMask)) computer.callToArmsPos = *castPointOverride;
    const int spellState = computer.cplayer->fun_4BAFA0(attackCallToArmsSpell); // 004FED30
    // 004FED48: the spell argument is the state just compared (eax), which is 3.
    if (spellState != callToArmsReady || !computer.cplayer->fun_4BBD30(spellState, &computer.callToArmsPos, nullptr))
        return char(movesLeft - 1);
    const uint32_t callToArmsUse = computer.flags2 & callToArmsUseMask; // 004FED55: read after the cast
    const uint32_t flags = computer.flags | attackCallToArmsInUse;            // 004FED5B, 004FED6D
    computer.callToArmsCounter = int(uint32_t(computer.removeCallToArmsAfter)); // 004FED70: zero-extended word
    computer.flags = flags;                                                     // 004FED7C
    if (callToArmsUse != callToArmsUseAttackFront) return char(movesLeft - 1); // 004FED81
    if ((flags & eventTaskCountMask) >= eventTaskLimit) return char(movesLeft - 1); // 004FED91 (jae)

    const int centreX = computer.callToArmsPos.x >> 12; // 004FED9A, 004FEDAC (sar): read after the cast
    const int centreY = computer.callToArmsPos.y >> 12; // 004FED97, 004FED9C
    int32_t best = frontSearchLimit; // [esp + 0x18]
    int bestX = 0, bestY = 0;        // [esp + 0x1c], [esp + 0x20]
    for (int y = centreY - frontSearchReach; y <= centreY + frontSearchReach; ++y) {     // edi, 004FEE94 (jle)
        for (int x = centreX - frontSearchReach; x <= centreX + frontSearchReach; ++x) { // ebx, 004FEE76 (jle)
            if (!computer.world->v_testCoordsInBounds_509090(uint32_t(x), uint32_t(y))) continue; // 004FEDF7
            const uint32_t dx = uint32_t(centreX - x); // [esp + 0x10]
            const int32_t distance =
                int32_t(uint32_t(y) * uint32_t(centreY) * uint32_t(centreY - y) + dx * dx); // 004FEE01..004FEE1A
            if (distance >= best) continue;                              // 004FEE1E (jge)
            if (computer.world->v_sub_509200(x, y) != 0) continue;       // 004FEE27
            if (model::tileOwner(*mapElementAt(computer.world, uint32_t(x), uint32_t(y))) !=
                computer.cplayer->f0_tagId)                              // 004FEE31..004FEE58
                continue;
            best = distance;
            bestX = x;
            bestY = y;
        }
    }

    const uint32_t flagsNow = computer.flags; // 004FEE9A
    const uint32_t slot = (((flagsNow >> eventTaskCountShift) & eventTaskNibble) +
                           ((flagsNow >> currentEventTaskShift) & eventTaskNibble)) % eventTaskSlots; // 004FEEB6
    // 004FEEB8..004FEF4C: the threat of every creature of the keeper (workers too) at its level.
    uint32_t threat = 0; // [esp + 0x14]
    if (CPlayer *const player = computer.cplayer) {
        for (CCreature *creature = model::firstCreature(*player); creature; creature = model::nextOwned(*creature))
            threat += uint32_t(model::threatAtLevel(*model::definition(*creature), model::level(*creature)));
    }
    const int32_t half = int32_t(threat) / 2; // 004FEF56..004FEF59 (cdq; sub; sar)
    if (bestX == 0 || bestY == 0) return char(movesLeft - 1); // 004FEF5B, 004FEF63
    computer.flags = ((((flagsNow & 0xFFFC0000u) + eventTaskCountOne) ^ flagsNow) & eventTaskCountMask) ^ flagsNow; // 004FEF7F
    dk2::MyRespondToAttack &task = computer.respondToAttack[slot];
    task._threatLevel = int16_t(half); // 004FEF82
    task.x = uint16_t(bestX);          // 004FEF87
    task.y = uint16_t(bestY);          // 004FEF8C
    task.f2 = 0;                       // 004FEF91
    computer.eventTasks[slot] = eventTaskRespondToAttack; // 004FEF98
    return char(movesLeft - 1);
}

// 004FE9C0. The attack front: for the first attacked player (bit n of +0x9B, read again for each bit, names element
// n - 1 of the player array) that has a Dungeon Heart (004C6460, type 5; the room pointer is tested, not the answer), a
// point 2 tiles diagonally off the Heart's centre tile (two draws of 2 choose the corner) is given to the route test
// 004D0E60 of the keeper's first creature that does not carry both definition flags 0x20 and 0x10. When the route test
// answers:
//   - with a use bit of +0x4B6 set, the point becomes the Call to Arms position +0x4E (x, y, z 0) and the answer is 1;
//   - without the keeper's Call to Arms (flag 0x80), the answer is 1 and +0x4E is not written;
//   - otherwise the route query 004D0E10 from the Call to Arms to the point decides: with a route, and 5/4 of the
//     keeper's fighters (non-workers) within 10 tiles of the Call to Arms at least the number of its fighters, the
//     route's point becomes the Call to Arms position and the answer is 1; else the next player is tried.
// A player bit whose element is the null pointer is cleared (004FECC3). Without a player taken the answer is 0.
//
// DEFECT kept: with no creature that passes the flag test, the head of the keeper's creature list walks the route,
// whatever its flags (004FEB1C: the head's tag in dx is kept).
int aao::recon::attackFront(MyComputerPlayer &computer) {
    // `probe` records the step each attacked player ended at (diagnostics only, FrontProbe); it holds values
    // the function computes and changes nothing the original does.
    FrontProbe &probe = frontProbe;
    probe = {};
    probe.step = FrontStep::NoAttackedPlayer;
    if (computer.playersAttackedFlags == 0) return 0; // 004FE9D0
    for (unsigned bit = 0; bit < attackedPlayerBits; ++bit) { // 004FEC4E..004FEC5F: offset < 0x11250
        const uint32_t attacked = computer.playersAttackedFlags; // 004FE9E5: read for every bit
        if (!(attacked & (1u << bit))) continue;                  // 004FE9FD
        probe.bit = uint8_t(bit);
        ++probe.tried;
        probe.walker = 0;
        probe.pointX = probe.pointY = 0;
        // 004FEA05..004FEA14: the keeper's player list (CPlayer +0x10FD), its array (+0xA), element bit - 1.
        const uintptr_t array = reinterpret_cast<uintptr_t>(computer.cplayer->plist->players_7);
        CPlayer *const player = reinterpret_cast<CPlayer *>(array + uintptr_t(bit) * playerSize - playerSize);
        if (!player) { // 004FEA1B, 004FECC3: the bit is cleared (the word read at 004FE9E5)
            probe.step = FrontStep::NoPlayer;
            computer.playersAttackedFlags = uint16_t(attacked & ~(1u << bit));
            continue;
        }
        CRoom *heart = nullptr; // [ebp - 4], cleared at 004FEA26
        player->findRoomOfType(heartType, &heart); // 004FEA2C
        if (!heart) {                              // 004FEA31
            probe.step = FrontStep::NoHeart;
            continue;
        }
        const uint32_t drawX = dk2::randomInt(2, &computer.world->gameSeed,
            reinterpret_cast<const char *>(imageBytes(sourceFileName)), 0x10FE); // 004FEA3D..004FEA4F: source line
        const uint32_t drawY = dk2::randomInt(2, &computer.world->gameSeed,
            reinterpret_cast<const char *>(imageBytes(sourceFileName)), 0x10FF); // 004FEA60..004FEA79: source line
        const int stepX = drawX ? -frontStep : frontStep;
        const int stepY = drawY ? -frontStep : frontStep;
        const uint32_t centre = load32(&heart->centrePos); // 004FEA8D: read after the draws
        dk2::Vec3i point;                                   // [ebp - 0x10]
        point.x = int32_t(tileCentre((centre & 0xFFFF) + uint32_t(stepX))); // 004FEA97..004FEAB0
        point.y = int32_t(tileCentre((centre >> 16) + uint32_t(stepY)));    // 004FEAB3..004FEACA
        point.z = 0;
        probe.pointX = point.x >> 12; // the tile (tileCentre)
        probe.pointY = point.y >> 12;
        // 004FEACD..004FEB20: the walker of the route.
        const uint16_t head = computer.cplayer->ownedCreature_first; // the player read after the draws
        uint16_t walker = head;
        for (CCreature *creature = model::creature(head); creature; creature = model::nextOwned(*creature)) {
            if ((model::definitionFlags(*model::definition(*creature)) & frontWalkerExcluded) != frontWalkerExcluded) {
                walker = model::tag(*creature);
                break;
            }
        }
        probe.walker = walker;
        if (walker == 0) { // 004FEB24
            probe.step = FrontStep::NoWalker;
            continue;
        }
        if (!dk2::CCreature_route2_4D0E60(model::creature(walker), &point, frontRouteFlags)) { // 004FEB47
            probe.step = FrontStep::NoWalk;
            continue;
        }
        probe.step = FrontStep::Found;
        if (computer.flags2 & callToArmsUseMask) { // 004FEB54
            computer.callToArmsPos = point;        // 004FEC9A..004FECAB
            return 1;
        }
        if (!(computer.flags & attackCallToArmsInUse)) return 1; // 004FEB64 (a byte test)
        // 004FEB6D..004FEBF7: the keeper's fighters, and those within 10 tiles of the Call to Arms (read for each).
        int fighters = 0, nearby = 0; // esi, [ebp - 0x18]
        for (CCreature *creature = model::firstCreature(*computer.cplayer); creature;
             creature = model::nextOwned(*creature)) {
            if (model::definitionFlags(*model::definition(*creature)) & model::definitionWorker) continue; // 004FEB8E
            ++fighters;
            const dk2::Vec3i &position = model::position(*creature);
            const int dx = absolute(int(uint32_t(position.x) - uint32_t(computer.callToArmsPos.x)));
            const int dy = absolute(int(uint32_t(position.y) - uint32_t(computer.callToArmsPos.y)));
            if (fixedSquare(dx) + fixedSquare(dy) < frontNearLimit) ++nearby; // 004FEBE3 (jae)
        }
        int32_t route[routeRecordWords]; // [ebp - 0x848]
        dk2::MyGlobNav_route2_4D0E10(route, computer.callToArmsPos.x >> routeShift,
            computer.callToArmsPos.y >> routeShift, point.x >> routeShift, point.y >> routeShift,
            frontRouteMode); // 004FEC24
        if (route[routeFound] == 0) { // 004FEC32
            probe.step = FrontStep::NoCallRoute;
            continue;
        }
        if (int32_t(uint32_t(nearby) * frontNearNumerator) / frontNearDenominator < fighters) { // 004FEC44 (jge)
            probe.step = FrontStep::TooFewNear;
            continue;
        }
        computer.callToArmsPos.x = int32_t(uint32_t(route[routePointX]) << routeShift); // 004FEC86
        computer.callToArmsPos.y = int32_t(uint32_t(route[routePointY]) << routeShift); // 004FEC8D
        computer.callToArmsPos.z = point.z;                                             // 004FEC90
        return 1;
    }
    return 0; // 004FEC65
}

// 004FEFC0. The Call to Arms removal test, called by the tick while the keeper's Call to Arms stands (flag 0x80) and by
// 004FECE0. The Call to Arms is removed when its counter +0x4EF is 0; else when fewer than +0x4EB hostile things are
// near it, counting, for every player of the keeper's player list (PlayerList +0, then CPlayer +0x3A) that 004BF390
// calls hostile, its creatures whose dword +0x16 is not 2 and its Dungeon Heart (004C6460, type 5) within the range
// (+0x4EC tiles, squared, compared signed) of the Call to Arms tile's centre; else when the keeper has fewer than +0x4ED
// creatures that are no workers and whose dword +0x16 is not 2. The removal clears flag 0x80, hands action 0x3F with the
// Call to Arms object's tag (CPlayer +0x138, zero-extended) to the action handler and sets the wait +0x4F3 to the
// profile's byte +0x4EE times 4.
//
// The original returns eax: the handler's answer after a removal, else the byte +0x4ED (zero-extended) it compared last.
// Both callers discard it; the reconstruction returns the same value. The C++ exception frame (0064D108) is the
// compiler's bookkeeping for the action, a stack object, and is not reproduced.
int aao::recon::callToArmsRemoval(MyComputerPlayer &computer) {
    bool remove = computer.callToArmsCounter == 0; // [ebp - 0x14], 004FEFE1..004FEFF2
    if (!remove) {
        int hostiles = 0; // [ebp - 0x1c]
        const uint32_t range = computer.removeCallToArmsWithinRange;          // 004FF00C
        const int32_t limit = int32_t((range * range) << rangeShift);          // 004FF01D, 004FF043
        const uint32_t centreX = tileCentre(uint32_t(computer.callToArmsPos.x >> 12)); // 004FF012..004FF046
        const uint32_t centreY = tileCentre(uint32_t(computer.callToArmsPos.y >> 12)); // 004FF017..004FF023
        CPlayer *player = static_cast<CPlayer *>(dk2::sceneObjects[computer.cplayer->plist->allocatedList]); // 004FF033
        for (; player; player = static_cast<CPlayer *>(dk2::sceneObjects[player->nextIdx])) { // 004FF16A
            if (!computer.cplayer->fun_4BF390(player->f0_tagId)) continue; // 004FF062: the keeper read again
            for (CCreature *creature = model::creature(player->ownedCreature_first); creature;
                 creature = model::nextOwned(*creature)) { // 004FF074..004FF0E2
                if (model::mapWhoType(*creature) == model::mapWhoPassedOver) continue; // 004FF083
                const dk2::Vec3i &position = model::position(*creature);
                const int dx = absolute(int(uint32_t(position.x) - centreX));
                const int dy = absolute(int(uint32_t(position.y) - centreY));
                if (int32_t(fixedSquare(dx) + fixedSquare(dy)) < limit) ++hostiles; // 004FF0CE (jge)
            }
            CRoom *heart = nullptr; // [ebp - 0x10]: the original does not clear it; it is read only after a find
            if (!player->findRoomOfType(heartType, &heart)) continue; // 004FF0ED
            const uint32_t centre = load32(&heart->centrePos);        // 004FF0F9
            const int dx = absolute(int(((centre & 0xFFFF) << 12) - centreX + 0x800)); // 004FF102..004FF11D
            const int dy = absolute(int(((centre >> 16) << 12) + 0x800 - centreY));    // 004FF107..004FF130
            if (int32_t(fixedSquare(dx) + fixedSquare(dy)) < limit) ++hostiles;        // 004FF15D (jge)
        }
        if (hostiles < int(computer.removeCallToArmsEnemyCreatures)) remove = true; // 004FF18F (jge)
    }
    if (!remove) {
        int own = 0; // ecx
        for (CCreature *creature = model::firstCreature(*computer.cplayer); creature;
             creature = model::nextOwned(*creature)) { // 004FF1A1..004FF1DA
            if (model::definitionFlags(*model::definition(*creature)) & model::definitionWorker) continue; // 004FF1BB
            if (model::mapWhoType(*creature) == model::mapWhoPassedOver) continue;                       // 004FF1C4
            ++own;
        }
        const int ownLimit = computer.removeCallToArmsOwnCreatures; // 004FF1DE
        if (own < ownLimit) remove = true;                          // 004FF1E6 (jge)
        if (!remove) return ownLimit;                               // 004FF1F2: eax holds the byte
    }
    computer.flags &= ~attackCallToArmsInUse; // 004FF1F9
    dk2::GameAction action{};
    action.data1 = computer.cplayer->callToArmsTag; // 004FF207: zero-extended
    action.data2 = 0;
    action.data3 = 0;
    action.actionKind = attackRemovalAction;
    action.playerTagId = computer.cplayer->f0_tagId; // 004FF201
    const int answer = computer.world->callActionHandler(&action); // 004FF22C
    computer.cannotAttackCounter = int(uint32_t(computer.waitBeforeAttackingAgain) << attackWaitShift); // 004FF23C
    return answer;
}

// ---------------------------------------------------------------------------------------------------------------------
// Offence: the attack planner 004FAEF0 (called by the tick in task phase 0) and its four
// helpers, the keeper's room furthest from its Heart 004FADF0, the tile centre 004FBD80, the threat of a creature type at
// a level 004FBDB0 and the local strength 004FAC40. Of the AI functions only 004FAEF0 calls the first three; 004FAC40 is
// also called by 004F9B90 and 004FA000 (the threat readers, below) and by 00503060 (the battle step, below).
// State contract:
// docs/NATIVE_AI_ENGINE_CONTRACTS.md, "The attack planner 004FAEF0".

namespace {
    // +0x4B6 bit 30 (004FAEFB..004FAF06): the keeper never plans an attack.
    constexpr uint32_t attackNever = 1u << 30;
    // +0x4B2 bit 23 (004FAF45): no attack before flag 0x20 ("all rooms built", a byte test at 004FAF4C) is set.
    constexpr uint32_t attackAfterAllRooms = 0x800000;
    // +0x4B2 bit 24 (004FAF51): no attack while a keeper spell awaits research (state 2 of 004BAFA0 for a number from 1
    // to the world's spell count, slot 0x114); the keeper then makes room for a researcher when it has a Library.
    constexpr uint32_t attackAfterResearch = 0x1000000;
    // +0x4B2 bit 25 (004FAF89..004FAF95): the keeper attacks only a player that attacked it (flags bit 6, tag +8).
    constexpr uint32_t attackOnlyAttackers = 1u << 25;
    // Keeper flags bit 6 (004FAF9B..004FAFAB): a player attacked the keeper, its tag at +8; both are cleared when read.
    constexpr uint32_t attackedByPlayer = 0x40;
    // 004FB008..004FB02C: the search passes over a player whose status (CPlayer +0x19A) is 1 or 3, and the player
    // numbers (CPlayer +0x10FC) 1 and 2 (the hero and the neutral player).
    constexpr int passedStatusA = 1, passedStatusB = 3;
    constexpr uint8_t passedNumberA = 1, passedNumberB = 2;
    // 004FB151..004FB160, 004FB95C..004FB96B: the superiority percentage is applied with a signed division by 100.
    constexpr int32_t percentScale = 100;
    // The breach records +0x9F, 0x41 bytes per player number: eight tunnel slots of 8 bytes (the word at +0 marks a
    // recorded tunnel; the dword at +0 becomes +0x76, the dword at +4 +0x72) and the tunnels left, the byte at +0x40.
    constexpr unsigned breachRecordSize = 0x41, breachSlots = 8, breachSlotSize = 8, tunnelsLeftAt = 0x40;
    // The hand-over to the route dig (004FB27C, 004FB5AF, 004FB9DB, 004FBCAD): flags bit 1 cleared, task phase (bits 22
    // to 25) 7, next task phase (bits 26 to 29) 4.
    constexpr uint32_t handOverKeep = 0xD1FFFFFD, handOverSet = 0x11C00000;
    // +0x4BA bits 0 to 3 (004FB223, 004FB5F9, 004FBA76, 004FBC68): the player number plus one of a new tunnel; cleared
    // when a recorded tunnel is resumed.
    constexpr uint32_t plannerNibble = 0xF;
    // 004FB39F..004FB3A2 and 004FB508..004FB50B: +0x4B6 bits 5 and 6 choose the target room, bits 3 and 4 the start room.
    constexpr unsigned targetChoiceShift = 5, startChoiceShift = 3, roomChoiceMask = 3;
    enum : uint32_t { targetHeart, targetRandom, targetWeakest, targetStrongest };
    enum : uint32_t { startFurthest, startRandom, startHeart, startNearest };
    // 004FB425..004FB427: the local strength around a target room: radius 0x5000 (5 tiles, 20.12), creatures only.
    constexpr int32_t targetStrengthRadius = 0x5000, targetStrengthTraps = 0;
    // 004FB3FB, 004FB48C: the start values of the weakest and of the strongest room's strength.
    constexpr int32_t weakestStart = 0x7FFFFFFF, strongestStart = 0;
    // 004FB65E, 004FB673: the staging point (+0x4E) lies 2 tiles beyond the keeper's Heart tile in x and in y.
    constexpr uint32_t stagingStep = 2;
    // 004FB6F4 (search) and 004FBB71 (attacker): the flags of the first route test; every other route test passes 1.
    constexpr char routeTestOpen = 0, routeTestMarked = 1;
    // 004FB7D9, 004FBC55: the next slab of a room's chain is the word at +4 of the map element (x low byte, y high).
    constexpr unsigned nextSlabAt = 4;
    // 004C6010 and 004FADF0 compare squared 20.12 distances: 004C6010 unsigned from 0xFFFFFFFF, 004FADF0 signed from 0.
    constexpr int32_t furthestStart = 0;
    // 004FAC88..004FACCD: the threat of a trap is the word +0x8C of its data (CTrap +0xF7); a trap whose byte +0xF6 is 2
    // is not counted (004FADA6).
    constexpr uint8_t trapNotCounted = 2;
    constexpr unsigned trapThreatAt = 0x8C, trapTypeAt = 0xF6, trapDataAt = 0xF7;

    // The breach record of a player number: the keeper's +0x9F + 0x41 x number (no bound, as in the original).
    uint8_t *breachRecord(MyComputerPlayer &computer, uint8_t number) {
        return raw(computer) + 0x9F + unsigned(number) * breachRecordSize;
    }

    // 004C6010 (sub_4C6010): the player's room nearest a point, bridges and type 0x16 excluded. A thiscall of the player
    // with two stack arguments (ret 8); Flame has no C++ declaration, so it is called at its image address.
    int exeNearestRoom(CPlayer *player, const dk2::Vec3i *point, CRoom **out) {
        using Nearest = int(__fastcall *)(CPlayer *, void *, const dk2::Vec3i *, CRoom **);
        return reinterpret_cast<Nearest>(0x004C6010 + aao::recon::imageDelta)(player, nullptr, point, out);
    }
}

// 004FBD80. The centre of a tile: x and y times 0x1000 plus 0x800, z 0 (32-bit, no bound).
void aao::recon::tilePosition(dk2::Vec3i &out, uint32_t x, uint32_t y) {
    out.x = int32_t((x << 12) + 0x800); // 004FBD88..004FBD99
    out.y = int32_t((y << 12) + 0x800); // 004FBD8B..004FBD9B
    out.z = 0;                          // 004FBD9E
}

// 004FBDB0. The threat of a creature type at a level (the low byte of the argument): at level 1 the base threat (+0x698,
// zero-extended); else the level table's signed word (006E4154 +0x105 + 2 x level) times the base, divided by 100
// (signed, truncated).
int32_t aao::recon::levelThreat(const dk2::MyCreatureDataObj &definition, uint32_t level) {
    const uint8_t low = uint8_t(level); // 004FBDB4 "cmp al, 1", 004FBDCA "and eax, 0xff"
    if (low == 1) return int32_t(model::baseThreat(definition)); // 004FBDBA
    return model::levelTableWord(model::threatByLevel, low) * int32_t(model::baseThreat(definition)) / 100; // 004FBDCF..004FBDF4
}

// 004FAC40. The local strength of a player around a point: without a player 0; else the sum of the threats (at their
// levels, the inline form of 004FBDB0) of its creatures whose dword +0x16 is not 2 and whose squared 20.12 distance from
// (x, y) is below radius squared >> 12 (compared unsigned); with `traps` not 0 also, by the same distance test, the word
// +0x8C of the data of each of its traps whose dword +0x16 is not 2 and whose byte +0xF6 is not 2. The sum wraps at
// 32 bits. z is not read.
int32_t aao::recon::localStrength(CPlayer *player, int32_t x, int32_t y, int32_t /*z: [ebp + 0x14], never read*/,
                                  int32_t radius, int32_t traps) {
    if (!player) return 0; // 004FAC4B: eax holds the null argument
    const uint32_t reach = uint32_t(int32_t(uint32_t(radius) * uint32_t(radius)) >> 12); // 004FAC57, 004FAC62 (sar)
    uint32_t sum = 0; // [ebp - 4]
    for (CCreature *creature = model::firstCreature(*player); creature; creature = model::nextOwned(*creature)) {
        if (model::mapWhoType(*creature) == model::mapWhoPassedOver) continue; // 004FAC7E
        const dk2::Vec3i &position = model::position(*creature);
        const int dx = absolute(int(uint32_t(position.x) - uint32_t(x)));     // 004FAC88..004FAC93
        const int dy = absolute(int(uint32_t(position.y) - uint32_t(y)));     // 004FAC98..004FACA0
        if (fixedSquare(dx) + fixedSquare(dy) >= reach) continue;             // 004FACCD (jae)
        sum += uint32_t(model::threatAtLevel(*model::definition(*creature), model::level(*creature))); // 004FACCF..004FAD22
    }
    if (traps == 0) return int32_t(sum); // 004FAD42
    for (dk2::CThing *trap = model::thing(uint16_t(player->ownedTrap_first)); trap; trap = model::thing(trap->fC_playerNodeY)) {
        if (model::mapWhoType(*trap) == model::mapWhoPassedOver) continue; // 004FAD59
        const dk2::Vec3i &position = model::position(*trap);
        const int dx = absolute(int(uint32_t(position.x) - uint32_t(x)));  // 004FAD5F..004FAD6A
        const int dy = absolute(int(uint32_t(position.y) - uint32_t(y)));  // 004FAD6F..004FAD77
        if (fixedSquare(dx) + fixedSquare(dy) >= reach) continue;          // 004FADA4 (jae)
        const uint8_t *const bytes = reinterpret_cast<const uint8_t *>(trap);
        if (bytes[trapTypeAt] == trapNotCounted) continue;                 // 004FADA6
        const uint8_t *data;
        std::memcpy(&data, bytes + trapDataAt, sizeof(data));              // 004FADAF
        uint16_t threat;
        std::memcpy(&threat, data + trapThreatAt, sizeof(threat));         // 004FADB7: zero-extended
        sum += threat;
    }
    return int32_t(sum); // 004FADD7
}

// 004FADF0. The keeper's room furthest from its Heart: the Heart tile (004C5F50 twice: x from the second answer, y from
// the first, both read after the second call), then over every room of the keeper (any type, destroyed ones too) the
// squared 20.12 distance of its centre tile (+0x27, +0x29) from the Heart tile; the largest, compared signed from 0, the
// first of equals. Null without a room at a positive distance.
CRoom *aao::recon::furthestRoom(MyComputerPlayer &computer) {
    dk2::Pos2us *const first = computer.cplayer->getDungeonHeartPosition();  // 004FAE06
    dk2::Pos2us *const second = computer.cplayer->getDungeonHeartPosition(); // 004FAE10
    const uint32_t heartX = tileCentre(second->x); // 004FAE1A, 004FAE2B
    const uint32_t heartY = tileCentre(first->y);  // 004FAE1F, 004FAE3B
    CRoom *furthest = nullptr;    // [ebp - 8]
    int32_t best = furthestStart; // [ebp - 4]
    for (CRoom *room = roomObject(computer.cplayer->roomList); room; room = roomObject(room->playerRoomListNodeY)) {
        const uint32_t centre = load32(&room->centrePos); // 004FAE54
        const int dx = absolute(int(((centre & 0xFFFF) << 12) - heartX + 0x800)); // 004FAE5D..004FAE78
        const int dy = absolute(int(((centre >> 16) << 12) + 0x800 - heartY));    // 004FAE62..004FAE8A
        const int32_t distance = int32_t(fixedSquare(dx) + fixedSquare(dy));
        if (distance <= best) continue; // 004FAEBA (jle)
        furthest = room;
        best = distance;
    }
    return furthest;
}

// 004FAEF0. The attack planner, called by the tick in task phase 0. Returns 1 when it handed a route to the route dig
// (task phase 7 with next phase 4), else 0. State contract and stages: docs/NATIVE_AI_ENGINE_CONTRACTS.md.
//
//   1. Gates (0): +0x4B6 bit 30; the attack pause +0x4F3; the keeper's Call to Arms (flag 0x80).
//   2. Readiness: 004FAB10. When it answers 0, or +0x4B2 bit 23 is set without flag 0x20, or (+0x4B2 bit 24) a keeper
//      spell awaits research (the researcher room 004FA8D0 then runs when the keeper has a Library), the planner answers
//      0. Else the superiority percentage is +0x4D8, and +0x4B2 bit 25 chooses the mode: clear, the search for a player;
//      set, the player that attacked the keeper (flags bit 6 with the tag +8, both cleared), or 0 without one.
//   3. Search: over the keeper's player list, the hostile players (004BF390) other than the passed ones. A player whose
//      tunnels are used up (breach byte +0x40) resumes its first recorded tunnel (the planner's nibble cleared; +0x72
//      and +0x76 from the slot; the slot cleared; the wait +0x4F3 = +0x4EE x 4 unless another slot is recorded) and the
//      planner answers 1. Of the others, those the keeper's threat (the inline sum over its creatures) is not below
//      (their threat, 004FBDB0 at each creature's level, times the percentage / 100) are compared by the squared 20.12
//      distance of their Heart from the keeper's; the nearest, the first of equals.
//   4. Target and start rooms of the chosen player: on the first attack (bit n of +0x9D, set now) the target is the
//      player's Heart, a random room, its weakest or its strongest room by local strength (004FAC40 at each room's
//      centre, 004FBD80) and the start the keeper's room furthest from its Heart (004FADF0), a random room, its Heart, or
//      its room nearest the target's first slab (004C6010); on a later attack both are random rooms (004C63D0). The bit
//      n of +0x9B is set before.
//   5. Hand-over: +0x72 the target's centre, +0x76 the start's centre, the task phases, one tunnel less, the nibble the
//      player number plus one; then the tail.
//   Attacker mode: the attacker resumes its first recorded tunnel when its tunnels are used up (answer 1, or 0 without
//      one; no wait set). Else bit n of +0x9B is set, the same threat comparison is made (the inline sum on both sides),
//      the attacker's room nearest the keeper's Heart (004C6010) is the target (+0x72 its first slab) and the keeper's
//      room nearest that slab the start (+0x76).
//   Tail (answer 1 throughout): unless a Call to Arms use bit of +0x4B6, tunnels left or the keeper's Call to Arms, the
//      staging point +0x4E (the Heart tile plus 2 tiles in x and y) is given to the route test 004D0E60 of the keeper's
//      first creature without both definition flags 0x20 and 0x10; when it passes, the start's centre +0x76 and then
//      every slab of the start room's chain are given to it until one passes; +0x4E keeps the last point tried.
//
// DEFECT kept: with no creature that passes the flag test, the head of the keeper's creature list is the route test's
// creature, whatever its flags (004FB6E1, 004FBB5E: the head's tag in bx is kept), as in 004FE9C0.
// Note (no behaviour): four null tests of the original can never fail, so their blocks are unreachable: the attacker's
// object (004FB8C8; its +0x10FC was read at 004FB7FC), the searched player (004FB106; the loop leaves at null) and the
// keeper's player in both threat sums (004FB071, 004FB834; read before at 004FAFDF and by 004FAB10). The inline sums
// below keep the keeper's test; the equivalence test lists the four blocks as unreachable.
// DEFECT kept: in the attacker mode the answer of the second 004C6010 (the keeper's room nearest the target, 004FBA33) is
// not tested: without such a room of the keeper the start stays the attacker's own room (+0x76 its centre).
// DEFECT kept: with the strongest-room choice (bits 5 and 6 of +0x4B6 = 3) the start value of the strength is 0 with a
// strict "greater" (004FB4D8 "jle"), so a player whose rooms all have no strength gives no target; the bits of +0x9B and
// +0x9D are set before the choice and stay set.
int aao::recon::attackPlanning(MyComputerPlayer &computer, const Use &use) {
    const Use callees = plannerCallees(use); // 004FAB10 and 004FA8D0 under the native policy
    if (computer.flags2 & attackNever) return 0;                   // 004FAF06
    if (computer.cannotAttackCounter != 0) return 0;               // 004FAF16
    if (computer.flags & attackCallToArmsInUse) return 0;          // 004FAF24 (bit 7)
    if (use.armyRetreat && use.memory && attackHeld(computer, use)) return 0; // no new offensive during the hold

    bool search = false;   // [ebp - 0xc]
    int32_t percent = 0;   // [ebp - 8]
    uint16_t attacker = 0; // bx
    // [attack] readiness = "combat_ready": the army is ready when more
    // than minimum_creatures (+0x4D7) creatures are combat-ready (non-workers at the attack level, available and named
    // by no expel rule); the readiness test 004FAB10 is then not called and grants nothing. Its answer is reported.
    bool ready = false;
    if (use.attackReadinessCount && use.memory) {
        const unsigned level = model::skillLevel(computer);
        ArmyCount army;
        countArmy(computer, use, level, army);
        ready = int(army.creatures) > int(computer.iAMinimumCreatures);
        use.memory->attackReadiness(computer, level, army.creatures, army.belowLevel, army.unavailable,
            army.expelPending, computer.iAMinimumCreatures, ready);
    } else {
        ready = checkArmyReadiness(computer, callees) != 0; // 004FAF32
    }
    if (ready) { // 004FAF39
        const uint32_t build = computer.buildFlags;   // 004FAF3F: read once for both tests
        const bool waitForRooms = (build & attackAfterAllRooms) && !(uint8_t(computer.flags) & allRoomsBuilt); // 004FAF4C
        bool research = false;
        if (!waitForRooms && (build & attackAfterResearch)) {          // 004FAF51
            const int spells = computer.world->v_getAvailableSpellCount(); // 004FAF5D
            for (int spell = 1; spell <= spells; ++spell) {              // 004FAF6D (jl), 004FAF87 (jle)
                const int state = computer.cplayer->fun_4BAFA0(uint8_t(spell)); // 004FAF78
                if (state != spellAwaitingResearch) continue;
                research = true;
                CRoom *library = nullptr; // [ebp - 0x2c]: only the answer is tested
                if (computer.cplayer->findRoomOfType(libraryType, &library)) // 004FBD38
                    makeRoomForResearcher(computer, plannerResearcher(use)); // 004FBD47
                break;
            }
        }
        if (!waitForRooms && !research) {
            if (!(computer.buildFlags & attackOnlyAttackers)) { // 004FAF89: read again
                search = true;                                  // 004FAFB3
            } else {
                const uint32_t flags = computer.flags;          // 004FAF97
                if (flags & attackedByPlayer) {                 // 004FAF9E
                    attacker = computer.attackingPlayerId;      // 004FAFA3
                    computer.flags = flags & ~attackedByPlayer; // 004FAFA9: the dword read at 004FAF97
                    computer.attackingPlayerId = 0;             // 004FAFAB
                }
            }
            percent = int32_t(computer.iAThreatSuperiority); // 004FAFBC: zero-extended
        }
    }

    // The keeper's threat: the inline form of 004FBDB0 over the keeper's creatures (004FB06C..004FB0FB,
    // 004FB81E..004FB8BE), 0 without a player; and the threat a player's own is compared with: times the percentage,
    // divided by 100 (both 32-bit, signed).
    const auto inlineThreat = [](CPlayer *player) {
        uint32_t sum = 0;
        if (!player) return int32_t(0);
        for (CCreature *creature = model::firstCreature(*player); creature; creature = model::nextOwned(*creature))
            sum += uint32_t(model::threatAtLevel(*model::definition(*creature), model::level(*creature)));
        return int32_t(sum);
    };
    const auto demanded = [&percent](int32_t threat) {
        return int32_t(uint32_t(threat) * uint32_t(percent)) / percentScale;
    };
    // A recorded tunnel resumed (004FB21B..004FB2EA, 004FBC60..004FBD10): the first slot whose word is not 0. Returns
    // the slot, or -1. The player number is read again for every access, as the original does.
    const auto resumeTunnel = [&computer](CPlayer *player) -> int {
        computer.blibBlubBlob = int(uint32_t(computer.blibBlubBlob) & ~plannerNibble); // 004FB223, 004FBC68
        int slot = 0;
        for (; slot < int(breachSlots); ++slot) { // 004FB244, 004FBC8C
            uint16_t marked;
            std::memcpy(&marked, breachRecord(computer, player->playerNumber) + slot * breachSlotSize, sizeof(marked));
            if (marked != 0) break;
        }
        if (slot == int(breachSlots)) return -1;
        computer.taskTimeCounter = 0;                                           // 004FB282, 004FBCA6
        computer.flags = (computer.flags & handOverKeep) | handOverSet;         // 004FB291, 004FBCB9
        const unsigned offset = unsigned(slot) * breachSlotSize;
        store32(&computer.digRoomAtX, load32(breachRecord(computer, player->playerNumber) + offset + 4)); // 004FB2B1
        store32(&computer.digRoomAtCurrentX, load32(breachRecord(computer, player->playerNumber) + offset)); // 004FB2CE
        const uint16_t cleared = 0;
        std::memcpy(breachRecord(computer, player->playerNumber) + offset, &cleared, sizeof(cleared)); // 004FB2E2
        return slot;
    };
    // The tail (004FB604..004FBD1A, 004FBA81..004FBC5E): answer 1 on every path.
    const auto routeTail = [&computer](CPlayer *target, CRoom *start, char firstTest) -> int {
        if (computer.flags2 & callToArmsUseMask) return 1;                                         // 004FB60F
        if (breachRecord(computer, target->playerNumber)[tunnelsLeftAt] != 0) return 1;            // 004FB632
        if (uint8_t(computer.flags) & attackCallToArmsInUse) return 1;                             // 004FB63B
        dk2::Pos2us *const first = computer.cplayer->getDungeonHeartPosition();  // 004FB644
        dk2::Pos2us *const second = computer.cplayer->getDungeonHeartPosition(); // 004FB64E
        const uint32_t stagingY = tileCentre(uint32_t(first->y) + stagingStep);   // 004FB657..004FB667
        const uint32_t stagingX = tileCentre(uint32_t(second->x) + stagingStep);  // 004FB65B..004FB673
        computer.callToArmsPos.y = int32_t(stagingY);
        computer.callToArmsPos.x = int32_t(stagingX);
        computer.callToArmsPos.z = 0;
        const uint16_t head = computer.cplayer->ownedCreature_first; // 004FB680: the keeper's player read again
        uint16_t routeWalker = head;
        for (CCreature *creature = model::creature(head); creature; creature = model::nextOwned(*creature)) {
            const uint8_t walkerFlags = model::definitionFlags(*model::definition(*creature)); // 004FB69D..004FB6BC
            if ((walkerFlags & frontWalkerExcluded) != frontWalkerExcluded) {
                routeWalker = model::tag(*creature);
                break;
            }
        }
        if (routeWalker == 0) return 1; // 004FB6E5
        CCreature *const creature = model::creature(routeWalker); // [ebp - 0x2c]
        if (!dk2::CCreature_route2_4D0E60(creature, &computer.callToArmsPos, firstTest)) return 1; // 004FB70B
        computer.callToArmsPos.x = int32_t(tileCentre(computer.digRoomAtCurrentX)); // 004FB71C..004FB732: read again
        computer.callToArmsPos.y = int32_t(tileCentre(computer.digRoomAtCurrentY)); // 004FB720..004FB73E
        computer.callToArmsPos.z = 0;
        if (dk2::CCreature_route2_4D0E60(creature, &computer.callToArmsPos, routeTestMarked)) return 1; // 004FB748
        uint8_t slabX = start->firstSlab.x, slabY = start->firstSlab.y; // 004FB75A..004FB763: read after the calls
        while (slabX != 0 || slabY != 0) { // 004FB769, 004FB770
            computer.callToArmsPos.y = int32_t(tileCentre(slabY)); // 004FB79C
            computer.callToArmsPos.x = int32_t(tileCentre(slabX)); // 004FB7AC
            computer.callToArmsPos.z = 0;
            if (dk2::CCreature_route2_4D0E60(creature, &computer.callToArmsPos, routeTestMarked)) return 1; // 004FB7B5
            // 004FB7C2..004FB7DE: the world read again; the element (width x y + x) << 4.
            const uint8_t *const element =
                reinterpret_cast<const uint8_t *>(mapElementAt(computer.world, uint32_t(slabX), uint32_t(slabY)));
            slabX = element[nextSlabAt];
            slabY = element[nextSlabAt + 1];
        }
        return 1;
    };

    // [attack] resume_first_tunnel: a recorded tunnel is resumed before another is dug.
    const auto recorded = [&](unsigned number) {
        for (unsigned slot = 0; slot < breachSlots; ++slot) {
            uint16_t marked;
            std::memcpy(&marked, breachRecord(computer, number) + slot * breachSlotSize, sizeof(marked));
            if (marked != 0) return true;
        }
        return false;
    };

    if (!search) { // 004FAFCB: the attacker mode (attacker 0: no attack)
        if (attacker == 0) return 0; // 004FB7E7
        CPlayer *const player = static_cast<CPlayer *>(dk2::sceneObjects[attacker]); // ebx
        const uint8_t number = player->playerNumber; // 004FB7FC: read before any test of the object (DEFECT above)
        if (breachRecord(computer, number)[tunnelsLeftAt] == 0 || (use.attackResumeFirst && recorded(number))) // 004FB818
            return resumeTunnel(player) < 0 ? 0 : 1;           // 004FBC9B, 004FBD1A
        CPlayer *const keeper = computer.cplayer;              // [ebp - 0x24]
        computer.playersAttackedFlags = uint16_t(computer.playersAttackedFlags | (1u << (number & 31))); // 004FB82D
        const int32_t own = inlineThreat(keeper);   // [ebp - 0x14]
        const int32_t enemy = inlineThreat(player); // [ebp - 0xc] (the null test 004FB8C8 never fails)
        if (own < demanded(enemy)) return 0;        // 004FB972 (jl)
        dk2::Pos2us *const first = keeper->getDungeonHeartPosition();                 // 004FB986
        dk2::Pos2us *const second = computer.cplayer->getDungeonHeartPosition();      // 004FB991
        dk2::Vec3i point{0, 0, 0};                                                    // [ebp - 0x38]
        point.y = int32_t(tileCentre(first->y));  // 004FB99B..004FB9B1: read after the second call
        point.x = int32_t(tileCentre(second->x)); // 004FB9A1..004FB9C3
        point.z = 0;
        CRoom *start = reinterpret_cast<CRoom *>(uintptr_t(uint32_t(percent))); // [ebp - 8]: the percentage's slot
        if (!exeNearestRoom(player, &point, &start)) return 0; // 004FB9C9, 004FB9D0
        computer.flags = (computer.flags & handOverKeep) | handOverSet; // 004FB9D6..004FB9EC
        computer.taskTimeCounter = 0;                                   // 004FB9E9 (edi = 0)
        const uint8_t slabY = start->firstSlab.y, slabX = start->firstSlab.x; // 004FB9EE, 004FB9F7
        computer.digRoomAtX = slabX; // 004FBA01: the dword of the two zero-extended bytes
        computer.digRoomAtY = slabY;
        point.y = int32_t(tileCentre(start->firstSlab.y)); // 004FBA06..004FBA1C: read again
        point.x = int32_t(tileCentre(start->firstSlab.x)); // 004FBA0B..004FBA30
        point.z = 0;
        exeNearestRoom(computer.cplayer, &point, &start); // 004FBA33: the answer is not tested (DEFECT above)
        store32(&computer.digRoomAtCurrentX, load32(&start->centrePos)); // 004FBA3B, 004FBA40
        uint8_t *const tunnels = breachRecord(computer, player->playerNumber) + tunnelsLeftAt; // 004FBA43: read again
        *tunnels = uint8_t(*tunnels - 1);                                                        // 004FBA5C
        computer.blibBlubBlob = int((uint32_t(computer.blibBlubBlob) & ~plannerNibble) |
                                    ((uint32_t(player->playerNumber) + 1) & plannerNibble)); // 004FBA67..004FBA7B
        return routeTail(player, start, routeTestMarked);
    }

    // 004FAFD1..004FB273: the search.
    CPlayer *chosen = nullptr;  // [ebp - 0x14]
    int32_t nearest = 0x7FFFFFFF; // [ebp - 0x10]
    for (CPlayer *player = static_cast<CPlayer *>(dk2::sceneObjects[computer.cplayer->plist->allocatedList]); player;
         player = static_cast<CPlayer *>(dk2::sceneObjects[player->nextIdx])) { // 004FAFEA, 004FB258
        if (player->status == passedStatusA || player->status == passedStatusB) continue;             // 004FB008, 004FB011
        if (player->playerNumber == passedNumberA || player->playerNumber == passedNumberB) continue; // 004FB022, 004FB02A
        if (!computer.cplayer->fun_4BF390(player->f0_tagId)) continue;                               // 004FB03C
        if (breachRecord(computer, player->playerNumber)[tunnelsLeftAt] == 0 || // 004FB05D, 004FB066
            (use.attackResumeFirst && recorded(player->playerNumber))) {
            const int slot = resumeTunnel(player);
            if (slot < 0) continue;
            // 004FB2EC..004FB32D: the wait +0x4F3, cleared again when another slot holds a tunnel (no early exit).
            computer.cannotAttackCounter = int(uint32_t(computer.waitBeforeAttackingAgain) << attackWaitShift);
            for (unsigned other = 0; other < breachSlots; ++other) {
                uint16_t marked;
                std::memcpy(&marked, breachRecord(computer, player->playerNumber) + other * breachSlotSize, sizeof(marked));
                if (marked != 0) computer.cannotAttackCounter = 0;
            }
            return 1; // 004FB32F
        }
        const int32_t own = inlineThreat(computer.cplayer); // [ebp - 0xc]
        uint32_t enemy = 0;                                  // ebx
        for (CCreature *creature = model::firstCreature(*player); creature; creature = model::nextOwned(*creature))
            enemy += uint32_t(threatOfLevel(*model::definition(*creature), model::level(*creature), use)); // 004FB131
        if (own < demanded(int32_t(enemy))) continue; // 004FB167 (jl)
        const uint32_t ownY = tileCentre(computer.cplayer->getDungeonHeartPosition()->y); // 004FB170, 004FB17A
        const uint32_t ownX = tileCentre(computer.cplayer->getDungeonHeartPosition()->x); // 004FB17E, 004FB188
        const uint32_t theirY = tileCentre(player->getDungeonHeartPosition()->y);          // 004FB19D, 004FB1A6
        const uint32_t theirX = uint32_t(player->getDungeonHeartPosition()->x);            // 004FB1B8, 004FB1BF
        const int dx = absolute(int((theirX << 12) - ownX + 0x800)); // 004FB1C4..004FB1D1
        const int dy = absolute(int(theirY - ownY));                 // 004FB1D6..004FB1DE
        const int32_t distance = int32_t(fixedSquare(dx) + fixedSquare(dy));
        if (distance >= nearest) continue; // 004FB20E (jge)
        nearest = distance;
        chosen = player;
    }
    if (!chosen) return 0; // 004FB33D

    // 004FB343..004FB3A5: the attacked and the first-attack bits of the player number (shl masks the count to 5 bits).
    computer.playersAttackedFlags =
        uint16_t(computer.playersAttackedFlags | (1u << (chosen->playerNumber & 31))); // 004FB364
    const uint32_t bit = 1u << (chosen->playerNumber & 31); // 004FB36B..004FB37E: read again
    const uint16_t firstAttacks = computer.firstAttackFlag; // 004FB371
    CRoom *start = nullptr;  // [ebp - 8]
    CRoom *target = nullptr; // [ebp - 4]
    if (uint32_t(firstAttacks) & bit) { // 004FB38A: a later attack
        computer.cplayer->fun_4C63D0(reinterpret_cast<dk2::CTag **>(&start)); // 004FB580
        chosen->fun_4C63D0(reinterpret_cast<dk2::CTag **>(&target));          // 004FB58B
    } else {
        const uint32_t targetChoice = (computer.flags2 >> targetChoiceShift) & roomChoiceMask; // 004FB399
        computer.firstAttackFlag = uint16_t(bit | firstAttacks);                                // 004FB3A5
        switch (targetChoice) { // 004FB3B5: jpt_4FB3B5 (004FBD54)
            case targetHeart: chosen->findRoomOfType(heartType, &target); break; // 004FB3C4
            case targetRandom: chosen->fun_4C63D0(reinterpret_cast<dk2::CTag **>(&target)); break; // 004FB3D4
            case targetWeakest:
            case targetStrongest: {
                const bool weakest = targetChoice == targetWeakest;
                CRoom *best = nullptr; // [ebp - 0x10]
                int32_t bestStrength = weakest ? weakestStart : strongestStart; // [ebp - 0x14]
                dk2::Vec3i centre{0, 0, 0};                                      // [ebp - 0x38]
                for (CRoom *room = roomObject(chosen->roomList); room; room = roomObject(room->playerRoomListNodeY)) {
                    const uint32_t position = load32(&room->centrePos); // 004FB404, 004FB491
                    positionOfTile(centre, position & 0xFFFF, position >> 16, use); // 004FB41D, 004FB4AA
                    // 004FB443, 004FB4D0: the point copied by value; ecx (the keeper's player) is not read.
                    const int32_t strength = measureLocalStrength(chosen, centre.x, centre.y, centre.z,
                        targetStrengthRadius, targetStrengthTraps, use);
                    if (weakest ? strength >= bestStrength : strength <= bestStrength) continue; // 004FB44B, 004FB4D8
                    best = room;
                    bestStrength = strength;
                }
                target = best; // 004FB467, 004FB4F4
                break;
            }
        }
        if (target) { // 004FB4FA
            // 004FB502: read after the target's calls; 004FB513: jpt_4FB513 (004FBD64).
            switch ((computer.flags2 >> startChoiceShift) & roomChoiceMask) {
                case startFurthest: start = findFurthestRoom(computer, use); break; // 004FB51C
                case startRandom: computer.cplayer->fun_4C63D0(reinterpret_cast<dk2::CTag **>(&start)); break; // 004FB58B
                case startHeart: computer.cplayer->findRoomOfType(heartType, &start); break;                  // 004FB538
                case startNearest: {
                    const dk2::Vec3i point{int32_t(tileCentre(target->firstSlab.x)), int32_t(tileCentre(target->firstSlab.y)),
                                           0}; // [ebp - 0x44], 004FB53F..004FB56B
                    exeNearestRoom(computer.cplayer, &point, &start); // 004FB572: the answer is not used
                    break;
                }
            }
        }
    }
    if (!start || !target) return 0; // 004FB595, 004FB5A0
    computer.taskTimeCounter = 0;                                   // 004FB5A8
    computer.flags = (computer.flags & handOverKeep) | handOverSet; // 004FB5BB
    store32(&computer.digRoomAtX, load32(&target->centrePos));       // 004FB5C0
    store32(&computer.digRoomAtCurrentX, load32(&start->centrePos)); // 004FB5C6
    uint8_t *const tunnels = breachRecord(computer, chosen->playerNumber) + tunnelsLeftAt; // 004FB5C9
    *tunnels = uint8_t(*tunnels - 1);                                                        // 004FB5E6
    computer.blibBlubBlob = int((uint32_t(computer.blibBlubBlob) & ~plannerNibble) |
                                ((uint32_t(chosen->playerNumber) + 1) & plannerNibble)); // 004FB5EA..004FB5FE
    return routeTail(chosen, start, routeTestOpen);
}

// ---------------------------------------------------------------------------------------------------------------------
// Defence: the two threat readers of the message handler 004FA400. 004F9B90 answers
// messages 1, 6, 12 and 47 (the message's two data are a tile), 004FA000 message 34 (the low word of the second datum is
// the tag of a room of the keeper). Both weigh the hostile against the allied strength around the place (004FAC40) and
// write a "respond to attack" event task, which the tick's 004FE0B0 then serves. State contract:
// docs/NATIVE_AI_ENGINE_CONTRACTS.md, "The threat readers 004F9B90 and 004FA000".

namespace {
    // 004F9BB8: the room type of the search that gates the reroll of 004F9B90 (0xB, the Prison).
    constexpr char threatPrisonType = 0xB;
    // 004F9C2A, 004FA07A: the bound of the imprisonment draw, compared unsigned with the profile byte +0x4C3 (jae).
    constexpr uint32_t imprisonDrawBound = 100;
    // 004F9C19, 004FA06A: the line arguments of the two draws.
    constexpr int positionThreatDrawLine = 0x542, roomThreatDrawLine = 0x5E9;
    // 004F9D22, 004F9D75: keeper flags bit 30 is the trap argument of 004FAC40 in 004F9B90.
    constexpr unsigned threatTrapsShift = 30;
    // 004F9D29 and 004F9D7C: the radii of 004F9B90 around the message's tile, hostile players 10 tiles and allies 4
    // (20.12 fixed point). 004FA18B, 004FA1D7: the radius of 004FA000 around the room's centre, 5 tiles for both.
    constexpr int32_t positionEnemyRadius = 0xA000, positionAllyRadius = 0x4000, roomThreatRadius = 0x5000;
    // 004F9F6B, 004FA3A4: profile field +0x4B2 bit 30 lets a reader answer without a tile of the keeper near the place.
    constexpr uint32_t respondWithoutTile = 0x40000000;
    // 004F9ED1, 004F9F41: the bits above the event task count, which the count's increment and decrement work on.
    constexpr uint32_t aboveEventTaskCount = 0xFFFC0000;
    // 004F9FE8, 004FA3E3: keeper flag 8, set by both readers on every path past the gate (the handler sets it again
    // after the call, 004FA520).
    constexpr uint32_t threatRead = 8;

    // 004F9BCF..004F9CB2 and 004FA01D..004FA102 (the same code but for the draw's line): for every creature of every
    // player hostile to the keeper one draw of 100 decides the bit of the keeper's player number (bit number - 1) in
    // the creature's word +0x3F7: set when the draw is below the profile byte +0x4C3, else cleared. The keeper's
    // player, its number (through the object table, by the player's tag) and the byte +0x4C3 are read again for each
    // creature. The shift count is the low byte of number - 1, which the processor takes modulo 32: for number 0 the
    // bit is bit 31, outside the word, and the word stays as it is.
    void rerollImprisonmentMarks(MyComputerPlayer &computer, int line) {
        CPlayer *player = static_cast<CPlayer *>(dk2::sceneObjects[computer.cplayer->plist->allocatedList]); // 004F9BDD
        for (; player; player = static_cast<CPlayer *>(dk2::sceneObjects[player->nextIdx])) {                // 004F9CA9
            if (!computer.cplayer->fun_4BF390(player->f0_tagId)) continue; // 004F9BF4: the keeper read again
            for (dk2::CCreature *creature = model::firstCreature(*player); creature;
                 creature = model::nextOwned(*creature)) { // 004F9C07, 004F9C94
                const uint32_t draw = dk2::randomInt(imprisonDrawBound, &computer.world->gameSeed,
                    reinterpret_cast<const char *>(imageBytes(sourceFileName)), line); // 004F9C2C
                const uint32_t chance = computer.imprisonPercentage;               // 004F9C36: after the draw
                const CPlayer *const own = static_cast<const CPlayer *>(dk2::sceneObjects[computer.cplayer->f0_tagId]);
                const uint32_t bit = 1u << ((uint32_t(own->playerNumber) - 1) & 31); // 004F9C55..004F9C5C (dec; shl cl)
                uint16_t &marks = model::imprisonMarks(*creature);
                if (draw < chance) marks = uint16_t(marks | bit);  // 004F9C3E (jae), 004F9C5E: a word write
                else marks = uint16_t(marks & ~bit);               // 004F9C87
            }
        }
    }

    // 004F9EB2..004F9EC2: the event task slot, (count + current) modulo 3, an unsigned division.
    uint32_t threatTaskSlot(uint32_t flags) {
        return (((flags >> eventTaskCountShift) & eventTaskNibble) + ((flags >> currentEventTaskShift) & eventTaskNibble)) %
               eventTaskSlots;
    }
    // 004F9EC9..004F9EDF: the flags with one event task more (the count's four bits wrap).
    uint32_t oneEventTaskMore(uint32_t flags) {
        return ((((flags & aboveEventTaskCount) + eventTaskCountOne) ^ flags) & eventTaskCountMask) ^ flags;
    }
    // 004F9F3A..004F9F50 ("and 0xfffc0000; dec; xor; and 0x3c0000; xor"): the flags with one event task fewer.
    uint32_t oneEventTaskFewer(uint32_t flags) {
        return ((((flags & aboveEventTaskCount) - 1) ^ flags) & eventTaskCountMask) ^ flags;
    }
    // 004F9EE9..004F9F05, 004FA34C..004FA368: the hostile strength times the profile word +0x4DA (zero-extended; the
    // 32-bit product wraps) divided by 100 as a signed number (imul by 0x51EB851F, sar 5, plus the sign bit: truncated
    // towards zero), minus the allied strength (wrapping).
    int32_t threatBalance(const MyComputerPlayer &computer, uint32_t enemies, uint32_t allies) {
        const int32_t weighted = int32_t(uint32_t(computer.bAThreatSuperiority) * enemies) / percentScale;
        return int32_t(uint32_t(weighted) - allies);
    }
}

// [defence.hero_combat]. Without it the army can fight in the heroes' central halls although its route goes elsewhere:
// the Imps claim hero floor beside the route,
// the heroes attack them there, the message's task carries the keeper's fighters to the spot and the battle step calls
// the rest. Does the keeper have something at stake at the tile:
//   - within heroAssetTiles one of its rooms (the rooms a keeper builds, a Portal, the Heart; no captured hero gate) or
//     a gem tile beside its own open ground;
//   - within heroRouteTiles the rest of the running route (its path from the cursor, or its target), the door or device of
//     its operation, or the front of its army.
namespace {
    constexpr uint32_t assetRooms = 0x1FEFE; // room types 1 to 7 and 9 to 16

    bool heroFightJustified(MyComputerPlayer &computer, const aao::recon::Use &use, int x, int y) {
        const auto within = [&](int tx, int ty, unsigned reach) {
            return (tx - x) * (tx - x) + (ty - y) * (ty - y) <= int(reach * reach);
        };
        const auto &route = use.memory->routeState(computer);
        if (route.breach.active && within(route.breach.x, route.breach.y, use.heroRouteTiles)) return true;
        if (((computer.flags >> 22) & 0xF) == 7) {
            if (within(computer.digRoomAtX, computer.digRoomAtY, use.heroRouteTiles) ||
                within(computer.digRoomAtCurrentX, computer.digRoomAtCurrentY, use.heroRouteTiles))
                return true;
            const auto &plan = route.plan;
            if (plan.valid)
                for (unsigned i = plan.index; i < plan.length && i < plan.capacity; ++i)
                    if (within(plan.x[i], plan.y[i], use.heroRouteTiles)) return true;
        }
        const auto &army = use.memory->armyOperation(computer);
        if (use.army && armyActive(army) && within(army.targetX, army.targetY, use.heroRouteTiles)) return true;
        const int reach = int(use.heroAssetTiles);
        const unsigned tag = computer.cplayer->f0_tagId;
        const auto own = [&](int tx, int ty) {
            return inMap(computer, tx, ty) && ownerAt(computer.world, uint32_t(tx), uint32_t(ty)) == tag &&
                !(terrainFlags(computer, tx, ty) & 1);
        };
        for (int ty = y - reach; ty <= y + reach; ++ty)
            for (int tx = x - reach; tx <= x + reach; ++tx) {
                if (!inMap(computer, tx, ty) || !within(tx, ty, use.heroAssetTiles)) continue;
                const dk2::MyMapElement *const element = mapElementAt(computer.world, uint32_t(tx), uint32_t(ty));
                if (const unsigned roomId = element->_roomIdFFF & 0xFFF) {
                    if (unsigned(uint16_t(element->_playerIdFFF) & 0xFFF) != tag) continue;
                    const CRoom *const room = roomObject(roomId);
                    if (room && room->typeId < 32 && ((assetRooms >> room->typeId) & 1)) return true;
                } else if (element->arr6DA4A8_idx == gemTerrain) {
                    if (own(tx + 1, ty) || own(tx - 1, ty) || own(tx, ty + 1) || own(tx, ty - 1)) return true;
                }
            }
        return false;
    }
}

// 004F9B90. The reaction of the message handler 004FA400 to messages 1, 6, 12 and 47; the message's first datum (+0x1F)
// is the x and its second (+0x23) the y of a tile, both dwords. Answers 0 at once when the keeper has three event tasks
// (flags bits 18 to 21, compared unsigned), else 1.
//   - With a Prison (004C6460, type 0xB; the answer is tested, the room is not used) the imprisonment marks of every
//     creature of the hostile players are drawn again (rerollImprisonmentMarks).
//   - Along the keeper's player list: the strength 004FAC40 of each hostile player (004BF390) within 10 tiles of the
//     tile's centre, with its traps when keeper flags bit 30 is set, is summed; a hostile player with any strength
//     there becomes the attacker (+8, flag 0x40). The strength of each ally (004BF3D0, the keeper itself included)
//     within 4 tiles is summed apart. The message is read once, before this walk; the keeper's player and flags are
//     read again at every use.
//   - The keeper's tile nearest the message's tile in a square of 5 tiles each way (world slot 0x1FC in bounds, slot
//     0x208 answering 0, the tile's owner the keeper; plain squared tile distance, the first of equals) is searched.
//   - The event task count is raised and the balance taken: hostile strength times +0x4DA / 100 minus allied strength.
//     With a tile: balance >= 0 writes the task (the balance's low word as threat, the tile); a negative balance takes
//     the count back and writes threat 0 and the tile into the slot without making it a task. Without a tile: with the
//     allied strength not negative, +0x4B2 bit 30 and a balance above 0, the task is written with the negated allied
//     strength as threat; else the count is taken back and threat 0 written; in both cases with the message's tile.
//   - Flag 8 is set.
//
// DEFECT kept: a tile on row 0 or column 0 is taken for "no tile" (004F9F09, 004F9F11), as in 004FECE0.
int aao::recon::positionThreat(MyComputerPlayer &computer, dk2::MyPlayerMessage *message, const Use &use) {
    if ((computer.flags & eventTaskCountMask) >= eventTaskLimit) return 0; // 004F9BA2 (jb)
    bool taskSet = false;                                                  // [esp + 0x24], cleared at 004F9BBA
    CRoom *prison = nullptr; // [esp + 0x40]: the original does not clear it and never reads it
    if (computer.cplayer->findRoomOfType(threatPrisonType, &prison)) // 004F9BC2
        rerollImprisonmentMarks(computer, positionThreatDrawLine);

    const uint32_t tileX = uint32_t(message->data1); // 004F9CC9: [esp + 0x20]
    CPlayer *player = static_cast<CPlayer *>(dk2::sceneObjects[computer.cplayer->plist->allocatedList]); // 004F9CCC..004F9CDF
    const uint32_t tileY = uint32_t(message->data2); // 004F9CD2: [esp + 0x30]
    const int32_t pointX = int32_t(tileCentre(tileX)), pointY = int32_t(tileCentre(tileY)); // ebp, ebx
    uint32_t enemies = 0, allies = 0; // [esp + 0x14], [esp + 0x18]
    uint32_t heroes = 0;                                  // [defence.hero_combat], read by the policy below only
    const auto attackerBefore = computer.attackingPlayerId;
    const uint32_t flagsBefore = computer.flags;
    for (; player; player = static_cast<CPlayer *>(dk2::sceneObjects[player->nextIdx])) { // 004F9DA1
        if (computer.cplayer->fun_4BF390(player->f0_tagId)) { // 004F9D15
            const int32_t traps = int32_t((computer.flags >> threatTrapsShift) & 1); // 004F9D1E: read at the call
            const uint32_t strength =
                uint32_t(measureLocalStrength(player, pointX, pointY, 0, positionEnemyRadius, traps, use)); // 004F9D3F
            enemies += strength;
            if (player->f0_tagId == dk2::g_goodPlayerId) heroes += strength;
            if (strength != 0) {                                 // 004F9D50
                computer.attackingPlayerId = player->f0_tagId;   // 004F9D56
                computer.flags |= attackedByPlayer;              // 004F9D5A..004F9D5E
            }
        }
        if (computer.cplayer->isAlly(player->f0_tagId)) { // 004F9D68: asked for every player
            const int32_t traps = int32_t((computer.flags >> threatTrapsShift) & 1); // 004F9D71: read again
            allies += uint32_t(measureLocalStrength(player, pointX, pointY, 0, positionAllyRadius, traps, use)); // 004F9D92
        }
    }

    // [defence.hero_combat]: heroes alone, where the keeper has nothing at stake. No task and no attacker;
    // the fight flag is set as natively, so the battle step still serves the creatures that fight there.
    if (use.heroCombat && use.memory && enemies != 0 && heroes == enemies &&
        !heroFightJustified(computer, use, int32_t(tileX), int32_t(tileY))) {
        computer.attackingPlayerId = attackerBefore;
        computer.flags = flagsBefore | threatRead;
        report(computer, use, "MILITARY_POLICY", "HERO_FIGHT_NOT_JUSTIFIED", true, tileY << 16 | (tileX & 0xFFFF),
            "policy=hero_combat source=threat x=%u y=%u heroes=%u allies=%u", tileX, tileY, heroes, allies);
        return 1;
    }

    // 004F9DB8..004F9E9D. The cursors are 32-bit and compared signed, as the original's (jg before each loop, jle at
    // its end); the message's data are any dwords.
    int32_t best = frontSearchLimit; // [esp + 0x28]
    uint32_t bestX = 0, bestY = 0;   // [esp + 0x2c], [esp + 0x1c]
    const uint32_t lastX = tileX + frontSearchReach, lastY = tileY + frontSearchReach; // [esp + 0x34], [esp + 0x3c]
    for (uint32_t y = tileY - frontSearchReach; int32_t(y) <= int32_t(lastY); ++y) {     // ebp, 004F9DDD, 004F9E9D
        for (uint32_t x = tileX - frontSearchReach; int32_t(x) <= int32_t(lastX); ++x) { // ebx, 004F9DF4, 004F9E83
            if (!computer.world->v_testCoordsInBounds_509090(x, y)) continue; // 004F9E0B
            const uint32_t stepX = tileX - x, stepY = tileY - y;              // [esp + 0x48], [esp + 0x10]
            const int32_t distance = int32_t(stepX * stepX + stepY * stepY);  // 004F9E19..004F9E27
            if (distance >= best) continue;                                   // 004F9E2B (jge)
            if (computer.world->v_sub_509200(int(x), int(y)) != 0) continue;  // 004F9E34
            if (model::tileOwner(*mapElementAt(computer.world, x, y)) != computer.cplayer->f0_tagId) // 004F9E3E..004F9E65
                continue;
            best = distance;
            bestX = x;
            bestY = y;
        }
    }

    const uint32_t flagsNow = computer.flags;         // 004F9EA7
    const uint32_t slot = threatTaskSlot(flagsNow);   // ebp
    const uint32_t raised = oneEventTaskMore(flagsNow);
    computer.flags = raised;                          // 004F9EE3
    const int32_t balance = threatBalance(computer, enemies, allies); // edx
    dk2::MyRespondToAttack &task = computer.respondToAttack[slot];
    if (bestX != 0 && bestY != 0) { // 004F9F09, 004F9F11 (DEFECT above)
        if (balance >= 0) {         // 004F9F17 (jl)
            task._threatLevel = int16_t(balance); // 004F9F1E
            task.x = uint16_t(bestX);             // 004F9F23
            taskSet = true;                       // 004F9F28
            task.y = uint16_t(bestY);             // 004F9F30
        } else {
            computer.flags = oneEventTaskFewer(raised); // 004F9F52
            task._threatLevel = 0;                      // 004F9F54
            task.x = uint16_t(bestX);                   // 004F9F59
            task.y = uint16_t(bestY);                   // 004F9F5E
        }
    } else {
        if (int32_t(allies) >= 0 && (computer.buildFlags & respondWithoutTile) && balance > 0) { // 004F9F69, 004F9F75, 004F9F79
            taskSet = true;                                    // 004F9F7D
            task._threatLevel = int16_t(0u - allies);          // 004F9F7B (neg), 004F9F85
        } else {
            computer.flags = oneEventTaskFewer(raised);        // 004F9F9F, 004F9FB4
            task._threatLevel = 0;                             // 004F9FB6
        }
        task.x = uint16_t(tileX); // 004F9FC5
        task.y = uint16_t(tileY); // 004F9FCA
    }
    if (taskSet) {                                            // 004F9FDA
        task.f2 = 0;                                          // 004F9FDC
        computer.eventTasks[slot] = eventTaskRespondToAttack; // 004F9FE1
    }
    computer.flags |= threatRead; // 004F9FE5..004F9FEC
    return 1;
}

// 004FA000. The reaction of the message handler 004FA400 to message 34; the low word of the message's second datum
// (+0x23) is the tag of the attacked room, whose object is taken without a test and whose centre (the two words at
// +0x27) is the place. Answers 0 at once when the keeper has three event tasks, else 1.
//   - The imprisonment marks are drawn again whether or not the keeper has a Prison (no room search here).
//   - Along the keeper's player list the strength of the hostile players and of the allies within 5 tiles of the
//     centre, traps never counted, is summed as in 004F9B90, the attacker (+8, flag 0x40) taken likewise.
//   - The keeper's tile with the lowest score in a square of 5 tiles each way around the centre is searched.
//   - The event task count is raised and stays raised; the task is always written: with a tile, the balance's low word
//     (0 for a negative balance) and the tile; without a tile, the negated allied strength under the three conditions
//     of 004F9B90 (else 0) and the room's centre.
//   - Flag 8 is set.
//
// DEFECT kept: the score of a tile (x, y) around the centre (cx, cy) is y * cy * (cy - y) + (cx - x)^2
// (004FA272..004FA28B: "imul edi, [cy]; imul edi, [cy - y]"), not (cy - y)^2 + (cx - x)^2, as in 004FECE0; the 32-bit
// product wraps and is compared signed, so rows beyond the centre score below every row before it.
// DEFECT kept: a tile on row 0 or column 0 is taken for "no tile" (004FA36A, 004FA372).
int aao::recon::roomThreat(MyComputerPlayer &computer, dk2::MyPlayerMessage *message, const Use &use) {
    if ((computer.flags & eventTaskCountMask) >= eventTaskLimit) return 0; // 004FA012 (jb)
    rerollImprisonmentMarks(computer, roomThreatDrawLine);                 // 004FA01D..004FA102

    CPlayer *player = static_cast<CPlayer *>(dk2::sceneObjects[computer.cplayer->plist->allocatedList]); // 004FA10A..004FA12C
    const CRoom *const room = roomObject(uint32_t(message->data2) & 0xFFFF); // 004FA121..004FA133: no null test
    const uint32_t centre = load32(&room->centrePos);                        // 004FA13A
    const uint32_t centreX = centre & 0xFFFF, centreY = centre >> 16;        // [esp + 0x20], [esp + 0x14]
    const int32_t pointX = int32_t(tileCentre(centreX)), pointY = int32_t(tileCentre(centreY)); // ebx, ebp
    uint32_t enemies = 0, allies = 0; // [esp + 0x18], [esp + 0x1c]
    for (; player; player = static_cast<CPlayer *>(dk2::sceneObjects[player->nextIdx])) { // 004FA1FE
        if (computer.cplayer->fun_4BF390(player->f0_tagId)) { // 004FA180
            const uint32_t strength =
                uint32_t(measureLocalStrength(player, pointX, pointY, 0, roomThreatRadius, 0, use)); // 004FA1A3
            enemies += strength;
            if (strength != 0) {                               // 004FA1B4
                const uint32_t flags = computer.flags;         // 004FA1B6
                computer.attackingPlayerId = player->f0_tagId; // 004FA1BE
                computer.flags = flags | attackedByPlayer;     // 004FA1C2
            }
        }
        if (computer.cplayer->isAlly(player->f0_tagId)) // 004FA1CC: asked for every player
            allies += uint32_t(measureLocalStrength(player, pointX, pointY, 0, roomThreatRadius, 0, use)); // 004FA1EF
    }

    // 004FA215..004FA301. The centre's halves are words, so no cursor wraps here.
    int32_t lowest = frontSearchLimit; // [esp + 0x24]
    uint32_t lowestX = 0, lowestY = 0; // [esp + 0x28], [esp + 0x2c]
    const uint32_t endX = centreX + frontSearchReach, endY = centreY + frontSearchReach; // [esp + 0x30], [esp + 0x34]
    for (uint32_t y = centreY - frontSearchReach; int32_t(y) <= int32_t(endY); ++y) {     // ebx, 004FA23A, 004FA301
        for (uint32_t x = centreX - frontSearchReach; int32_t(x) <= int32_t(endX); ++x) { // ebp, 004FA251, 004FA2E7
            if (!computer.world->v_testCoordsInBounds_509090(x, y)) continue; // 004FA268
            const uint32_t across = centreX - x;                              // [esp + 0x44]
            const int32_t score = int32_t(y * centreY * (centreY - y) + across * across); // 004FA272..004FA28B (DEFECT above)
            if (score >= lowest) continue;                                    // 004FA28F (jge)
            if (computer.world->v_sub_509200(int(x), int(y)) != 0) continue;  // 004FA298
            if (model::tileOwner(*mapElementAt(computer.world, x, y)) != computer.cplayer->f0_tagId) // 004FA2A2..004FA2C9
                continue;
            lowest = score;
            lowestX = x;
            lowestY = y;
        }
    }

    const uint32_t flagsNow = computer.flags;       // 004FA30F
    const uint32_t slot = threatTaskSlot(flagsNow); // ebx
    computer.flags = oneEventTaskMore(flagsNow);    // 004FA341
    const int32_t balance = threatBalance(computer, enemies, allies); // edx
    dk2::MyRespondToAttack &task = computer.respondToAttack[slot];
    if (lowestX != 0 && lowestY != 0) { // 004FA36A, 004FA372 (DEFECT above)
        task._threatLevel = balance < 0 ? int16_t(0) : int16_t(balance); // 004FA378 (jl), 004FA37A, 004FA38B
        task.x = uint16_t(lowestX);                                      // 004FA37F, 004FA392
        task.y = uint16_t(lowestY);                                      // 004FA384, 004FA397
    } else {
        const bool answered =
            int32_t(allies) >= 0 && (computer.buildFlags & respondWithoutTile) && balance > 0; // 004FA3A2, 004FA3AE, 004FA3B2
        task._threatLevel = answered ? int16_t(0u - allies) : int16_t(0); // 004FA3B4 (neg), 004FA3B6, 004FA3BD
        task.x = uint16_t(centreX);                                       // 004FA3C7
        task.y = uint16_t(centreY);                                       // 004FA3CC
    }
    task.f2 = 0;                                          // 004FA3D6
    computer.eventTasks[slot] = eventTaskRespondToAttack; // 004FA3DD
    computer.flags |= threatRead;                         // 004FA3E1..004FA3E8
    return 1;
}

// ---------------------------------------------------------------------------------------------------------------------
// The attack response 004FE0B0, called by the tick for every
// "respond to attack" event task while the budget lasts. Flame replaces it with C++ of its own; that version was compared
// with the machine code here: its recall never found a creature (see recallToHeart).

namespace {
    // 004FE166: the recall takes a creature nearer than this (dx^2 + dy^2 in 20.12 fixed point): 5 tiles.
    constexpr int32_t recallLimit = 0x19000;
    // 004FE179, 004FE3CA: definition flag +0x686 bit 14, a creature the response never moves.
    constexpr uint32_t responseExcluded = 0x4000;
    // 004FE469, 004FE471: the state kinds (g_stateEntries +0x16) of a creature that is not called to a threat.
    constexpr uint8_t responseKindSeven = 7, responseKindThree = 3;
    // 004FE4D4: the state group (00478050) likewise.
    constexpr int responseStayGroup = 0x16;

    dk2::MyRespondToAttack &currentResponse(MyComputerPlayer &computer) {
        return computer.respondToAttack[(computer.flags >> currentEventTaskShift) & eventTaskNibble];
    }
    // 004FE2FB..004FE333, 004FE337..004FE36C, 004FE92D..004FE960, 004FE964..004FE999: the next event task becomes the
    // current one (modulo 3) and the count falls by one.
    void finishResponse(MyComputerPlayer &computer) {
        const uint32_t flags = computer.flags;
        const uint32_t next = (((flags >> currentEventTaskShift) & eventTaskNibble) + 1) % eventTaskSlots;
        computer.flags = oneEventTaskFewer((flags & ~(eventTaskNibble << currentEventTaskShift)) | next << currentEventTaskShift);
    }

    // 004FE0E8..004FE1CC: the first creature of the keeper's list within 5 tiles of the event that may be recalled.
    CCreature *creatureToRecall(MyComputerPlayer &computer) {
        for (CCreature *creature = model::firstCreature(*computer.cplayer); creature; creature = model::nextOwned(*creature)) {
            const dk2::MyRespondToAttack &task = currentResponse(computer); // read for every creature
            const dk2::Vec3i &at = model::position(*creature);
            const int dx = absolute(int32_t(uint32_t(at.x) - tileCentre(task.x)));
            const int dy = absolute(int32_t(uint32_t(at.y) - tileCentre(task.y)));
            if (int32_t(fixedSquare(dy) + fixedSquare(dx)) >= recallLimit) continue;                       // 004FE16B (jge)
            if (load32(reinterpret_cast<const uint8_t *>(model::definition(*creature)) + 0x686) & responseExcluded) continue;
            if (creature->fun_4888C0_checkState()) continue;                                               // 004FE185
            if (model::droppedCounter(*creature) <= model::droppedCounterLimit &&                          // 004FE192 (ja)
                computer.world->getGameTick() > model::droppedCounterLimit) continue;                      // 004FE1A1 (ja)
            if (computer.cplayer->hasThingInHand(int16_t(model::tag(*creature)))) continue;                // 004FE1B2
            if (model::stateId(*creature) == model::stateDropped) continue;                                // 004FE1B4
            return creature;
        }
        return nullptr;
    }

    // [defence] blocking_response_to_threat_fix, Flame's correction: a creature the keeper may not lift is
    // passed over for as many choices as the keeper has other creatures. Natively it is chosen again at every call, and
    // the response never gets past it.
    unsigned *blockedSkips(const aao::recon::Use &use, MyComputerPlayer &computer, uint16_t tag, bool add) {
        aao::recon::Memory::BlockedResponders &blocked = use.memory->blockedResponders(computer);
        for (auto &entry : blocked.entries)
            if (entry.tag == tag && entry.skips) return &entry.skips;
        if (!add) return nullptr;
        auto *chosen = &blocked.entries[0];
        for (auto &entry : blocked.entries)
            if (entry.skips < chosen->skips) chosen = &entry;
        chosen->tag = tag;
        return &chosen->skips;
    }

    // 004FE39E..004FE51C: the first creature of the keeper's list that answers the threat: no worker, above half its
    // health, in none of the excluded states, and willing to fight (0045A6D0 with 0).
    CCreature *creatureToSend(MyComputerPlayer &computer, const aao::recon::Use &use) {
        const unsigned owned = unsigned(computer.cplayer->totalNumberOfOwnedThings[0]);
        for (CCreature *creature = model::firstCreature(*computer.cplayer); creature; creature = model::nextOwned(*creature)) {
            const uint32_t definitionFlags = load32(reinterpret_cast<const uint8_t *>(model::definition(*creature)) + 0x686);
            if (definitionFlags & (model::definitionWorker | responseExcluded)) continue; // 004FE3C2, 004FE3CA
            if (creature->fun_4888C0_checkState()) continue;                              // 004FE3DA
            if (!creature->fun_45A6D0(0)) continue;                                       // 004FE3EA
            const int32_t health = model::health(*creature);                              // 004FE3F2: read once
            const uint32_t full = uint32_t(model::fullHealth(*creature));
            if (health <= int32_t(full >> 2)) continue;                                   // 004FE453 (jle)
            const uint8_t kind = model::stateKind(model::stateId(*creature));             // 004FE459
            if (kind == responseKindSeven || kind == responseKindThree) continue;
            if (health <= int32_t(full >> 1)) continue;                                   // 004FE4C7 (jle)
            if (model::state(*creature).fun_478050() == responseStayGroup) continue;      // 004FE4D4
            if (computer.cplayer->hasThingInHand(int16_t(model::tag(*creature)))) continue; // 004FE4E6
            if (model::stateId(*creature) == model::stateDropped) continue;               // 004FE4EA
            if (creature->fun_48F350()) continue;                                         // 004FE4FA
            if (model::definitionFlags(*model::definition(*creature)) & model::definitionWorker) continue;    // 004FE504: read again
            if (use.responseSkipsBlocked && use.memory)
                if (unsigned *const skips = blockedSkips(use, computer, model::tag(*creature), false)) {
                    --*skips;
                    if (*skips >= owned) *skips = owned ? owned - 1 : 0;
                    continue;
                }
            return creature;
        }
        return nullptr;
    }

    // 004FE628..004FE67B and its two copies: a tile of the keeper a creature can stand on.
    bool responseTile(MyComputerPlayer &computer, uint32_t x, uint32_t y) {
        if (!computer.world->v_testCoordsInBounds_509090(x, y)) return false;
        auto *const tile = const_cast<dk2::MyMapElement *>(mapElementAt(computer.world, x, y));
        const auto *const holder = reinterpret_cast<const uint8_t *>(
            uintptr_t(load32(reinterpret_cast<const uint8_t *>(computer.world) + 0x9F2)));
        const auto *const bytes = reinterpret_cast<const uint8_t *>(uintptr_t(load32(holder + 0x10)));
        if (bytes[load32(holder + 0x8) * y + x] & 8) return false;  // 004FE65A
        if (tile->sub_454110()) return false;                       // 004FE667
        return model::tileOwner(*tile) == computer.cplayer->f0_tagId; // 004FE677
    }

    // 004FE5B0..004FE7FE: the keeper's free tile nearest the event along a spiral: the event's tile, the tile right of it,
    // then legs of 1, 1, 2, 2, ... tiles, down, left, up and right. Gives up once a leg is as long as twice the larger
    // side of the map.
    //
    // DEFECT kept: a tile in column 0 is found and then taken for "none" (004FE7FB).
    bool nearestOwnTile(MyComputerPlayer &computer, uint32_t &foundX, uint32_t &foundY) {
        const dk2::MyRespondToAttack &task = currentResponse(computer);
        uint32_t x = task.x, y = task.y;
        dk2::CWorld *const world = computer.world;
        const uint32_t height = uint32_t(world->v_getCMapHeight_508FB0()); // 004FE5E1
        const uint32_t limit = 2 * (uint32_t(world->v_getCMapWidth_508FA0()) > height // 004FE5FE (jbe)
            ? uint32_t(computer.world->v_getCMapWidth_508FA0()) : uint32_t(computer.world->v_getCMapHeight_508FB0()));
        foundX = foundY = 0;
        if (responseTile(computer, x, y)) {
            foundX = x;
            foundY = y;
            return foundX != 0;
        }
        ++x;
        uint32_t step = 1;
        for (int32_t leg = 1;;) {
            for (int32_t i = 0; i < leg; ++i, y += step) // 004FE6B7..004FE732
                if (responseTile(computer, x, y)) {
                    foundX = x;
                    foundY = y;
                    return foundX != 0;
                }
            ++leg;                  // 004FE73E
            const uint32_t across = 0u - step; // 004FE73F
            for (int32_t i = 0; i < leg; ++i, x += across) // 004FE74F..004FE7C0
                if (responseTile(computer, x, y)) {
                    foundX = x;
                    foundY = y;
                    return foundX != 0;
                }
            step = across;                           // 004FE7D5
            if (leg >= int32_t(limit)) return false; // 004FE7E2 (jl)
        }
    }

    // 004FE1F9..004FE280 and 004FE860..004FE8AD: prepare the pick-up, take the creature and, when the hand holds it, drop
    // it 0x100 beside the point. `point` is asked only then.
    template <typename Point> bool moveResponder(MyComputerPlayer &computer, CCreature &creature, Point point) {
        computer.cplayer->fun_4BFBD0(&creature);
        computer.cplayer->takeThingInHand(model::tag(creature));
        if (!computer.cplayer->hasThingInHand(int16_t(model::tag(creature)))) return false;
        dk2::Vec3i at = point();
        at.x = int32_t(uint32_t(at.x) + dropOffset);
        at.y = int32_t(uint32_t(at.y) + dropOffset);
        uint16_t angle = 0;
        computer.cplayer->dropThingFromHand(&at, &angle);
        return true;
    }

    void reportResponse(MyComputerPlayer &computer, const aao::recon::Use &use, const char *reason, const CCreature &creature,
                        bool moved) {
        const dk2::MyRespondToAttack &task = currentResponse(computer);
        report(computer, use, "MILITARY_POLICY", reason, true, 0, "creature=%u x=%u y=%u threat=%d moved=%u",
            unsigned(model::tag(creature)), unsigned(task.x), unsigned(task.y), int(task._threatLevel), unsigned(moved));
    }
}

// 004FE0B0. The current event task (flags bits 14 to 17) carries a threat (+0x5A + 8 x slot) and a tile (+4, +6). Answers
// 0 always: the tick's loop ends and the rest of the budget is gone.
//   - Threat 0 or more: fighters are called to the tile, one per unit of the budget (creatureToSend). The keeper asks
//     the pick-up permission (0048E6A0); then, when the event's tile does NOT belong to the keeper, it is moved to the
//     keeper's nearest free tile and the creature lifted and dropped there. On the keeper's own tile nothing is moved.
//     The creature's threat at its level is taken off the event's, moved or not. At 0 or below the event is over.
//   - Below 0: the recall (the threat readers write it when the event is far from the keeper's land, the enemy stronger
//     and the profile's "remove if it cannot reinforce", +0x4B2 bit 30, is set): creatures within 5 tiles of the event
//     are dropped at the Dungeon Heart, one per unit, each adding its threat, until the event reaches 0.
//   - Without a creature of the keeper at all, or without one that qualifies, the event is over.
//
// DEFECT kept under the native policy: the test of the tile's owner is the wrong way round, as Flame's author found (DK2
// 1.5.1 does not have it): the threat readers write tiles of the keeper, so no fighter is ever moved. [defence]
// response_to_threat_fix turns it round, as Flame does.
char aao::recon::attackResponse(MyComputerPlayer &computer, char actionsLeft, const Use &use) {
    if (currentResponse(computer)._threatLevel < 0) { // 004FE0C3 (jge)
        for (char left = actionsLeft; left;) {
            if (computer.cplayer->totalNumberOfOwnedThings[0] == 0) { // 004FE0E0
                finishResponse(computer);
                return 0;
            }
            CCreature *const creature = creatureToRecall(computer);
            --left; // 004FE1D5
            if (!creature) {
                finishResponse(computer);
                return 0;
            }
            if (creature->_belongsTo(int16_t(computer.cplayer->f0_tagId))) { // 004FE1EC
                const bool moved = moveResponder(computer, *creature, [&] {
                    dk2::Pos2us *const first = computer.cplayer->getDungeonHeartPosition();  // 004FE22E
                    dk2::Pos2us *const second = computer.cplayer->getDungeonHeartPosition(); // 004FE238
                    return dk2::Vec3i{int(tileCentre(second->x)), int(tileCentre(first->y)), 0};
                });
                const int32_t threat = model::threatAtLevel(*model::definition(*creature), model::level(*creature));
                currentResponse(computer)._threatLevel += int16_t(threat); // 004FE2DE
                reportResponse(computer, use, "THREAT_RECALLED", *creature, moved);
            }
            dk2::MyRespondToAttack &task = currentResponse(computer);
            if (task._threatLevel >= 0) { // 004FE2F9 (jl)
                task._threatLevel = 0;
                finishResponse(computer);
                return 0;
            }
        }
        return 0;
    }
    for (char left = actionsLeft; left;) {
        if (computer.cplayer->totalNumberOfOwnedThings[0] == 0) { // 004FE396
            finishResponse(computer);
            return 0;
        }
        CCreature *const creature = creatureToSend(computer, use);
        --left; // 004FE528
        if (!creature) {
            finishResponse(computer);
            return 0;
        }
        if (creature->_belongsTo(int16_t(computer.cplayer->f0_tagId))) { // 004FE53F
            const dk2::MyRespondToAttack &event = currentResponse(computer);
            dk2::Vec3i point{int(tileCentre(event.x)), int(tileCentre(event.y)), 0};
            const bool own = model::tileOwner(*computer.world->v_getMapElem_2(&point)) == computer.cplayer->f0_tagId;
            bool move = false, moved = false;
            if (own == use.responseOnOwnLand) { // 004FE5AA (je): natively only for a tile that is not the keeper's
                uint32_t x, y;
                move = nearestOwnTile(computer, x, y);
                if (move) {
                    currentResponse(computer).x = uint16_t(x); // 004FE80A
                    currentResponse(computer).y = uint16_t(y); // 004FE81D
                    const dk2::MyRespondToAttack &found = currentResponse(computer);
                    point = {int(tileCentre(found.x)), int(tileCentre(found.y)), 0};
                }
            }
            if (move) moved = moveResponder(computer, *creature, [&] { return point; });
            const int32_t threat = model::threatAtLevel(*model::definition(*creature), model::level(*creature));
            currentResponse(computer)._threatLevel -= int16_t(threat); // 004FE90B
            reportResponse(computer, use, "THREAT_ANSWERED", *creature, moved);
        } else if (use.responseSkipsBlocked && use.memory) {
            const unsigned owned = unsigned(computer.cplayer->totalNumberOfOwnedThings[0]);
            *blockedSkips(use, computer, model::tag(*creature), true) = owned ? owned - 1 : 0;
        }
        dk2::MyRespondToAttack &task = currentResponse(computer);
        if (task._threatLevel <= 0) { // 004FE926 (jg)
            task._threatLevel = 0;
            finishResponse(computer);
            return 0;
        }
    }
    return 0;
}

// ---------------------------------------------------------------------------------------------------------------------
// Defence: the battle step 00503060, called by the tick (00500C20) while the keeper's
// fight flag is set. State contract: docs/NATIVE_AI_ENGINE_CONTRACTS.md, "The battle step 00503060".

namespace {
    // Keeper flag 8 (Flame's MCPF_FightGoingOn, the bit the threat readers set as well): 0050306B clears it, 005030A6
    // sets it again for every creature of the keeper found in a fight state.
    constexpr uint32_t battleFightFlag = 8;
    // 005030EF, 005030F4: the strength 004FAC40 of the target's owner is asked within 12 tiles of the fighter (20.12
    // fixed point), its traps not counted.
    // DEFECT kept: 004FAC40 squares the radius in 32 bits and shifts the product right by 12 as a signed number
    // (004FAC57, 004FAC62): 0xC000 squared is 0x90000000, the reach becomes 0xFFF90000 and is compared unsigned
    // (004FACCD), so every creature of that player on the map counts. No other caller passes a radius that wraps.
    constexpr int32_t battleStrengthRadius = 0xC000, battleStrengthTraps = 0;
    // 00503133..00503139 ("test ch, 1"): bit 8 of the flags (+0x17B) of the terrain under the fighter (world slot
    // 0x68); on such terrain no Call to Arms is cast.
    constexpr uint32_t battleTerrainExcluded = 0x100;
    // 00503179: the Call to Arms is cast only on a game tick that is a multiple of 40 (an unsigned division).
    constexpr uint32_t battleCastPeriod = 0x28;
    // 005031CA: the route query starts two tiles beyond the centre of the Heart's tile in x ((x << 12) + 0x2800).
    constexpr uint32_t battleRouteOffsetX = 0x2800;
    // 005031C2..005031EB: the four options of the navigation query 00452970.
    constexpr int battleRouteOptionA = 1, battleRouteOptionB = 0, battleRouteOptionC = 0, battleRouteOptionD = 0;
    // The line arguments of the six draws (0050321C, 0050328E, 00503315, 0050343E, 005034CD, 005035B7).
    constexpr int battleSpellDrawLine = 0x1C98, battleKindDrawLine = 0x1C9F, battleHealDrawLine = 0x1CB2,
                  battleHealTargetDrawLine = 0x1CCB, battleAttackDrawLine = 0x1CE8, battleAttackTargetDrawLine = 0x1D05;
    // 0050322C, 0050329F: the bound of the first two draws. 0050323C: a draw below +0x4B6 bits 0 to 2 tries no spell.
    // 005032BA..005032BD: a draw below +0x4B2 bits 26 to 28 tries a healing spell, any other an attacking one.
    constexpr uint32_t battleChoiceBound = 4, battleNoSpellMask = 7, battleHealMask = 7;
    constexpr unsigned battleHealShift = 26;
    // 00503341..0050334F, 005034F8..00503506: a spell's draw must reach 4 minus +0x4B6 bits 23 to 25 (compared
    // unsigned: for bits above 4 the bound wraps and no draw reaches it).
    constexpr uint32_t battleAcceptBase = 4, battleAcceptMask = 7;
    constexpr unsigned battleAcceptShift = 23;
    // 005032E7, 0050349F: the state (004BAFA0) of a keeper spell that can be cast.
    constexpr int battleSpellAvailable = 3;
    // The flags (+0x54) of a keeper spell's data (world slot 0x110): 0050330A a healing spell, 005034C2 an attacking
    // one, 0050330E and 005034C6 a spell the step never casts.
    constexpr uint32_t battleSpellHeals = 8, battleSpellAttacks = 4, battleSpellNever = 0x10;
    // 00503325..0050332E, 005034DD..005034E6 ("mul by 0xD1CC931B; shr edx, 0xb"): the spell's mana cost (+0x58,
    // unsigned) divided by 2499; the draw's bound is that plus 1 for a healing spell and plus 2 for an attacking one.
    constexpr uint32_t battleCostStep = 2499, battleHealBoundExtra = 1, battleAttackBoundExtra = 2;
    // 005033C4, 005035A9: a creature is in reach below this squared 20.12 distance from the fighter (5 tiles; signed).
    constexpr int32_t battleSpellReach = 0x19000;
    // 0050344F, 005035C8: the bound of a target's draw; 0050345D, 005035D6: a draw above 75 ends the walk (ja).
    constexpr uint32_t battleTargetBound = 100, battleTargetGoesOn = 0x4B;

    // The 20.12 squared distance of two things (00503380..005033C2, 00503565..005035A7), compared signed.
    int32_t battleDistance(const dk2::CThing &thing, const dk2::CThing &fighter) {
        const dk2::Vec3i &at = model::position(thing), &from = model::position(fighter);
        const int dx = absolute(int(uint32_t(at.x) - uint32_t(from.x)));
        const int dy = absolute(int(uint32_t(at.y) - uint32_t(from.y)));
        return int32_t(fixedSquare(dx) + fixedSquare(dy));
    }

    // 005030EF..00503214. The Call to Arms at a fighter whose target belongs to `enemy`. In order: the enemy's strength
    // around the fighter above the profile word +0x4DC (signed); the terrain under the fighter; then the fighter's
    // position becomes the Call to Arms position +0x4E; the keeper's mana above the cost of spell 3 (004BE560; signed);
    // the game tick; the spell's state; a route (00452970) from beside the keeper's Heart to the position; the cast.
    //
    // DEFECT kept: the Call to Arms position +0x4E is overwritten (00503142..00503156) before the mana, tick, spell and
    // route tests, so it changes whenever the first two tests pass, cast or not.
    // DEFECT kept: the tag argument of the route query is the keeper's tag in the low word of the register that held
    // the start's y (005031C7..005031E3: "shl ecx, 0xc; add ecx, 0x800; ... mov cx, [player + 4]"), so its high word
    // is the high word of (Heart y << 12) + 0x800.
    bool battleCallToArms(MyComputerPlayer &computer, dk2::CCreature &fighter, CPlayer *enemy, const aao::recon::Use &use) {
        const dk2::Vec3i &position = model::position(fighter); // edi = fighter + 0x1A
        const int32_t strength = aao::recon::measureLocalStrength(enemy, position.x, position.y, position.z,
            battleStrengthRadius, battleStrengthTraps, use);                    // 00503114: the position by value
        if (strength <= int32_t(uint32_t(computer.bACallToArmsValue))) return false; // 00503124 (jle)
        // [defence.hero_combat]: never under the native policy.
        if (use.heroCombat && use.memory && enemy->f0_tagId == dk2::g_goodPlayerId &&
            !heroFightJustified(computer, use, position.x >> 12, position.y >> 12)) {
            report(computer, use, "MILITARY_POLICY", "HERO_FIGHT_NOT_JUSTIFIED", true,
                uint32_t(position.y >> 12) << 16 | uint32_t(position.x >> 12),
                "policy=hero_combat source=call_to_arms x=%d y=%d heroes=%d creature=%u", position.x >> 12, position.y >> 12,
                strength, unsigned(model::tag(fighter)));
            return false;
        }
        const auto *const terrain = reinterpret_cast<const dk2::MyTerrainDataObj *>(
            computer.world->v_sub_509480(int(reinterpret_cast<intptr_t>(&position)))); // 00503130: the position's address
        if (uint32_t(terrain->_flags) & battleTerrainExcluded) return false;   // 00503139
        computer.callToArmsPos = position;                                     // 00503142..00503156 (DEFECT above)
        CPlayer *const keeper = computer.cplayer;                              // 00503159
        const int32_t mana = keeper->mana;                                     // 0050315C: read before the call
        if (mana <= keeper->GetNumberOfCreaturesOfType_SpellShot(attackCallToArmsSpell)) return false; // 00503169 (jle)
        if (uint32_t(computer.world->getGameTick()) % battleCastPeriod != 0) return false;             // 00503182
        if (computer.cplayer->fun_4BAFA0(attackCallToArmsSpell) != battleSpellAvailable) return false; // 00503195
        dk2::Pos2us *const first = computer.cplayer->getDungeonHeartPosition();  // 005031A5
        dk2::Pos2us *const second = computer.cplayer->getDungeonHeartPosition(); // 005031AF
        const uint32_t startY = tileCentre(first->y);                            // 005031B8, 005031C7, 005031D0
        int start[3] = {int((uint32_t(second->x) << 12) + battleRouteOffsetX), int(startY), 0}; // [ebp - 0x2c]
        const uint32_t tagArgument = (startY & 0xFFFF0000u) | computer.cplayer->f0_tagId; // 005031E3 (DEFECT above)
        if (!exeNavigationRoute(&computer.world->cmap, start, reinterpret_cast<int *>(&computer.callToArmsPos),
                tagArgument, battleRouteOptionA, battleRouteOptionB, battleRouteOptionC, battleRouteOptionD)) // 005031FC
            return false;
        return computer.cplayer->fun_4BBD30(attackCallToArmsSpell, &computer.callToArmsPos, nullptr) != 0; // 0050320D
    }

    // 005032DE..00503310 and 00503496..005034C8: the data of keeper spell `number` when the keeper can cast it now
    // (state 3, 004BAFA0; no time left to wait, 004BE390) and its flags hold `kind` and not 0x10; else null.
    const dk2::MyKeeperSpellDataObj *battleSpellData(MyComputerPlayer &computer, uint32_t number, uint32_t kind) {
        if (computer.cplayer->fun_4BAFA0(uint8_t(number)) != battleSpellAvailable) return nullptr;
        if (computer.cplayer->sub_4BE390(int(number)) != 0) return nullptr;
        const auto *const data =
            reinterpret_cast<const dk2::MyKeeperSpellDataObj *>(computer.world->v_fun_50DD60(uint8_t(number)));
        const uint32_t flags = uint32_t(data->f54); // no null test: the spell is one of the keeper's
        if (!(flags & kind) || (flags & battleSpellNever)) return nullptr;
        return data;
    }

    // 00503341..00503353, 005034F8..0050350A: does a spell's draw reach the profile's bound (jae).
    bool battleSpellAccepted(const MyComputerPlayer &computer, uint32_t draw) {
        return draw >= battleAcceptBase - ((computer.flags2 >> battleAcceptShift) & battleAcceptMask);
    }

    // 0050328B..00503687. One keeper spell, tried for the fighter whose draw asked for it. A draw of 4 below +0x4B2
    // bits 26 to 28 chooses a healing spell, any other an attacking one; the keeper's spells are asked in the order of
    // their numbers, from 1 to the world's spell count (slot 0x114, read once).
    //   - Healing: every usable spell with data flag 8 becomes the spell and draws (bound: cost / 2499 + 1); a draw that
    //     reaches the bound of battleSpellAccepted ends the search. The target is a creature of the keeper within 5
    //     tiles of the fighter whose health is below half its full health and which lacks the state flag 0x200000: each
    //     such creature becomes the target and draws 100; a draw above 75 ends the walk.
    //   - Attacking: a usable spell with data flag 4 draws (bound: cost / 2499 + 2) and becomes the spell only when its
    //     draw is accepted. The target is a creature of the owner of the fighter's target (the tag +0x502 read again)
    //     within 5 tiles of the fighter, chosen by the same walk.
    //   - With a target and a spell: a spell cast on a thing (world slot 0x250 not 0) is tested by 004BBA40 and cast by
    //     004BBF90; any other is cast at the target's position, tested by 004BB8A0 and cast by 004BBD30. A cast costs
    //     one action (for 004BBF90 whatever it answers).
    //
    // DEFECT kept: a healing spell is taken before its draw (00503332), so the last usable healing spell is cast even
    // when no draw accepted one; an attacking spell is taken only by an accepted draw (00503516).
    // [training] combat_pit_heal = false (`pitHeal` false): a fighter of the Combat Pit (flag 0x8000) is no target of
    // the healing spell; it is passed over before it could become the target or draw. Every other creature near a fight
    // is healed as natively, and so are prisoners (their Heal is the prisoner policy's own).
    // battleHealsPit ([training] combat_pit_heal): set by the dispatcher stepBattle for its call (declared above it).
    int battleSpell(MyComputerPlayer &computer, dk2::CCreature &fighter, int actionsLeft) {
        const char *const file = reinterpret_cast<const char *>(imageBytes(sourceFileName));
        uint16_t target = 0; // [ebp - 0xc]: the dword is cleared, its low word written
        uint8_t spell = 0;   // [ebp - 8]: one byte; the dword's other bytes are not written (the callees read the byte)
        const uint32_t kind = dk2::randomInt(battleChoiceBound, &computer.world->gameSeed, file, battleKindDrawLine); // 005032AC
        const bool heal = kind < ((computer.buildFlags >> battleHealShift) & battleHealMask); // 005032C7 (jae)
        const int32_t count = computer.world->v_getAvailableSpellCount();                     // 005032CD, 00503480
        if (heal) {
            for (uint32_t number = 1; int32_t(number) <= count; ++number) { // ebx; 005032DC (jl), 00503358 (jle)
                const dk2::MyKeeperSpellDataObj *const data = battleSpellData(computer, number, battleSpellHeals);
                if (!data) continue;
                spell = uint8_t(number); // 00503332 (DEFECT above)
                const uint32_t draw = dk2::randomInt(uint32_t(data->f58) / battleCostStep + battleHealBoundExtra,
                    &computer.world->gameSeed, file, battleHealDrawLine); // 00503336
                if (battleSpellAccepted(computer, draw)) break;           // 00503353
            }
            if (spell != 0) { // 0050335D
                for (dk2::CCreature *creature = model::firstCreature(*computer.cplayer); creature;
                     creature = model::nextOwned(*creature)) { // 00503365..00503375, 00503466..00503475
                    if (battleDistance(*creature, fighter) >= battleSpellReach) continue; // 005033C9 (jge)
                    const int32_t health = model::health(*creature);                      // 005033D5
                    const uint32_t full = uint32_t(model::fullHealth(*creature));         // 005033CF..00503423
                    if (health >= int32_t(full >> 1)) continue;                           // 00503425 (shr), 00503429 (jge)
                    if (model::stateFlags(*creature) & model::flagNeverPicked) continue;  // 0050342B
                    if (!battleHealsPit && (model::stateFlags(*creature) & model::flag8000)) continue; // no Heal in the Combat Pit
                    target = model::tag(*creature);                                       // 0050343A, 00503451
                    if (dk2::randomInt(battleTargetBound, &computer.world->gameSeed, file, battleHealTargetDrawLine) >
                        battleTargetGoesOn) // 00503455, 00503460 (ja)
                        break;
                }
            }
        } else {
            for (uint32_t number = 1; int32_t(number) <= count; ++number) { // ebx; 00503490 (jl), 00503512 (jle)
                const dk2::MyKeeperSpellDataObj *const data = battleSpellData(computer, number, battleSpellAttacks);
                if (!data) continue;
                const uint32_t draw = dk2::randomInt(uint32_t(data->f58) / battleCostStep + battleAttackBoundExtra,
                    &computer.world->gameSeed, file, battleAttackDrawLine); // 005034ED
                if (!battleSpellAccepted(computer, draw)) continue;        // 0050350A
                spell = uint8_t(number);                                   // 00503516
                break;
            }
            if (spell != 0) { // 0050351C
                const uint16_t attacked = fighter.fight.attacking; // 00503526: the fighter's target, read again
                if (dk2::sceneObjectsPresent[attacked] != 0) {     // 0050352D: a 16-bit index
                    CPlayer *const enemy = model::thing(attacked)->f26_pPlayer_owner; // 00503542
                    if (enemy) {                                                      // 00503545
                        for (dk2::CCreature *creature = model::firstCreature(*enemy); creature;
                             creature = model::nextOwned(*creature)) { // 0050354F..0050355A, 005035DB..005035EA
                            if (battleDistance(*creature, fighter) >= battleSpellReach) continue; // 005035AE (jge)
                            target = model::tag(*creature);                                       // 005035B3, 005035CA
                            if (dk2::randomInt(battleTargetBound, &computer.world->gameSeed, file,
                                    battleAttackTargetDrawLine) > battleTargetGoesOn) // 005035CE, 005035D9 (ja)
                                break;
                        }
                    }
                }
            }
        }

        if (target == 0 || spell == 0) return actionsLeft;       // 005035F3, 005035FF
        if (computer.world->v_fun_5177B0(spell) != 0) {          // 0050360C: cast on a thing
            if (!computer.cplayer->sub_4BBA40(spell, target, 0)) return actionsLeft; // 0050361D
            computer.cplayer->sub_4BBF90(spell, target, 0);      // 0050362D: the answer is not used
            return int(uint32_t(actionsLeft) - 1);               // 0050367B
        }
        dk2::Vec3i at = model::position(*model::thing(target));  // 00503634..0050365C: no null test; [ebp - 0x2c]
        if (!computer.cplayer->sub_4BB8A0(spell, int(reinterpret_cast<intptr_t>(&at)), 0)) return actionsLeft; // 0050365F
        if (!computer.cplayer->fun_4BBD30(spell, &at, nullptr)) return actionsLeft;                             // 00503672
        return int(uint32_t(actionsLeft) - 1);                   // 0050367B
    }
}

// 00503060. The battle step, called by the tick with its budget (a dword) while the keeper's fight flag (flag 8) is set;
// returns the budget, or one less after a cast. The flag is cleared, then every creature of the keeper is looked at in
// list order; one in a fight state (state group 0x16, 00478050; sparring in the Combat Pit included) sets the flag again
// and then:
//   - when its target (the tag +0x502; the byte table 006ED540 says whether the tag names a thing) has an owner
//     (+0x2A), the keeper's Call to Arms does not stand (flag 0x80, as read when the flag 8 was set) and the wait
//     +0x4F3 is 0, the Call to Arms is tried at the fighter (battleCallToArms). A cast sets the removal counter +0x4EF
//     from +0x4E9 (zero-extended) and the flag 0x80, costs one action and ends the step;
//   - else, and after a Call to Arms that was not cast, a draw of 4 at or above +0x4B6 bits 0 to 2 tries one keeper
//     spell for this fighter (battleSpell) and ends the step, cast or not; a lower draw goes on to the next creature.
// The keeper's player (+0xE) and the world (+0xA) are read again at every use.
int aao::recon::battleStep(MyComputerPlayer &computer, int actionsLeft, const Use &use) {
    computer.flags &= ~battleFightFlag; // 0050306B..00503073
    for (dk2::CCreature *fighter = model::firstCreature(*computer.cplayer); fighter;
         fighter = model::nextOwned(*fighter)) { // 0050306D..00503087, 00503243..00503255
        if (uint32_t(model::state(*fighter).fun_478050()) != model::fightStateGroup) continue; // 00503098..005030A0
        const uint32_t flags = computer.flags | battleFightFlag; // 005030A6..005030AD
        computer.flags = flags;
        const uint16_t attacked = fighter->fight.attacking; // 005030AF: a 16-bit index of both tables
        if (dk2::sceneObjectsPresent[attacked] != 0 && !(flags & attackCallToArmsInUse) &&
            computer.cannotAttackCounter == 0) { // 005030BE, 005030CD, 005030DC
            CPlayer *const enemy = model::thing(attacked)->f26_pPlayer_owner; // 005030C6, 005030E4
            if (enemy && battleCallToArms(computer, *fighter, enemy, use)) {  // 005030E7
                computer.callToArmsCounter = int(uint32_t(computer.removeCallToArmsAfter)); // 0050326C, 00503273
                computer.flags |= attackCallToArmsInUse;                                    // 00503279..0050327D
                return int(uint32_t(actionsLeft) - 1);                                      // 0050327F
            }
        }
        const uint32_t draw = dk2::randomInt(battleChoiceBound, &computer.world->gameSeed,
            reinterpret_cast<const char *>(imageBytes(sourceFileName)), battleSpellDrawLine); // 0050322E
        if (draw >= (computer.flags2 & battleNoSpellMask)) return battleSpell(computer, *fighter, actionsLeft); // 00503241 (jae)
    }
    return actionsLeft; // 0050325B, 0050367E
}

// ---------------------------------------------------------------------------------------------------------------------
// Controlled expansion and dungeon development: staged Portals, Heart-centred placement, local Treasuries and creature
// expulsion. None of it has a native counterpart; each branch is off under the native policy and acts through native
// mechanisms (the room selection's next-room slot, the site search 005012A0, the tile build 004FD2B0, the hand and a
// Portal as in 004FA8D0). The decisions are the functions without engine access below; the rest reads the keeper and
// the map.

unsigned aao::recon::portalStageRoom(const Use::PortalStage &stage, uint32_t owned, uint32_t available) {
    const auto in = [](uint32_t rooms, uint8_t room) { return room < 32 && ((rooms >> room) & 1) != 0; };
    for (unsigned i = 0; i < stage.allCount && i < 15; ++i)
        if (in(available, stage.all[i]) && !in(owned, stage.all[i])) return stage.all[i];
    const struct { const uint8_t *rooms; unsigned count; } groups[] = {{stage.any2, stage.any2Count},
        {stage.any3, stage.any3Count}};
    for (const auto &group : groups) {
        bool met = false;
        unsigned first = 0;
        for (unsigned i = 0; i < group.count && i < 15; ++i) {
            if (in(owned, group.rooms[i])) met = true;
            else if (!first && in(available, group.rooms[i])) first = group.rooms[i];
        }
        if (!met && first) return first;
    }
    return 0;
}

const aao::recon::Use::PortalStage *aao::recon::portalStageFor(const Use &use, unsigned portals) {
    if (!use.stagedPortals || portals == 0) return nullptr;
    return &use.portalStages[portals >= 3 ? 2 : portals - 1];
}

void aao::recon::plotSides(unsigned area, unsigned &side, unsigned &longSide) {
    side = 0;
    while ((side + 1) * (side + 1) <= area) ++side;
    longSide = side * side < area ? side + 1 : side;
}

int aao::recon::chooseHeartSite(const uint32_t *distances, unsigned count) {
    int best = -1;
    for (unsigned i = 0; i < count; ++i)
        if (best < 0 || distances[i] < distances[best]) best = int(i);
    return best;
}

int aao::recon::guardSiteValue(const Use &use, unsigned approaches, unsigned depth, unsigned width, bool crossing) {
    int value = int(use.guardSharedValue * (approaches > 1 ? approaches - 1 : 0)) - int(use.guardDepthCost * depth);
    if (width < guardWideOpen) value += int(use.guardNarrowValue * (guardWideOpen - width));
    return crossing ? value + int(use.guardCrossingValue) : value;
}

bool aao::recon::chooseTreasuryPlot(const uint8_t *usable, unsigned side, unsigned anchorX, unsigned anchorY,
                                    unsigned maxTiles, unsigned minTiles, TreasuryPlot &plot) {
    unsigned bestArea = 0, bestDistance = 0;
    const auto away = [](unsigned anchor, unsigned first, unsigned extent) -> unsigned {
        if (anchor < first) return first - anchor;
        return anchor >= first + extent ? anchor - (first + extent - 1) : 0;
    };
    for (unsigned y = 0; y < side; ++y) {
        for (unsigned x = 0; x < side; ++x) {
            unsigned widest = side - x; // the widest run of usable tiles from x that every row y .. y + height - 1 has
            for (unsigned height = 1; y + height <= side && height <= maxTiles; ++height) {
                unsigned width = 0;
                while (width < widest && usable[(y + height - 1) * side + x + width]) ++width;
                widest = width;
                if (widest == 0) break;
                unsigned taken = widest;
                while (taken * height > maxTiles) --taken;
                if (taken == 0) break;
                const unsigned area = taken * height;
                if (area < minTiles) continue;
                const unsigned dx = away(anchorX, x, taken), dy = away(anchorY, y, height);
                const unsigned distance = dx * dx + dy * dy;
                if (area > bestArea || (area == bestArea && distance < bestDistance)) {
                    bestArea = area;
                    bestDistance = distance;
                    plot.x = uint8_t(x);
                    plot.y = uint8_t(y);
                    plot.width = uint8_t(taken);
                    plot.height = uint8_t(height);
                }
            }
        }
    }
    return bestArea != 0;
}

unsigned aao::recon::chooseTreasuryShape(const uint8_t *usable, unsigned side, unsigned anchorX, unsigned anchorY,
                                         unsigned maxTiles, uint8_t *shape) {
    if (side == 0 || side > treasuryShapeSide) return 0;
    std::memset(shape, 0, size_t(side) * side);
    int start = -1;
    unsigned nearest = 0;
    for (unsigned y = 0; y < side; ++y)
        for (unsigned x = 0; x < side; ++x) {
            if (!usable[y * side + x]) continue;
            const unsigned dx = x > anchorX ? x - anchorX : anchorX - x, dy = y > anchorY ? y - anchorY : anchorY - y;
            const unsigned distance = dx * dx + dy * dy;
            if (start < 0 || distance < nearest) {
                start = int(y * side + x);
                nearest = distance;
            }
        }
    if (start < 0 || maxTiles == 0) return 0;
    uint16_t queue[treasuryShapeSide * treasuryShapeSide];
    unsigned head = 0, tail = 0;
    shape[start] = 1;
    queue[tail++] = uint16_t(start);
    static constexpr int moves[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
    while (head < tail && tail < maxTiles) {
        const unsigned tile = queue[head++];
        const int x = int(tile % side), y = int(tile / side);
        for (const auto &move : moves) {
            const int nx = x + move[0], ny = y + move[1];
            if (nx < 0 || ny < 0 || nx >= int(side) || ny >= int(side)) continue;
            const unsigned next = unsigned(ny) * side + unsigned(nx);
            if (shape[next] || !usable[next] || tail >= maxTiles) continue;
            shape[next] = 1;
            queue[tail++] = uint16_t(next);
        }
    }
    return tail;
}

bool aao::recon::expelRuleApplies(const Use &use, unsigned creatureType, uint32_t owned, uint32_t &rooms) {
    rooms = 0;
    if (creatureType == 0) return false;
    for (unsigned i = 0; i < use.expelAlwaysCount && i < sizeof(use.expelAlways); ++i)
        if (use.expelAlways[i] == creatureType) return true;
    for (unsigned i = 0; i < use.expelIfRoomsCount && i < sizeof(use.expelIfRooms) / sizeof(use.expelIfRooms[0]); ++i) {
        const Use::ExpelRule &rule = use.expelIfRooms[i];
        if (rule.creature != creatureType || rule.rooms == 0 || (owned & rule.rooms) != rule.rooms) continue;
        rooms = rule.rooms;
        return true;
    }
    return false;
}

unsigned aao::recon::populationLimit(const Use &use, unsigned creatureType, uint32_t owned, uint32_t &rooms) {
    unsigned limit = populationUnlimited;
    const bool listed = creatureType < sizeof(use.expelKeep);
    if (expelRuleApplies(use, creatureType, owned, rooms)) {
        if (rooms == 0) return 0; // the always list
        limit = listed ? use.expelKeep[creatureType] : 0;
    }
    if (listed && use.expelMaximum[creatureType] && use.expelMaximum[creatureType] < limit) {
        limit = use.expelMaximum[creatureType];
        rooms = 0;
    }
    return limit;
}

// [rooms.captured]: the disposal of captured rooms. The order of the tests: a tile the keeper owned before is kept
// (recaptured); then what the native sale would refuse anyway (a type that is not Buildable: Portal, Heart, hero gates,
// the hero bridge, the Hero Portal, the Crypt; the Portal and Heart types are named as well, so no room definition can
// make them sellable); then bridges (no bridge disposal: telling offence from defence and leaving no creature drowned
// or cut off cannot be guaranteed with the existing mechanisms); then a type the keeper cannot build under the map
// (availability 1 or 4, which the native sale refuses too: no free demolition), whoever owned it; then the switch of
// the previous owner. A type that is only not researched yet (2) is sold.
aao::recon::CapturedVerdict aao::recon::capturedRoomVerdict(const Use &use, CapturedFrom from, bool everOwn,
                                                            unsigned type, bool buildable, unsigned availability) {
    if (everOwn || (from != CapturedFrom::Neutral && from != CapturedFrom::Enemy)) return CapturedVerdict::KeptRecaptured;
    if (!buildable || type == unsigned(portalType) || type == unsigned(heartType) || type == unsigned(heroPortalType))
        return CapturedVerdict::KeptUnsellable;
    if (type == capturedWoodenBridge || type == capturedStoneBridge) return CapturedVerdict::KeptBridge;
    if (availability == 1 || availability == 4) return CapturedVerdict::KeptUnbuildable;
    if (from == CapturedFrom::Enemy ? !use.sellCapturedEnemy : !use.sellCapturedNeutral)
        return CapturedVerdict::KeptConfiguration;
    return CapturedVerdict::Sell;
}

namespace {
    using aao::recon::CapturedFrom;
    using aao::recon::CapturedTile;
    using aao::recon::CapturedVerdict;

    // The native sale of one room tile (handler 00512890: data1 = x | y << 16, the seller's tag; it calls
    // 004C5DB0(x, y, 1) and always answers 1, so the tile is looked at again afterwards).
    constexpr uint32_t sellRoomTileAction = 0x30;
    // The largest map side the ownership memory covers.
    constexpr unsigned capturedMapSide = 256;
    constexpr unsigned treasuryRoomType = 1;
    // Rooms reported per scan (each with its captured tiles); further rooms of the same scan are judged all the same.
    constexpr unsigned capturedGroupLimit = 16;
    // The room definition's flag the native sale's opening test 0044F770 reads: +0x43D bit 0x80, Buildable.
    constexpr uint8_t roomBuildableFlag = 0x80;

    // The room type of a tile, as the native sale's opening test reads it (the tile's room word +2): 0 for no room
    // and for a destroyed one. `room` receives the room's tag.
    unsigned capturedTileType(const dk2::MyMapElement &element, uint16_t &room) {
        room = uint16_t(uint16_t(element._roomIdFFF) & 0xFFF);
        if (!room) return 0;
        const CRoom *const object = aao::model::room(room);
        if (!object || aao::model::roomDestroyed(*object)) return 0;
        const unsigned type = aao::model::roomType(*object);
        return type <= CapturedTile::typeMask ? type : 0;
    }

    // The owner class of a tile (its owner word +8, the one the native sale tests): the keeper, the neutral player
    // (also a tile nobody owns), or any other player, the heroes included.
    CapturedFrom capturedOwner(MyComputerPlayer &computer, const dk2::MyMapElement &element) {
        const unsigned owner = aao::model::tileOwner(element);
        if (owner == unsigned(computer.cplayer->f0_tagId)) return CapturedFrom::Own;
        if (owner == 0 || owner == unsigned(dk2::g_neutralPlayerId)) return CapturedFrom::Neutral;
        return CapturedFrom::Enemy;
    }

    struct CapturedGroup {
        uint16_t room = 0, x = 0, y = 0, tiles = 0;
        uint8_t type = 0;
        CapturedFrom from = CapturedFrom::None;
        CapturedVerdict verdict = CapturedVerdict::Sell;
    };

    // Does the Treasury the tile belongs to serve a gem seam: the connected Treasury tiles, whoever owns
    // them (a Treasury is captured tile by tile), with a gem tile within use.capturedTreasuryGemTiles of one of them in a
    // straight line. `served` holds the answer of every tile looked at in this scan (0 unknown, 1 no, 2 yes).
    bool treasuryServesGems(MyComputerPlayer &computer, const aao::recon::Use &use, unsigned width, unsigned height,
                            unsigned x, unsigned y, uint8_t *served) {
        static uint16_t queue[capturedMapSide * capturedMapSide];
        static constexpr int steps[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
        if (const uint8_t known = served[y * width + x]) return known == 2;
        const auto onMap = [&](int tx, int ty) { return unsigned(tx) < width && unsigned(ty) < height; };
        const int reach = int(use.capturedTreasuryGemTiles);
        unsigned head = 0, tail = 0;
        queue[tail++] = uint16_t(y * width + x);
        served[y * width + x] = 1;
        bool gem = false;
        for (; head < tail; ++head) {
            const int tx = int(queue[head] % width), ty = int(queue[head] / width);
            for (int dy = -reach; dy <= reach && !gem; ++dy)
                for (int dx = -reach; dx <= reach && !gem; ++dx)
                    gem = dx * dx + dy * dy <= reach * reach && onMap(tx + dx, ty + dy) &&
                        terrainAt(computer.world, uint32_t(tx + dx), uint32_t(ty + dy)) == gemTerrain;
            for (const auto &step : steps) {
                const int nx = tx + step[0], ny = ty + step[1];
                if (!onMap(nx, ny) || served[unsigned(ny) * width + unsigned(nx)]) continue;
                uint16_t room = 0;
                if (capturedTileType(*mapElementAt(computer.world, uint32_t(nx), uint32_t(ny)), room) != treasuryRoomType)
                    continue;
                served[unsigned(ny) * width + unsigned(nx)] = 1;
                queue[tail++] = uint16_t(unsigned(ny) * width + unsigned(nx));
            }
        }
        if (gem)
            for (unsigned i = 0; i < tail; ++i) served[queue[i]] = 2;
        return gem;
    }

    // One scan of the map's room tiles into the ownership memory. Only reads the map. The first scan after a reset
    // (match start, load) records what it sees and judges nothing, so no room the keeper holds then is ever sold.
    void scanCapturedRooms(MyComputerPlayer &computer, const aao::recon::Use &use,
                           aao::recon::Memory::CapturedRooms &captured, uint32_t tick) {
        CapturedGroup groups[capturedGroupLimit];
        unsigned groupCount = 0;
        const bool judge = captured.baseline;
        static uint8_t served[capturedMapSide * capturedMapSide];
        bool servedClear = false;
        for (unsigned y = 0; y < captured.height; ++y) {
            for (unsigned x = 0; x < captured.width; ++x) {
                const dk2::MyMapElement *const element = mapElementAt(computer.world, x, y);
                uint16_t &word = captured.tiles[y * captured.width + x];
                uint16_t room = 0;
                const unsigned type = capturedTileType(*element, room);
                if (!type) {
                    word = 0;
                    continue;
                }
                const unsigned was = CapturedTile::type(word);
                const CapturedFrom before = CapturedTile::from(word);
                const bool ever = (word & CapturedTile::everOwn) != 0 && was == type;
                const CapturedFrom now = capturedOwner(computer, *element);
                if (now != CapturedFrom::Own) {
                    // Lost or never ours. A tile that waited for its sale is not "ever own": taken back, it is a
                    // capture again.
                    word = CapturedTile::make(type, now, ever, false);
                    continue;
                }
                if ((word & CapturedTile::pending) && was == type) continue; // waits for its sale
                if (!judge || was != type || (before != CapturedFrom::Neutral && before != CapturedFrom::Enemy)) {
                    // Held at the baseline, built by the keeper, or already the keeper's.
                    word = CapturedTile::make(type, CapturedFrom::Own, true, false);
                    continue;
                }
                const auto *const data = computer.world->v_f98_50D0B0_getMyRoomDataObj(uint8_t(type));
                const bool buildable = data && (uint8_t(data->f43D) & roomBuildableFlag) != 0;
                const unsigned availability = unsigned(computer.cplayer->fun_4BAB20(uint8_t(type)));
                CapturedVerdict verdict =
                    aao::recon::capturedRoomVerdict(use, before, ever, type, buildable, availability);
                if (verdict == CapturedVerdict::Sell && type == treasuryRoomType && use.capturedTreasuryGemTiles) {
                    if (!servedClear) std::memset(served, 0, size_t(captured.width) * captured.height);
                    servedClear = true;
                    if (treasuryServesGems(computer, use, captured.width, captured.height, x, y, served))
                        verdict = CapturedVerdict::KeptInfiniteGold;
                }
                if (verdict == CapturedVerdict::Sell) {
                    // A full queue leaves the word as it was: the tile is found again at the next scan.
                    if (captured.pendingCount >= aao::recon::Memory::CapturedRooms::pendingCapacity) continue;
                    aao::recon::Memory::CapturedRooms::Sale &sale = captured.pending[captured.pendingCount++];
                    sale.x = uint16_t(x);
                    sale.y = uint16_t(y);
                    sale.type = uint8_t(type);
                    sale.from = uint8_t(before);
                    sale.attempts = 0;
                    word = CapturedTile::make(type, CapturedFrom::Own, false, true);
                } else {
                    word = CapturedTile::make(type, CapturedFrom::Own, true, false);
                }
                CapturedGroup *group = nullptr;
                for (unsigned i = 0; i < groupCount && !group; ++i)
                    if (groups[i].room == room && groups[i].verdict == verdict) group = &groups[i];
                if (!group && groupCount < capturedGroupLimit) {
                    group = &groups[groupCount++];
                    group->room = room;
                    group->x = uint16_t(x);
                    group->y = uint16_t(y);
                    group->type = uint8_t(type);
                    group->from = before;
                    group->verdict = verdict;
                }
                if (group) ++group->tiles;
            }
        }
        captured.baseline = true;
        captured.scannedTick = tick;
        for (unsigned i = 0; i < groupCount; ++i)
            use.memory->capturedRoom(computer, groups[i].type, groups[i].x, groups[i].y, groups[i].tiles,
                groups[i].from, groups[i].verdict);
    }

    // The tile of a waiting sale is still the keeper's room of the type it was captured as.
    bool capturedSaleStands(MyComputerPlayer &computer, const aao::recon::Memory::CapturedRooms::Sale &sale) {
        const dk2::MyMapElement *const element = mapElementAt(computer.world, sale.x, sale.y);
        uint16_t room = 0;
        return capturedTileType(*element, room) == sale.type && capturedOwner(computer, *element) == CapturedFrom::Own;
    }
}

// [rooms.captured]: see the declaration. The scan reads the map; every sale is the native one, for the keeper's own tag.
char aao::recon::sellCapturedRooms(MyComputerPlayer &computer, char actionsLeft, const Use &use) {
    if (!use.memory || (!use.sellCapturedEnemy && !use.sellCapturedNeutral)) return actionsLeft;
    const unsigned width = unsigned(computer.world->cmap.width), height = unsigned(computer.world->cmap.height);
    if (!width || !height || width > capturedMapSide || height > capturedMapSide) return actionsLeft;
    Memory::CapturedRooms &captured = use.memory->capturedRooms(computer, width, height);
    if (!captured.tiles || captured.width != width || captured.height != height) return actionsLeft;
    const uint32_t tick = computer.world->getGameTick();
    if (!captured.baseline || tick < captured.scannedTick || tick - captured.scannedTick >= use.capturedCheckTicks)
        scanCapturedRooms(computer, use, captured, tick);
    if (actionsLeft <= 0 || !captured.pendingCount) return actionsLeft;
    const int goldBefore = computer.cplayer->money;
    unsigned sold = 0, refused = 0, issued = 0, firstType = 0, firstX = 0, firstY = 0;
    while (actionsLeft > 0 && issued < capturedSalesPerCall && captured.pendingCount) {
        Memory::CapturedRooms::Sale &sale = captured.pending[captured.pendingCount - 1];
        uint16_t &word = captured.tiles[unsigned(sale.y) * width + sale.x];
        if (!(word & CapturedTile::pending) || CapturedTile::type(word) != sale.type ||
            !capturedSaleStands(computer, sale)) {
            // Lost, sold or rebuilt since: no sale. The next scan records the tile as it is.
            word = uint16_t(word & ~CapturedTile::pending);
            --captured.pendingCount;
            continue;
        }
        dk2::GameAction action{};
        action.data1 = uint32_t(sale.x) | uint32_t(sale.y) << 16;
        action.data2 = 0;
        action.data3 = 0;
        action.actionKind = sellRoomTileAction;
        action.playerTagId = computer.cplayer->f0_tagId;
        computer.world->callActionHandler(&action);
        actionsLeft = char(actionsLeft - 1);
        ++issued;
        if (!capturedSaleStands(computer, sale)) { // sold: the tile is the keeper's claimed path now
            if (!sold) {
                firstType = sale.type;
                firstX = sale.x;
                firstY = sale.y;
            }
            ++sold;
            word = 0;
            --captured.pendingCount;
            continue;
        }
        ++refused;
        if (++sale.attempts >= capturedSaleAttempts) { // given up: from now on a room tile of the keeper's
            word = CapturedTile::make(sale.type, CapturedFrom::Own, true, false);
            use.memory->capturedRoom(computer, sale.type, sale.x, sale.y, 1, CapturedFrom(sale.from),
                CapturedVerdict::SaleRefused);
            --captured.pendingCount;
        }
        break; // a sale that did not take is tried again at the next call, not with this call's budget
    }
    if (sold || refused)
        use.memory->capturedRoomSold(computer, firstType, firstX, firstY, sold, refused,
            computer.cplayer->money - goldBefore, captured.pendingCount);
    return actionsLeft;
}

namespace {
    // The keeper's rooms are walked through its room list, as nearestOwnRoom does: the engine's room search 004C6460
    // draws from the world's random sequence, which a policy branch must not touch.
    constexpr unsigned roomWalkLimit = 512;

    uint32_t ownRoomTypes(MyComputerPlayer &computer) {
        uint32_t owned = 0;
        unsigned walked = 0;
        for (CRoom *room = roomObject(computer.cplayer->roomList); room && walked < roomWalkLimit;
             room = roomObject(room->playerRoomListNodeY), ++walked)
            if (room->typeId < 32 && !model::roomDestroyed(*room)) owned |= 1u << room->typeId;
        return owned;
    }

    uint32_t availableStageRooms(MyComputerPlayer &computer, const aao::recon::Use::PortalStage &stage) {
        uint32_t named = 0, available = 0;
        for (unsigned i = 0; i < stage.allCount && i < 15; ++i) named |= 1u << (stage.all[i] & 31);
        for (unsigned i = 0; i < stage.any2Count && i < 15; ++i) named |= 1u << (stage.any2[i] & 31);
        for (unsigned i = 0; i < stage.any3Count && i < 15; ++i) named |= 1u << (stage.any3[i] & 31);
        for (uint8_t room = 1; room < 32; ++room)
            if (((named >> room) & 1) && computer.cplayer->fun_4BAB20(room) == 3) available |= 1u << room;
        return available;
    }

    bool stageRoomFirst(MyComputerPlayer &computer, const aao::recon::Use &use) {
        if (!use.stagedPortals || !use.expansion || !use.memory) return false;
        if (computer.flags & nextRoomSet) return false;
        // Only while the last check of the expansion step found an eligible Portal held back by its stage.
        if (!use.memory->portalStageRoom(computer)) return false;
        const aao::recon::Use::PortalStage *const stage = aao::recon::portalStageFor(use, ownPortals(computer));
        if (!stage) return false;
        const unsigned room =
            aao::recon::portalStageRoom(*stage, ownRoomTypes(computer), availableStageRooms(computer, *stage));
        if (!room || room == unsigned(computer.currentRoomToBuild & 0x7F)) return false;
        computer.nextRoomToBuild = uint8_t(room);
        computer.flags |= nextRoomSet;
        use.memory->stageRoomScheduled(computer, room);
        return true;
    }

    constexpr unsigned treasuryType = 1;

    void heartTile(MyComputerPlayer &computer, int &x, int &y) {
        dk2::Pos2us *const heart = computer.cplayer->getDungeonHeartPosition();
        x = heart->x;
        y = heart->y;
    }

    CRoom *roomNearestHeart(MyComputerPlayer &computer, uint8_t type) {
        int heartX, heartY;
        heartTile(computer, heartX, heartY);
        CRoom *nearest = nullptr;
        uint32_t best = 0;
        unsigned walked = 0;
        for (CRoom *room = roomObject(computer.cplayer->roomList); room && walked < roomWalkLimit;
             room = roomObject(room->playerRoomListNodeY), ++walked) {
            if (room->typeId != type || model::roomDestroyed(*room)) continue;
            const uint32_t centre = load32(&room->centrePos);
            const int dx = int(centre & 0xFFFF) - heartX, dy = int(centre >> 16) - heartY;
            const uint32_t distance = uint32_t(dx * dx + dy * dy);
            if (!nearest || distance < best) {
                nearest = room;
                best = distance;
            }
        }
        return nearest;
    }

    // The dig plan of the site search 005012A0: the keeper's bytes +0x72 .. +0x95 (the plot +0x72, the cursor +0x76,
    // the join path +0x82 and +0x86, the walk and the tile counts +0x8F .. +0x95). The search writes nothing else.
    constexpr size_t planOffset = 0x72, planSize = 0x24;
    struct SitePlan {
        uint8_t bytes[planSize];
    };
    constexpr unsigned siteLimit = 256;
    // The rooms that are no centre of the dungeon: a site is searched from them only when no other room gives one
    // (Portals 3 and 0x19 and the Guard Room 9), or never (the bridges 8 and 0x11, which stand on water and lava).
    bool remoteRoom(uint8_t type) { return type == 3 || type == 0x19 || type == 9; }
    bool bridgeRoom(uint8_t type) { return type == 8 || type == 0x11; }

    // -----------------------------------------------------------------------------------------------------------------
    // Plots that can be completed, the extended site search and the Treasury beside infinite gold near the Heart.
    constexpr unsigned blockedTileTicks = 2400; // how long a plot tile that could not be built is left alone
    constexpr int plotSideSteps[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};

    bool plotTileBlocked(MyComputerPlayer &computer, const aao::recon::Use &use, int x, int y) {
        if (!use.memory) return false;
        const uint32_t now = computer.world->getGameTick();
        for (auto &entry : use.memory->development(computer).blocked) {
            if (!entry.used) continue;
            if (now < entry.tick || now - entry.tick >= blockedTileTicks) entry.used = false;
            else if (entry.x == x && entry.y == y) return true;
        }
        return false;
    }

    void blockPlotTile(MyComputerPlayer &computer, const aao::recon::Use &use, int x, int y) {
        auto &blocked = use.memory->development(computer).blocked;
        auto *slot = &blocked[0];
        for (auto &entry : blocked) {
            if (!entry.used) {
                slot = &entry;
                break;
            }
            if (entry.tick < slot->tick) slot = &entry;
        }
        slot->used = true;
        slot->x = uint16_t(x);
        slot->y = uint16_t(y);
        slot->tick = computer.world->getGameTick();
    }

    bool coverListed(MyComputerPlayer &computer, const aao::recon::Use &use, int x, int y) {
        if (!use.infiniteGoldCover || !use.memory) return false;
        const auto &cover = use.memory->infiniteGoldCover(computer);
        for (unsigned i = 0; i < cover.coverCount && i < cover.tileCapacity; ++i)
            if (cover.cover[i].x == x && cover.cover[i].y == y) return true;
        return false;
    }

    // Can the tile become a tile of the room (the build token; with bit 7, an expansion, a tile of the keeper's room of
    // the type is one already). Solid ground must be diggable, destructible and not a hostile player's; open ground is
    // the keeper's, when the engine accepts the room there (the tile build's own test), or ground Imps can claim. No
    // liquid, no gem, no vault, no other room, no cover of an infinite gold site and no tile that could not be built
    // a short while ago.
    bool plotTileUsable(MyComputerPlayer &computer, const aao::recon::Use &use, unsigned token, int x, int y) {
        if (x <= 0 || y <= 0 || x >= int(computer.world->cmap.width) - 1 || y >= int(computer.world->cmap.height) - 1 ||
            !inMap(computer, x, y))
            return false;
        const dk2::MyMapElement *const element = mapElementAt(computer.world, uint32_t(x), uint32_t(y));
        const unsigned owner = unsigned(uint16_t(element->_playerIdFFF) & 0xFFF), tag = computer.cplayer->f0_tagId;
        if (const unsigned roomId = element->_roomIdFFF & 0xFFF) {
            if (!(token & 0x80) || owner != tag) return false;
            const CRoom *const room = roomObject(roomId);
            return room && room->typeId == (token & 0x7F);
        }
        const uint8_t terrain = element->arr6DA4A8_idx;
        const uint32_t flags = terrainFlags(computer, x, y);
        if ((flags & 0x182) || terrain == gemTerrain || terrain == manaVaultTerrain || terrain == claimedVaultTerrain)
            return false;
        if (plotTileBlocked(computer, use, x, y)) return false;
        if (owner != tag && computer.cplayer->fun_4BF390(uint16_t(owner))) return false;
        if (flags & 1) return (flags & 8) && !coverListed(computer, use, x, y);
        // [rooms.placement] clear_own_devices: a door or trap of the keeper is sold by the tile build.
        if (owner == tag)
            return computer.world->v_sub_509280(x, y, int16_t(tag), int(token & 0x7F)) != 0 ||
                (use.clearDevices && ownDeviceOn(computer, x, y) != 0);
        return (dk2::g_MyTerrainDataObj_arr[terrain]->f1CB & 1) != 0;
    }

    bool besideGem(MyComputerPlayer &computer, int x, int y) {
        for (const auto &step : plotSideSteps)
            if (inMap(computer, x + step[0], y + step[1]) &&
                terrainAt(computer.world, uint32_t(x + step[0]), uint32_t(y + step[1])) == gemTerrain)
                return true;
        return false;
    }

    // The plot the keeper's plan holds (+0x72, the signed steps and extents) as its north-west corner and size.
    struct PlotRect {
        int x = 0, y = 0, width = 0, height = 0;
    };
    PlotRect plannedPlot(const MyComputerPlayer &computer) {
        PlotRect plot;
        plot.width = int8_t(computer.maxX);
        plot.height = int8_t(computer.maxY);
        plot.x = int(computer.digRoomAtX) - (int8_t(computer.digDX) < 0 ? plot.width - 1 : 0);
        plot.y = int(computer.digRoomAtY) - (int8_t(computer.digDY) < 0 ? plot.height - 1 : 0);
        return plot;
    }

    // Every tile of the planned plot can become a tile of the room; a new room other than a Treasury also leaves the
    // sides of infinite gold free. A plot that fails is reported with its first such tile.
    bool plannedPlotUsable(MyComputerPlayer &computer, const aao::recon::Use &use) {
        if (!use.validatePlots) return true;
        const unsigned token = computer.currentRoomToBuild;
        const PlotRect plot = plannedPlot(computer);
        for (int y = plot.y; y < plot.y + plot.height; ++y)
            for (int x = plot.x; x < plot.x + plot.width; ++x) {
                const bool usable = plotTileUsable(computer, use, token, x, y);
                if (usable && ((token & 0x80) || (token & 0x7F) == treasuryType || !besideGem(computer, x, y))) continue;
                report(computer, use, "CONSTRUCTION_POLICY", "PLOT_REJECTED", true,
                    (unsigned(plot.y) << 16 | unsigned(plot.x)) ^ token << 24,
                    "policy=validate_plots token=%u x=%d y=%d width=%d height=%d tile_x=%d tile_y=%d terrain=%u why=%s",
                    token, plot.x, plot.y, plot.width, plot.height, x, y,
                    inMap(computer, x, y) ? unsigned(terrainAt(computer.world, uint32_t(x), uint32_t(y))) : 0u,
                    usable ? "BESIDE_INFINITE_GOLD" : "NOT_BUILDABLE");
                return false;
            }
        return true;
    }

    bool expandRoomChecked(MyComputerPlayer &computer, CRoom *room, const aao::recon::Use &use) {
        if (!use.validatePlots) return aao::recon::expandRoom(computer, room, use) != 0;
        uint8_t before[planSize];
        std::memcpy(before, raw(computer) + planOffset, planSize);
        const uint32_t flags = computer.flags;
        const auto counter = computer.taskTimeCounter;
        if (!aao::recon::expandRoom(computer, room, use)) return false;
        if (plannedPlotUsable(computer, use)) return true;
        std::memcpy(raw(computer) + planOffset, before, planSize);
        computer.flags = flags;
        computer.taskTimeCounter = counter;
        return false;
    }

    PlotCheck plotCheck(MyComputerPlayer &computer, const aao::recon::Use &use) {
        if (!use.validatePlots || !use.memory) return PlotCheck::Wait;
        auto &state = use.memory->development(computer);
        const int x = computer.digRoomAtCurrentX, y = computer.digRoomAtCurrentY;
        const unsigned token = computer.currentRoomToBuild;
        if (!plotTileUsable(computer, use, token, x, y)) {
            report(computer, use, "CONSTRUCTION_POLICY", "PLOT_TILE_SKIPPED", false, 0,
                "policy=validate_plots token=%u x=%d y=%d why=NOT_BUILDABLE", token, x, y);
            state.watching = false;
            return PlotCheck::Skip;
        }
        if (!use.plotStallTicks) return PlotCheck::Wait;
        // The watch: the cursor waits at one tile while no tile of the plot is dug or claimed.
        const PlotRect plot = plannedPlot(computer);
        const unsigned tag = computer.cplayer->f0_tagId;
        unsigned open = 0, built = 0;
        for (int ty = plot.y; ty < plot.y + plot.height; ++ty)
            for (int tx = plot.x; tx < plot.x + plot.width; ++tx) {
                if (!inMap(computer, tx, ty)) continue;
                const dk2::MyMapElement *const element = mapElementAt(computer.world, uint32_t(tx), uint32_t(ty));
                const bool own = unsigned(uint16_t(element->_playerIdFFF) & 0xFFF) == tag;
                built += own && (element->_roomIdFFF & 0xFFF) != 0;
                open += (terrainFlags(computer, tx, ty) & 1) ? 2 : !own;
            }
        const uint32_t now = computer.world->getGameTick();
        if (!state.watching || state.watchX != x || state.watchY != y || state.watchOpen != open ||
            now < state.watchTick) {
            state.watching = true;
            state.watchX = uint16_t(x);
            state.watchY = uint16_t(y);
            state.watchOpen = uint16_t(open);
            state.watchTick = now;
            return PlotCheck::Wait;
        }
        if (now - state.watchTick < use.plotStallTicks) return PlotCheck::Wait;
        state.watching = false;
        blockPlotTile(computer, use, x, y);
        report(computer, use, "CONSTRUCTION_POLICY", built ? "PLOT_TILE_SKIPPED" : "PLOT_REPLANNED", false, 0,
            "policy=plot_stall_ticks token=%u x=%d y=%d why=STALLED built_tiles=%u", token, x, y, built);
        return built ? PlotCheck::Skip : PlotCheck::Replan;
    }

    bool joiningRoute(MyComputerPlayer &computer, const aao::recon::Use &use) {
        if (!use.memory || (!use.extendedConnectionTiles && !use.nearGoldDistance && !use.guardRooms) ||
            ((computer.flags >> 26) & 0xF) != 2)
            return false;
        const auto &state = use.memory->development(computer);
        return state.joining && computer.digRoomAtX == state.joinX && computer.digRoomAtY == state.joinY;
    }

    bool joiningStalled(MyComputerPlayer &computer, const aao::recon::Use &use) {
        if (!use.plotStallTicks) return false;
        auto &state = use.memory->development(computer);
        const uint16_t x = computer.digRoomAtCurrentX, y = computer.digRoomAtCurrentY;
        const uint32_t now = computer.world->getGameTick();
        if (!state.watching || state.watchX != x || state.watchY != y || now < state.watchTick) {
            state.watching = true;
            state.watchX = x;
            state.watchY = y;
            state.watchOpen = 0xFFFF;
            state.watchTick = now;
            return false;
        }
        if (now - state.watchTick < use.plotStallTicks) return false;
        state.watching = state.joining = false;
        blockPlotTile(computer, use, x, y);
        report(computer, use, "CONSTRUCTION_POLICY", "PLOT_REPLANNED", false, 0,
            "policy=plot_stall_ticks token=%u x=%u y=%u why=PASSAGE_STALLED built_tiles=0",
            unsigned(computer.currentRoomToBuild), unsigned(x), unsigned(y));
        return true;
    }

    // The extended search. The passage to a site starts on open ground joined to the Heart by the keeper's own floor and
    // is dug (or claimed) through ground that is no liquid, no gem, no cover and no hostile player's. siteReach is its
    // length up to a tile, that tile included; the keeper's own floor adds nothing.
    constexpr unsigned siteSide = 256;
    constexpr uint16_t siteUnreached = 0xFFFF;
    uint16_t siteReach[siteSide * siteSide];
    uint32_t siteFrom[siteSide * siteSide]; // the tile before it on the passage
    uint32_t siteQueue[2][siteSide * siteSide];
    // Summed-area tables: tiles that can not be a tile of the room, tiles of the keeper's rooms, open tiles, tiles beside
    // infinite gold (any), tiles beside the infinite gold the Treasury is for.
    enum SiteSum { SumUnusable, SumRooms, SumOpen, SumBesideGem, SumWantedGold, SumCount };
    uint16_t siteSums[SumCount][(siteSide + 1) * (siteSide + 1)];

    unsigned siteSum(SiteSum which, int x0, int y0, int x1, int y1) { // the tiles [x0, x1) x [y0, y1), inside the map
        const uint16_t *const sum = siteSums[which];
        const auto at = [&](int x, int y) { return unsigned(sum[size_t(y) * (siteSide + 1) + size_t(x)]); };
        return uint16_t(at(x1, y1) - at(x0, y1) - at(x1, y0) + at(x0, y0)); // modulo 65536, exact below it
    }

    // What the running search allows besides: the Heart's own wall ring (open_heart_ring); the heroes' floor, doors and,
    // with hostile_wall, walls where no hostile fighter is near (passage_hero_land).
    bool passageHeartRing = false, passageHeroes = false;

    // [defence.guard_room]: what the running search looks for instead of the Heart: a plot whose centre lies within
    // `distance` tiles of one of the points, the best by the point's value less the distance. With keepWalls no
    // solid tile beside open ground that is not the keeper's is dug (a wall that closes the dungeon).
    struct SiteGoal {
        struct Point {
            int x = 0, y = 0, value = 0;
        };
        static constexpr unsigned pointLimit = 64;
        Point points[pointLimit];
        unsigned count = 0, distance = 0;
        bool keepWalls = false;
        unsigned taken = 0; // the point of the plot chosen
    };
    SiteGoal *siteGoal = nullptr;

    // The distance, in half tiles, of the centre of the plot (x, y, w, h) from the goal's point i.
    unsigned pointAway(const SiteGoal &goal, unsigned i, int x, int y, int w, int h) {
        const auto &at = goal.points[i];
        const int px = 2 * x + w - 1 - 2 * at.x, py = 2 * y + h - 1 - 2 * at.y;
        return tiles(uint32_t(px * px + py * py));
    }

    // Diagnostics only: why the plots in reach of a goal's points were turned down in the last pass of the goal's
    // search, for GUARD_ROOM_NO_SITE. A plot counts once, for its first reason: the tiles' reasons in the order below
    // (the first of its unusable tiles), then the plot's. A tile's reason is read from the map for a tile the search
    // found unusable. No decision reads any of it.
    enum SiteWhy : uint8_t {
        WhyUsable, WhyRoom, WhyLiquid, WhyGem, WhyRock, WhyForeign, WhyWall, WhyTile, // tiles
        WhyGoldRule, WhyBuildArea, WhyWorse, WhyNoPassage, WhyLongPassage, WhyCount   // plots
    };
    const char *const siteWhyNames[WhyCount] = {"usable", "room", "liquid", "gem", "rock", "foreign_ground", "wall_rule",
        "other_tile", "gold_rule", "build_area", "worse", "no_passage", "long_passage"};
    struct SiteTally {
        unsigned inReach = 0;
        unsigned why[WhyCount] = {};
    };
    SiteTally siteTally;
    uint8_t siteWhy[siteSide * siteSide]; // per tile of a goal's search: the SiteWhy of the tile

    // The reason of a tile the search found unusable: a room of any keeper, water or lava, a gem or vault tile, rock, open
    // or solid ground of another player (a hostile keeper's, the heroes'), a solid tile beside foreign open ground (the
    // wall that closes the dungeon), or another (a cover of infinite gold, a tile refused a short while ago, the tile
    // build's own refusal).
    SiteWhy unusableWhy(MyComputerPlayer &computer, int x, int y, bool wall, bool exposed) {
        if (wall) return WhyWall;
        if (exposed || !inMap(computer, x, y)) return WhyTile;
        const dk2::MyMapElement *const element = mapElementAt(computer.world, uint32_t(x), uint32_t(y));
        if (element->_roomIdFFF & 0xFFF) return WhyRoom;
        const uint32_t flags = terrainFlags(computer, x, y);
        if (flags & 0x180) return WhyLiquid; // water 0x80, lava 0x100
        const uint8_t terrain = element->arr6DA4A8_idx;
        if (terrain == gemTerrain || terrain == manaVaultTerrain || terrain == claimedVaultTerrain) return WhyGem;
        if (flags & 2) return WhyRock;
        const unsigned owner = unsigned(uint16_t(element->_playerIdFFF) & 0xFFF);
        if (owner != computer.cplayer->f0_tagId && owner != unsigned(dk2::g_neutralPlayerId)) return WhyForeign;
        return WhyTile;
    }

    SiteWhy plotWhy(int x, int y, int w, int h, int width) {
        unsigned first = WhyCount;
        for (int ty = y; ty < y + h; ++ty)
            for (int tx = x; tx < x + w; ++tx) {
                const unsigned why = siteWhy[size_t(ty) * size_t(width) + size_t(tx)];
                if (why != WhyUsable && why < first) first = why;
            }
        return first == WhyCount ? WhyTile : SiteWhy(first);
    }

    bool goalInReach(const SiteGoal &goal, int x, int y, int w, int h) {
        for (unsigned i = 0; i < goal.count; ++i)
            if (pointAway(goal, i, x, y, w, h) <= 2 * goal.distance) return true;
        return false;
    }

    bool closingWall(MyComputerPlayer &computer, int x, int y) {
        if (!(terrainFlags(computer, x, y) & 1)) return false;
        for (const auto &step : plotSideSteps) {
            const int nx = x + step[0], ny = y + step[1];
            if (inMap(computer, nx, ny) && !(terrainFlags(computer, nx, ny) & 1) &&
                ownerAt(computer.world, uint32_t(nx), uint32_t(ny)) != computer.cplayer->f0_tagId)
                return true;
        }
        return false;
    }

    bool passageTile(MyComputerPlayer &computer, const aao::recon::Use &use, int x, int y, bool &own) {
        own = false;
        const uint32_t flags = terrainFlags(computer, x, y);
        if (flags & 0x182) return false;
        const unsigned owner = ownerAt(computer.world, uint32_t(x), uint32_t(y)), tag = computer.cplayer->f0_tagId;
        if (!(flags & 1) && owner == tag) return own = true;
        if (owner != tag && computer.cplayer->fun_4BF390(uint16_t(owner))) {
            if (!passageHeroes || owner != dk2::g_goodPlayerId || guardNearTile(x, y)) return false;
            if ((flags & 1) && !use.routeCosts.hostileWall) return false;
        }
        if (mapElementAt(computer.world, uint32_t(x), uint32_t(y))->_roomIdFFF & 0xFFF) return false;
        if (plotTileBlocked(computer, use, x, y)) return false;
        if (flags & 1)
            return (flags & 8) && terrainAt(computer.world, uint32_t(x), uint32_t(y)) != gemTerrain &&
                !coverListed(computer, use, x, y) && (passageHeartRing || !besideOwnHeart(computer, tag, x, y));
        return true;
    }

    // Level by level, the keeper's own floor inside a level, up to a passage of `limit` tiles and the plot's tile.
    void measurePassages(MyComputerPlayer &computer, const aao::recon::Use &use, int width, int height, int heartX,
                         int heartY, unsigned limit) {
        const auto index = [&](int x, int y) { return size_t(y) * size_t(width) + size_t(x); };
        std::memset(siteReach, 0xFF, size_t(width) * size_t(height) * sizeof(siteReach[0]));
        if (!inMap(computer, heartX, heartY)) return;
        const uint32_t heart = uint32_t(heartY) << 16 | uint32_t(heartX);
        siteReach[index(heartX, heartY)] = 0;
        siteFrom[index(heartX, heartY)] = heart;
        siteQueue[0][0] = heart;
        unsigned count = 1, turn = 0;
        for (unsigned level = 0; count && level <= limit; ++level, turn ^= 1) {
            uint32_t *const now = siteQueue[turn], *const then = siteQueue[turn ^ 1];
            unsigned later = 0;
            for (unsigned i = 0; i < count; ++i) { // `count` grows while the level is walked
                const int x = int(now[i] & 0xFFFF), y = int(now[i] >> 16);
                for (const auto &step : plotSideSteps) {
                    const int nx = x + step[0], ny = y + step[1];
                    if (nx <= 0 || ny <= 0 || nx >= width - 1 || ny >= height - 1) continue;
                    uint16_t &reached = siteReach[index(nx, ny)];
                    bool own;
                    if (reached <= level || !passageTile(computer, use, nx, ny, own)) continue;
                    const unsigned cost = own ? level : level + 1;
                    if (reached <= cost) continue;
                    reached = uint16_t(cost); // every tile enters a queue once: its first value is its least
                    siteFrom[index(nx, ny)] = now[i];
                    if (own) now[count++] = uint32_t(ny) << 16 | uint32_t(nx);
                    else then[later++] = uint32_t(ny) << 16 | uint32_t(nx);
                }
            }
            count = later;
        }
    }

    // Chooses the site and writes the plan. `gold` (a map of width x height bytes) holds the gem tiles a Treasury is
    // wanted beside, or null. Among the plots a passage of at most `limit` tiles joins to the dungeon the one with the
    // least sum of its centre's distance from the Heart and twice its passage is taken. The native rules on the space
    // between rooms (the gap, the share of open border tiles) and free sides of infinite gold are kept while a plot
    // keeps them; only then is one taken that does not.
    bool searchExtendedSite(MyComputerPlayer &computer, const aao::recon::Use &use, unsigned limit, int heartX, int heartY,
                            const uint8_t *gold) {
        using Placement = aao::recon::Memory::Placement;
        const int width = int(computer.world->cmap.width), height = int(computer.world->cmap.height);
        if (width <= 2 || height <= 2 || width > int(siteSide) || height > int(siteSide)) return false;
        const unsigned token = computer.currentRoomToBuild, room = token & 0x7F, tag = computer.cplayer->f0_tagId;
        unsigned shortSide, longSide;
        aao::recon::plotSides(computer.defaultRoomSize, shortSide, longSide);
        if (!shortSide) return false;
        const auto index = [&](int x, int y) { return size_t(y) * size_t(width) + size_t(x); };
        measurePassages(computer, use, width, height, heartX, heartY, limit);

        for (unsigned which = 0; which < SumCount; ++which)
            std::memset(siteSums[which], 0, (siteSide + 1) * sizeof(uint16_t));
        for (int y = 0; y < height; ++y) {
            uint16_t row[SumCount] = {};
            for (unsigned which = 0; which < SumCount; ++which) siteSums[which][size_t(y + 1) * (siteSide + 1)] = 0;
            for (int x = 0; x < width; ++x) {
                const dk2::MyMapElement *const element = mapElementAt(computer.world, uint32_t(x), uint32_t(y));
                // The three tests in the order and with the short-circuits of one expression, so that naming them for
                // the tally changes nothing.
                const bool usable = plotTileUsable(computer, use, room, x, y);
                const bool exposed = usable && gold && coverExposed(computer, use, x, y);
                const bool wall = usable && !exposed && siteGoal && siteGoal->keepWalls && closingWall(computer, x, y);
                const bool unusable = !usable || exposed || wall;
                row[SumUnusable] = uint16_t(row[SumUnusable] + unusable);
                if (siteGoal) // diagnostics only: the tile's reason for the tally
                    siteWhy[index(x, y)] = uint8_t(unusable ? unusableWhy(computer, x, y, wall, exposed) : WhyUsable);
                row[SumRooms] = uint16_t(row[SumRooms] + ((element->_roomIdFFF & 0xFFF) != 0 &&
                    unsigned(uint16_t(element->_playerIdFFF) & 0xFFF) == tag));
                row[SumOpen] = uint16_t(row[SumOpen] + !(terrainFlags(computer, x, y) & 1));
                row[SumBesideGem] = uint16_t(row[SumBesideGem] + besideGem(computer, x, y));
                bool wanted = false;
                for (const auto &step : plotSideSteps) {
                    const int nx = x + step[0], ny = y + step[1];
                    wanted = wanted || (gold && nx >= 0 && ny >= 0 && nx < width && ny < height && gold[index(nx, ny)]);
                }
                row[SumWantedGold] = uint16_t(row[SumWantedGold] + wanted);
                for (unsigned which = 0; which < SumCount; ++which)
                    siteSums[which][size_t(y + 1) * (siteSide + 1) + size_t(x + 1)] =
                        uint16_t(siteSums[which][size_t(y) * (siteSide + 1) + size_t(x + 1)] + row[which]);
            }
        }

        const unsigned gap = (computer.buildFlags >> 2) & 0xF;
        bool found = false;
        uint32_t bestScore = 0;
        PlotRect best;
        int entryX = 0, entryY = 0;
        unsigned bestPassage = 0, bestDistance = 0;
        if (siteGoal) siteTally = {};
        for (unsigned pass = 0; pass < 3 && !found; ++pass)
            for (unsigned turned = 0; turned < (shortSide == longSide ? 1u : 2u); ++turned) {
                const int w = int(turned ? shortSide : longSide), h = int(turned ? longSide : shortSide);
                for (int y = 1; y + h < height; ++y)
                    for (int x = 1; x + w < width; ++x) {
                        // Diagnostics only: the last pass of a goal's search counts the plots in reach
                        // of a point and the first reason each is turned down for.
                        const bool counted = siteGoal && pass == 2 && goalInReach(*siteGoal, x, y, w, h);
                        if (counted) ++siteTally.inReach;
                        const auto turnedDown = [&](SiteWhy why) {
                            if (counted) ++siteTally.why[why];
                        };
                        if (siteSum(SumUnusable, x, y, x + w, y + h)) {
                            if (counted) turnedDown(plotWhy(x, y, w, h, width));
                            continue;
                        }
                        const unsigned wanted = siteSum(SumWantedGold, x, y, x + w, y + h);
                        if (gold ? !wanted
                                 : pass < 2 && room != treasuryType && siteSum(SumBesideGem, x, y, x + w, y + h)) {
                            turnedDown(WhyGoldRule);
                            continue;
                        }
                        if (!insideBuildArea(computer, x, y) || !insideBuildArea(computer, x + w, y + h)) {
                            turnedDown(WhyBuildArea);
                            continue;
                        }
                        if (pass == 0 && gap) {
                            if (siteSum(SumRooms, x - 1, y - 1, x + w + 1, y + h + 1)) continue;
                            const unsigned opened = siteSum(SumOpen, x - 1, y - 1, x + w + 1, y + h + 1) -
                                siteSum(SumOpen, x, y, x + w, y + h);
                            if (opened * 100 / unsigned(2 * (w + h) + 4) > unsigned(computer.openness)) continue;
                        }
                        const int dx = 2 * x + w - 1 - 2 * heartX, dy = 2 * y + h - 1 - 2 * heartY;
                        const unsigned distance = tiles(uint32_t(dx * dx + dy * dy)); // in half tiles
                        // A plot that touches more of the wanted gold wins one tile of distance per touching tile.
                        uint32_t least = distance > 2 * wanted ? distance - 2 * wanted : 0;
                        unsigned point = 0;
                        if (siteGoal) { // the best point in reach; one of its value is four of the score
                            bool reached = false;
                            int worth = 0;
                            for (unsigned i = 0; i < siteGoal->count; ++i) {
                                const auto &at = siteGoal->points[i];
                                const unsigned away = pointAway(*siteGoal, i, x, y, w, h); // in half tiles
                                if (away > 2 * siteGoal->distance) continue;
                                const int value = 4 * at.value - 2 * int(away);
                                if (reached && value <= worth) continue;
                                reached = true;
                                worth = value;
                                point = i;
                            }
                            if (!reached) continue;
                            least = uint32_t(1000000 - worth);
                        }
                        if (found && least >= bestScore) {
                            turnedDown(WhyWorse);
                            continue;
                        }
                        // The tile of the plot the dungeon is nearest to.
                        unsigned reach = siteUnreached;
                        int atX = 0, atY = 0;
                        for (int ty = y; ty < y + h; ++ty)
                            for (int tx = x; tx < x + w; ++tx)
                                if (siteReach[index(tx, ty)] < reach) {
                                    reach = siteReach[index(tx, ty)];
                                    atX = tx;
                                    atY = ty;
                                }
                        if (reach == siteUnreached) {
                            turnedDown(WhyNoPassage);
                            continue;
                        }
                        const bool own = !(terrainFlags(computer, atX, atY) & 1) &&
                            ownerAt(computer.world, uint32_t(atX), uint32_t(atY)) == tag;
                        const unsigned passage = own ? reach : reach - 1; // the tile itself belongs to the plot
                        const uint32_t score = least + 4 * passage;
                        if (passage > limit || (found && score >= bestScore)) {
                            turnedDown(passage > limit ? WhyLongPassage : WhyWorse);
                            continue;
                        }
                        found = true;
                        bestScore = score;
                        if (siteGoal) siteGoal->taken = point;
                        best.x = x;
                        best.y = y;
                        best.width = w;
                        best.height = h;
                        entryX = atX;
                        entryY = atY;
                        bestPassage = passage;
                        bestDistance = distance / 2;
                    }
            }
        if (!found) return false;

        // The plan, as the site search writes one: the plot from its north-west corner, row first. With a passage the plot
        // dig swaps the plot and the passage (a cursor x of 0) and the route dig digs from the dungeon's floor to the
        // plot's first tile (task phase 7, next 2); without one the plot is dug at once.
        int originX = entryX, originY = entryY;
        while (siteReach[index(originX, originY)] != 0) { // every step back is an earlier tile of the passage
            const uint32_t from = siteFrom[index(originX, originY)];
            originX = int(from & 0xFFFF);
            originY = int(from >> 16);
        }
        auto &state = use.memory->development(computer);
        state.watching = false;
        state.joining = bestPassage != 0;
        state.joinX = uint16_t(entryX);
        state.joinY = uint16_t(entryY);
        state.joinHeartRing = passageHeartRing;
        state.joinHeroLand = passageHeroes;
        computer.digRoomAtX = uint16_t(best.x);
        computer.digRoomAtY = uint16_t(best.y);
        computer.digRoomAtCurrentX = uint16_t(bestPassage ? 0 : best.x);
        computer.digRoomAtCurrentY = uint16_t(bestPassage ? 0 : best.y);
        store32(&computer.joinPathStartX, uint32_t(entryY) << 16 | uint32_t(entryX));
        store32(&computer.joinPathEndX, uint32_t(originY) << 16 | uint32_t(originX));
        computer.digDX = 1;
        computer.digDY = 1;
        computer.innerLoopXOrY = 1;
        computer.maxX = char(best.width);
        computer.maxY = char(best.height);
        computer.squaresTarget = char(best.width * best.height);
        computer.squaresCurrent = 0;
        computer.taskTimeCounter = 0;
        computer.flags = (computer.flags & 0xFCBFFFFF) | 0x800000; // as 004FCE70 after a site: phase 2
        use.memory->placement(computer, gold ? Placement::SiteBesideGold : Placement::SiteExtended, token,
            unsigned(best.x), unsigned(best.y), bestDistance, bestPassage, unsigned(best.width * best.height));
        return true;
    }

    // The extended search, then with the passages that are allowed only when it finds nothing. A Heart whose walls are
    // all reinforced is closed on every side: without these passages no passage leaves it, and a keeper whose Heart is
    // its only room finds no site at all (The Pass).
    bool takeExtendedSite(MyComputerPlayer &computer, const aao::recon::Use &use, unsigned limit, int heartX, int heartY,
                          const uint8_t *gold) {
        passageHeartRing = passageHeroes = false;
        bool found = searchExtendedSite(computer, use, limit, heartX, heartY, gold);
        if (!found && use.openHeartRing) {
            passageHeartRing = true;
            found = searchExtendedSite(computer, use, limit, heartX, heartY, gold);
        }
        if (!found && use.passageHeroLand && !gold) {
            surveyGuards(computer, use.guardWalkTiles);
            passageHeroes = true;
            found = searchExtendedSite(computer, use, limit, heartX, heartY, gold);
        }
        if (found && (passageHeartRing || passageHeroes))
            report(computer, use, "CONSTRUCTION_POLICY", passageHeroes ? "SITE_ACROSS_HERO_LAND" : "SITE_THROUGH_HEART_RING",
                false, 0, "policy=%s token=%u x=%u y=%u", passageHeroes ? "passage_hero_land" : "open_heart_ring",
                unsigned(computer.currentRoomToBuild), unsigned(computer.digRoomAtX), unsigned(computer.digRoomAtY));
        passageHeartRing = passageHeroes = false;
        return found;
    }

    // -----------------------------------------------------------------------------------------------------------------
    // [defence.guard_room], the Guard Post placement. The approaches: for every rival keeper the least-cost way from its
    // Heart to this keeper's by the costs of the route planner (open ground first, then liquid that is bridged, then
    // ground that is dug), over the whole map, so a shore the rival faces and the place a bridge would reach lie on it.
    // Without a rival the heroes' nearest room stands for one.
    // The points: the keeper's own floor on those ways, from where each enters its land, valued by guardSiteValue.
    constexpr unsigned approachLimit = 8, approachTiles = 1024;
    uint8_t approachGround[siteSide * siteSide];
    uint16_t approachPath[approachLimit][approachTiles];

    uint8_t approachGroundAt(MyComputerPlayer &computer, int x, int y, unsigned tag) {
        using aao::recon::RouteGround;
        const dk2::MyMapElement *const element = mapElementAt(computer.world, uint32_t(x), uint32_t(y));
        if (const unsigned roomId = element->_roomIdFFF & 0xFFF) {
            const CRoom *const room = roomObject(roomId);
            if (room && (room->typeId == 5 || bridgeRoom(room->typeId))) return uint8_t(RouteGround::OpenGround);
        }
        const uint32_t flags = terrainFlags(computer, x, y);
        const unsigned owner = unsigned(uint16_t(element->_playerIdFFF) & 0xFFF);
        if (flags & 0x80) return uint8_t(RouteGround::Water);
        if (flags & 0x100) return uint8_t(RouteGround::Lava);
        if (!(flags & 1)) return uint8_t(owner == tag ? RouteGround::OwnFloor : RouteGround::OpenGround);
        if ((flags & 2) || !(flags & 8) || element->arr6DA4A8_idx == gemTerrain) return uint8_t(RouteGround::Blocked);
        return uint8_t(owner == tag || computer.cplayer->fun_4BF390(uint16_t(owner)) ? RouteGround::HostileWall
                                                                                     : RouteGround::Earth);
    }

    // The nearest standing room of a player of the type (0: any) to a tile.
    const CRoom *nearestRoomOf(const CPlayer &player, uint8_t type, int x, int y) {
        const CRoom *nearest = nullptr;
        int best = 0;
        unsigned walked = 0;
        for (const CRoom *room = roomObject(player.roomList); room && walked < 512;
             room = roomObject(room->playerRoomListNodeY), ++walked) {
            if ((type && room->typeId != type) || model::roomDestroyed(*room)) continue;
            const uint32_t centre = load32(&room->centrePos);
            const int dx = int(centre & 0xFFFF) - x, dy = int(centre >> 16) - y, distance = dx * dx + dy * dy;
            if (nearest && distance >= best) continue;
            nearest = room;
            best = distance;
        }
        return nearest;
    }

    unsigned approachPoints(MyComputerPlayer &computer, const aao::recon::Use &use, int heartX, int heartY, SiteGoal &goal,
                            unsigned &rivals) {
        const int width = int(computer.world->cmap.width), height = int(computer.world->cmap.height);
        rivals = goal.count = 0;
        if (width <= 2 || height <= 2 || width > int(siteSide) || height > int(siteSide)) return 0;
        const unsigned tag = computer.cplayer->f0_tagId;
        const auto index = [&](int x, int y) { return unsigned(y) * unsigned(width) + unsigned(x); };
        for (int y = 0; y < height; ++y)
            for (int x = 0; x < width; ++x) approachGround[index(x, y)] = approachGroundAt(computer, x, y, tag);
        aao::recon::Use::RouteCosts costs = use.routeCosts;
        costs.bend = costs.besideOwnFloor = costs.threatened = costs.guarded = 0;
        unsigned lengths[approachLimit] = {}, entries[approachLimit] = {}, ways = 0;
        for (unsigned pass = 0; pass < 2 && ways == 0; ++pass) { // the rival keepers; without one the heroes
            unsigned players = 0;
            for (CPlayer *player = static_cast<CPlayer *>(dk2::sceneObjects[computer.cplayer->plist->allocatedList]);
                 player && players < 32 && ways < approachLimit;
                 player = static_cast<CPlayer *>(dk2::sceneObjects[player->nextIdx]), ++players) {
                const bool heroes = player->f0_tagId == dk2::g_goodPlayerId;
                if (player->f0_tagId == tag || heroes != (pass == 1) || !computer.cplayer->fun_4BF390(player->f0_tagId))
                    continue;
                if (!heroes && (player->status == 1 || player->status == 3)) continue; // the keeper has lost
                const CRoom *const from = nearestRoomOf(*player, heroes ? uint8_t(0) : uint8_t(5), heartX, heartY);
                if (!from) continue;
                const uint32_t centre = load32(&from->centrePos);
                const int x = int(centre & 0xFFFF), y = int(centre >> 16);
                if (x <= 0 || y <= 0 || x >= width || y >= height) continue;
                uint32_t cost = 0;
                const unsigned length = aao::recon::planRoute(approachGround, unsigned(width), unsigned(height), index(x, y),
                    index(heartX, heartY), costs, approachPath[ways], approachTiles, cost);
                if (!length) continue;
                unsigned entry = 0;
                while (entry < length && approachGround[approachPath[ways][entry]] != uint8_t(aao::recon::RouteGround::OwnFloor))
                    ++entry;
                if (entry == length) continue;
                entries[ways] = entry;
                lengths[ways++] = length;
            }
        }
        rivals = ways;
        const int reach = int(use.guardSiteDistance);
        const auto open = [&](int x, int y) {
            if (x < 0 || y < 0 || x >= width || y >= height) return false;
            const auto ground = approachGround[index(x, y)];
            return ground == uint8_t(aao::recon::RouteGround::OwnFloor) || ground == uint8_t(aao::recon::RouteGround::OpenGround);
        };
        for (unsigned way = 0; way < ways; ++way)
            for (unsigned i = entries[way]; i < lengths[way]; ++i) {
                const int x = int(approachPath[way][i] % unsigned(width)), y = int(approachPath[way][i] / unsigned(width));
                if (approachGround[index(x, y)] != uint8_t(aao::recon::RouteGround::OwnFloor)) continue;
                unsigned approaches = 0;
                for (unsigned other = 0; other < ways; ++other)
                    for (unsigned k = entries[other]; k < lengths[other]; ++k) {
                        const int dx = int(approachPath[other][k] % unsigned(width)) - x;
                        const int dy = int(approachPath[other][k] / unsigned(width)) - y;
                        if (dx * dx + dy * dy > reach * reach) continue;
                        ++approaches;
                        break;
                    }
                unsigned across = 1, along = 1; // the open width through the tile, each way
                for (int step = 1; step < int(aao::recon::guardWideOpen) && open(x + step, y); ++step) ++across;
                for (int step = 1; step < int(aao::recon::guardWideOpen) && open(x - step, y); ++step) ++across;
                for (int step = 1; step < int(aao::recon::guardWideOpen) && open(x, y + step); ++step) ++along;
                for (int step = 1; step < int(aao::recon::guardWideOpen) && open(x, y - step); ++step) ++along;
                bool crossing = false;
                for (unsigned back = 1; back <= 3 && back <= i && !crossing; ++back) {
                    const unsigned before = approachPath[way][i - back];
                    const unsigned roomId = mapElementAt(computer.world, before % unsigned(width),
                        before / unsigned(width))->_roomIdFFF & 0xFFF;
                    const CRoom *const room = roomId ? roomObject(roomId) : nullptr;
                    crossing = approachGround[before] == uint8_t(aao::recon::RouteGround::Water) ||
                        approachGround[before] == uint8_t(aao::recon::RouteGround::Lava) || (room && bridgeRoom(room->typeId));
                }
                const int value = aao::recon::guardSiteValue(use, approaches, i - entries[way], across < along ? across : along,
                    crossing);
                unsigned at = goal.count; // the tile's own entry, else a free one, else the entry of the least value
                for (unsigned k = 0; k < goal.count && at == goal.count; ++k)
                    if (goal.points[k].x == x && goal.points[k].y == y) at = k;
                if (at == goal.count && goal.count < SiteGoal::pointLimit) {
                    ++goal.count;
                } else {
                    if (at == goal.count) {
                        at = 0;
                        for (unsigned k = 1; k < goal.count; ++k)
                            if (goal.points[k].value < goal.points[at].value) at = k;
                    }
                    if (goal.points[at].value >= value) continue;
                }
                goal.points[at].x = x;
                goal.points[at].y = y;
                goal.points[at].value = value;
            }
        return goal.count;
    }

    // Hands the plot of a room of `area` tiles to the native plot dig (task phase 2) when the search finds one for the goal.
    bool startRoomAt(MyComputerPlayer &computer, const aao::recon::Use &use, uint8_t type, unsigned area, SiteGoal &goal,
                     int heartX, int heartY) {
        const uint8_t tokenBefore = uint8_t(computer.currentRoomToBuild), areaBefore = computer.defaultRoomSize;
        uint8_t plan[planSize];
        std::memcpy(plan, raw(computer) + planOffset, planSize);
        const auto development = use.memory->development(computer);
        computer.currentRoomToBuild = type;
        computer.defaultRoomSize = uint8_t(area);
        siteGoal = &goal;
        const bool found = searchExtendedSite(computer, use, use.guardConnectionTiles, heartX, heartY, nullptr);
        siteGoal = nullptr;
        computer.defaultRoomSize = areaBefore;
        if (found) {
            developmentRan(computer, use, true);
            return true;
        }
        std::memcpy(raw(computer) + planOffset, plan, planSize);
        computer.currentRoomToBuild = tokenBefore;
        use.memory->development(computer) = development;
        return false;
    }

    constexpr uint8_t guardRoomType = 9, hatcheryType = 4;

    // [defence.guard_room]. The Guard Room itself is a room of the common controls (the room order, [rooms.size], the
    // price test of room planning) and gets its site from guardRoomSite. This step,
    // when the task slot is free and every check_interval_ticks, only builds the Lair and the Hatchery beside a Guard Room
    // that stands farther than heart_distance from the Heart, at their whole price, and records the Guard Rooms standing.
    bool startGuardSupport(MyComputerPlayer &computer, const aao::recon::Use &use) {
        if (!use.guardRooms || !use.memory || ((computer.flags >> 22) & 0xF) != 0) return false;
        auto &state = use.memory->development(computer).guardRoom;
        const uint32_t now = computer.world->getGameTick();
        if (state.known && now >= state.tick && now - state.tick < use.guardCheckTicks) return false;
        state.known = true;
        state.tick = now;
        if (!use.freeRoomTiles && use.memory->plot(computer).held) return false; // an unfinished plot goes first
        const uint32_t owned = ownRoomTypes(computer);
        if (!((owned >> 5) & 1)) return false;
        int heartX, heartY;
        heartTile(computer, heartX, heartY);
        static SiteGoal goal;

        // May the keeper build the room now: available and its whole price there.
        const auto affordable = [&](uint8_t type, unsigned area, const char *room) {
            if (computer.cplayer->fun_4BAB20(type) != 3) return false;
            const uint32_t price = tilePrice(computer, type) * area;
            if (uint32_t(computer.cplayer->money) >= price) return true;
            report(computer, use, "CONSTRUCTION_POLICY", "GUARD_SUPPORT_WAITS_FOR_GOLD", true, type,
                "policy=guard_room room=%s price=%u money=%d", room, price, int(computer.cplayer->money));
            return false;
        };

        unsigned rooms = 0, walked = 0;
        for (CRoom *room = roomObject(computer.cplayer->roomList); room && walked < roomWalkLimit;
             room = roomObject(room->playerRoomListNodeY), ++walked) {
            if (room->typeId != guardRoomType || model::roomDestroyed(*room)) continue;
            ++rooms;
            const uint32_t centre = load32(&room->centrePos);
            const int x = int(centre & 0xFFFF), y = int(centre >> 16);
            const unsigned distance = tiles(uint32_t((x - heartX) * (x - heartX) + (y - heartY) * (y - heartY)));
            if (distance <= use.guardHeartDistance) continue;
            const struct { uint8_t type; unsigned area; const char *name; } supports[] = {
                {uint8_t(lairType), use.guardLairTiles, "lair"}, {hatcheryType, use.guardHatcheryTiles, "hatchery"}};
            for (const auto &support : supports) {
                if (!support.area) continue;
                bool there = false;
                unsigned others = 0;
                for (CRoom *other = roomObject(computer.cplayer->roomList); other && others < roomWalkLimit && !there;
                     other = roomObject(other->playerRoomListNodeY), ++others) {
                    if (other->typeId != support.type || model::roomDestroyed(*other)) continue;
                    const uint32_t at = load32(&other->centrePos);
                    const int dx = int(at & 0xFFFF) - x, dy = int(at >> 16) - y, reach = int(use.guardSupportDistance) + 1;
                    there = dx * dx + dy * dy <= reach * reach;
                }
                if (there || !affordable(support.type, support.area, support.name)) continue;
                goal.count = 1;
                goal.points[0].x = x;
                goal.points[0].y = y;
                goal.points[0].value = 0;
                goal.distance = use.guardSupportDistance;
                goal.keepWalls = true;
                const bool started = startRoomAt(computer, use, support.type, support.area, goal, heartX, heartY);
                report(computer, use, "CONSTRUCTION_POLICY", started ? "GUARD_SUPPORT_STARTED" : "GUARD_SUPPORT_NO_SITE", !started,
                    support.type, "policy=guard_room room=%s tiles=%u x=%u y=%u guard_x=%d guard_y=%d heart_distance=%u",
                    support.name, support.area, started ? unsigned(computer.digRoomAtX) : 0u,
                    started ? unsigned(computer.digRoomAtY) : 0u, x, y, distance);
                if (started) return true;
            }
        }
        if (rooms != state.rooms) {
            report(computer, use, "CONSTRUCTION_POLICY", rooms > state.rooms ? "GUARD_ROOM_STANDS" : "GUARD_ROOM_LOST", false, 0,
                "policy=guard_room rooms=%u before=%u", rooms, state.rooms);
            state.rooms = rooms;
        }
        return false;
    }

    // [defence.guard_room] strategic_placement. The site of a Guard Room that room planning
    // builds (the room order, or a creature's request), asked by the heart-centred site selection before its own search:
    // the plot of the configured area ([rooms.size] guard_room, both orientations of a rectangle) within site_distance of
    // the most valuable approach point (approachPoints) that has one. Only a full-size plot is taken here. Without one
    // the common search serves the room as any other (full-size sites near the dungeon, then farther ones, a smaller room
    // last), and for check_interval_ticks this search is not repeated. True: the plot is handed to the plot dig.
    bool guardRoomSite(MyComputerPlayer &computer, const aao::recon::Use &use, int heartX, int heartY) {
        if (!use.guardRooms || !use.memory || computer.currentRoomToBuild != guardRoomType) return false;
        auto &state = use.memory->development(computer).guardRoom;
        const uint32_t now = computer.world->getGameTick();
        if (state.noSite && now >= state.noSiteTick && now - state.noSiteTick < use.guardCheckTicks) return false;
        const auto noSite = [&] {
            state.noSite = true;
            state.noSiteTick = now;
        };
        static SiteGoal goal;
        const unsigned area = computer.defaultRoomSize;
        unsigned rivals = 0, walked = 0, rooms = 0;
        if (!approachPoints(computer, use, heartX, heartY, goal, rivals)) {
            report(computer, use, "CONSTRUCTION_POLICY", "GUARD_ROOM_NO_APPROACH", true, 0,
                "policy=guard_room approaches=%u then=common_search", rivals);
            noSite();
            return false;
        }
        // A second Guard Room covers another approach: no point near one that stands.
        for (CRoom *room = roomObject(computer.cplayer->roomList); room && walked < roomWalkLimit;
             room = roomObject(room->playerRoomListNodeY), ++walked) {
            if (room->typeId != guardRoomType || model::roomDestroyed(*room)) continue;
            ++rooms;
            const uint32_t centre = load32(&room->centrePos);
            const int reach = 2 * int(use.guardSiteDistance);
            unsigned kept = 0;
            for (unsigned i = 0; i < goal.count; ++i) {
                const int dx = goal.points[i].x - int(centre & 0xFFFF), dy = goal.points[i].y - int(centre >> 16);
                if (dx * dx + dy * dy > reach * reach) goal.points[kept++] = goal.points[i];
            }
            goal.count = kept;
        }
        goal.distance = use.guardSiteDistance;
        goal.keepWalls = true;
        goal.taken = 0;
        siteTally = {};
        if (goal.count) ++state.searches; // diagnostics only: makes a repeated NO_SITE a record of its own
        const bool started = goal.count && startRoomAt(computer, use, guardRoomType, area, goal, heartX, heartY);
        const auto &point = goal.points[goal.taken];
        const int dx = point.x - heartX, dy = point.y - heartY;
        // Diagnostics only: without a site, the best points (x:y:value, up to
        // three) and why the plots in their reach were turned down in the search's last pass (siteTally).
        char more[360] = "";
        if (!started) {
            unsigned order[SiteGoal::pointLimit];
            for (unsigned i = 0; i < goal.count; ++i) order[i] = i;
            const unsigned shown = goal.count < 3 ? goal.count : 3;
            for (unsigned i = 0; i < shown; ++i)
                for (unsigned j = i + 1; j < goal.count; ++j)
                    if (goal.points[order[j]].value > goal.points[order[i]].value) {
                        const unsigned kept = order[i];
                        order[i] = order[j];
                        order[j] = kept;
                    }
            char points[64] = "none", why[256] = "none";
            size_t used = 0;
            for (unsigned i = 0; i < shown && used < sizeof(points); ++i) {
                const auto &at = goal.points[order[i]];
                const int written = std::snprintf(points + used, sizeof(points) - used, "%s%d:%d:%d", i ? "," : "", at.x,
                    at.y, at.value);
                if (written < 0) break;
                used += size_t(written);
            }
            used = 0;
            for (unsigned which = WhyRoom; which < WhyCount && used < sizeof(why); ++which) {
                if (!siteTally.why[which]) continue;
                const int written = std::snprintf(why + used, sizeof(why) - used, "%s%s:%u", used ? "," : "",
                    siteWhyNames[which], siteTally.why[which]);
                if (written < 0) break;
                used += size_t(written);
            }
            std::snprintf(more, sizeof(more), " best_points=%s plots_in_reach=%u rejected=%s", points, siteTally.inReach,
                why);
        }
        report(computer, use, "CONSTRUCTION_POLICY", started ? "GUARD_ROOM_STARTED" : "GUARD_ROOM_NO_SITE", !started, 0,
            "policy=guard_room room=guard_room tiles=%u approaches=%u points=%u standing=%u x=%u y=%u point_x=%d point_y=%d "
            "point_value=%d heart_distance=%u searches=%u then=%s%s",
            area, rivals, goal.count, rooms, started ? unsigned(computer.digRoomAtX) : 0u,
            started ? unsigned(computer.digRoomAtY) : 0u, started ? point.x : 0, started ? point.y : 0,
            started ? point.value : 0, started ? tiles(uint32_t(dx * dx + dy * dy)) : 0u, state.searches,
            started ? "plot_dig" : "common_search", more);
        if (started) state.noSite = false;
        else noSite();
        return started;
    }

    // [economy.local_treasury] near_heart_distance. A new Treasury is wanted beside a gem seam that has a tile within the
    // distance of the Heart and no Treasury of the keeper beside it.
    bool treasuryBesideGold(MyComputerPlayer &computer, const aao::recon::Use &use, int heartX, int heartY) {
        if (!use.nearGoldDistance || !use.memory || computer.currentRoomToBuild != treasuryType) return false;
        const int width = int(computer.world->cmap.width), height = int(computer.world->cmap.height);
        if (width <= 2 || height <= 2 || width > int(siteSide) || height > int(siteSide)) return false;
        static uint8_t gold[siteSide * siteSide]; // 1: a gem tile of a seam that wants a Treasury, 2: of a served one
        std::memset(gold, 0, size_t(width) * size_t(height));
        const auto index = [&](int x, int y) { return size_t(y) * size_t(width) + size_t(x); };
        const int distance = int(use.nearGoldDistance);
        const unsigned tag = computer.cplayer->f0_tagId;
        uint32_t *const seam = siteQueue[0]; // free until the passages are measured
        bool wanted = false;
        for (int y = heartY - distance; y <= heartY + distance; ++y)
            for (int x = heartX - distance; x <= heartX + distance; ++x) {
                if (x < 0 || y < 0 || x >= width || y >= height || gold[index(x, y)]) continue;
                if ((x - heartX) * (x - heartX) + (y - heartY) * (y - heartY) > distance * distance) continue;
                if (terrainAt(computer.world, uint32_t(x), uint32_t(y)) != gemTerrain) continue;
                unsigned size = 0;
                bool served = false;
                gold[index(x, y)] = 2;
                seam[size++] = uint32_t(y) << 16 | uint32_t(x);
                for (unsigned next = 0; next < size; ++next)
                    for (const auto &step : plotSideSteps) {
                        const int nx = int(seam[next] & 0xFFFF) + step[0], ny = int(seam[next] >> 16) + step[1];
                        if (nx < 0 || ny < 0 || nx >= width || ny >= height) continue;
                        const dk2::MyMapElement *const element = mapElementAt(computer.world, uint32_t(nx), uint32_t(ny));
                        if (element->arr6DA4A8_idx == gemTerrain) {
                            if (gold[index(nx, ny)]) continue;
                            gold[index(nx, ny)] = 2;
                            seam[size++] = uint32_t(ny) << 16 | uint32_t(nx);
                        } else if (unsigned(uint16_t(element->_playerIdFFF) & 0xFFF) == tag) {
                            const unsigned roomId = element->_roomIdFFF & 0xFFF;
                            const CRoom *const room = roomId ? roomObject(roomId) : nullptr;
                            served = served || (room && room->typeId == treasuryType && !model::roomDestroyed(*room));
                        }
                    }
                if (served) continue;
                wanted = true;
                for (unsigned i = 0; i < size; ++i) gold[index(int(seam[i] & 0xFFFF), int(seam[i] >> 16))] = 1;
            }
        if (!wanted) return false;
        for (size_t i = 0; i < size_t(width) * size_t(height); ++i) gold[i] = gold[i] == 1;
        return takeExtendedSite(computer, use, use.nearGoldDistance, heartX, heartY, gold);
    }

    // [economy] remark_infinite_gold. The marks of infinite gold are lost with the native untag of gold marks (message
    // 42 for a Treasury, the untag counter), and a Treasury beside a seam is not built by a route that marks it.
    void remarkGems(MyComputerPlayer &computer, const aao::recon::Use &use, const uint32_t *seam, size_t seamSize,
                    unsigned &marks) {
        constexpr unsigned marksPerCheck = 4;
        if (!use.remarkInfiniteGold) return;
        CPlayer *const player = computer.cplayer;
        for (size_t i = 0; i < seamSize && marks < marksPerCheck; ++i) {
            const int x = int(seam[i] & 0xFFFF), y = int(seam[i] >> 16);
            if (taskOn(computer, x, y)) continue;
            bool beside = false;
            for (const auto &step : plotSideSteps) {
                const int nx = x + step[0], ny = y + step[1];
                beside = beside || (inMap(computer, nx, ny) && !(terrainFlags(computer, nx, ny) & 0x181) &&
                    ownerAt(computer.world, uint32_t(nx), uint32_t(ny)) == player->f0_tagId);
            }
            if (!beside || miningThreatened(computer, use, x, y) || coverRefuses(computer, use, x, y)) continue;
            if (miningRelieved(computer, use, x, y)) return; // the relief is not undone by a new mark
            if (uint32_t(0x1F4u - player->taskStack->numberOfFreeTasks) >= 0x1C2u) return;
            if (issueDig(computer.world, uint32_t(y) << 16 | uint32_t(x), player->f0_tagId) == 0) return;
            ++marks;
            report(computer, use, "ECONOMY_CORRECTION", "INFINITE_GOLD_MARKED", true, unsigned(y) << 16 | unsigned(x),
                "policy=remark_infinite_gold tile_x=%d tile_y=%d", x, y);
        }
    }

    // [rooms.placement] heart_centred: task phase 1 under the policy. The native search 005012A0 is asked from the
    // centre of every room of the keeper (the Dungeon Heart is one) in each of its four directions; of the sites it
    // accepts the one whose centre is nearest the Heart is taken (chooseHeartSite), and the plot dig (phase 2) starts,
    // as after a native search that found a site. Rooms that are no centre of the dungeon are asked only when no other
    // room gives a site: a preference, not a radius. Without any site the room is given up, as the native search gives
    // it up after its last direction. The search itself, its gap and openness rules and the build area are unchanged;
    // nothing is drawn from the random sequence.
    char heartCentredSiteSelection(MyComputerPlayer &computer, char actionsLeft, const aao::recon::Use &use) {
        using Placement = aao::recon::Memory::Placement;
        const char budgetAfter = char(actionsLeft - 1);
        const uint32_t side = dk2::asm_fast_sqrt(computer.defaultRoomSize);
        int heartX, heartY;
        heartTile(computer, heartX, heartY);
        // [economy.local_treasury] near_heart_distance: a Treasury goes beside infinite gold first.
        if (treasuryBesideGold(computer, use, heartX, heartY)) return budgetAfter;
        // [defence.guard_room] strategic_placement: a Guard Room at an approach first; without
        // one, the search below, as for every room (full-size sites, then farther ones, a smaller one last).
        if (guardRoomSite(computer, use, heartX, heartY)) return budgetAfter;
        const uint32_t flags = computer.flags;
        SitePlan initial;
        std::memcpy(initial.bytes, raw(computer) + planOffset, planSize);
        static SitePlan plans[siteLimit];
        static uint32_t distances[siteLimit];
        // [rooms.placement] full_size_sites: the plot the configuration asks for (plotSides) and the sites of the native
        // search that are smaller. A smaller site is kept aside for the last resort.
        unsigned fullShort = 0, fullLong = 0;
        aao::recon::plotSides(computer.defaultRoomSize, fullShort, fullLong);
        const bool fullSize = use.fullSizeSites && use.memory != nullptr && fullShort != 0;
        SitePlan smaller;
        uint32_t smallerDistance = 0;
        unsigned smallerSites = 0, smallerTiles = 0;
        unsigned sites = 0, starts = 0;
        for (int pass = 0; pass < 2 && sites == 0; ++pass) {
            unsigned walked = 0;
            for (CRoom *room = roomObject(computer.cplayer->roomList); room && walked < roomWalkLimit;
                 room = roomObject(room->playerRoomListNodeY), ++walked) {
                const uint8_t type = room->typeId;
                if (model::roomDestroyed(*room) || bridgeRoom(type) || remoteRoom(type) != (pass == 1)) continue;
                ++starts;
                const uint32_t start = load32(&room->centrePos);
                for (uint32_t direction = 0; direction < 4 && sites < siteLimit; ++direction) {
                    computer.flags = (flags & ~0x300u) | (direction << 8);
                    if (!aao::recon::roomSiteSearch(computer, int(start), int(computer.defaultRoomSize), char(side)))
                        continue;
                    if (!plannedPlotUsable(computer, use)) continue; // [rooms.placement] validate_plots
                    // Twice the offset of the plot's centre from the Heart, so that an even side keeps its half tile.
                    const int dx = 2 * int(computer.digRoomAtX) + int(computer.digDX) * (int(computer.maxX) - 1) - 2 * heartX;
                    const int dy = 2 * int(computer.digRoomAtY) + int(computer.digDY) * (int(computer.maxY) - 1) - 2 * heartY;
                    const unsigned plotTiles = unsigned(int(int8_t(computer.maxX)) * int(int8_t(computer.maxY)));
                    if (fullSize && plotTiles < fullShort * fullLong) { // the nearest smaller site
                        if (!smallerSites++ || uint32_t(dx * dx + dy * dy) < smallerDistance) {
                            std::memcpy(smaller.bytes, raw(computer) + planOffset, planSize);
                            smallerDistance = uint32_t(dx * dx + dy * dy);
                            smallerTiles = plotTiles;
                        }
                        continue;
                    }
                    std::memcpy(plans[sites].bytes, raw(computer) + planOffset, planSize);
                    distances[sites++] = uint32_t(dx * dx + dy * dy);
                }
            }
        }
        computer.flags = flags;
        const int chosen = aao::recon::chooseHeartSite(distances, sites);
        if (chosen < 0) {
            std::memcpy(raw(computer) + planOffset, initial.bytes, planSize);
            // [rooms.placement] extended_connection_tiles: a site a short passage joins to the dungeon.
            if (use.extendedConnectionTiles && use.memory &&
                takeExtendedSite(computer, use, use.extendedConnectionTiles, heartX, heartY, nullptr))
                return budgetAfter;
            // Before any smaller room, the search goes as far as
            // far_connection_tiles: distant ground of the keeper, ground to dig, a site at the end of a long corridor.
            if (fullSize && use.farConnectionTiles > use.extendedConnectionTiles &&
                takeExtendedSite(computer, use, use.farConnectionTiles, heartX, heartY, nullptr)) {
                report(computer, use, "CONSTRUCTION_POLICY", "FULL_SIZE_SITE_FAR", false, 0,
                    "policy=full_size_sites token=%u area=%u x=%u y=%u width=%d height=%d smaller_sites=%u limit=%u",
                    unsigned(computer.currentRoomToBuild), unsigned(computer.defaultRoomSize),
                    unsigned(computer.digRoomAtX), unsigned(computer.digRoomAtY), int(int8_t(computer.maxX)),
                    int(int8_t(computer.maxY)), smallerSites, use.farConnectionTiles);
                return budgetAfter;
            }
            if (smallerSites) { // the last resort: the room keeps its configured size as the aim of [rooms.upkeep]
                std::memcpy(raw(computer) + planOffset, smaller.bytes, planSize);
                report(computer, use, "CONSTRUCTION_POLICY", "FULL_SIZE_SITE_NOT_FOUND", false, 0,
                    "policy=full_size_sites token=%u area=%u wanted_tiles=%u plot_tiles=%u x=%u y=%u smaller_sites=%u "
                    "searched_tiles=%u why=NO_FULL_SIZE_PLOT_IN_REACH", unsigned(computer.currentRoomToBuild),
                    unsigned(computer.defaultRoomSize), fullShort * fullLong, smallerTiles, unsigned(computer.digRoomAtX),
                    unsigned(computer.digRoomAtY), smallerSites,
                    use.farConnectionTiles > use.extendedConnectionTiles ? use.farConnectionTiles : use.extendedConnectionTiles);
                use.memory->placement(computer, Placement::SiteNearHeart, computer.currentRoomToBuild, computer.digRoomAtX,
                    computer.digRoomAtY, tiles(smallerDistance / 4), smallerSites, starts);
                computer.taskTimeCounter = 0;
                computer.flags = (computer.flags & 0xFCBFFFFF) | 0x800000; // phase 2, as after a site
                return budgetAfter;
            }
            if (use.memory)
                use.memory->placement(computer, Placement::NoSite, computer.currentRoomToBuild, 0, 0, 0, 0, starts);
            computer.taskTimeCounter = 0;
            computer.flags &= 0xFC3FFFFF; // as 004FCE70 gives a room up
            return 0;
        }
        std::memcpy(raw(computer) + planOffset, plans[chosen].bytes, planSize);
        if (use.memory)
            use.memory->placement(computer, Placement::SiteNearHeart, computer.currentRoomToBuild, computer.digRoomAtX,
                computer.digRoomAtY, tiles(distances[chosen] / 4), sites, starts);
        computer.taskTimeCounter = 0;
        computer.flags = (computer.flags & 0xFCBFFFFF) | 0x800000; // as 004FCE70 after a site: phase 2
        return budgetAfter;
    }

    // [economy.local_treasury]. A deposit the keeper works needs a Treasury of its own when no Treasury of the keeper
    // is within min_distance walking tiles of it:
    //   1. the walking distance from the keeper's Treasury tiles, breadth first over ground an Imp walks (not solid, not
    //      lava), up to min_distance. Without any Treasury nothing is built: the first Treasury is room planning's;
    //   2. the anchors: the keeper's own open tiles without a room beside a gold or gem tile that the walk did not
    //      reach. A gold tile counts when its deposit has min_deposit_tiles gold tiles within the mining area;
    //   3. for an anchor, the plot (chooseTreasuryPlot) on a window of ground around it: tiles of the keeper without a
    //      room on which the engine accepts a Treasury tile (world slot 0x22C, the tile build's own test). Nothing is
    //      dug: the plot lies on ground the Imps have claimed, a corridor strip included. Where no rectangle has
    //      max_tiles, the irregular plot (chooseTreasuryShape) on a wider window
    //      is taken when it has more tiles than the best rectangle: a bent corridor, a strip of 1 x 9;
    //   4. gems go before gold, then the larger plot, then the larger deposit. The keeper must hold the price of the
    //      plot (no free tile is asked for), and a remembered unfinished plot is not displaced;
    //   5. the plot is handed to the native tile build (task phase 3) with the Treasury token.
    // A local Treasury is never grown by this step, and under the policy an expansion request goes to the Treasury
    // nearest the Heart, so max_tiles holds for its whole life. The next check finds the deposit served.
    constexpr unsigned anchorLimit = 64;

    bool openOwnGround(MyComputerPlayer &computer, int x, int y) {
        if (!inMap(computer, x, y)) return false;
        const dk2::MyMapElement *const element = mapElementAt(computer.world, uint32_t(x), uint32_t(y));
        if (unsigned(uint16_t(element->_playerIdFFF) & 0xFFF) != computer.cplayer->f0_tagId) return false;
        if (element->_roomIdFFF & 0xFFF) return false;
        return (terrainFlags(computer, x, y) & 0x181) == 0; // not solid, not water, not lava
    }

    bool startLocalTreasury(MyComputerPlayer &computer, const aao::recon::Use &use, bool probe) {
        using Treasury = aao::recon::Memory::Treasury;
        const int width = computer.world->cmap.width, height = computer.world->cmap.height;
        if (width <= 0 || height <= 0 || width > 512 || height > 512) return false;
        if (!use.freeRoomTiles && use.memory->plot(computer).held) return false;
        const unsigned tag = computer.cplayer->f0_tagId;
        static constexpr int steps[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
        // Fixed buffers, as surveyMap: 0xFFFF marks a tile the walk did not reach.
        static uint16_t reached[512 * 512];
        static uint32_t queue[512 * 512];
        std::memset(reached, 0xFF, size_t(width) * size_t(height) * sizeof(reached[0]));
        size_t head = 0, tail = 0;
        for (int y = 0; y < height; ++y)
            for (int x = 0; x < width; ++x) {
                const dk2::MyMapElement *const element = mapElementAt(computer.world, uint32_t(x), uint32_t(y));
                const unsigned roomId = element->_roomIdFFF & 0xFFF;
                if (!roomId || unsigned(uint16_t(element->_playerIdFFF) & 0xFFF) != tag) continue;
                const CRoom *const room = roomObject(roomId);
                if (!room || room->typeId != treasuryType || model::roomDestroyed(*room)) continue;
                reached[size_t(y) * size_t(width) + size_t(x)] = 0;
                queue[tail++] = uint32_t(y) << 16 | uint32_t(x);
            }
        if (tail == 0) return false;
        while (head < tail) {
            const int x = int(queue[head] & 0xFFFF), y = int(queue[head] >> 16);
            ++head;
            const unsigned distance = reached[size_t(y) * size_t(width) + size_t(x)];
            if (distance >= use.localTreasuryMinDistance) continue;
            for (const auto &step : steps) {
                const int nx = x + step[0], ny = y + step[1];
                if (nx < 0 || ny < 0 || nx >= width || ny >= height) continue;
                uint16_t &mark = reached[size_t(ny) * size_t(width) + size_t(nx)];
                if (mark != 0xFFFF || (terrainFlags(computer, nx, ny) & 0x101)) continue;
                mark = uint16_t(distance + 1);
                queue[tail++] = uint32_t(ny) << 16 | uint32_t(nx);
            }
        }

        // The window: a square around the anchor that holds every plot of max_tiles that touches it.
        unsigned reach = 1;
        while (reach * reach < use.localTreasuryMaxTiles) ++reach;
        if (reach > 5) reach = 5;
        const unsigned side = 2 * reach + 1;
        const int radius = int(use.miningRadius);
        struct Choice {
            bool found = false, infinite = false, irregular = false;
            unsigned area = 0, deposit = 0, x = 0, y = 0, width = 0, height = 0, depositX = 0, depositY = 0;
            uint32_t rows[aao::recon::treasuryShapeSide] = {};
        } best;
        // The wider window of the irregular plot: every tile a plot of max_tiles that begins at the anchor can reach.
        constexpr unsigned shapeSide = aao::recon::treasuryShapeSide;
        unsigned shapeReach = use.localTreasuryMaxTiles > 1 ? use.localTreasuryMaxTiles - 1 : 1;
        if (shapeReach > shapeSide / 2) shapeReach = shapeSide / 2;
        const unsigned wide = 2 * shapeReach + 1;
        bool ground = true; // false once an anchor had no plot
        unsigned anchors = 0, blockedX = 0, blockedY = 0;
        for (int y = 0; y < height && anchors < anchorLimit; ++y) {
            for (int x = 0; x < width && anchors < anchorLimit; ++x) {
                const uint8_t terrain = terrainAt(computer.world, uint32_t(x), uint32_t(y));
                if (terrain != finiteGoldTerrain && terrain != gemTerrain) continue;
                const bool infinite = terrain == gemTerrain;
                // A tile under fire is no tile of the Treasury of a gem seam.
                const auto exposed = [&](int tx, int ty) { return infinite && coverExposed(computer, use, tx, ty); };
                int anchorX = -1, anchorY = -1;
                for (const auto &step : steps) {
                    const int nx = x + step[0], ny = y + step[1];
                    if (!openOwnGround(computer, nx, ny) || exposed(nx, ny)) continue;
                    if (reached[size_t(ny) * size_t(width) + size_t(nx)] != 0xFFFF) continue; // a Treasury is near
                    anchorX = nx;
                    anchorY = ny;
                    break;
                }
                if (anchorX < 0) continue;
                unsigned deposit = 0;
                for (int ty = y - radius; ty <= y + radius; ++ty)
                    for (int tx = x - radius; tx <= x + radius; ++tx)
                        if (tx >= 0 && ty >= 0 && tx < width && ty < height &&
                            terrainAt(computer.world, uint32_t(tx), uint32_t(ty)) == terrain)
                            ++deposit;
                if (!infinite && deposit < use.localTreasuryMinDepositTiles) continue;
                ++anchors;
                uint8_t usable[11 * 11];
                for (unsigned wy = 0; wy < side; ++wy)
                    for (unsigned wx = 0; wx < side; ++wx) {
                        const int tx = anchorX - int(reach) + int(wx), ty = anchorY - int(reach) + int(wy);
                        usable[wy * side + wx] = openOwnGround(computer, tx, ty) && !exposed(tx, ty) &&
                            computer.world->v_sub_509280(tx, ty, int16_t(tag), int(treasuryType)) != 0;
                    }
                aao::recon::TreasuryPlot plot;
                const bool rectangle = aao::recon::chooseTreasuryPlot(usable, side, reach, reach,
                    use.localTreasuryMaxTiles, use.localTreasuryMinTiles, plot);
                unsigned area = rectangle ? unsigned(plot.width) * plot.height : 0;
                // The irregular plot, where the rectangle is not already max_tiles.
                static uint8_t wideUsable[shapeSide * shapeSide], shapeTiles[shapeSide * shapeSide];
                unsigned shapeCount = 0;
                if (area < use.localTreasuryMaxTiles) {
                    for (unsigned wy = 0; wy < wide; ++wy)
                        for (unsigned wx = 0; wx < wide; ++wx) {
                            const int tx = anchorX - int(shapeReach) + int(wx), ty = anchorY - int(shapeReach) + int(wy);
                            wideUsable[wy * wide + wx] = openOwnGround(computer, tx, ty) && !exposed(tx, ty) &&
                                computer.world->v_sub_509280(tx, ty, int16_t(tag), int(treasuryType)) != 0;
                        }
                    shapeCount = aao::recon::chooseTreasuryShape(wideUsable, wide, shapeReach, shapeReach,
                        use.localTreasuryMaxTiles, shapeTiles);
                }
                const bool irregular = shapeCount > area && shapeCount >= use.localTreasuryMinTiles;
                if (irregular) area = shapeCount;
                if (area == 0) {
                    if (ground) {
                        ground = false;
                        blockedX = unsigned(x);
                        blockedY = unsigned(y);
                    }
                    continue;
                }
                const bool better = !best.found || (infinite && !best.infinite) ||
                    (infinite == best.infinite && (area > best.area || (area == best.area && deposit > best.deposit)));
                if (!better) continue;
                best.found = true;
                best.infinite = infinite;
                best.irregular = irregular;
                best.area = area;
                best.deposit = deposit;
                if (irregular) {
                    unsigned x0 = wide, y0 = wide, x1 = 0, y1 = 0;
                    for (unsigned wy = 0; wy < wide; ++wy)
                        for (unsigned wx = 0; wx < wide; ++wx) {
                            if (!shapeTiles[wy * wide + wx]) continue;
                            if (wx < x0) x0 = wx;
                            if (wx > x1) x1 = wx;
                            if (wy < y0) y0 = wy;
                            if (wy > y1) y1 = wy;
                        }
                    best.x = unsigned(anchorX - int(shapeReach) + int(x0));
                    best.y = unsigned(anchorY - int(shapeReach) + int(y0));
                    best.width = x1 - x0 + 1;
                    best.height = y1 - y0 + 1;
                    for (unsigned wy = y0; wy <= y1; ++wy) {
                        uint32_t row = 0;
                        for (unsigned wx = x0; wx <= x1; ++wx)
                            if (shapeTiles[wy * wide + wx]) row |= 1u << (wx - x0);
                        best.rows[wy - y0] = row;
                    }
                } else {
                    best.x = unsigned(anchorX - int(reach) + int(plot.x));
                    best.y = unsigned(anchorY - int(reach) + int(plot.y));
                    best.width = plot.width;
                    best.height = plot.height;
                }
                best.depositX = unsigned(x);
                best.depositY = unsigned(y);
            }
        }
        if (!best.found) {
            if (!ground)
                use.memory->localTreasury(computer, Treasury::NoGround, 0, 0, 0, 0, 0, blockedX, blockedY, false, 0);
            return false;
        }
        const uint32_t price = tilePrice(computer, uint8_t(treasuryType)) * best.area;
        if (uint32_t(computer.cplayer->money) < price) {
            use.memory->localTreasury(computer, Treasury::WaitsForGold, best.x, best.y, best.width, best.height,
                best.area, best.depositX, best.depositY, best.infinite, price);
            return false;
        }
        if (probe) return true;
        // The irregular plot is remembered for the tile build; a rectangle needs no shape.
        aao::recon::Memory::TreasuryShape &shape = use.memory->treasuryShape(computer);
        shape = {};
        if (best.irregular) {
            shape.active = true;
            shape.x = uint16_t(best.x);
            shape.y = uint16_t(best.y);
            shape.width = uint8_t(best.width);
            shape.height = uint8_t(best.height);
            for (unsigned row = 0; row < best.height && row < aao::recon::treasuryShapeSide; ++row)
                shape.rows[row] = best.rows[row];
        }
        // The plot of the tile build 004FD2B0: the rectangle from its north-west corner, row first, steps +1.
        computer.currentRoomToBuild = uint8_t(treasuryType);
        computer.digRoomAtX = uint16_t(best.x);
        computer.digRoomAtY = uint16_t(best.y);
        computer.digRoomAtCurrentX = uint16_t(best.x);
        computer.digRoomAtCurrentY = uint16_t(best.y);
        computer.digDX = 1;
        computer.digDY = 1;
        computer.innerLoopXOrY = 1;
        computer.maxX = char(best.width);
        computer.maxY = char(best.height);
        computer.taskTimeCounter = 0;
        computer.flags = (computer.flags & 0xFC3FFFFF) | 0xC00000; // phase 3, the tile build
        use.memory->localTreasury(computer, Treasury::Started, best.x, best.y, best.width, best.height, best.area,
            best.depositX, best.depositY, best.infinite, price);
        return true;
    }

    // Keeper flags (+0): a fight is going on (8) and the Call to Arms is in use (0x80); bits 18 to 21 count the event
    // tasks (the answers to an attack).
    constexpr uint32_t fightGoingOn = 0x8, callToArmsInUse = 0x80, eventTaskCount = 0x3C0000;
    constexpr unsigned creatureWalkLimit = 2048;

    // The pick-up tests of 004FA8D0 after the anti-thrash rule (004FAA0E..004FAA76), and the state kind every pick-up
    // routine skips.
    bool expelLiftable(MyComputerPlayer &computer, CCreature &creature) {
        if (computer.cplayer->hasThingInHand(int16_t(model::tag(creature)))) return false;
        const uint32_t before = model::stateId(creature);
        if (before == model::stateDropped) return false; // 004FAA28
        if (creature.fun_48F350()) return false;
        const uint32_t state = model::stateId(creature);
        if (state == researcherRoomSkipStateA || state == researcherRoomSkipStateB) return false;
        if (model::stateKind(state) == stateKindNeverMoved) return false;
        return creature._belongsTo(int16_t(computer.cplayer->f0_tagId)) != 0;
    }
}

// [tick] sparring_is_no_fight. The tick's test of the keeper's fight flag (00500E8E, the flag's one reader) chooses
// between the fight branch 00503060 and the Imp creation. The fight branch clears the flag (00503070), walks the
// keeper's creatures and sets it again for every creature in a fight state (state group 0x16, 0050309D..005030AD), a
// sparring fighter of the Combat Pit included; everything else it does (the Call to Arms at the fighter's position,
// the spells) it does for such a creature. With a Combat Pit in use the flag therefore stands and the Imp creation is
// never reached.
//
// The tick asks this while the flag is set. True: the flag stands for sparring alone: at least one creature of the
// keeper is in a fight state, and no creature of the keeper fights an enemy by the shared classification
// (combatState; a fight without a readable target is a fight with an enemy unless the creature is a fighter of the
// Combat Pit). The tick then runs the Imp creation in place of the fight branch. The flag is not written: the fight
// branch would have cleared it and set it again for the same sparring creature, so it stands as it would natively and
// the question is asked again at the next tick. False, and the original tick: no creature in a fight state (the fight
// branch then only clears the flag, as natively), or any creature in a fight with an enemy (the fight branch runs for
// it, with its sparring creatures as natively). With the entry off the answer is always false.
bool aao::recon::sparringAlone(MyComputerPlayer &computer, const Use &use) {
    if (!use.sparringIsNoFight) return false;
    unsigned sparring = 0, walked = 0;
    for (CCreature *creature = model::firstCreature(*computer.cplayer); creature && walked < creatureWalkLimit;
         creature = model::nextOwned(*creature), ++walked) {
        const Combat state = combatState(computer, *creature, use, false);
        if (state == Combat::Hostile) return false; // a fight with an enemy: the original tick
        // Not in a fight with an enemy and in a fight state: it spars, whatever else it is marked for (the mark
        // of a Call to Arms answer can outlive its call). These are the creatures the fight branch sets the flag for.
        if (model::stateGroup(model::state(*creature)) == model::fightStateGroup) ++sparring;
    }
    if (!sparring) return false; // nobody the fight branch would set the flag for
    if (use.memory) use.memory->sparringNoFight(computer, sparring);
    return true; // sparring alone
}

// [creatures.expel]. One creature of a type a rule names is taken with the hand and dropped on the centre tile of one of
// the keeper's Portals, where it leaves the dungeon: the mechanism of the researcher room 004FA8D0, with its pick-up
// tests. A rule is the always list, or a type with rooms that must all exist (expelRuleApplies); a rule whose room is
// lost stops by itself, because the rooms are read at every check. Workers are not expelled. One action of the budget
// per creature taken; at most one creature per check.
//
// The keeper's fight flag (+0 bit 3) does not stop the step: the message handler sets it for every fight message, the
// sparring of the keeper's own Combat Pit included, so it stands for most of a match. Protection is per creature, by
// the shared classification (combatState): a creature that fights an enemy, answers the Call to Arms or belongs to the
// running operation is left; one that spars is not.
// A creature a rule names that cannot be taken now (a participant, the anti-thrash rule, a pick-up test) leaves the
// check uncounted (Memory::expelWaits), so the next call takes it as soon as it can be taken; check_interval_ticks
// spaces the checks after an expulsion and while no creature of a rule is there.
char aao::recon::expelCreatures(MyComputerPlayer &computer, char actionsLeft, const Use &use) {
    if (actionsLeft == 0 || !use.memory || !use.expels()) return actionsLeft;
    if (!use.memory->expelDue(computer, use.expelCheckTicks)) return actionsLeft;
    CRoom *portal = nullptr;
    unsigned walked = 0;
    for (CRoom *room = roomObject(computer.cplayer->roomList); room && walked < roomWalkLimit;
         room = roomObject(room->playerRoomListNodeY), ++walked) {
        if (model::roomDestroyed(*room)) continue;
        if (room->typeId == uint8_t(portalType)) {
            portal = room;
            break;
        }
        if (room->typeId == uint8_t(heroPortalType) && !portal) portal = room;
    }
    if (!portal) return actionsLeft;
    const uint32_t owned = ownRoomTypes(computer);
    walked = 0;
    for (CCreature *creature = model::firstCreature(*computer.cplayer); creature && walked < creatureWalkLimit;
         creature = model::nextOwned(*creature), ++walked) {
        if (model::isWorker(*model::definition(*creature))) continue;
        uint32_t rooms = 0;
        unsigned keep = 0, population = 0;
        if (!expulsionPending(computer, *creature, use, owned, rooms, &keep, &population)) continue;
        if (combatEngaged(combatState(computer, *creature, use))) { // sparring protects nobody
            use.memory->expelWaits(computer, model::tag(*creature), creature->typeId, Memory::ExpelWait::Participant);
            continue;
        }
        if (heldByAntiThrash(computer, *creature)) { // 004FA9F5
            use.memory->expelWaits(computer, model::tag(*creature), creature->typeId, Memory::ExpelWait::AntiThrash);
            continue;
        }
        if (!expelLiftable(computer, *creature)) {
            use.memory->expelWaits(computer, model::tag(*creature), creature->typeId, Memory::ExpelWait::NotLiftable);
            continue;
        }
        computer.cplayer->fun_4BFBD0(creature);
        computer.cplayer->takeThingInHand(model::tag(*creature));
        const bool held = computer.cplayer->hasThingInHand(int16_t(model::tag(*creature)));
        if (held) {
            dk2::Vec3i point = dropPointAt(*portal);
            uint16_t angle = 0;
            computer.cplayer->dropThingFromHand(&point, &angle);
        }
        use.memory->creatureExpelled(computer, model::tag(*creature), creature->typeId, rooms, held, keep, population);
        return char(actionsLeft - 1);
    }
    return actionsLeft;
}

// ---------------------------------------------------------------------------------------------------------------------
// [expansion.guarded_objectives]. An objective is guarded when hostile forces can interfere with reaching or taking
// it: a hostile creature that can walk to the target, or to a tile of the planned path outside the keeper's own floor,
// within guard_walk_tiles steps, or a hostile ranged device whose reach covers one of those tiles (objectiveGuards,
// with the planner at the end of this file). A guarded objective is a target only while the keeper is ready: the rooms
// of the three groups (every available room of the first, one available room of the second and of the third; the rule
// of a Portal stage, portalStageRoom), and combat creatures that number minimum_creatures, the minimum_creatures
// strongest of them averaging minimum_average_level (not the whole army's average, which a weak newcomer would
// lower). The army leaves out workers, creatures an expel rule names, creatures held in a Prison and unconscious
// ones. Nothing else of the keeper waits: room planning, training and the other objectives go on, and the room order is
// not changed for a waiting objective. The thresholds are this policy's own: no strength is compared.

bool aao::recon::guardedArmyReady(uint8_t *levels, unsigned count, unsigned minimumCreatures,
                                  unsigned minimumAverageLevel, unsigned &strongestSum) {
    strongestSum = 0;
    const unsigned asked = minimumCreatures ? minimumCreatures : count;
    if (count == 0 || count < asked) {
        for (unsigned i = 0; i < count; ++i) strongestSum += levels[i];
        return false;
    }
    for (unsigned i = 1; i < count; ++i) // the highest level first
        for (unsigned at = i; at > 0 && levels[at - 1] < levels[at]; --at) {
            const uint8_t level = levels[at];
            levels[at] = levels[at - 1];
            levels[at - 1] = level;
        }
    for (unsigned i = 0; i < asked; ++i) strongestSum += levels[i];
    return strongestSum >= minimumAverageLevel * asked;
}

bool aao::recon::keptArmyReady(uint8_t *levels, unsigned count, unsigned minimumCreatures,
                               unsigned minimumAverageLevel) {
    const unsigned asked = minimumCreatures ? minimumCreatures : 1;
    if (count < asked) return false;
    for (unsigned i = 1; i < count; ++i) // the highest level first
        for (unsigned at = i; at > 0 && levels[at - 1] < levels[at]; --at) {
            const uint8_t level = levels[at];
            levels[at] = levels[at - 1];
            levels[at - 1] = level;
        }
    unsigned sum = 0;
    for (unsigned i = 0; i < asked; ++i) sum += levels[i];
    return sum >= minimumAverageLevel * asked;
}

namespace {
    // The army count of the guarded objectives at a level (0: every level), shared with the attack readiness.
    void countArmy(MyComputerPlayer &computer, const aao::recon::Use &use, unsigned level, ArmyCount &army,
                   uint8_t *levels) {
        army = {};
        const uint32_t owned = ownRoomTypes(computer);
        const unsigned tag = computer.cplayer->f0_tagId;
        unsigned walked = 0;
        for (dk2::CCreature *creature = aao::model::firstCreature(*computer.cplayer); creature && walked < 2048;
             creature = aao::model::nextOwned(*creature), ++walked) {
            if (aao::model::isWorker(*aao::model::definition(*creature))) continue;
            uint32_t rooms = 0;
            if (expulsionPending(computer, *creature, use, owned, rooms)) { // pending expulsion
                ++army.expelPending;
                continue;
            }
            // An unconscious creature and one a captor holds are no part of the army.
            if ((aao::model::stateFlags(*creature) & aao::model::flagNeverPicked) || creature->prisonOwner != 0) {
                ++army.unavailable;
                continue;
            }
            // Held in another player's Prison (Alcatraz starts the keeper with fighters in the heroes' Prison).
            const dk2::Vec3i &position = aao::model::position(*creature);
            const int tx = position.x >> 12, ty = position.y >> 12;
            if (inMap(computer, tx, ty)) {
                const unsigned roomId = mapElementAt(computer.world, uint32_t(tx), uint32_t(ty))->_roomIdFFF & 0xFFF;
                const CRoom *const room = roomId ? roomObject(roomId) : nullptr;
                if (room && room->typeId == uint8_t(prisonType) && room->playerId != tag) {
                    ++army.unavailable;
                    continue;
                }
            }
            if (aao::model::level(*creature) < level) {
                ++army.belowLevel;
                continue;
            }
            if (levels && army.creatures < armyLevelLimit) levels[army.creatures] = uint8_t(aao::model::level(*creature));
            ++army.creatures;
            army.levelSum += aao::model::level(*creature);
        }
    }

    // The army test of a requirement or a guarded objective (guardedArmyReady) on the keeper's army.
    bool strongestReady(MyComputerPlayer &computer, const aao::recon::Use &use, unsigned minimumCreatures,
                        unsigned minimumAverageLevel, ArmyCount &army, unsigned &strongestSum) {
        uint8_t levels[armyLevelLimit];
        countArmy(computer, use, 0, army, levels);
        const unsigned stored = army.creatures < armyLevelLimit ? army.creatures : armyLevelLimit;
        return aao::recon::guardedArmyReady(levels, stored, minimumCreatures, minimumAverageLevel, strongestSum);
    }

    // keep_ready: the levels of the fighters a running operation still has: every non-worker the keeper
    // owns that no captor holds, the unconscious ones (the Imps carry them home) and those an expel rule names (while
    // they are still there) included.
    constexpr unsigned keptLevelLimit = 256;
    unsigned keptLevels(MyComputerPlayer &computer, uint8_t *levels, unsigned &levelSum) {
        unsigned count = 0, walked = 0;
        levelSum = 0;
        for (dk2::CCreature *creature = aao::model::firstCreature(*computer.cplayer);
             creature && walked < 2048 && count < keptLevelLimit;
             creature = aao::model::nextOwned(*creature), ++walked) {
            if (aao::model::isWorker(*aao::model::definition(*creature)) || creature->prisonOwner != 0) continue;
            levels[count] = aao::model::level(*creature);
            levelSum += levels[count++];
        }
        return count;
    }

    // The minimum and the average level a guarded objective of the kind asks for. The objective's own
    // values ([expansion.requirements.<objective>] guarded_*) replace the common.
    void guardedMinimum(const aao::recon::Use &use, unsigned kind, unsigned &creatures, unsigned &averageLevel) {
        const auto &own = use.requirements[kind <= aao::recon::Memory::objectiveKinds ? kind : 0];
        creatures = own.guardedOwnCreatures ? own.guardedMinCreatures : use.guardedMinCreatures;
        averageLevel = own.guardedOwnLevel ? own.guardedMinAverageLevel : use.guardedMinAverageLevel;
    }

    // The test a guarded objective of the kind is judged by, its values in `army`: the rooms of the
    // guarded objectives, then the army (guardedArmyReady). Reads the game state only.
    bool guardedArmyTest(MyComputerPlayer &computer, const aao::recon::Use &use, unsigned kind,
                         aao::recon::Memory::GuardedArmy &army) {
        using Failed = aao::recon::Memory::GuardedFailed;
        army = {};
        army.missingRoom = aao::recon::portalStageRoom(use.guardedRooms, ownRoomTypes(computer),
            availableStageRooms(computer, use.guardedRooms));
        guardedMinimum(use, kind, army.minimumCreatures, army.minimumAverageLevel);
        ArmyCount count;
        const bool fighters = strongestReady(computer, use, army.minimumCreatures, army.minimumAverageLevel, count,
            army.strongestLevelSum);
        army.creatures = count.creatures;
        army.levelSum = count.levelSum;
        const unsigned asked = army.minimumCreatures ? army.minimumCreatures : count.creatures;
        army.neededLevelSum = asked * army.minimumAverageLevel;
        army.failed = army.missingRoom ? Failed::Rooms
            : count.creatures == 0 || count.creatures < asked ? Failed::Creatures
            : !fighters ? Failed::Levels : Failed::None;
        return army.failed == Failed::None;
    }

    // Would the keeper be ready for a guarded objective of the kind now (the test its start is judged by).
    bool guardedReadyNow(MyComputerPlayer &computer, const aao::recon::Use &use, unsigned kind) {
        aao::recon::Memory::GuardedArmy army;
        return guardedArmyTest(computer, use, kind, army);
    }

    // Is the keeper ready for a guarded objective; the verdict is reported. `attack`: for an attack route (the record
    // names it).
    bool guardedReady(MyComputerPlayer &computer, const aao::recon::Use &use, unsigned kind, unsigned x, unsigned y,
                      unsigned guards, const aao::recon::Memory::DeviceTally &tally, bool attack) {
        const unsigned devices = unsigned(tally.traps) + tally.doors + tally.fear;
        aao::recon::Memory::GuardedArmy army;
        bool ready = guardedArmyTest(computer, use, kind, army);
        army.attack = attack;
        const unsigned creatures = army.creatures, levelSum = army.levelSum, minimum = army.minimumCreatures,
            average = army.minimumAverageLevel;
        // keep_ready: the running route of an objective a ready keeper started. A creature that is
        // unconscious or about to be expelled does not end it; too few fighters left do.
        if (!ready && !army.missingRoom && use.guardedKeepReady && kind && ((computer.flags >> 22) & 0xF) == 7 &&
            use.memory->development(computer).startedReady) {
            uint8_t levels[keptLevelLimit];
            unsigned keptSum = 0;
            const unsigned kept = keptLevels(computer, levels, keptSum);
            ready = aao::recon::keptArmyReady(levels, kept, minimum, average);
            // keep_fighters_percent: a lower average or a few fighters lost end no running operation; the
            // losses at a door or device are judged by [operations.retreat].
            if (!ready && use.guardedKeepPercent)
                ready = kept != 0 && kept * 100 >= minimum * use.guardedKeepPercent;
            report(computer, use, "EXPANSION_OBJECTIVE", ready ? "READINESS_KEPT" : "READINESS_LOST", true, kind,
                "policy=keep_ready objective_kind=%u target_x=%u target_y=%u creatures=%u level_sum=%u fighters=%u "
                "fighter_level_sum=%u minimum_creatures=%u minimum_average_level=%u", kind, x, y, creatures, levelSum, kept,
                keptSum, minimum, average);
        }
        use.memory->guardedObjective(computer, kind, x, y, guards, devices, army, ready, tally);
        return ready;
    }

    // [expansion.requirements]: may objectives of this kind be judged now: the rooms, the army (the
    // count of the guarded objectives) and the earliest tick. The first Portal waits for no room and no army: without
    // one no creature ever comes.
    bool requirementMet(MyComputerPlayer &computer, const aao::recon::Use &use, unsigned kind) {
        const auto &asks = use.requirements[kind];
        const bool first = kind == unsigned(Objective::Portal) && ownPortals(computer) == 0;
        const bool early = asks.afterTicks != 0 && computer.world->getGameTick() < asks.afterTicks;
        unsigned missing = 0, creatures = 0, levelSum = 0, strongest = 0;
        bool army = true;
        if (!first) {
            if (asks.rooms.allCount || asks.rooms.any2Count || asks.rooms.any3Count)
                missing = aao::recon::portalStageRoom(asks.rooms, ownRoomTypes(computer),
                    availableStageRooms(computer, asks.rooms));
            if (asks.minCreatures || asks.minAverageLevel) { // the strongest minimum_creatures
                ArmyCount count;
                army = strongestReady(computer, use, asks.minCreatures, asks.minAverageLevel, count, strongest);
                creatures = count.creatures;
                levelSum = count.levelSum;
            }
        }
        if (!early && !missing && army) return true;
        static const char *const names[] = {"gold_route", "portal", "infinite_gold", "finite_gold", "mana_vault",
            "neutral_creature", "magic_item"};
        report(computer, use, "EXPANSION_OBJECTIVE", "REQUIREMENTS_WAIT", true, kind,
            "policy=requirements objective=%s waits_for=%s missing_room_type=%u creatures=%u minimum_creatures=%u "
            "level_sum=%u strongest_level_sum=%u minimum_average_level=%u after_ticks=%u", names[kind],
            early ? "tick" : missing ? "room" : "army", missing, creatures, asks.minCreatures, levelSum, strongest,
            asks.minAverageLevel, asks.afterTicks);
        return false;
    }
}

// ---------------------------------------------------------------------------------------------------------------------
// The route planner ([expansion.route]) and the door breach
// ([expansion.door_breach]) of the route dig 004FDC50. Neither has a native counterpart; under the native policy the
// route dig never comes here.
//
// The planner. The line walker 00502230 heads for the target and hugs a wall around what it cannot dig: it knows no cost,
// never digs where it can walk and walks any distance around an obstacle. The planner gives every tile an entry cost by
// its ground and takes the path with the lowest total (planRoute): a least-cost search, with its entry costs as
// configuration values. A shortcut through earth is "justified" exactly when it is the
// cheaper path. The route dig then moves its cursor along that path, one tile per pass, and does on each tile what it
// does natively: a dig mark on a diggable tile (the cursor waits until the Imps have dug it), a bridge on water or lava,
// a step on open ground. The path is four-connected and never visits a tile twice, so a route is one tile wide.
//
// The ground of a tile (routeGroundAt), by the terrain flags the route dig reads (world slot 0x6C) and the tile's owner:
//   - the map border, rock, gems (flag 2 with flag 8) and solid ground that is not diggable: blocked;
//   - water, lava: a bridge tile when the bridge the route dig would build is available now (004BAB20 answers 3), else
//     blocked;
//   - a tile of a player the keeper is hostile to (004BF390): blocked, unless it is the hero player's floor and the
//     route may cross hero land (an objective route with door breaching): hero floor, or a hero door when a door of a
//     hostile player stands on it (a thing of type 4). Another keeper's land and every hostile wall stay blocked;
//   - a diggable tile (flag 8): earth, or gold (terrain 6); blocked when it touches a tile of the keeper's own Dungeon
//     Heart room, so the Heart's wall ring is never opened by a route;
//   - any other ground: the keeper's own floor, or open ground.
// A tile of a player the keeper is not hostile to is judged by its terrain alone.

namespace {
    using aao::recon::RouteGround;
    using RouteCosts = aao::recon::Use::RouteCosts;
    using RouteState = aao::recon::Memory::RouteState;
    using RoutePlan = aao::recon::Memory::RoutePlan;
    using DoorBreach = aao::recon::Memory::DoorBreach;

    constexpr unsigned planSide = 256, planTileLimit = planSide * planSide;
    constexpr uint32_t noRouteCost = 0xFFFFFFFFu;
    // The four steps: north, east, south, west.
    constexpr int planStepX[4] = {0, 1, 0, -1}, planStepY[4] = {-1, 0, 1, 0};
    constexpr unsigned planStart = 4; // "entered by no step": the start tile

    struct PlanEntry {
        uint32_t cost, state;
    };
    // Every push follows a lower cost of a state, at most three per state taken from the queue: the queue cannot outgrow
    // this. Should it, the search answers "no path".
    constexpr unsigned planHeapLimit = 1u << 20;
    // Fixed buffers (the reconstruction allocates nothing). A state is a tile and the step that entered it.
    uint32_t planCost[planTileLimit * 4];
    uint8_t planFrom[planTileLimit * 4];
    PlanEntry planHeap[planHeapLimit];
    uint16_t planPath[aao::recon::Memory::RoutePlan::capacity];
    uint8_t planGround[planTileLimit];

    bool planBefore(const PlanEntry &a, const PlanEntry &b) {
        return a.cost < b.cost || (a.cost == b.cost && a.state < b.state);
    }

    uint8_t groundKind(uint8_t ground) {
        return uint8_t(ground & ~(aao::recon::routeThreatened | aao::recon::routeGuarded));
    }

    uint32_t groundCost(uint8_t ground, const RouteCosts &costs) {
        switch (RouteGround(groundKind(ground))) {
            case RouteGround::OwnFloor: return 1;
            case RouteGround::OpenGround: return costs.openGround;
            case RouteGround::Earth: return costs.earth;
            case RouteGround::Gold: return costs.gold;
            case RouteGround::Water: return costs.waterBridge;
            case RouteGround::Lava: return costs.lavaBridge;
            case RouteGround::HostileFloor: return costs.hostileFloor;
            case RouteGround::HostileDoor: return costs.hostileDoor;
            case RouteGround::HostileWall: return costs.hostileWall ? costs.hostileWall : noRouteCost;
            default: return noRouteCost;
        }
    }

    bool dugGround(uint8_t ground) {
        return groundKind(ground) == uint8_t(RouteGround::Earth) || groundKind(ground) == uint8_t(RouteGround::Gold) ||
            groundKind(ground) == uint8_t(RouteGround::HostileWall);
    }

    bool builtGround(uint8_t ground) {
        return dugGround(ground) || groundKind(ground) == uint8_t(RouteGround::Water) ||
            groundKind(ground) == uint8_t(RouteGround::Lava);
    }

    // The cost of the step in direction `step` onto the tile `next`, when the tile before was entered by `from`
    // (planStart: it is the start). noRouteCost: the tile is not entered.
    uint32_t stepCost(const uint8_t *ground, unsigned width, unsigned height, unsigned next, unsigned step, unsigned from,
                      const RouteCosts &costs) {
        const uint8_t kind = ground[next];
        uint32_t cost = groundCost(kind, costs);
        if (cost == noRouteCost) return noRouteCost;
        cost += costs.tileLength; // [expansion.route] tile_length
        if (kind & aao::recon::routeThreatened) cost += costs.threatened; // a threatened tile
        if (kind & aao::recon::routeGuarded) cost += costs.guarded;       // guarded_tile
        if (builtGround(kind) && from != planStart && from != step) cost += costs.bend;
        if (dugGround(kind)) {
            const unsigned x = next % width, y = next / width;
            const uint8_t own = uint8_t(RouteGround::OwnFloor);
            bool beside;
            if (planStepX[step] == 0) // a step north or south: the sides are west and east
                beside = (x > 0 && groundKind(ground[next - 1]) == own) ||
                    (x + 1 < width && groundKind(ground[next + 1]) == own);
            else
                beside = (y > 0 && groundKind(ground[next - width]) == own) ||
                    (y + 1 < height && groundKind(ground[next + width]) == own);
            if (beside) cost += costs.besideOwnFloor;
        }
        return cost;
    }
}

namespace {
    // A tile passed twice: the tiles between its two visits are dropped.
    void cutLoops(uint16_t *path, unsigned &length) {
        for (unsigned i = 0; i < length; ++i) {
            unsigned last = i;
            for (unsigned j = length - 1; j > i; --j)
                if (path[j] == path[i]) {
                    last = j;
                    break;
                }
            if (last == i) continue;
            const unsigned cut = last - i;
            for (unsigned j = last + 1; j < length; ++j) path[j - cut] = path[j];
            length -= cut;
        }
    }

    // Ground a creature walks without the Imps opening it first; a door is broken by fighters.
    bool passageGround(uint8_t ground) {
        switch (RouteGround(groundKind(ground))) {
            case RouteGround::OwnFloor: case RouteGround::OpenGround: case RouteGround::HostileFloor:
            case RouteGround::HostileDoor: return true;
            default: return false;
        }
    }
    uint8_t passageMap[planTileLimit];
    uint16_t passagePath[aao::recon::Memory::RoutePlan::capacity];
}

uint32_t aao::recon::routePathCost(const uint8_t *ground, unsigned width, unsigned height, const uint16_t *path,
                                   unsigned length, const Use::RouteCosts &costs) {
    if (!width || !height || width > planSide || height > planSide || !length) return noRouteCost;
    const unsigned count = width * height;
    if (path[0] >= count) return noRouteCost;
    uint32_t total = 0;
    unsigned from = planStart;
    for (unsigned i = 1; i < length; ++i) {
        if (path[i] >= count) return noRouteCost;
        const int dx = int(path[i] % width) - int(path[i - 1] % width);
        const int dy = int(path[i] / width) - int(path[i - 1] / width);
        unsigned step = planStart;
        for (unsigned d = 0; d < 4; ++d)
            if (planStepX[d] == dx && planStepY[d] == dy) step = d;
        if (step == planStart) return noRouteCost;
        const uint32_t cost = stepCost(ground, width, height, path[i], step, from, costs);
        if (cost == noRouteCost) return noRouteCost;
        total += cost;
        from = step;
    }
    return total;
}

// Dijkstra's search over the states (tile, the step that entered it), so that the bend rule is exact. A step never goes
// straight back. The first state of the target that leaves the queue ends the search. Equal costs leave the queue in
// the order of their state numbers, so the same input gives the same path. A path that passes a tile twice (a loop
// that saves a bend, possible only when the bend costs more than the four steps of the smallest loop) has the loop cut
// out: a route never crosses itself.
unsigned aao::recon::planRoute(const uint8_t *ground, unsigned width, unsigned height, unsigned from, unsigned to,
                               const Use::RouteCosts &costs, uint16_t *path, unsigned capacity, uint32_t &cost) {
    cost = 0;
    if (!width || !height || width > planSide || height > planSide || !capacity) return 0;
    const unsigned count = width * height;
    if (from >= count || to >= count) return 0;
    if (from == to) {
        path[0] = uint16_t(from);
        return 1;
    }
    std::memset(planCost, 0xFF, size_t(count) * 4 * sizeof(uint32_t));
    unsigned heapSize = 0;
    bool overflow = false;
    const auto push = [&](uint32_t total, uint32_t state) {
        if (heapSize == planHeapLimit) {
            overflow = true;
            return;
        }
        unsigned at = heapSize++;
        const PlanEntry entry{total, state};
        while (at > 0) {
            const unsigned parent = (at - 1) / 2;
            if (!planBefore(entry, planHeap[parent])) break;
            planHeap[at] = planHeap[parent];
            at = parent;
        }
        planHeap[at] = entry;
    };
    const auto pop = [&]() {
        const PlanEntry top = planHeap[0];
        const PlanEntry last = planHeap[--heapSize];
        unsigned at = 0;
        for (;;) {
            unsigned child = at * 2 + 1;
            if (child >= heapSize) break;
            if (child + 1 < heapSize && planBefore(planHeap[child + 1], planHeap[child])) ++child;
            if (!planBefore(planHeap[child], last)) break;
            planHeap[at] = planHeap[child];
            at = child;
        }
        if (heapSize) planHeap[at] = last;
        return top;
    };
    const auto relax = [&](unsigned tile, unsigned entered, uint32_t base) {
        const int x = int(tile % width), y = int(tile / width);
        for (unsigned step = 0; step < 4; ++step) {
            if (entered != planStart && step == (entered ^ 2)) continue; // never straight back
            const int nx = x + planStepX[step], ny = y + planStepY[step];
            if (nx < 0 || ny < 0 || nx >= int(width) || ny >= int(height)) continue;
            const unsigned next = unsigned(ny) * width + unsigned(nx);
            if (next == from) continue; // the start is never entered again
            const uint32_t entry = stepCost(ground, width, height, next, step, entered, costs);
            if (entry == noRouteCost) continue;
            const uint32_t total = base + entry;
            const uint32_t state = next * 4 + step;
            if (total < planCost[state]) {
                planCost[state] = total;
                planFrom[state] = uint8_t(entered);
                push(total, state);
            }
        }
    };
    relax(from, planStart, 0);
    uint32_t found = noRouteCost;
    while (heapSize) {
        const PlanEntry entry = pop();
        if (entry.cost != planCost[entry.state]) continue; // an older, dearer entry of the state
        if (entry.state / 4 == to) {
            found = entry.state;
            break;
        }
        relax(entry.state / 4, entry.state % 4, entry.cost);
    }
    if (found == noRouteCost || overflow) return 0;
    // The length of the path, then the tiles from the target back to the start.
    unsigned length = 1;
    for (uint32_t state = found;;) {
        ++length;
        if (length > count + 1) return 0; // cannot happen: every step back lowers the cost
        const unsigned entered = planFrom[state];
        if (entered == planStart) break;
        const unsigned step = state % 4;
        const unsigned tile = state / 4;
        const unsigned before = unsigned(int(tile) - planStepX[step] - planStepY[step] * int(width));
        state = before * 4 + entered;
    }
    if (length > capacity) return 0;
    unsigned at = length;
    for (uint32_t state = found;;) {
        path[--at] = uint16_t(state / 4);
        const unsigned entered = planFrom[state];
        const unsigned step = state % 4;
        const unsigned before = unsigned(int(state / 4) - planStepX[step] - planStepY[step] * int(width));
        if (entered == planStart) {
            path[--at] = uint16_t(before);
            break;
        }
        state = before * 4 + entered;
    }
    cutLoops(path, length);
    cost = routePathCost(ground, width, height, path, length, costs);
    return cost == noRouteCost ? 0 : length;
}

// [expansion.route] passage_detour_tiles. The costs weigh a whole route, and near a door or an opening a
// wall and the passage beside it come out almost equal: on Alcatraz the wall (36,39) costs 72 and the door (36,40) next
// to it 73, the wall (44,35) 61 and the opening three tiles away 88, while digging such a wall takes the Imps two to four
// times as long as fighters need for a door. So each wall of the finished path is compared with what stands open near it:
// between the last walkable tile before it and the first one after it, the cheapest way over walkable ground and doors
// alone replaces the breach when it is at most passageDetour tiles longer, a door counted as the hostile floor tiles it
// costs, and leads past no more tiles in the reach of a hostile device. A wall with no such passage is opened, so a
// real shortcut stays one.
unsigned aao::recon::preferPassages(const uint8_t *ground, unsigned width, unsigned height, const Use::RouteCosts &costs,
                                    uint16_t *path, unsigned length, unsigned capacity, uint32_t &cost,
                                    unsigned &breachesAvoided) {
    breachesAvoided = 0;
    if (!costs.passageDetour || !length || width > planSide || height > planSide) return length;
    const unsigned count = width * height;
    const auto wall = [&](unsigned tile) { return groundKind(ground[tile]) == uint8_t(RouteGround::HostileWall); };
    bool mapped = false;
    for (unsigned i = 1; i < length; ++i) {
        if (!wall(path[i])) continue;
        unsigned before = i - 1, after = i + 1;
        while (before > 0 && !passageGround(ground[path[before]])) --before;
        while (after < length && !passageGround(ground[path[after]])) ++after;
        if (after >= length) break; // the route ends behind the wall
        if (!mapped) {
            for (unsigned tile = 0; tile < count; ++tile)
                passageMap[tile] = passageGround(ground[tile]) ? ground[tile] : uint8_t(RouteGround::Blocked);
            mapped = true;
        }
        uint32_t ignored = 0;
        const unsigned tiles = planRoute(passageMap, width, height, path[before], path[after], costs, passagePath,
            aao::recon::Memory::RoutePlan::capacity, ignored);
        const auto weigh = [&](const uint16_t *tilesOf, unsigned first, unsigned last, unsigned &doors, unsigned &reached) {
            doors = reached = 0;
            for (unsigned t = first; t <= last; ++t) {
                doors += groundKind(ground[tilesOf[t]]) == uint8_t(RouteGround::HostileDoor);
                reached += (ground[tilesOf[t]] & aao::recon::routeThreatened) != 0;
            }
        };
        unsigned doors = 0, reached = 0, ownDoors = 0, ownReached = 0;
        if (tiles) weigh(passagePath, 0, tiles - 1, doors, reached);
        weigh(path, before, after, ownDoors, ownReached);
        const unsigned steps = after - before;
        const unsigned doorTiles = doors > ownDoors
            ? (doors - ownDoors) * costs.hostileDoor / (costs.hostileFloor + costs.tileLength) : 0;
        if (!tiles || tiles - 1 + doorTiles > steps + costs.passageDetour || reached > ownReached ||
            length - steps + tiles - 1 > capacity) {
            i = after;
            continue;
        }
        // path[0..before] + the passage + path[after..]
        const unsigned rest = length - after; // path[after] and what follows
        std::memmove(path + before + tiles - 1, path + after, size_t(rest) * sizeof(uint16_t));
        std::memcpy(path + before, passagePath, size_t(tiles - 1) * sizeof(uint16_t));
        length = before + tiles - 1 + rest;
        ++breachesAvoided;
        cutLoops(path, length);
        i = 0; // a cut loop moves the tiles; every replaced wall is gone, so this ends
    }
    if (breachesAvoided) cost = routePathCost(ground, width, height, path, length, costs);
    return length;
}

unsigned aao::recon::breachForce(const uint32_t *threats, unsigned available, unsigned defenders, uint32_t defenceThreat,
                                 const Use &use, uint32_t &forceThreat) {
    forceThreat = 0;
    unsigned count = defenders ? use.breachFightersDefended : use.breachFightersUndefended;
    if (count > use.breachFightersMax) count = use.breachFightersMax;
    if (count > available) count = available; // fewer are there: they go
    uint64_t force = 0;
    for (unsigned i = 0; i < count; ++i) force += threats[i];
    if (defenders && count) {
        const uint64_t needed = uint64_t(defenceThreat) * use.breachSuperiorityPercent;
        while (force * 100 < needed && count < use.breachFightersMax && count < available) force += threats[count++];
    }
    forceThreat = uint32_t(force > 0xFFFFFFFFu ? 0xFFFFFFFFu : force);
    return count;
}

unsigned aao::recon::partyWanted(unsigned sized, bool defended, const Use &use) {
    if (!use.breachFullParty) return sized;
    unsigned asked = defended ? use.breachFightersDefended : use.breachFightersUndefended;
    if (asked > use.breachFightersMax) asked = use.breachFightersMax;
    return sized > asked ? sized : asked;
}

unsigned aao::recon::deviceForce(const uint32_t *threats, unsigned available, unsigned defenders,
                                 uint32_t defenceThreat, bool deviceDefended, const Use &use, uint32_t &forceThreat,
                                 unsigned &configured) {
    if (!deviceDefended) {
        configured = defenders ? use.breachFightersDefended : use.breachFightersUndefended;
        return breachForce(threats, available, defenders, defenceThreat, use, forceThreat);
    }
    configured = use.breachFightersMax;
    const unsigned count = available < use.breachFightersMax ? available : use.breachFightersMax;
    uint64_t force = 0;
    for (unsigned i = 0; i < count; ++i) force += threats[i];
    forceThreat = uint32_t(force > 0xFFFFFFFFu ? 0xFFFFFFFFu : force);
    return count;
}

bool aao::recon::retreatDue(unsigned losses, unsigned afterLosses, unsigned survivors, uint32_t forceThreat,
                            uint32_t defenceThreat) {
    if (losses < afterLosses || losses == 0) return false;
    return survivors == 0 || forceThreat < defenceThreat;
}

bool aao::recon::deviceCovers(int dx, int dy, unsigned range) {
    return uint32_t(dx * dx + dy * dy) < range * range;
}

// The native line of sight; the header's lineOfSight hands its test of a tile to this one.
bool aao::recon::lineOfSightOver(int ax, int ay, int bx, int by, bool (*blocks)(void *, int, int), void *context) {
    const int nx = bx > ax ? bx - ax : ax - bx, ny = by > ay ? by - ay : ay - by;
    const int sx = bx > ax ? 1 : -1, sy = by > ay ? 1 : -1;
    int x = ax, y = ay, ix = 0, iy = 0;
    while (ix < nx || iy < ny) {
        const int64_t across = int64_t(2 * ix + 1) * ny, down = int64_t(2 * iy + 1) * nx;
        if (across == down) {
            if (blocks(context, x + sx, y) || blocks(context, x, y + sy)) return false;
            x += sx;
            y += sy;
            ++ix;
            ++iy;
        } else if (across < down) {
            x += sx;
            ++ix;
        } else {
            y += sy;
            ++iy;
        }
        if (x == bx && y == by) return true;
        if (blocks(context, x, y)) return false;
    }
    return true;
}

namespace {
    // The model's creature spell data, read for the firing positions.
    // The reach in whole tiles of a creature's ranged attacks at its level: the largest truncated range (as 0045CCF4
    // compares it) of an available attacking spell that is no status spell and names a shot; a reach below 2 tiles is
    // melee-like and counts as none. Every ranged attack of a creature needs a clear line (0045E8F0).
    unsigned creatureRangedReach(const dk2::CWorld &world, const dk2::CCreature &creature) {
        const auto *const definition = reinterpret_cast<const uint8_t *>(creature.creatureData);
        const auto *const spells = reinterpret_cast<const uint8_t *>(world.creatureSpellDataObjArr);
        const int count = world.creatureSpellDataObjArr_count;
        if (!definition || !spells || count <= 0 || count > 256) return 0;
        const unsigned slots = definition[model::spellSlotCountOffset];
        unsigned best = 0;
        for (unsigned i = 0; i < slots && i < model::spellSlotLimit; ++i) {
            const uint8_t *const slot = definition + model::spellSlotOffset + model::spellSlotSize * i;
            if (!slot[0] || slot[1] > creature.level) continue;
            const uint8_t *spell = nullptr;
            for (int k = 0; k < count && !spell; ++k) {
                const uint8_t *const record = spells + size_t(k) * model::spellRecordSize;
                if (record[model::spellIdOffset] == slot[0]) spell = record;
            }
            if (!spell) continue;
            uint32_t flags;
            int32_t range;
            std::memcpy(&flags, spell + model::spellFlagsOffset, sizeof(flags));
            std::memcpy(&range, spell + model::spellRangeOffset, sizeof(range));
            if (!(flags & 1) || (flags & 8) || !spell[model::spellShotOffset] || range <= 0) continue;
            const unsigned tiles = unsigned(range >> 12);
            if (tiles >= 2 && tiles > best) best = tiles;
        }
        return best;
    }
}

namespace {
    // A standing door of a player the keeper is hostile to on a tile: a thing of type 4 (model::thingIsDoor) with
    // health left (CPhysicalThing +0x40), or null.
    dk2::CPhysicalThing *hostileDoorAt(MyComputerPlayer &computer, int x, int y) {
        const dk2::MyMapElement *const element = mapElementAt(computer.world, uint32_t(x), uint32_t(y));
        unsigned things = 0;
        for (dk2::CThing *thing = model::firstOnTile(*element); thing && things < 64;
             thing = model::nextOnTile(*thing), ++things) {
            if (model::thingType(*thing) != model::thingIsDoor) continue;
            if (!computer.cplayer->fun_4BF390(model::owner(*thing))) continue;
            auto *const door = static_cast<dk2::CPhysicalThing *>(thing);
            if (model::doorHealth(*door) > 0) return door;
        }
        return nullptr;
    }

    // How the planner judges ground for one path: the keeper, the bridges it can build now, and whether the hero
    // player's land may be crossed. Hostility is asked once per owner.
    struct GroundRule {
        uint16_t tag = 0;
        bool waterBridge = false, lavaBridge = false, heroLand = false;
        // The attacked keeper's tag on an attack route (0: no attack route). Its land is
        // passable to the search (the path is cut at the border, attackBorderPath), and a tile beside the land of any
        // other hostile player is blocked, so that the native enemy-land test fires only at the attacked keeper's border.
        uint16_t attacked = 0;
        // [expansion.route] hostile_wall: the solid tiles of the land the route may cross are dug, the reinforced ones
        // included (the engine's dig action tests terrain flag 8 and no owner, 00507BB0 and 00507EF0).
        bool hostileWall = false;
        bool heartRing = false; // the passage to a room's site opens the Heart's own wall ring
        // The passage to a room's site passes by the tiles the last one stopped at (plot_stall_ticks), as
        // the site search does; else the same passage is planned and stops again.
        const aao::recon::Use *passBy = nullptr;
        uint16_t knownOwner[8] = {};
        bool knownHostile[8] = {};
        unsigned known = 0;
    };

    constexpr unsigned hostileWallStalls = 2;

    GroundRule groundRule(MyComputerPlayer &computer, const aao::recon::Use &use, bool heroLand, bool everyBridge) {
        GroundRule rule;
        rule.hostileWall = use.routeCosts.hostileWall != 0 && use.memory &&
            use.memory->development(computer).wallStalls < hostileWallStalls;
        rule.tag = computer.cplayer->f0_tagId;
        const bool stone = computer.cplayer->fun_4BAB20(0x11) == 3;
        rule.waterBridge = everyBridge || stone || computer.cplayer->fun_4BAB20(8) == 3;
        rule.lavaBridge = everyBridge || stone;
        rule.heroLand = heroLand;
        return rule;
    }

    bool hostileOwner(MyComputerPlayer &computer, GroundRule &rule, unsigned owner) {
        if (owner == rule.tag) return false;
        for (unsigned i = 0; i < rule.known; ++i)
            if (rule.knownOwner[i] == owner) return rule.knownHostile[i];
        const bool hostile = computer.cplayer->fun_4BF390(uint16_t(owner)) != 0;
        if (rule.known < 8) {
            rule.knownOwner[rule.known] = uint16_t(owner);
            rule.knownHostile[rule.known++] = hostile;
        }
        return hostile;
    }

    // Does the tile touch (its eight neighbours) a tile of the keeper's own Dungeon Heart room.
    bool besideOwnHeart(MyComputerPlayer &computer, unsigned tag, int x, int y) {
        for (int dy = -1; dy <= 1; ++dy)
            for (int dx = -1; dx <= 1; ++dx) {
                if ((!dx && !dy) || !inMap(computer, x + dx, y + dy)) continue;
                const unsigned id = mapElementAt(computer.world, uint32_t(x + dx), uint32_t(y + dy))->_roomIdFFF & 0xFFF;
                const CRoom *const room = id ? roomObject(id) : nullptr;
                if (room && room->typeId == uint8_t(heartType) && room->playerId == tag) return true;
            }
        return false;
    }

    // Does the 3 x 3 square of a tile hold land of a player the keeper is hostile to (other than `except`, 0: any), the
    // square of the native enemy-land test 004FDB90. `heroes` false leaves the heroes' land out.
    bool hostileLandBeside(MyComputerPlayer &computer, GroundRule &rule, int x, int y, unsigned except,
                           bool heroes = true) {
        for (int dy = -1; dy <= 1; ++dy)
            for (int dx = -1; dx <= 1; ++dx) {
                if (x + dx < 0 || y + dy < 0 || !inMap(computer, x + dx, y + dy)) continue;
                const unsigned owner = ownerAt(computer.world, uint32_t(x + dx), uint32_t(y + dy));
                if (!heroes && owner == dk2::g_goodPlayerId) continue;
                if (owner != except && hostileOwner(computer, rule, owner)) return true;
            }
        return false;
    }

    // [attack] route_hero_land: the same square holds land of the attacked keeper.
    bool attackedLandBeside(MyComputerPlayer &computer, unsigned attacked, int x, int y) {
        for (int dy = -1; dy <= 1; ++dy)
            for (int dx = -1; dx <= 1; ++dx) {
                if (x + dx < 0 || y + dy < 0 || !inMap(computer, x + dx, y + dy)) continue;
                if (ownerAt(computer.world, uint32_t(x + dx), uint32_t(y + dy)) == attacked) return true;
            }
        return false;
    }

    // A solid tile Imps can dig on land of a player the keeper is hostile to.
    bool hostileWallAt(MyComputerPlayer &computer, int x, int y) {
        if (!inMap(computer, x, y) || (terrainFlags(computer, x, y) & 0xB) != 9) return false; // solid, diggable
        const unsigned owner = ownerAt(computer.world, uint32_t(x), uint32_t(y));
        return owner != computer.cplayer->f0_tagId && computer.cplayer->fun_4BF390(uint16_t(owner)) != 0;
    }

    // The route's cursor stands on a hostile wall that is to be dug (`dug` false), or on open ground (`dug`): the wall
    // watched before fell.
    void watchHostileWall(MyComputerPlayer &computer, const aao::recon::Use &use, bool dug) {
        if (!use.routeCosts.hostileWall) return;
        auto &state = use.memory->development(computer);
        const uint16_t x = computer.digRoomAtCurrentX, y = computer.digRoomAtCurrentY;
        const bool here = state.wallMarked && state.wallX == x && state.wallY == y;
        if (dug) {
            if (!here) return;
            state.wallMarked = false;
            state.wallStalls = 0;
            report(computer, use, "EXPANSION_OBJECTIVE", "HOSTILE_WALL_OPENED", false, 0,
                "policy=hostile_wall tile_x=%u tile_y=%u target_x=%u target_y=%u", unsigned(x), unsigned(y),
                unsigned(computer.digRoomAtX), unsigned(computer.digRoomAtY));
            return;
        }
        if (here || !hostileWallAt(computer, x, y)) return;
        state.wallMarked = true;
        state.wallX = x;
        state.wallY = y;
        report(computer, use, "EXPANSION_OBJECTIVE", "HOSTILE_WALL_DIG", false, 0,
            "policy=hostile_wall tile_x=%u tile_y=%u terrain=%u owner=%u target_x=%u target_y=%u", unsigned(x), unsigned(y),
            unsigned(terrainAt(computer.world, x, y)), unsigned(ownerAt(computer.world, x, y)),
            unsigned(computer.digRoomAtX), unsigned(computer.digRoomAtY));
    }

    // An objective's route stalled: at a hostile wall nobody dug, it counts against the walls.
    void hostileWallStalled(MyComputerPlayer &computer, const aao::recon::Use &use) {
        if (!use.routeCosts.hostileWall) return;
        auto &state = use.memory->development(computer);
        const int x = computer.digRoomAtCurrentX, y = computer.digRoomAtCurrentY;
        if (!state.wallMarked || state.wallX != x || state.wallY != y || !hostileWallAt(computer, x, y)) return;
        state.wallMarked = false;
        if (state.wallStalls < 0xFF) ++state.wallStalls;
        report(computer, use, "EXPANSION_OBJECTIVE", "HOSTILE_WALL_STALLED", false, 0,
            "policy=hostile_wall tile_x=%d tile_y=%d stalls=%u walls_closed=%u", x, y, unsigned(state.wallStalls),
            unsigned(state.wallStalls >= hostileWallStalls));
    }

    uint8_t routeGroundAt(MyComputerPlayer &computer, GroundRule &rule, int x, int y) {
        const int width = computer.world->cmap.width, height = computer.world->cmap.height;
        if (x <= 0 || y <= 0 || x >= width - 1 || y >= height - 1 || !inMap(computer, x, y))
            return uint8_t(RouteGround::Blocked); // the map border
        if (rule.passBy && plotTileBlocked(computer, *rule.passBy, x, y)) return uint8_t(RouteGround::Blocked);
        if (rule.attacked) { // an attack route
            if (ownerAt(computer.world, uint32_t(x), uint32_t(y)) == rule.attacked) {
                // The attacked keeper's walls and doors cost what they cost on the heroes' land, so an
                // entrance near the front is taken before a new passage through the walls.
                if (!rule.hostileWall) return uint8_t(RouteGround::HostileFloor);
                if (hostileDoorAt(computer, x, y)) return uint8_t(RouteGround::HostileDoor);
                const uint32_t solid = terrainFlags(computer, x, y) & 0xB;
                if (solid == 9) return uint8_t(RouteGround::HostileWall);
                return uint8_t((solid & 1) ? RouteGround::Blocked : RouteGround::HostileFloor);
            }
            if (hostileLandBeside(computer, rule, x, y, rule.attacked, !rule.heroLand)) return uint8_t(RouteGround::Blocked);
        }
        const uint32_t flags = terrainFlags(computer, x, y);
        if (flags & 0x80) return uint8_t(rule.waterBridge ? RouteGround::Water : RouteGround::Blocked);
        if (flags & 0x100) return uint8_t(rule.lavaBridge ? RouteGround::Lava : RouteGround::Blocked);
        const unsigned owner = ownerAt(computer.world, uint32_t(x), uint32_t(y));
        if (hostileOwner(computer, rule, owner)) {
            if (!rule.heroLand || owner != dk2::g_goodPlayerId) return uint8_t(RouteGround::Blocked);
            // The door is looked for before the solid flag: whether the engine reports a closed door's tile as solid
            // is not verified, and the door is what the route is after.
            if (hostileDoorAt(computer, x, y)) return uint8_t(RouteGround::HostileDoor);
            if (rule.hostileWall && (flags & 0xB) == 9) // solid, diggable, not indestructible
                return uint8_t(!rule.heartRing && besideOwnHeart(computer, rule.tag, x, y) ? RouteGround::Blocked
                                                                                           : RouteGround::HostileWall);
            return uint8_t((flags & 1) ? RouteGround::Blocked : RouteGround::HostileFloor);
        }
        if (flags & 8) {
            if ((flags & 2) || (!rule.heartRing && besideOwnHeart(computer, rule.tag, x, y)))
                return uint8_t(RouteGround::Blocked);
            return uint8_t(terrainAt(computer.world, uint32_t(x), uint32_t(y)) == finiteGoldTerrain ? RouteGround::Gold
                                                                                                    : RouteGround::Earth);
        }
        if (flags & 1) return uint8_t(RouteGround::Blocked);
        return uint8_t(owner == rule.tag ? RouteGround::OwnFloor : RouteGround::OpenGround);
    }

    // The part of the map a path is searched in: the rectangle of the two ends, widened by a margin, inside the map.
    struct RouteWindow {
        int x0 = 0, y0 = 0;
        unsigned width = 0, height = 0;
    };
    constexpr int routeWindowMargin = 32;

    bool routeWindow(MyComputerPlayer &computer, int ax, int ay, int bx, int by, RouteWindow &window) {
        const int mapWidth = computer.world->cmap.width, mapHeight = computer.world->cmap.height;
        if (!inMap(computer, ax, ay) || !inMap(computer, bx, by) || ax >= mapWidth || bx >= mapWidth || ay >= mapHeight ||
            by >= mapHeight)
            return false;
        const int x0 = (ax < bx ? ax : bx) - routeWindowMargin, x1 = (ax < bx ? bx : ax) + routeWindowMargin;
        const int y0 = (ay < by ? ay : by) - routeWindowMargin, y1 = (ay < by ? by : ay) + routeWindowMargin;
        window.x0 = x0 < 0 ? 0 : x0;
        window.y0 = y0 < 0 ? 0 : y0;
        const int right = x1 >= mapWidth ? mapWidth - 1 : x1, bottom = y1 >= mapHeight ? mapHeight - 1 : y1;
        window.width = unsigned(right - window.x0 + 1);
        window.height = unsigned(bottom - window.y0 + 1);
        return window.width <= planSide && window.height <= planSide;
    }

    // -----------------------------------------------------------------------------------------------------------------
    // Hostile ranged devices. One threat model for every reader (the guards of an objective, the operations, the
    // avoidance, suspension and removal of devices, the cover of infinite gold): a device is a hostile ranged trap whose
    // shot does damage, a Fear Trap, or (with
    // [expansion.devices] attacking_doors) a hostile door whose data names a trap; an alarm is known and reported, never
    // a device of any rule. Lines of sight follow the native rule (lineOfSight).

    using DeviceKind = aao::recon::Memory::DeviceKind;
    struct Device {
        int16_t x = 0, y = 0;
        uint16_t range = 0;
        bool hero = false;   // the hero player's: the only kind an operation removes
        uint8_t kind = 0;    // DeviceKind
        uint8_t type = 0;    // the trap's or the door's type
        int16_t threat = 0;  // the threat a Fear Trap radiates (data +0x8C)
        bool square = false; // a door's arm: the 5 x 5 square around the door; its own line sees through doors
        uint16_t owner = 0;  // the owner's player tag
    };
    bool alarmDevice(const Device &device) { return device.kind == uint8_t(DeviceKind::Alarm); }
    constexpr unsigned deviceLimit = 64;
    // The farthest a device is looked for around a tile or a window; a reach is taken as at most this (the game's
    // ranged traps reach 7 tiles at most, a Sentry's 5 plus 2).
    constexpr int deviceScanReach = 8;
    Device planDevices[deviceLimit];
    unsigned planDeviceCount = 0;
    // The window and the length of the path planBetween made last (the path itself is planPath, the ground planGround).
    RouteWindow planWindowLast;
    unsigned planLengthLast = 0;
    unsigned planPassagesLast = 0; // the walls of it a passage nearby replaced

    // The planned ground. While `plannedOn`, a solid tile marked in plannedOpen (map coordinates, planSide wide) is open
    // to the line tests: a tile the plan still has to dig. sightOpenX/Y name one tile more taken as open: the cover test
    // of infinite gold asks what the removal of a tile would expose.
    uint8_t plannedOpen[planTileLimit];
    uint16_t plannedList[aao::recon::Memory::RoutePlan::capacity];
    unsigned plannedCount = 0;
    bool plannedOn = false;
    int sightOpenX = -1, sightOpenY = -1;

    void clearPlannedGround() {
        for (unsigned i = 0; i < plannedCount; ++i) plannedOpen[plannedList[i]] = 0;
        plannedCount = 0;
        plannedOn = false;
    }

    // A tile of a plan still to be dug (diggable now: terrain flag 8 without flag 2) is planned ground.
    void planToDig(MyComputerPlayer &computer, int x, int y) {
        if (x < 0 || y < 0 || x >= int(planSide) || y >= int(planSide) || !inMap(computer, x, y)) return;
        if (plannedCount == aao::recon::Memory::RoutePlan::capacity) return;
        const uint32_t flags = terrainFlags(computer, x, y);
        if (!(flags & 8) || (flags & 2)) return;
        const unsigned index = unsigned(y) * planSide + unsigned(x);
        if (plannedOpen[index]) return;
        plannedOpen[index] = 1;
        plannedList[plannedCount++] = uint16_t(index);
    }

    // A completed, shut door without a barricade on the tile: what stops the sight of creatures and traps (004511A0 with
    // its first flag 0, 004512B0).
    bool sightDoorOn(MyComputerPlayer &computer, int x, int y) {
        const dk2::MyMapElement *const element = mapElementAt(computer.world, uint32_t(x), uint32_t(y));
        if (!element->sceneObjIdx) return false;
        unsigned things = 0;
        for (dk2::CThing *thing = model::firstOnTile(*element); thing && things < 64;
             thing = model::nextOnTile(*thing), ++things)
            if (model::thingType(*thing) == model::thingIsDoor && model::doorBlocksSight(*static_cast<dk2::CDoor *>(thing)))
                return true;
        return false;
    }

    // Does the tile stop a line of sight (004511A0): solid ground (terrain flag 1; the planned ground and the tile
    // sightOpen apart) always, a shut door when `doors`. Water and lava never do.
    bool sightBlocked(MyComputerPlayer &computer, int x, int y, bool doors) {
        if (!inMap(computer, x, y)) return true;
        if (x == sightOpenX && y == sightOpenY) return false;
        if (terrainFlags(computer, x, y) & 1)
            return !(plannedOn && x < int(planSide) && y < int(planSide) && plannedOpen[unsigned(y) * planSide + unsigned(x)]);
        return doors && sightDoorOn(computer, x, y);
    }

    // The kind of a standing ranged trap: its shot does damage (or the shot is not in the table: taken as damaging), or
    // it does none and the trap radiates a threat (a Fear Trap), or neither (an alarm).
    uint8_t trapKind(MyComputerPlayer &computer, const dk2::CTrap &trap) {
        const uint8_t *const shot = model::shotRecord(*computer.world, model::trapShot(trap));
        if (!shot || shot[model::shotDamageTypeOffset] != 0) return uint8_t(DeviceKind::Trap);
        return uint8_t(model::trapThreat(trap) > 0 ? DeviceKind::Fear : DeviceKind::Alarm);
    }

    // A device of a player the keeper is hostile to on a tile, described into `device` (alarms included), or null: a
    // standing ranged trap (a thing of type 3), or with attacking_doors a standing, completed door (type 4) whose data
    // names a trap. A door that is open now is counted: it shuts.
    dk2::CPhysicalThing *hostileDeviceOn(MyComputerPlayer &computer, const aao::recon::Use &use, int x, int y,
                                         Device &device) {
        const dk2::MyMapElement *const element = mapElementAt(computer.world, uint32_t(x), uint32_t(y));
        unsigned things = 0;
        for (dk2::CThing *thing = model::firstOnTile(*element); thing && things < 64;
             thing = model::nextOnTile(*thing), ++things) {
            const uint32_t type = model::thingType(*thing);
            if (type == model::thingIsTrap) {
                auto *const trap = static_cast<dk2::CTrap *>(thing);
                if (!model::trapStands(*trap) || !model::trapRanged(*trap)) continue;
                if (!computer.cplayer->fun_4BF390(model::owner(*thing))) continue;
                device = {};
                device.x = int16_t(x);
                device.y = int16_t(y);
                const uint32_t reach = model::trapReach(*trap);
                device.range = uint16_t(reach > uint32_t(deviceScanReach) ? uint32_t(deviceScanReach) : reach);
                device.hero = model::owner(*trap) == dk2::g_goodPlayerId;
                device.owner = uint16_t(model::owner(*trap));
                device.kind = trapKind(computer, *trap);
                device.type = model::trapType(*trap);
                device.threat = model::trapThreat(*trap);
                return trap;
            }
            if (type == model::thingIsDoor && use.attackingDoors) {
                auto *const door = static_cast<dk2::CDoor *>(thing);
                if (!model::doorTrap(*door) || door->blueprint != 0 || model::doorHealth(*door) <= 0) continue;
                if (!computer.cplayer->fun_4BF390(model::owner(*thing))) continue;
                device = {};
                device.x = int16_t(x);
                device.y = int16_t(y);
                device.range = uint16_t(model::doorArmReach);
                device.square = true;
                device.hero = model::owner(*door) == dk2::g_goodPlayerId;
                device.owner = uint16_t(model::owner(*door));
                device.kind = uint8_t(DeviceKind::Door);
                device.type = model::doorType(*door);
                return door;
            }
        }
        return nullptr;
    }

    // The hero player's device on the tile that an operation removes (no alarm), or null.
    dk2::CPhysicalThing *heroDeviceOn(MyComputerPlayer &computer, const aao::recon::Use &use, int x, int y,
                                      Device &device) {
        dk2::CPhysicalThing *const thing = inMap(computer, x, y) ? hostileDeviceOn(computer, use, x, y, device) : nullptr;
        return thing && device.hero && !alarmDevice(device) ? thing : nullptr;
    }

    // Does the device reach the tile: the trap's reach (squared tile distance below the squared reach, 004A9617) or the
    // door arm's square, and the native line of sight from the device's tile; the device's own tile counts.
    bool deviceReaches(MyComputerPlayer &computer, const Device &device, int x, int y) {
        const int dx = x - device.x, dy = y - device.y;
        if (device.square ? (absolute(dx) > model::doorArmReach || absolute(dy) > model::doorArmReach)
                          : !aao::recon::deviceCovers(dx, dy, device.range))
            return false;
        if (!dx && !dy) return true;
        const bool doors = !device.square; // the door's arm tests solid ground only (004A61B8)
        return aao::recon::lineOfSight(device.x, device.y, x, y,
            [&](int tx, int ty) { return sightBlocked(computer, tx, ty, doors); });
    }

    // The hostile devices on the tiles of a rectangle widened by deviceScanReach (at most deviceLimit, alarms
    // included). A trap stands on a tile of its owner (its own tick removes it otherwise, 004A8535), and so does a
    // door, so the keeper's tiles are skipped.
    unsigned devicesAround(MyComputerPlayer &computer, const aao::recon::Use &use, int x0, int y0, int x1, int y1,
                           Device *out) {
        const unsigned tag = computer.cplayer->f0_tagId;
        unsigned count = 0;
        for (int y = y0 - deviceScanReach; y <= y1 + deviceScanReach; ++y)
            for (int x = x0 - deviceScanReach; x <= x1 + deviceScanReach; ++x) {
                if (x < 0 || y < 0 || !inMap(computer, x, y)) continue;
                if (ownerAt(computer.world, uint32_t(x), uint32_t(y)) == tag) continue;
                Device device;
                if (count == deviceLimit || !hostileDeviceOn(computer, use, x, y, device)) continue;
                out[count++] = device;
            }
        return count;
    }

    // A hostile device (no alarm) whose reach covers the tile (`heroOnly`: of the hero player), looked for around it.
    bool deviceReaching(MyComputerPlayer &computer, const aao::recon::Use &use, int x, int y, bool heroOnly,
                        Device &found) {
        Device list[deviceLimit];
        const unsigned count = devicesAround(computer, use, x, y, x, y, list);
        for (unsigned i = 0; i < count; ++i) {
            if (alarmDevice(list[i]) || (heroOnly && !list[i].hero)) continue;
            if (!deviceReaches(computer, list[i], x, y)) continue;
            found = list[i];
            return true;
        }
        return false;
    }

    bool devicesKnown(const aao::recon::Use &use) {
        if (use.devicesAvoid || use.devicesRemoval || use.guardedObjectives) return true;
        for (const auto &requirement : use.requirements)
            if (!requirement.takeGuarded) return true; // its guards are judged
        return false;
    }

    // The working positions of the gem seam beside a tile (its orthogonal gem neighbours and the gems joined to them, at
    // most 64): the orthogonal neighbours of the seam's gem tiles that are no gem, have no terrain flag 2 (the tiles
    // surveyMap takes an access tile from) and are no lava (0x100: nobody stands there), at most `limit`. The protected
    // sites of the infinite gold cover (coverSite) take their working positions by the same rule.
    unsigned seamWorkingPositions(MyComputerPlayer &computer, int x, int y, int16_t *xs, int16_t *ys, unsigned limit) {
        static constexpr int steps[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
        constexpr unsigned seamLimit = 64;
        int16_t seamX[seamLimit], seamY[seamLimit];
        unsigned seam = 0;
        const auto known = [&](int tx, int ty) {
            for (unsigned i = 0; i < seam; ++i)
                if (seamX[i] == tx && seamY[i] == ty) return true;
            return false;
        };
        for (const auto &step : steps) {
            const int nx = x + step[0], ny = y + step[1];
            if (seam < seamLimit && inMap(computer, nx, ny) && terrainAt(computer.world, uint32_t(nx), uint32_t(ny)) == gemTerrain &&
                !known(nx, ny)) {
                seamX[seam] = int16_t(nx);
                seamY[seam++] = int16_t(ny);
            }
        }
        for (unsigned next = 0; next < seam; ++next)
            for (const auto &step : steps) {
                const int nx = seamX[next] + step[0], ny = seamY[next] + step[1];
                if (seam < seamLimit && inMap(computer, nx, ny) &&
                    terrainAt(computer.world, uint32_t(nx), uint32_t(ny)) == gemTerrain && !known(nx, ny)) {
                    seamX[seam] = int16_t(nx);
                    seamY[seam++] = int16_t(ny);
                }
            }
        unsigned count = 0;
        for (unsigned i = 0; i < seam; ++i)
            for (const auto &step : steps) {
                const int nx = seamX[i] + step[0], ny = seamY[i] + step[1];
                if (count == limit || !inMap(computer, nx, ny)) continue;
                if ((terrainFlags(computer, nx, ny) & 0x102) || terrainAt(computer.world, uint32_t(nx), uint32_t(ny)) == gemTerrain)
                    continue;
                bool seen = false;
                for (unsigned k = 0; k < count && !seen; ++k) seen = xs[k] == nx && ys[k] == ny;
                if (seen) continue;
                xs[count] = int16_t(nx);
                ys[count++] = int16_t(ny);
            }
        return count;
    }
    constexpr unsigned workingPositionLimit = 32;

    // -----------------------------------------------------------------------------------------------------------------
    // [economy.infinite_gold_cover]: the cover of infinite gold mining sites. The firing positions and the protected
    // sites are kept in Memory::InfiniteGoldCover (filled by the scan and the expansion survey); the rules ask them
    // here.

    using CoverState = aao::recon::Memory::InfiniteGoldCover;
    using FiringPosition = aao::recon::Memory::FiringPosition;
    using Cover = aao::recon::Memory::Cover;
    constexpr uint8_t noFiringType = 255;

    bool coverActive(const aao::recon::Use &use) { return use.infiniteGoldCover && use.memory; }

    // Does the firing position reach the tile: a creature's reach (plus the margin) or a device's, and the native line
    // of sight; a shut door stops the line of a creature and of a trap, not the door arm's own.
    bool positionReaches(MyComputerPlayer &computer, const FiringPosition &from, int x, int y) {
        const int dx = x - from.x, dy = y - from.y;
        const bool square = from.device && from.kind == uint8_t(DeviceKind::Door);
        if (square ? (absolute(dx) > model::doorArmReach || absolute(dy) > model::doorArmReach)
                   : !aao::recon::deviceCovers(dx, dy, from.reach))
            return false;
        if (!dx && !dy) return true;
        return aao::recon::lineOfSight(from.x, from.y, x, y,
            [&](int tx, int ty) { return sightBlocked(computer, tx, ty, !square); });
    }

    // Is the tile under fire: a firing position reaches it (the first is named in `fire`). Without
    // `removable` the devices the keeper removes itself are left out.
    bool underFire(MyComputerPlayer &computer, const CoverState &cover, int x, int y, unsigned *fire = nullptr,
                   bool removable = true) {
        for (unsigned i = 0; i < cover.positionCount && i < CoverState::positionCapacity; ++i)
            if ((removable || !cover.positions[i].removable) && positionReaches(computer, cover.positions[i], x, y)) {
                if (fire) *fire = i;
                return true;
            }
        return false;
    }

    // Could the firing position reach the tile by distance alone (the reach test without the line).
    bool withinReach(const FiringPosition &from, int x, int y) {
        const int dx = x - from.x, dy = y - from.y;
        if (from.device && from.kind == uint8_t(DeviceKind::Door))
            return absolute(dx) <= model::doorArmReach && absolute(dy) <= model::doorArmReach;
        return aao::recon::deviceCovers(dx, dy, from.reach);
    }

    // Does (x, y) lie in the rectangle of two tiles (the tiles a line between them can enter).
    bool betweenTiles(int x, int y, int ax, int ay, int bx, int by) {
        return x >= (ax < bx ? ax : bx) && x <= (ax < bx ? bx : ax) && y >= (ay < by ? ay : by) && y <= (ay < by ? by : ay);
    }

    // The ground around a working position: the Imps that mine a gem stand, haul and wait within this many
    // tiles of it (a square), so a solid tile there that fire would reach once it is opened stays.
    constexpr int coverGroundTiles = 2;

    bool coverGroundOf(const aao::recon::Memory::WorkPosition &work, int x, int y) {
        return absolute(x - work.x) <= coverGroundTiles && absolute(y - work.y) <= coverGroundTiles;
    }

    // Is (x, y) cover of a protected site: its removal would put under fire a working position of the site that is out
    // of fire now; or (a tile that would itself be under fire once opened is not mined) it lies in the ground around a
    // working position and a firing position reaches it. Both hold for a site the keeper works and for an eligible one
    // it does not work yet, so the cover is not lost before the site is chosen (Alcatraz). Names the working position
    // and the firing position.
    bool coverTile(MyComputerPlayer &computer, const CoverState &cover, int x, int y, unsigned &work, unsigned &fire) {
        if (!cover.positionCount) return false;
        for (unsigned w = 0; w < cover.workCount && w < CoverState::workCapacity; ++w) {
            if (!coverGroundOf(cover.work[w], x, y)) continue;
            if (!underFire(computer, cover, x, y, &fire)) break;
            work = w;
            return true;
        }
        for (unsigned w = 0; w < cover.workCount && w < CoverState::workCapacity; ++w) {
            const auto &position = cover.work[w];
            if (position.x == x && position.y == y) continue;
            bool candidate = false;
            for (unsigned f = 0; f < cover.positionCount && !candidate; ++f) {
                const FiringPosition &from = cover.positions[f];
                candidate = withinReach(from, position.x, position.y) &&
                    betweenTiles(x, y, from.x, from.y, position.x, position.y);
            }
            if (!candidate || underFire(computer, cover, position.x, position.y)) continue; // under fire already
            for (unsigned f = 0; f < cover.positionCount; ++f) {
                const FiringPosition &from = cover.positions[f];
                if (!withinReach(from, position.x, position.y) || !betweenTiles(x, y, from.x, from.y, position.x, position.y))
                    continue;
                sightOpenX = x;
                sightOpenY = y;
                const bool opened = positionReaches(computer, from, position.x, position.y);
                sightOpenX = sightOpenY = -1;
                if (opened) {
                    work = w;
                    fire = f;
                    return true;
                }
            }
        }
        return false;
    }

    // R2: a gem tile is held while every open orthogonal neighbour (not solid, not lava: where an Imp stands to mine it)
    // lies under fire: one open side out of fire is enough to mine it.
    bool gemHeld(MyComputerPlayer &computer, const CoverState &cover, int x, int y, int &workX, int &workY, unsigned &fire) {
        if (!cover.positionCount) return false;
        static constexpr int steps[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
        bool exposed = false;
        for (const auto &step : steps) {
            const int nx = x + step[0], ny = y + step[1];
            if (!inMap(computer, nx, ny) || (terrainFlags(computer, nx, ny) & 0x101)) continue;
            unsigned from = 0;
            if (!underFire(computer, cover, nx, ny, &from)) return false;
            if (exposed) continue;
            exposed = true;
            fire = from;
            workX = nx;
            workY = ny;
        }
        return exposed;
    }

    // Remembers a tile reported as kept cover (reported once until it is released).
    void keepCoverTile(MyComputerPlayer &computer, const aao::recon::Use &use, CoverState &cover, int x, int y,
                       int workX, int workY, const FiringPosition &from) {
        for (unsigned i = 0; i < cover.keptCount && i < CoverState::tileCapacity; ++i)
            if (cover.kept[i].x == x && cover.kept[i].y == y) return;
        if (cover.keptCount < CoverState::tileCapacity) {
            auto &kept = cover.kept[cover.keptCount++];
            kept.x = uint16_t(x);
            kept.y = uint16_t(y);
            kept.workX = uint16_t(workX);
            kept.workY = uint16_t(workY);
            kept.fireX = from.x;
            kept.fireY = from.y;
            kept.type = from.type;
        }
        use.memory->coverEvent(computer, Cover::Kept, unsigned(x), unsigned(y), unsigned(workX), unsigned(workY), from.x,
            from.y, from.type);
    }

    // R1 and R2 at a tile the seam dig or its connecting earth would mark: true (reported) when the cover keeps it.
    bool coverRefuses(MyComputerPlayer &computer, const aao::recon::Use &use, int x, int y) {
        if (!coverActive(use)) return false;
        CoverState &cover = use.memory->infiniteGoldCover(computer);
        if (!cover.positionCount) return false;
        unsigned fire = 0;
        if (terrainAt(computer.world, uint32_t(x), uint32_t(y)) == gemTerrain) {
            int workX = 0, workY = 0;
            if (!gemHeld(computer, cover, x, y, workX, workY, fire)) return false;
            const FiringPosition &from = cover.positions[fire];
            use.memory->coverEvent(computer, Cover::GemHeld, unsigned(x), unsigned(y), unsigned(workX), unsigned(workY),
                from.x, from.y, from.type);
            return true;
        }
        unsigned work = 0;
        if (!coverTile(computer, cover, x, y, work, fire)) return false;
        keepCoverTile(computer, use, cover, x, y, cover.work[work].x, cover.work[work].y, cover.positions[fire]);
        return true;
    }

    // R3 and R6: is the tile under fire from a remembered firing position. R3 leaves out (`removable` false) the
    // devices the objective's own route removes before it works there (else they would make every side of the infinite
    // gold of Furnace unsafe, and the route that removes them would never start).
    bool coverExposed(MyComputerPlayer &computer, const aao::recon::Use &use, int x, int y, bool removable) {
        if (!coverActive(use)) return false;
        const CoverState &cover = use.memory->infiniteGoldCover(computer);
        return cover.positionCount && underFire(computer, cover, x, y, nullptr, removable);
    }

    // Names the firing position that makes every side of an infinite gold seam unsafe (R3).
    void reportFire(MyComputerPlayer &computer, const aao::recon::Use &use, int x, int y) {
        const CoverState &cover = use.memory->infiniteGoldCover(computer);
        unsigned fire = 0;
        if (!underFire(computer, cover, x, y, &fire, false)) return;
        const FiringPosition &from = cover.positions[fire];
        report(computer, use, "EXPANSION_OBJECTIVE", "INFINITE_GOLD_UNDER_FIRE", true, unsigned(y) << 16 | unsigned(x),
            "policy=infinite_gold_cover side_x=%d side_y=%d fire_x=%u fire_y=%u source=%s type=%u reach=%u", x, y,
            unsigned(from.x), unsigned(from.y), from.device ? "device" : "creature", unsigned(from.type),
            unsigned(from.reach));
    }

    // The expansion survey's sites: the survey begins (the sites are found afresh), adds a seam, and ends (an unchosen
    // seam is protected only while the keeper wants another gem seam: expansion.infinite_gold_deposits).
    void coverSurveyBegins(MyComputerPlayer &computer, const aao::recon::Use &use) {
        if (!coverActive(use)) return;
        CoverState &cover = use.memory->infiniteGoldCover(computer);
        cover.siteCount = 0;
        cover.workCount = 0;
    }

    void coverSite(MyComputerPlayer &computer, const aao::recon::Use &use, bool chosen, const uint32_t *seam,
                   size_t seamSize) {
        if (!coverActive(use) || !seamSize) return;
        CoverState &cover = use.memory->infiniteGoldCover(computer);
        if (cover.siteCount >= CoverState::siteCapacity) return;
        const unsigned site = cover.siteCount++;
        cover.sites[site].chosen = chosen;
        cover.sites[site].protect = true;
        cover.sites[site].x = uint16_t(seam[0] & 0xFFFF);
        cover.sites[site].y = uint16_t(seam[0] >> 16);
        static constexpr int steps[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
        for (size_t index = 0; index < seamSize; ++index) {
            const int sx = int(seam[index] & 0xFFFF), sy = int(seam[index] >> 16);
            for (const auto &step : steps) {
                const int nx = sx + step[0], ny = sy + step[1];
                if (cover.workCount >= CoverState::workCapacity || !inMap(computer, nx, ny)) continue;
                if ((terrainFlags(computer, nx, ny) & 0x102) || terrainAt(computer.world, uint32_t(nx), uint32_t(ny)) == gemTerrain)
                    continue;
                bool seen = false;
                for (unsigned k = 0; k < cover.workCount && !seen; ++k)
                    seen = cover.work[k].x == nx && cover.work[k].y == ny;
                if (seen) continue;
                auto &work = cover.work[cover.workCount++];
                work.x = uint16_t(nx);
                work.y = uint16_t(ny);
                work.site = uint8_t(site);
            }
        }
    }

    void coverSurveyEnds(MyComputerPlayer &computer, const aao::recon::Use &use, bool moreWanted) {
        if (!coverActive(use) || moreWanted) return;
        CoverState &cover = use.memory->infiniteGoldCover(computer);
        uint8_t map[CoverState::siteCapacity] = {};
        bool kept[CoverState::siteCapacity] = {};
        const unsigned before = cover.siteCount;
        unsigned sites = 0;
        for (unsigned i = 0; i < before && i < CoverState::siteCapacity; ++i) {
            if (!cover.sites[i].chosen) continue;
            kept[i] = true;
            map[i] = uint8_t(sites);
            cover.sites[sites++] = cover.sites[i];
        }
        unsigned work = 0;
        for (unsigned i = 0; i < cover.workCount && i < CoverState::workCapacity; ++i) {
            const unsigned site = cover.work[i].site;
            if (site >= before || !kept[site]) continue; // a working position of an unchosen seam
            auto position = cover.work[i];
            position.site = map[site];
            cover.work[work++] = position;
        }
        cover.siteCount = uint8_t(sites);
        cover.workCount = uint8_t(work);
    }

    // R7: the seam dig at its target begins, counts a mark or a tile the cover kept, and ends.
    void coverSeamBegins(MyComputerPlayer &computer, const aao::recon::Use &use) {
        if (!coverActive(use)) return;
        CoverState &cover = use.memory->infiniteGoldCover(computer);
        cover.seamKnown = true;
        cover.seamX = computer.digRoomAtX;
        cover.seamY = computer.digRoomAtY;
        cover.seamMarks = cover.seamHeld = 0;
    }

    void coverSeamTally(MyComputerPlayer &computer, const aao::recon::Use &use, bool marked) {
        if (!coverActive(use)) return;
        CoverState &cover = use.memory->infiniteGoldCover(computer);
        if (!cover.seamKnown || cover.seamX != computer.digRoomAtX || cover.seamY != computer.digRoomAtY) return;
        uint16_t &count = marked ? cover.seamMarks : cover.seamHeld;
        if (count < 0xFFFF) ++count;
    }

    void coverSeamEnds(MyComputerPlayer &computer, const aao::recon::Use &use) {
        if (!coverActive(use)) return;
        CoverState &cover = use.memory->infiniteGoldCover(computer);
        const bool same = cover.seamKnown && cover.seamX == computer.digRoomAtX && cover.seamY == computer.digRoomAtY;
        cover.seamKnown = false;
        if (!same || cover.seamMarks || !cover.seamHeld) return;
        if (terrainAt(computer.world, computer.digRoomAtX, computer.digRoomAtY) == gemTerrain) return; // a finite seam only
        use.memory->coverEvent(computer, Cover::SeamFailed, computer.digRoomAtX, computer.digRoomAtY, 0, 0, 0, 0,
            noFiringType);
    }

    // R4 in the planner's window: the cover tiles of the last scan are not diggable (the two ends apart), and on a
    // route to a gem seam (planGemRoute) a step under fire from a creature's firing position pays threatened_tile.
    bool planGemRoute = false;
    void setPlanGemRoute(bool gemRoute) { planGemRoute = gemRoute; }
    void coverOnPlan(MyComputerPlayer &computer, const aao::recon::Use &use, const RouteWindow &window, unsigned from,
                     unsigned to) {
        const CoverState &cover = use.memory->infiniteGoldCover(computer);
        const int right = window.x0 + int(window.width) - 1, bottom = window.y0 + int(window.height) - 1;
        for (unsigned i = 0; i < cover.coverCount && i < CoverState::tileCapacity; ++i) {
            const int x = cover.cover[i].x, y = cover.cover[i].y;
            if (x < window.x0 || y < window.y0 || x > right || y > bottom) continue;
            const unsigned tile = unsigned(y - window.y0) * window.width + unsigned(x - window.x0);
            if (planGemRoute && cover.cover[i].removable) continue; // the route removes the device first
            if (tile != from && tile != to) planGround[tile] = uint8_t(RouteGround::Blocked);
        }
        if (!planGemRoute) return;
        for (unsigned f = 0; f < cover.positionCount && f < CoverState::positionCapacity; ++f) {
            const FiringPosition &position = cover.positions[f];
            if (position.device) continue; // the devices are marked by their own rule
            const int reach = int(position.reach);
            for (int y = position.y - reach; y <= position.y + reach; ++y)
                for (int x = position.x - reach; x <= position.x + reach; ++x) {
                    if (x < window.x0 || y < window.y0 || x > right || y > bottom) continue;
                    if (!positionReaches(computer, position, x, y)) continue;
                    planGround[unsigned(y - window.y0) * window.width + unsigned(x - window.x0)] |= aao::recon::routeThreatened;
                }
        }
    }

    // The least-cost path between two tiles of the map, into planPath (window indices); the window and the ground stay
    // in planGround for the caller. The two ends are never blocked for their own route: the cursor stands on the start,
    // and the target is the tile the route was sent to. Returns the number of tiles (0: no path).
    // The tiles inside the reach of a hostile ranged device carry routeThreatened (a step onto one costs
    // RouteCosts::threatened more, 0 without [expansion.devices] avoid). Under avoid the device's own tile is blocked,
    // unless the device is one an operation removes (the hero player's, with removal): the route then stops before its
    // reach, and the tile is free once the device is gone. An alarm marks nothing; the cover of infinite gold is not
    // diggable (R4).
    unsigned planBetween(MyComputerPlayer &computer, const aao::recon::Use &use, GroundRule &rule, int fromX, int fromY,
                         int toX, int toY, RouteWindow &window, uint32_t &cost) {
        cost = 0;
        planLengthLast = 0;
        planDeviceCount = 0;
        if (!routeWindow(computer, fromX, fromY, toX, toY, window)) return 0;
        planWindowLast = window;
        for (unsigned wy = 0; wy < window.height; ++wy)
            for (unsigned wx = 0; wx < window.width; ++wx)
                planGround[wy * window.width + wx] = routeGroundAt(computer, rule, window.x0 + int(wx), window.y0 + int(wy));
        const unsigned from = unsigned(fromY - window.y0) * window.width + unsigned(fromX - window.x0);
        const unsigned to = unsigned(toY - window.y0) * window.width + unsigned(toX - window.x0);
        if (devicesKnown(use)) {
            const int right = window.x0 + int(window.width) - 1, bottom = window.y0 + int(window.height) - 1;
            planDeviceCount = devicesAround(computer, use, window.x0, window.y0, right, bottom, planDevices);
            for (unsigned i = 0; i < planDeviceCount; ++i) {
                const Device &device = planDevices[i];
                if (alarmDevice(device)) continue;
                const int reach = int(device.range);
                for (int y = device.y - reach; y <= device.y + reach; ++y)
                    for (int x = device.x - reach; x <= device.x + reach; ++x) {
                        if (x < window.x0 || y < window.y0 || x > right || y > bottom) continue;
                        if (!deviceReaches(computer, device, x, y)) continue;
                        const unsigned tile = unsigned(y - window.y0) * window.width + unsigned(x - window.x0);
                        planGround[tile] |= aao::recon::routeThreatened;
                        if (x == device.x && y == device.y && use.devicesAvoid && !(device.hero && use.devicesRemoval))
                            planGround[tile] = uint8_t(RouteGround::Blocked);
                    }
            }
        }
        if (use.routeCosts.guarded) { // [expansion.route] guarded_tile
            surveyGuards(computer, use.routeCosts.guardReach);
            for (unsigned wy = 0; wy < window.height; ++wy)
                for (unsigned wx = 0; wx < window.width; ++wx) {
                    uint8_t &ground = planGround[wy * window.width + wx];
                    if (groundKind(ground) != uint8_t(RouteGround::Blocked) &&
                        groundKind(ground) != uint8_t(RouteGround::OwnFloor) &&
                        guardNearTile(window.x0 + int(wx), window.y0 + int(wy)))
                        ground |= aao::recon::routeGuarded;
                }
        }
        if (coverActive(use)) coverOnPlan(computer, use, window, from, to);
        if (groundKind(planGround[to]) == uint8_t(RouteGround::Blocked)) planGround[to] = uint8_t(RouteGround::OpenGround);
        unsigned length = aao::recon::planRoute(planGround, window.width, window.height, from, to, use.routeCosts,
            planPath, aao::recon::Memory::RoutePlan::capacity, cost);
        unsigned avoided = 0;
        length = aao::recon::preferPassages(planGround, window.width, window.height, use.routeCosts, planPath, length,
            aao::recon::Memory::RoutePlan::capacity, cost, avoided);
        planLengthLast = length;
        planPassagesLast = avoided;
        return length;
    }

    // -----------------------------------------------------------------------------------------------------------------
    // The guards of an objective.

    // A creature that can interfere: of a player the keeper is hostile to (heroes, hostile keepers), no worker, not
    // unconscious and not held by a captor.
    bool hostileFighter(MyComputerPlayer &computer, const dk2::CThing &thing) {
        if (model::thingType(thing) != model::thingIsCreature) return false;
        if (model::owner(thing) == computer.cplayer->f0_tagId || !computer.cplayer->fun_4BF390(model::owner(thing)))
            return false;
        const auto &creature = static_cast<const CCreature &>(thing);
        if (model::isWorker(*model::definition(creature))) return false;
        return !(model::stateFlags(creature) & model::flagNeverPicked) && creature.prisonOwner == 0;
    }

    // A creature attacks only what it sees: within DistanceCanSee (CCreature definition +0x77B, 4 whole tiles for all
    // 46 creatures of the 1.7 data) in the native line of sight 004512F0.
    constexpr int creatureSightTiles = 4;

    // The liquids of the guards' walk: bit 0 water, bit 1 lava.
    constexpr unsigned liquidWater = 1, liquidLava = 2, liquidBoth = 3;

    // The liquids a creature may step into. The navigation setup CCreature::fun_48EBF0 lets it enter lava with its
    // definition's flag 0x20 (+0x686, 0048EC20) and water with 0x10 (0048EC4D), or both while its flight test
    // CCreature::fun_48ED40 says it flies (the flying creatures of the 1.7 data, the Firefly and the Fairy, carry both
    // flags anyway); the step test sub_4C8BD0 then refuses the step into the other liquid (004C8C9C..004C8CDF). A step
    // within the liquid it already stands in is never refused, so that liquid is counted as one it may cross.
    unsigned creatureLiquids(const CCreature &creature, unsigned standingIn) {
        const uint8_t flags = model::definitionFlags(*model::definition(creature));
        return (flags & model::definitionWalksWater ? liquidWater : 0u) |
            (flags & model::definitionWalksLava ? liquidLava : 0u) | standingIn;
    }

    // The tiles within a distance of a hostile fighter (guardNear, planSide wide), filled afresh by every survey.
    uint8_t guardNear[planTileLimit];

    void surveyGuards(MyComputerPlayer &computer, unsigned reach) {
        std::memset(guardNear, 0, sizeof(guardNear));
        const int radius = int(reach);
        unsigned players = 0;
        for (CPlayer *player = static_cast<CPlayer *>(dk2::sceneObjects[computer.cplayer->plist->allocatedList]);
             player && players < 32; player = static_cast<CPlayer *>(dk2::sceneObjects[player->nextIdx]), ++players) {
            if (player->f0_tagId == computer.cplayer->f0_tagId || !computer.cplayer->fun_4BF390(player->f0_tagId)) continue;
            unsigned walked = 0;
            for (CCreature *creature = model::firstCreature(*player); creature && walked < 2048;
                 creature = model::nextOwned(*creature), ++walked) {
                if (!hostileFighter(computer, *creature)) continue;
                const dk2::Vec3i &position = model::position(*creature);
                const int cx = position.x >> 12, cy = position.y >> 12;
                for (int y = cy - radius; y <= cy + radius; ++y)
                    for (int x = cx - radius; x <= cx + radius; ++x)
                        if (x >= 0 && y >= 0 && x < int(planSide) && y < int(planSide) &&
                            (x - cx) * (x - cx) + (y - cy) * (y - cy) <= radius * radius)
                            guardNear[y * int(planSide) + x] = 1;
            }
        }
    }

    bool guardNearTile(int x, int y) {
        return x >= 0 && y >= 0 && x < int(planSide) && y < int(planSide) && guardNear[y * int(planSide) + x] != 0;
    }

    constexpr unsigned guardWalkLimit = 32; // the window's margin: a longer walk would leave it
    uint8_t guardSteps[planTileLimit]; // 0: not reached; else the walk's step count plus one
    uint16_t guardQueue[planTileLimit];
    // The walks of the creatures that cross fewer liquids than every one (no liquid, water, lava), made when needed.
    uint8_t guardLiquidSteps[liquidBoth][planTileLimit];
    uint16_t guardLiquidQueue[planTileLimit];

    // The liquid of a tile for a walking creature: its terrain's water (0x80) or lava (0x100) flag, none on a bridge
    // (the room lies on the liquid, whose flag the tile keeps).
    unsigned walkLiquid(MyComputerPlayer &computer, int x, int y) {
        const uint32_t flags = terrainFlags(computer, x, y);
        if (!(flags & 0x180)) return 0;
        const dk2::MyMapElement *const element = mapElementAt(computer.world, uint32_t(x), uint32_t(y));
        if (const unsigned roomId = element->_roomIdFFF & 0xFFF) {
            const CRoom *const room = roomObject(roomId);
            if (room && bridgeRoom(room->typeId)) return 0;
        }
        return flags & 0x80 ? liquidWater : liquidLava;
    }

    // The guards' walk on from the tiles queued in `queue` [0, tail) (their `steps` 1): at most `reach` steps over
    // ground that is not solid, not the keeper's and, of the liquids, only `liquids`. Returns the tiles reached.
    unsigned guardWalk(MyComputerPlayer &computer, const RouteWindow &window, unsigned reach, unsigned liquids,
                       uint8_t *steps, uint16_t *queue, unsigned tail) {
        const unsigned tag = computer.cplayer->f0_tagId;
        static constexpr int moves[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
        for (unsigned head = 0; head < tail;) {
            const unsigned tile = queue[head++];
            const unsigned taken = steps[tile] - 1u;
            if (taken >= reach) continue;
            const int wx = int(tile % window.width), wy = int(tile / window.width);
            for (const auto &move : moves) {
                const int nx = wx + move[0], ny = wy + move[1];
                if (nx < 0 || ny < 0 || nx >= int(window.width) || ny >= int(window.height)) continue;
                const unsigned next = unsigned(ny) * window.width + unsigned(nx);
                const int mapX = window.x0 + nx, mapY = window.y0 + ny;
                if (steps[next] || !inMap(computer, mapX, mapY)) continue;
                if (terrainFlags(computer, mapX, mapY) & 1) continue; // solid ground stops the walk
                if (walkLiquid(computer, mapX, mapY) & ~liquids) continue; // a liquid these creatures do not enter
                if (ownerAt(computer.world, uint32_t(mapX), uint32_t(mapY)) == tag) continue; // the keeper's side
                steps[next] = uint8_t(taken + 2);
                queue[tail++] = uint16_t(next);
            }
        }
        return tail;
    }

    // Counts a device that covers a judged tile into the tally (an alarm only as an alarm).
    void tallyDevice(aao::recon::Memory::DeviceTally &tally, const Device &device, bool planned) {
        uint8_t &count = device.kind == uint8_t(DeviceKind::Alarm) ? tally.alarms
            : device.kind == uint8_t(DeviceKind::Door) ? tally.doors
            : device.kind == uint8_t(DeviceKind::Fear) ? tally.fear : tally.traps;
        if (count < 0xFF) ++count;
        if (alarmDevice(device)) return;
        if (planned && tally.plannedLines < 0xFF) ++tally.plannedLines;
        if (tally.first) return;
        tally.first = true;
        tally.firstKind = device.kind;
        tally.firstType = device.type;
        tally.firstX = uint16_t(device.x);
        tally.firstY = uint16_t(device.y);
    }

    unsigned tallyDevices(const aao::recon::Memory::DeviceTally &tally) {
        return unsigned(tally.traps) + tally.doors + tally.fear;
    }

    // The hostile forces that guard the objective at (x, y). The judged tiles are the target and (`path`: the path
    // planBetween made last) the tiles of the path that are not the keeper's floor; a tile of the path that is still to
    // be dug or bridged is one: once it is open, what stands beside it can step onto it. A guard is a hostile fighter
    // that can walk, within guard_walk_tiles steps over ground that is not solid and not the keeper's, to a judged tile,
    // crossing only the liquids it may step into (creatureLiquids: a Salamander in a lava lake guards the lake's
    // island, a Warlock beyond the lava does not); or one that such a walk over any liquid finds and that fires on a
    // judged tile from where it stands, within its ranged reach and its sight, in a clear line. The others are no
    // guards: they cannot reach the objective or its approach. The devices are the hostile ones whose reach covers a
    // judged tile. The devices are counted by kind (an alarm guards nothing); with working_positions the working
    // positions of an infinite gold objective are judged tiles too, and with planned_ground a device whose line to a
    // judged tile only the path's tiles still to be dug open counts. The creatures and devices of `spared` (a player
    // tag, 0: none) are left out.
    void objectiveGuards(MyComputerPlayer &computer, const aao::recon::Use &use, unsigned kind, int x, int y, bool path,
                         unsigned &guards, aao::recon::Memory::DeviceTally &tally, uint16_t spared) {
        guards = 0;
        tally = {};
        RouteWindow window = planWindowLast;
        unsigned length = planLengthLast;
        if (!path || length < 2) {
            length = 0;
            if (!routeWindow(computer, x, y, x, y, window)) return;
            planDeviceCount = devicesAround(computer, use, window.x0, window.y0, window.x0 + int(window.width) - 1,
                window.y0 + int(window.height) - 1, planDevices);
        }
        if (x < window.x0 || y < window.y0 || x >= window.x0 + int(window.width) || y >= window.y0 + int(window.height))
            return;
        std::memset(guardSteps, 0, size_t(window.width) * window.height);
        unsigned tail = 0;
        const auto seed = [&](unsigned tile) {
            if (guardSteps[tile]) return;
            guardSteps[tile] = 1;
            guardQueue[tail++] = uint16_t(tile);
        };
        seed(unsigned(y - window.y0) * window.width + unsigned(x - window.x0));
        for (unsigned i = 1; i < length; ++i)
            if (groundKind(planGround[planPath[i]]) != uint8_t(RouteGround::OwnFloor)) seed(planPath[i]);
        if (use.workingPositions && kind == unsigned(Objective::InfiniteGold)) { // working positions at the gold
            int16_t xs[workingPositionLimit], ys[workingPositionLimit];
            const unsigned count = seamWorkingPositions(computer, x, y, xs, ys, workingPositionLimit);
            for (unsigned i = 0; i < count; ++i)
                if (xs[i] >= window.x0 && ys[i] >= window.y0 && xs[i] < window.x0 + int(window.width) &&
                    ys[i] < window.y0 + int(window.height))
                    seed(unsigned(ys[i] - window.y0) * window.width + unsigned(xs[i] - window.x0));
        }
        const unsigned seeds = tail;
        if (use.plannedGround && length >= 2) // planned_ground
            for (unsigned i = 1; i < length; ++i)
                planToDig(computer, window.x0 + int(planPath[i] % window.width), window.y0 + int(planPath[i] / window.width));
        for (unsigned d = 0; d < planDeviceCount; ++d) {
            if (spared && planDevices[d].owner == spared) continue;
            const auto covered = [&] {
                for (unsigned i = 0; i < seeds; ++i)
                    if (deviceReaches(computer, planDevices[d], window.x0 + int(guardQueue[i] % window.width),
                            window.y0 + int(guardQueue[i] / window.width)))
                        return true;
                return false;
            };
            bool covers = covered(), planned = false;
            if (!covers && plannedCount) {
                plannedOn = true;
                covers = planned = covered();
                plannedOn = false;
            }
            if (covers) tallyDevice(tally, planDevices[d], planned);
        }
        clearPlannedGround();
        const unsigned reach = use.guardWalkTiles < guardWalkLimit ? use.guardWalkTiles : guardWalkLimit;
        // The walk over every liquid finds the creatures that may guard; each is then judged by the walk of the liquids
        // it may cross (made once, when a creature first needs it), or by its fire.
        const unsigned found = guardWalk(computer, window, reach, liquidBoth, guardSteps, guardQueue, tail);
        bool walked[liquidBoth] = {};
        const auto reaches = [&](unsigned liquids, unsigned tile) {
            if (liquids == liquidBoth) return true; // the walk that found it
            if (!walked[liquids]) {
                walked[liquids] = true;
                uint8_t *const steps = guardLiquidSteps[liquids];
                std::memset(steps, 0, size_t(window.width) * window.height);
                for (unsigned i = 0; i < seeds; ++i) {
                    steps[guardQueue[i]] = 1;
                    guardLiquidQueue[i] = guardQueue[i];
                }
                guardWalk(computer, window, reach, liquids, steps, guardLiquidQueue, seeds);
            }
            return guardLiquidSteps[liquids][tile] != 0;
        };
        const auto fires = [&](const CCreature &creature, int fromX, int fromY) {
            const unsigned ranged = creatureRangedReach(*computer.world, creature);
            const int range = int(ranged < unsigned(creatureSightTiles) ? ranged : unsigned(creatureSightTiles));
            if (!range) return false;
            for (unsigned i = 0; i < seeds; ++i) {
                const int sx = window.x0 + int(guardQueue[i] % window.width), sy = window.y0 + int(guardQueue[i] / window.width);
                const int dx = sx - fromX, dy = sy - fromY;
                if (dx * dx + dy * dy > range * range) continue;
                if (aao::recon::lineOfSight(fromX, fromY, sx, sy,
                        [&](int tx, int ty) { return sightBlocked(computer, tx, ty, true); }))
                    return true;
            }
            return false;
        };
        for (unsigned i = 0; i < found; ++i) {
            const unsigned tile = guardQueue[i];
            const int tx = window.x0 + int(tile % window.width), ty = window.y0 + int(tile / window.width);
            const dk2::MyMapElement *const element = mapElementAt(computer.world, uint32_t(tx), uint32_t(ty));
            unsigned things = 0, liquid = 0;
            bool liquidKnown = false;
            for (dk2::CThing *thing = model::firstOnTile(*element); thing && things < 64;
                 thing = model::nextOnTile(*thing), ++things) {
                if (!hostileFighter(computer, *thing) || (spared && model::owner(*thing) == spared)) continue;
                if (!liquidKnown) {
                    liquid = walkLiquid(computer, tx, ty);
                    liquidKnown = true;
                }
                const auto &creature = static_cast<const CCreature &>(*thing);
                if (reaches(creatureLiquids(creature, liquid), tile)) {
                    ++guards;
                    if (!reaches(0, tile) && tally.liquidGuards < 0xFF) ++tally.liquidGuards;
                } else if (fires(creature, tx, ty)) {
                    ++guards;
                    if (tally.firingGuards < 0xFF) ++tally.firingGuards;
                }
            }
        }
    }

    bool miningThreatened(MyComputerPlayer &computer, const aao::recon::Use &use, int x, int y) {
        Device device;
        if (!deviceReaching(computer, use, x, y, false, device)) return false;
        use.memory->miningSuspended(computer, unsigned(x), unsigned(y), unsigned(device.x), unsigned(device.y),
            device.kind, device.type);
        return true;
    }

    bool guardsJudged(const aao::recon::Use &use, unsigned kind) {
        return use.guardedObjectives ||
            (kind && kind <= aao::recon::Memory::objectiveKinds && !use.requirements[kind].takeGuarded);
    }

    bool guardedBlocked(MyComputerPlayer &computer, const aao::recon::Use &use, unsigned kind, unsigned x, unsigned y,
                        bool path, uint16_t spared) {
        unsigned guards = 0;
        aao::recon::Memory::DeviceTally tally;
        objectiveGuards(computer, use, kind, int(x), int(y), path, guards, tally, spared);
        if (!guards && !tallyDevices(tally)) return false; // unguarded (an alarm alone guards nothing): taken at once
        if (kind <= aao::recon::Memory::objectiveKinds && !use.requirements[kind].takeGuarded) {
            report(computer, use, "EXPANSION_OBJECTIVE", "GUARDED_OBJECTIVE_PASSED", true, kind << 28 | y << 14 | x,
                "policy=requirements objective_kind=%u target_x=%u target_y=%u guards=%u devices=%u take_guarded=0", kind, x,
                y, guards, tallyDevices(tally));
            return true;
        }
        return !guardedReady(computer, use, kind, x, y, guards, tally, spared != 0);
    }

    // -----------------------------------------------------------------------------------------------------------------
    // The door breach.

    // 004FECE0 casts keeper spell 3, the Call to Arms, through CPlayer::fun_4BBD30(3, position, 0) when its
    // availability (004BAFA0) is 3; 004FEFC0 removes it with action 0x3F, data1 the object's tag (CPlayer +0x138).
    constexpr int callToArmsSpell = 3, spellAvailable = 3;
    constexpr int callToArmsRemovalAction = 0x3F;
    // The removal of a breach's Call to Arms is asked again when the object still stands.
    constexpr uint32_t callRemovalRetryTicks = 60;
    constexpr uint8_t callRemovalAttempts = 8;
    // 004FF75E, 004FF916: the state groups of a creature at work in the Training Room and in the Combat Pit.
    constexpr int breachTrainingGroup = 0xD, breachCombatPitGroup = 0x10;
    constexpr unsigned breachFighterList = 32;
    constexpr unsigned breachCreatureWalk = 2048;

    // The tile of the keeper orthogonally beside the door on which fighters are dropped: the engine drops a creature on
    // the keeper's own ground only. The tile the route waits on is taken first.
    bool breachDropTile(MyComputerPlayer &computer, int doorX, int doorY, int &dropX, int &dropY) {
        const unsigned tag = computer.cplayer->f0_tagId;
        const int candidates[5][2] = {{int(computer.digRoomAtCurrentX), int(computer.digRoomAtCurrentY)},
            {doorX, doorY - 1}, {doorX + 1, doorY}, {doorX, doorY + 1}, {doorX - 1, doorY}};
        for (const auto &candidate : candidates) {
            const int x = candidate[0], y = candidate[1];
            if (absolute(x - doorX) + absolute(y - doorY) != 1 || !inMap(computer, x, y)) continue;
            if (ownerAt(computer.world, uint32_t(x), uint32_t(y)) != tag || (terrainFlags(computer, x, y) & 0x181)) continue;
            dropX = x;
            dropY = y;
            return true;
        }
        return false;
    }

    // The defence of a door: the creatures of players the keeper is hostile to on the tiles a walk of defence_steps
    // from the door's tile reaches over ground a creature walks (not solid, not lava) without stepping on the keeper's
    // own tiles. Their number and the sum of their threats (004FBDB0 at their levels).
    void doorDefence(MyComputerPlayer &computer, const aao::recon::Use &use, int doorX, int doorY, unsigned &defenders,
                     uint32_t &threat) {
        defenders = 0;
        threat = 0;
        constexpr int limit = 40;
        const int reach = int(use.breachDefenceSteps) < limit ? int(use.breachDefenceSteps) : limit;
        constexpr int side = 2 * limit + 1;
        static uint8_t steps[side * side]; // 0: not reached; else the walk's step count plus one
        static uint16_t queue[side * side];
        std::memset(steps, 0, sizeof(steps));
        if (!inMap(computer, doorX, doorY)) return;
        static constexpr int moves[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
        const unsigned tag = computer.cplayer->f0_tagId;
        unsigned head = 0, tail = 0;
        steps[limit * side + limit] = 1;
        queue[tail++] = uint16_t(limit * side + limit);
        while (head < tail) {
            const int index = queue[head++];
            const int wx = index % side, wy = index / side;
            const int tx = doorX + wx - limit, ty = doorY + wy - limit;
            const dk2::MyMapElement *const element = mapElementAt(computer.world, uint32_t(tx), uint32_t(ty));
            unsigned things = 0;
            for (dk2::CThing *thing = model::firstOnTile(*element); thing && things < 64;
                 thing = model::nextOnTile(*thing), ++things) {
                if (model::thingType(*thing) != model::thingIsCreature) continue;
                if (model::owner(*thing) == tag || !computer.cplayer->fun_4BF390(model::owner(*thing))) continue;
                const auto *const creature = static_cast<const CCreature *>(thing);
                // An unconscious creature and one a captor holds defend nothing.
                if ((model::stateFlags(*creature) & model::flagNeverPicked) || creature->prisonOwner != 0) continue;
                const int32_t own = model::threatAtLevel(*model::definition(*creature), model::level(*creature));
                ++defenders;
                if (own > 0) threat += uint32_t(own);
            }
            const int taken = steps[index] - 1;
            if (taken >= reach) continue;
            for (const auto &move : moves) {
                const int nx = wx + move[0], ny = wy + move[1];
                if (nx < 0 || ny < 0 || nx >= side || ny >= side) continue;
                const int mapX = doorX + nx - limit, mapY = doorY + ny - limit;
                if (steps[ny * side + nx] || !inMap(computer, mapX, mapY)) continue;
                if (terrainFlags(computer, mapX, mapY) & 0x101) continue; // solid ground and lava stop the walk
                if (ownerAt(computer.world, uint32_t(mapX), uint32_t(mapY)) == tag) continue; // the keeper's side
                steps[ny * side + nx] = uint8_t(taken + 2);
                queue[tail++] = uint16_t(ny * side + nx);
            }
        }
    }

    struct Fighter {
        CCreature *creature = nullptr;
        uint32_t threat = 0;
        bool training = false;
        uint32_t distance = 0; // squared tiles from the door
    };

    // The order fighters are taken in: the strongest first, one that is not training before one that is, the nearest.
    bool fighterBefore(const Fighter &a, const Fighter &b) {
        if (a.threat != b.threat) return a.threat > b.threat;
        if (a.training != b.training) return !a.training;
        return a.distance < b.distance;
    }

    // The keeper's creatures that may be dropped at a door, in the order they are taken (at most breachFighterList, the
    // best): no worker; no creature an expel rule names; none in a battle with an enemy (a sparring fighter of the
    // Combat Pit is taken: combatState) and none that answers a standing Call to Arms; none already sent to this door;
    // health at least minimum_health_percent of its full health; not in another player's Prison; and the pick-up tests
    // of the creature moves (the anti-thrash rule, the hand, the dropped state, the states of 0048F350, the state kind
    // every pick-up routine skips, the pick-up permission 0048E6A0).
    unsigned breachFighters(MyComputerPlayer &computer, const aao::recon::Use &use, const DoorBreach &breach, int doorX,
                            int doorY, Fighter *list) {
        unsigned count = 0;
        const uint32_t owned = ownRoomTypes(computer);
        const unsigned tag = computer.cplayer->f0_tagId;
        unsigned walked = 0;
        for (CCreature *creature = model::firstCreature(*computer.cplayer); creature && walked < breachCreatureWalk;
             creature = model::nextOwned(*creature), ++walked) {
            if (model::isWorker(*model::definition(*creature))) continue;
            uint32_t rooms = 0;
            if (expulsionPending(computer, *creature, use, owned, rooms)) continue;
            // Sparring keeps nobody back. Nor is a creature taken that answers a standing Call to Arms (the native
            // attack's, the fight branch's or an operation's).
            const Combat state = combatState(computer, *creature, use, false);
            if (state == Combat::Hostile || state == Combat::CallToArms) continue;
            if (armySent(computer, use, model::tag(*creature))) continue; // the army's
            bool sent = false;
            for (unsigned i = 0; i < breach.fighterCount && i < DoorBreach::fighterSlots; ++i)
                sent = sent || breach.fighters[i] == model::tag(*creature);
            if (sent && !breach.redrop) continue;
            // Only a creature that can fight (not unconscious, not held by a captor).
            if ((model::stateFlags(*creature) & model::flagNeverPicked) || creature->prisonOwner != 0) continue;
            if (int64_t(model::health(*creature)) * 100 <
                int64_t(model::fullHealth(*creature)) * int64_t(use.breachMinimumHealthPercent))
                continue;
            const dk2::Vec3i &position = model::position(*creature);
            const int tx = position.x >> 12, ty = position.y >> 12;
            if (inMap(computer, tx, ty)) {
                const unsigned roomId = mapElementAt(computer.world, uint32_t(tx), uint32_t(ty))->_roomIdFFF & 0xFFF;
                const CRoom *const room = roomId ? roomObject(roomId) : nullptr;
                if (room && room->playerId != tag && room->typeId == uint8_t(prisonType)) continue;
            }
            // full_party: a fighter the training or job moves dropped a moment ago is taken all the same.
            if (!use.breachFullParty && heldByAntiThrash(computer, *creature)) continue;
            if (computer.cplayer->hasThingInHand(int16_t(model::tag(*creature)))) continue;
            if (model::stateId(*creature) == model::stateDropped) continue;
            if (creature->fun_48F350()) continue;
            if (model::stateKind(model::stateId(*creature)) == stateKindNeverMoved) continue;
            if (!creature->_belongsTo(int16_t(computer.cplayer->f0_tagId))) continue;
            Fighter fighter;
            fighter.creature = creature;
            const int32_t threat = model::threatAtLevel(*model::definition(*creature), model::level(*creature));
            fighter.threat = threat > 0 ? uint32_t(threat) : 0;
            const int group = model::state(*creature).fun_478050();
            fighter.training = group == breachTrainingGroup || group == breachCombatPitGroup;
            const int dx = tx - doorX, dy = ty - doorY;
            fighter.distance = uint32_t(dx * dx + dy * dy);
            unsigned at = count < breachFighterList ? count : breachFighterList - 1;
            if (count == breachFighterList && !fighterBefore(fighter, list[at])) continue;
            while (at > 0 && fighterBefore(fighter, list[at - 1])) {
                list[at] = list[at - 1];
                --at;
            }
            list[at] = fighter;
            if (count < breachFighterList) ++count;
        }
        // Against a Fear Trap the party shares its threat (data +0x8C,
        // divided among the creatures it reaches); a creature whose Fear (+0x696, its base: the level only raises it) is
        // below its share would back off and flee, so it is not sent, and the fearless (+0x686 bit 0x40000) go first.
        if (use.deviceDefence && breach.fearThreat > 0 && count) {
            const unsigned share = count < use.breachFightersMax ? count : use.breachFightersMax;
            const int32_t each = int32_t(breach.fearThreat) / int32_t(share ? share : 1);
            Fighter chosen[breachFighterList];
            unsigned kept = 0;
            for (unsigned i = 0; i < count; ++i)
                if (model::fearless(*model::definition(*list[i].creature))) chosen[kept++] = list[i];
            for (unsigned i = 0; i < count; ++i) {
                const dk2::MyCreatureDataObj &definition = *model::definition(*list[i].creature);
                if (!model::fearless(definition) && int32_t(model::fear(definition)) >= each) chosen[kept++] = list[i];
            }
            for (unsigned i = 0; i < kept; ++i) list[i] = chosen[i];
            count = kept;
        }
        return count;
    }

    // The devices (alarms apart) whose reach covers the target, the target itself when it is
    // one. With device_defence they make the target device-defended; a Fear Trap among them gives the fighter choice
    // its threat (the largest).
    void deviceDefenceOf(MyComputerPlayer &computer, const aao::recon::Use &use, int x, int y, DoorBreach &breach) {
        Device list[deviceLimit];
        const unsigned count = devicesAround(computer, use, x, y, x, y, list);
        unsigned devices = 0;
        int16_t fear = 0;
        for (unsigned i = 0; i < count; ++i) {
            if (alarmDevice(list[i]) || !deviceReaches(computer, list[i], x, y)) continue;
            ++devices;
            if (list[i].kind == uint8_t(DeviceKind::Fear) && list[i].threat > fear) fear = list[i].threat;
        }
        breach.devices = uint8_t(devices > 0xFF ? 0xFF : devices);
        breach.deviceDefended = use.deviceDefence && devices != 0;
        breach.fearThreat = breach.deviceDefended ? fear : int16_t(0);
    }

    // The fighters a door asks for now (0: the door is not attacked), with the defence and the force for the record.
    // The party is sized by deviceForce (breachForce unless a device defends the target), and the configuration's
    // figure and the fighters at hand are kept for the record.
    unsigned breachWanted(MyComputerPlayer &computer, const aao::recon::Use &use, DoorBreach &breach, int doorX,
                          int doorY, uint32_t &force, uint32_t &defence) {
        unsigned defenders = 0;
        doorDefence(computer, use, doorX, doorY, defenders, defence);
        Fighter list[breachFighterList];
        const unsigned available = breachFighters(computer, use, breach, doorX, doorY, list);
        uint32_t threats[breachFighterList];
        for (unsigned i = 0; i < available; ++i) threats[i] = list[i].threat;
        unsigned configured = 0;
        const unsigned count = aao::recon::deviceForce(threats, available, defenders, defence, breach.deviceDefended, use,
            force, configured);
        breach.configured = uint8_t(configured > 0xFF ? 0xFF : configured);
        breach.available = uint8_t(available > 0xFF ? 0xFF : available);
        return aao::recon::partyWanted(count, defenders != 0 || breach.deviceDefended, use); // full_party
    }

    // Asks the engine to remove the Call to Arms a breach cast, as 004FEFC0 does, while it still stands and the native
    // attack has not taken it over (the keeper's Call to Arms flag: 004FEFC0 then removes it itself).
    void removeBreachCall(MyComputerPlayer &computer, const aao::recon::Use &use, RouteState &route) {
        if (!route.callTag) return;
        // The removal has worked when the call no longer stands, another banner took the tag
        // or the banner is going (callRemoved); the tag alone is never cleared by the engine.
        if (callRemoved(computer, route.callTag) || (computer.flags & callToArmsInUse)) {
            route.callTag = 0;
            return;
        }
        dk2::GameAction action{};
        action.data1 = route.callTag;
        action.data2 = 0;
        action.data3 = 0;
        action.actionKind = callToArmsRemovalAction;
        action.playerTagId = computer.cplayer->f0_tagId;
        const int answer = computer.world->callActionHandler(&action);
        route.callRemovalTick = computer.world->getGameTick();
        ++route.callRemovals;
        use.memory->doorBreach(computer, aao::recon::Memory::Breach::CallRemoved, route.breach, route.callTag,
            unsigned(answer));
        if (callRemoved(computer, route.callTag)) route.callTag = 0;
    }

    // The breach is over (the door fell, the route gave up or ended): its Call to Arms is removed, its state cleared.
    void endBreach(MyComputerPlayer &computer, const aao::recon::Use &use, RouteState &route) {
        if (route.breach.callCast && route.callTag) {
            route.callRemovals = 0;
            removeBreachCall(computer, use, route);
        }
        route.breach = {};
    }

    // An operation is the breach of a door (kind 0) or the removal of a ranged device of the hero player (kind 1). Both
    // keep the record RouteState::breach, the operation record.
    constexpr unsigned operationDoor = 0, operationDevice = 1;

    // The thing an operation is after, while it stands: the hostile door on the tile, or the hero player's device.
    // A device of the hero player is a ranged trap, a Fear Trap or (attacking_doors) a door whose data names a trap.
    dk2::CPhysicalThing *operationTarget(MyComputerPlayer &computer, const aao::recon::Use &use, unsigned kind, int x,
                                         int y) {
        if (kind == operationDevice) {
            Device device;
            return heroDeviceOn(computer, use, x, y, device);
        }
        return hostileDoorAt(computer, x, y);
    }

    void closeFallenBreach(MyComputerPlayer &computer, const aao::recon::Use &use, RouteState &route) {
        const DoorBreach &breach = route.breach;
        if (!breach.active || operationTarget(computer, use, breach.kind, breach.x, breach.y)) return;
        use.memory->doorBreach(computer, aao::recon::Memory::Breach::Destroyed, breach,
            computer.world->getGameTick() - breach.startTick, breach.dropped);
        endBreach(computer, use, route);
    }

    // The tile fighters are dropped on for a device: the keeper's own tile nearest the device by walking steps (ground
    // that is not solid and not lava), at most the device's reach plus drop_steps steps away, on which the engine lets
    // a creature be dropped. The route stops before the reach, so the tile is as a rule one the route's Imps claimed.
    // Told apart from that are a tile that is too far yet (Far: a fighter could walk from the keeper's
    // ground to the device, but the nearest tile lies beyond that distance; the Imps' claim brings it nearer) and no way
    // at all (Closed: earth, rock or lava lies between, so no claim ever brings one).
    // Closed: no ground of the keeper walks to the device: the route goes on (digs, bridges). Far: the keeper's ground
    // walks to it from beyond the reach: the route waits for the claim. Found: dropX, dropY. OutOfSight (drop_in_sight):
    // the keeper's ground walks to it, but the device and a fighter there do not see each other.
    enum class DropTile : uint8_t { Closed, Far, Found, OutOfSight };

    // Does dry ground (not solid, no water, no lava) lead from the device to a tile of the keeper, within the square
    // deviceDropTile looks at.
    bool dryWay(MyComputerPlayer &computer, int deviceX, int deviceY) {
        constexpr int limit = 16, side = 2 * limit + 1;
        static uint8_t seen[side * side];
        static uint16_t queue[side * side];
        std::memset(seen, 0, sizeof(seen));
        static constexpr int moves[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
        const unsigned tag = computer.cplayer->f0_tagId;
        unsigned head = 0, tail = 0;
        seen[limit * side + limit] = 1;
        queue[tail++] = uint16_t(limit * side + limit);
        while (head < tail) {
            const int index = queue[head++], wx = index % side, wy = index / side;
            if (head > 1 && ownerAt(computer.world, uint32_t(deviceX + wx - limit), uint32_t(deviceY + wy - limit)) == tag)
                return true;
            for (const auto &move : moves) {
                const int nx = wx + move[0], ny = wy + move[1];
                if (nx < 0 || ny < 0 || nx >= side || ny >= side || seen[ny * side + nx]) continue;
                const int mapX = deviceX + nx - limit, mapY = deviceY + ny - limit;
                if (!inMap(computer, mapX, mapY) || (terrainFlags(computer, mapX, mapY) & 0x181)) continue;
                seen[ny * side + nx] = 1;
                queue[tail++] = uint16_t(ny * side + nx);
            }
        }
        return false;
    }
    // [expansion.devices] drop_in_sight. A creature takes a hostile trap as its
    // target only when the trap is revealed and the creature sees it within DistanceCanSee (creatureSightTiles, above)
    // in the native line of sight 004512F0; a hidden trap reveals
    // itself when it fires, at a target within its reach and in its line (NATIVE_ENGINE_RESEARCH). A fighter dropped
    // where it does not see the device, or the device does not see it, does nothing and walks back to its work (on
    // Olympia, fighters dropped behind a bank of gold leave a Hero Sentry untouched).
    //
    // Do a fighter dropped on (x, y) and the device see each other: the device reaches the tile (its own test, the line
    // included) and the tile lies within the creatures' sight. A device whose reach is a single tile (no stock ranged
    // trap) asks for a tile beside it. The line is the current one: no planned ground is open here.
    bool deviceSeenFrom(MyComputerPlayer &computer, const Device &device, int x, int y) {
        const int dx = x - device.x, dy = y - device.y;
        if (dx * dx + dy * dy > creatureSightTiles * creatureSightTiles) return false;
        if (device.square || device.range > 1) return deviceReaches(computer, device, x, y);
        return dx * dx + dy * dy <= 2 && aao::recon::lineOfSight(device.x, device.y, x, y,
            [&](int tx, int ty) { return sightBlocked(computer, tx, ty, true); });
    }

    // The keeper's tile nearest the device on the walk (deviceDropTile), and why it is no drop tile; for the records.
    struct DropProbe {
        bool own = false;
        int x = 0, y = 0;
    };

    DropTile deviceDropTile(MyComputerPlayer &computer, const aao::recon::Use &use, int deviceX, int deviceY, int &dropX,
                            int &dropY, DropProbe *probe = nullptr) {
        Device device;
        if (!heroDeviceOn(computer, use, deviceX, deviceY, device)) return DropTile::Far;
        constexpr int limit = 16;
        constexpr int side = 2 * limit + 1;
        const uint32_t wide = uint32_t(device.range) + use.deviceDropSteps;
        const int reach = wide < uint32_t(limit) ? int(wide) : limit;
        static uint8_t steps[side * side];
        static uint16_t queue[side * side];
        std::memset(steps, 0, sizeof(steps));
        static constexpr int moves[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
        const unsigned tag = computer.cplayer->f0_tagId;
        unsigned head = 0, tail = 0;
        bool ownSeen = false; // drop_in_sight: a tile of the keeper within the walk, none seen by the device
        steps[limit * side + limit] = 1;
        queue[tail++] = uint16_t(limit * side + limit);
        while (head < tail) {
            const int index = queue[head++];
            const int wx = index % side, wy = index / side;
            const int tx = deviceX + wx - limit, ty = deviceY + wy - limit;
            if (head > 1 && ownerAt(computer.world, uint32_t(tx), uint32_t(ty)) == tag &&
                !(terrainFlags(computer, tx, ty) & 0x181)) {
                if (steps[index] - 1 > reach) {
                    // Own ground in the walk that sees nothing; the route goes on to make a tile that does.
                    if (ownSeen) return DropTile::OutOfSight;
                    if (probe && !probe->own) *probe = {true, tx, ty};
                    // bridge_to_device: the Imps claim over dry ground only.
                    if (use.deviceBridge && !dryWay(computer, deviceX, deviceY)) return DropTile::Closed;
                    return DropTile::Far;
                }
                // drop_in_sight: the nearest tile on the walk from which the device is seen; the walk
                // goes on through the tiles that are not.
                if (!use.deviceDropInSight || deviceSeenFrom(computer, device, tx, ty)) {
                    dropX = tx;
                    dropY = ty;
                    return DropTile::Found;
                }
                if (probe && !probe->own) *probe = {true, tx, ty};
                ownSeen = true;
            }
            const int taken = steps[index] - 1;
            if (taken >= 254) continue; // the step count's byte
            for (const auto &move : moves) {
                const int nx = wx + move[0], ny = wy + move[1];
                if (nx < 0 || ny < 0 || nx >= side || ny >= side) continue;
                const int mapX = deviceX + nx - limit, mapY = deviceY + ny - limit;
                if (steps[ny * side + nx] || !inMap(computer, mapX, mapY)) continue;
                if (terrainFlags(computer, mapX, mapY) & 0x101) continue;
                steps[ny * side + nx] = uint8_t(taken + 2);
                queue[tail++] = uint16_t(ny * side + nx);
            }
        }
        return ownSeen ? DropTile::OutOfSight : DropTile::Closed;
    }

    // -----------------------------------------------------------------------------------------------------------------
    // Losses and the retreat of an operation.

    unsigned activeFighters(const DoorBreach &operation) {
        unsigned count = 0;
        for (unsigned i = 0; i < operation.fighterCount && i < DoorBreach::fighterSlots; ++i)
            count += operation.fighterState[i] == 0;
        return count;
    }

    // A fighter is lost to its operation when it is gone (no creature under its tag, or not the keeper's any more),
    // unconscious (state flag 0x200000: it is alive and the keeper's, but out of the fight) or held by a captor
    // (CCreature +0x3CB). A wounded creature that still stands is no loss.
    bool fighterLost(const MyComputerPlayer &computer, uint16_t tag) {
        const CCreature *const creature = model::creature(tag);
        if (!creature || model::thingType(*creature) != model::thingIsCreature) return true;
        if (model::owner(*creature) != computer.cplayer->f0_tagId) return true;
        if (model::stateFlags(*creature) & model::flagNeverPicked) return true;
        return creature->prisonOwner != 0;
    }

    // Counts the fighters lost since the last look; each is counted once, whatever becomes of it later.
    unsigned countLosses(MyComputerPlayer &computer, const aao::recon::Use &use, DoorBreach &operation) {
        unsigned lost = 0;
        for (unsigned i = 0; i < operation.fighterCount && i < DoorBreach::fighterSlots; ++i) {
            if (operation.fighterState[i] != 0 || !fighterLost(computer, operation.fighters[i])) continue;
            operation.fighterState[i] = 1;
            ++operation.losses;
            ++lost;
            use.memory->doorBreach(computer, aao::recon::Memory::Breach::FighterLost, operation, operation.fighters[i],
                operation.losses);
        }
        return lost;
    }

    // The strength an operation still has: its fighters that take part (their number and threat) with the fighters
    // that could still be dropped, up to fighters_max in all, against the defence counted now.
    void operationStrength(MyComputerPlayer &computer, const aao::recon::Use &use, const DoorBreach &operation,
                           unsigned &survivors, uint32_t &force, uint32_t &defence) {
        survivors = 0;
        uint64_t sum = 0;
        for (unsigned i = 0; i < operation.fighterCount && i < DoorBreach::fighterSlots; ++i) {
            if (operation.fighterState[i] != 0) continue;
            const CCreature *const creature = model::creature(operation.fighters[i]);
            const int32_t threat = model::threatAtLevel(*model::definition(*creature), model::level(*creature));
            if (threat > 0) sum += uint32_t(threat);
            ++survivors;
        }
        DoorBreach probe = operation;
        probe.redrop = false;
        Fighter list[breachFighterList];
        const unsigned available = breachFighters(computer, use, probe, operation.x, operation.y, list);
        const unsigned room = use.breachFightersMax > survivors ? use.breachFightersMax - survivors : 0;
        for (unsigned i = 0; i < available && i < room; ++i) sum += list[i].threat;
        force = uint32_t(sum > 0xFFFFFFFFu ? 0xFFFFFFFFu : sum);
        unsigned defenders = 0;
        doorDefence(computer, use, operation.x, operation.y, defenders, defence);
    }

    // The operation's fighters that are still out there become the retreat's (evacuateFighters brings them home).
    void beginRetreat(MyComputerPlayer &computer, const aao::recon::Use &use, RouteState &route,
                      aao::recon::Memory::RetreatCause cause, uint32_t force, uint32_t defence) {
        DoorBreach retreat = route.breach;
        retreat.retreating = true;
        retreat.retreatTick = computer.world->getGameTick();
        retreat.cause = uint8_t(cause);
        use.memory->doorBreach(computer, aao::recon::Memory::Breach::RetreatStarted, retreat, force, defence);
        if (activeFighters(retreat)) {
            route.retreat = retreat;
            return;
        }
        use.memory->doorBreach(computer, aao::recon::Memory::Breach::Retreated, retreat, 0, retreat.losses);
    }

    // NoAccess: no fighter can walk to the device yet; the route goes on.
    enum class BreachStep : uint8_t { Waits, Destroyed, GaveUp, NoAccess };

    // An operation that did not reach its aim is given up. With [operations.retreat] and at least one fighter sent,
    // the target is held for retreat_hold_ticks and the fighters still out there are brought home.
    BreachStep abandonOperation(MyComputerPlayer &computer, const aao::recon::Use &use, RouteState &route,
                                aao::recon::Memory::RetreatCause cause, uint32_t force, uint32_t defence,
                                aao::recon::Memory::RouteEnd &end) {
        using RetreatCause = aao::recon::Memory::RetreatCause;
        using RouteEnd = aao::recon::Memory::RouteEnd;
        end = cause == RetreatCause::TimedOut ? RouteEnd::DoorBreachTimedOut
            : cause == RetreatCause::Failed ? RouteEnd::DoorBreachFailed : RouteEnd::Retreated;
        if (use.retreat && route.breach.fighterCount) {
            use.memory->holdTarget(computer, use.retreatHoldTicks);
            beginRetreat(computer, use, route, cause, force, defence);
        }
        endBreach(computer, use, route);
        return BreachStep::GaveUp;
    }

    // [expansion.door_breach] idle_redrop_ticks. A dropped fighter attacks at once, but one that lost its target stands
    // there or walks home. When the target took no damage for so long, the fighters of the party that fight nobody are
    // dropped again, one per step and each once a round. It is neither progress nor an escalation. True when the hand
    // did something.
    bool redropIdle(MyComputerPlayer &computer, const aao::recon::Use &use, DoorBreach &breach, int targetX, int targetY,
                    int dropX, int dropY) {
        const uint32_t now = computer.world->getGameTick();
        if (!breach.roundRuns) {
            const uint32_t since = breach.roundTick > breach.progressTick ? breach.roundTick : breach.progressTick;
            if (now - since < use.breachIdleRedropTicks) return false;
            breach.roundRuns = true;
            breach.roundIndex = 0;
        }
        DoorBreach again = breach;
        again.redrop = true; // the pick-up tests for the fighters of the party
        Fighter list[breachFighterList];
        const unsigned available = breachFighters(computer, use, again, targetX, targetY, list);
        while (breach.roundIndex < breach.fighterCount && breach.roundIndex < DoorBreach::fighterSlots) {
            const unsigned slot = breach.roundIndex++;
            if (breach.fighterState[slot] != 0) continue;
            for (unsigned i = 0; i < available; ++i) {
                if (model::tag(*list[i].creature) != breach.fighters[slot]) continue;
                const bool held = carry(computer, *list[i].creature, tilePoint(dropX, dropY));
                report(computer, use, "EXPANSION_OBJECTIVE", "IDLE_FIGHTER_DROPPED", false, 0,
                    "policy=idle_redrop_ticks target_x=%d target_y=%d creature=%u dropped=%u idle_ticks=%u drop_x=%d "
                    "drop_y=%d", targetX, targetY, unsigned(breach.fighters[slot]), unsigned(held),
                    unsigned(now - breach.damageTick), dropX, dropY);
                return true;
            }
        }
        breach.roundRuns = false;
        breach.roundTick = now;
        return false;
    }

    // One step of the operation at the door or device on (targetX, targetY). In short:
    //   - the target is gone: the operation is over, the route goes on;
    //   - no tile of the keeper to drop on yet: the route waits for the Imps' claim (its stall clock runs).
    //     At a device no fighter can walk to (earth or lava between), the claim never comes: the route goes on,
    //     digging and bridging inside the device's reach, until the way is open and the operation can start;
    //   - at the start hostile forces around the target ask for the guarded readiness, else the
    //     route is given up (Guarded); the defence and the fighters at hand then size the party (breachForce: a sizing
    //     rule that never refuses);
    //   - a fighter that is gone, unconscious or captured is a loss; from retreat_after_losses losses on, the
    //     operation retreats when no fighter is left or the fighters there and at hand are weaker than the defence;
    //   - while the native Call to Arms stands, or the keeper answers an attack, nothing is dropped;
    //   - one fighter per step is taken with the hand and dropped on the keeper's tile;
    //   - the target's health is watched: without damage for engage_ticks the operation escalates (one more fighter; at
    //     fighters_max the strongest at hand is dropped again), up to `escalations` times; then, when the configuration
    //     says so, the Call to Arms is cast once (at a device on its tile when the engine takes it, else on the drop
    //     tile); then the route is given up (DoorBreachFailed);
    //   - limit_ticks after the start the route is given up (DoorBreachTimedOut).
    // The task's time counter is kept at 0 during an operation (the tick's task timeout would reset the route) and the
    // objective route's stall clock is restarted: the operation has its own limit.
    BreachStep operationStep(MyComputerPlayer &computer, const aao::recon::Use &use, RouteState &route, unsigned kind,
                             unsigned guardKind, int targetX, int targetY, aao::recon::Memory::RouteEnd &end) {
        using Breach = aao::recon::Memory::Breach;
        using RetreatCause = aao::recon::Memory::RetreatCause;
        DoorBreach &breach = route.breach;
        const uint32_t now = computer.world->getGameTick();
        dk2::CPhysicalThing *const target = operationTarget(computer, use, kind, targetX, targetY);
        if (!target) {
            closeFallenBreach(computer, use, route);
            return BreachStep::Destroyed;
        }
        int dropX = 0, dropY = 0;
        DropProbe probe;
        const DropTile access = kind == operationDevice
            ? deviceDropTile(computer, use, targetX, targetY, dropX, dropY, &probe)
            : breachDropTile(computer, targetX, targetY, dropX, dropY) ? DropTile::Found : DropTile::Far;
        const bool dropTile = access == DropTile::Found;
        if (!breach.active) {
            DoorBreach fresh;
            fresh.kind = uint8_t(kind);
            fresh.x = uint16_t(targetX);
            fresh.y = uint16_t(targetY);
            fresh.startTick = fresh.progressTick = fresh.damageTick = now;
            fresh.health = model::doorHealth(*target);
            // The route and its target, for the records only (guardKind is the objective's kind on an objective route,
            // else 0).
            using BreachRoute = aao::recon::Memory::BreachRoute;
            fresh.route = uint8_t(route.attack ? BreachRoute::Attack : route.joining ? BreachRoute::Passage
                : guardKind ? BreachRoute::Objective : BreachRoute::Gold);
            fresh.routeObjective = uint8_t(guardKind);
            fresh.routeX = uint16_t(computer.digRoomAtX);
            fresh.routeY = uint16_t(computer.digRoomAtY);
            if (kind == operationDevice) { // the device's kind and type, for the records
                Device device;
                if (heroDeviceOn(computer, use, targetX, targetY, device)) {
                    fresh.deviceKind = device.kind;
                    fresh.deviceType = device.type;
                }
            } else if (use.attackingDoors) { // and a door that is a device itself (a Magic Door), for the records
                Device device;
                if (hostileDeviceOn(computer, use, targetX, targetY, device) && device.kind == uint8_t(DeviceKind::Door)) {
                    fresh.deviceKind = device.kind;
                    fresh.deviceType = device.type;
                }
            }
            if (access == DropTile::Far) {
                use.memory->doorBreach(computer, Breach::WaitsForClaim, fresh, 0, 0);
                return BreachStep::Waits;
            }
            // An attack route is judged here like any route; the attacked keeper's own forces are left out, since the
            // attack's readiness answers for them.
            if (guardsJudged(use, guardKind) &&
                guardedBlocked(computer, use, guardKind, unsigned(targetX), unsigned(targetY), false,
                    route.attack ? route.attackedTag : uint16_t(0))) {
                end = aao::recon::Memory::RouteEnd::Guarded;
                if (route.attack) use.memory->attackRoute(computer).guarded = true;
                return BreachStep::GaveUp;
            }
            if (access == DropTile::Closed || access == DropTile::OutOfSight) {
                // [expansion.devices] drop_in_sight: no fighter is committed while none would see the
                // device. The route makes the approach: it digs or bridges its next tile (the cursor goes on, as for a
                // closed device); where the next tile asks for no work, the cursor steps on once the Imps have claimed
                // its tile, so that the claim follows it tile by tile towards the device, and holds until then (the Imp
                // relocation carries Imps to a cursor on ground that is not the keeper's; the route's stall clock runs).
                const RoutePlan &plan = route.plan;
                const unsigned next = plan.index + 1u;
                const uint32_t ground = next < plan.length && inMap(computer, plan.x[next], plan.y[next])
                    ? terrainFlags(computer, plan.x[next], plan.y[next]) : 0;
                const bool claimed = ownerAt(computer.world, computer.digRoomAtCurrentX, computer.digRoomAtCurrentY) ==
                    computer.cplayer->f0_tagId;
                fresh.access = uint8_t(access == DropTile::OutOfSight ? aao::recon::Memory::DeviceAccess::OutOfSight
                                                                      : aao::recon::Memory::DeviceAccess::Closed);
                fresh.nextWork = uint8_t(ground & 8 ? 1 : ground & 0x180 ? 2 : claimed ? 3 : 0);
                fresh.ownX = uint16_t(probe.x);
                fresh.ownY = uint16_t(probe.y);
                use.memory->doorBreach(computer, Breach::Approached, fresh, computer.digRoomAtCurrentX,
                    computer.digRoomAtCurrentY);
                if (access == DropTile::OutOfSight && !fresh.nextWork) return BreachStep::Waits;
                return BreachStep::NoAccess;
            }
            uint32_t force = 0, defence = 0;
            if (devicesKnown(use) || use.deviceDefence) deviceDefenceOf(computer, use, targetX, targetY, fresh);
            unsigned wanted = breachWanted(computer, use, fresh, targetX, targetY, force, defence);
            if (!wanted) wanted = 1; // nobody at hand now: the operation waits for a fighter (engage_ticks)
            breach = fresh;
            breach.active = true;
            breach.wanted = uint8_t(wanted);
            if (use.expansionYieldTicks) { // the limit goes on where the route gave the task slot up
                auto &state = use.memory->development(computer);
                if (state.obstacleTicks && state.obstacleTicks <= now && state.obstacleX == breach.x &&
                    state.obstacleY == breach.y)
                    breach.startTick = now - state.obstacleTicks;
                state.obstacleTicks = 0;
            }
            use.memory->doorBreach(computer, Breach::Started, breach, wanted, defence);
        }
        computer.taskTimeCounter = 0;
        use.memory->objectiveRouteHeld(computer);
        if (use.retreat) {
            for (unsigned lost = countLosses(computer, use, breach); lost && breach.dropped; --lost) --breach.dropped;
            if (breach.losses >= use.retreatAfterLosses && breach.losses) {
                unsigned survivors = 0;
                uint32_t force = 0, defence = 0;
                operationStrength(computer, use, breach, survivors, force, defence);
                if (aao::recon::retreatDue(breach.losses, use.retreatAfterLosses, survivors, force, defence))
                    return abandonOperation(computer, use, route,
                        survivors ? RetreatCause::Losses : RetreatCause::NoSurvivor, force, defence, end);
                // No strength is compared with a device; a device-defended target that took no
                // damage for engage_ticks after a loss is a failure, and the survivors are brought home (damage taken
                // since the last call counts: the target's health is below the one recorded).
                if (breach.deviceDefended && model::doorHealth(*target) >= breach.health &&
                    now - breach.damageTick >= use.breachEngageTicks)
                    return abandonOperation(computer, use, route, RetreatCause::NoProgress, force, defence, end);
            }
        }
        if (now - breach.startTick >= use.breachLimitTicks) {
            use.memory->doorBreach(computer, Breach::TimedOut, breach, now - breach.startTick, breach.dropped);
            return abandonOperation(computer, use, route, RetreatCause::TimedOut, 0, 0, end);
        }
        if (model::doorHealth(*target) < breach.health) {
            breach.health = model::doorHealth(*target);
            breach.progressTick = breach.damageTick = now;
            use.memory->doorBreach(computer, Breach::Damaged, breach, unsigned(breach.health), 0);
        }
        // military_wait_when_short: +0x9B, the players the keeper attacks, is never cleared once an attack was planned,
        // so it would make every later operation wait. The wait needs a running army, call or answer to an attack, and a
        // party the fighters at hand do not complete.
        bool military = (computer.flags & (callToArmsInUse | eventTaskCount)) != 0;
        if (!use.breachWaitWhenShort) {
            military = military || computer.playersAttackedFlags != 0;
        } else if (military || (use.army && armyActive(use.memory->armyOperation(computer)))) {
            Fighter hand[breachFighterList];
            military = breach.dropped < breach.wanted &&
                breachFighters(computer, use, breach, targetX, targetY, hand) < unsigned(breach.wanted - breach.dropped);
        }
        if (military) {
            // military_wait_ticks: after that the operation goes on with the fighters the attack and the
            // defence leave (breachFighters takes none that fights, answers the call or marches with the army).
            if (!breach.militaryWait) {
                breach.militaryWait = true;
                breach.militaryTick = now;
            }
            if (!use.breachMilitaryWaitTicks || now - breach.militaryTick < use.breachMilitaryWaitTicks) {
                if (use.breachMilitaryWaitTicks) breach.progressTick = now; // the wait is no lack of progress
                use.memory->doorBreach(computer, Breach::WaitsForMilitary, breach, 0, 0);
                return BreachStep::Waits;
            }
        } else {
            breach.militaryWait = false;
        }
        bool fightersMissing = false; // full_party: the party is not complete and nobody is at hand
        if (breach.dropped < breach.wanted) {
            Fighter list[breachFighterList];
            const unsigned available = dropTile ? breachFighters(computer, use, breach, targetX, targetY, list) : 0;
            if (!available) {
                use.memory->doorBreach(computer, dropTile ? Breach::WaitsForFighters : Breach::WaitsForClaim, breach, 0, 0);
                // idle_redrop_ticks: the fighters that are there do not stand idle until the others come.
                if (use.breachIdleRedropTicks && dropTile && breach.dropped &&
                    redropIdle(computer, use, breach, targetX, targetY, dropX, dropY))
                    return BreachStep::Waits;
                if (now - breach.progressTick < use.breachEngageTicks) return BreachStep::Waits;
                // full_party: the operation waits for its first fighter up to limit_ticks (an objective's
                // route gives the task slot to room planning meanwhile, yield_ticks), and for the missing ones while the
                // others fight.
                if (use.breachFullParty) {
                    if (breach.dropped == 0) return BreachStep::Waits;
                    fightersMissing = true;
                } else {
                    if (breach.dropped == 0) { // nobody could be sent at all
                        use.memory->doorBreach(computer, Breach::NotEngaged, breach, now - breach.startTick, 0);
                        return abandonOperation(computer, use, route, RetreatCause::Failed, 0, 0, end);
                    }
                    breach.wanted = breach.dropped; // the operation goes on with the fighters that are there
                    return BreachStep::Waits;
                }
            } else {
                CCreature &fighter = *list[0].creature;
                const uint16_t tag = model::tag(fighter);
                computer.cplayer->fun_4BFBD0(&fighter);
                computer.cplayer->takeThingInHand(tag);
                const bool held = computer.cplayer->hasThingInHand(int16_t(tag));
                if (held) {
                    dk2::Vec3i point{0, 0, 0};
                    model::tileCentre(point, uint32_t(dropX), uint32_t(dropY));
                    point.x += int32_t(dropOffset); // every AI drop lands 0x100 right and down of the tile centre
                    point.y += int32_t(dropOffset);
                    uint16_t angle = 0;
                    computer.cplayer->dropThingFromHand(&point, &angle);
                    ++breach.dropped;
                }
                breach.dropX = uint16_t(dropX); // for the records
                breach.dropY = uint16_t(dropY);
                // The fighter joins the operation's list; one dropped again (redrop) keeps its place. A fighter that was
                // lost to the operation and is sent again stays counted as that one loss: no participant is counted twice.
                unsigned slot = 0;
                while (slot < breach.fighterCount && slot < DoorBreach::fighterSlots && breach.fighters[slot] != tag) ++slot;
                if (slot == breach.fighterCount && breach.fighterCount < DoorBreach::fighterSlots)
                    breach.fighters[breach.fighterCount++] = tag;
                breach.redrop = false;
                breach.progressTick = now;
                use.memory->doorBreach(computer, Breach::FighterDropped, breach, tag, unsigned(held));
                return BreachStep::Waits;
            }
        }
        if (use.breachIdleRedropTicks && dropTile && redropIdle(computer, use, breach, targetX, targetY, dropX, dropY))
            return BreachStep::Waits; // idle_redrop_ticks
        if (now - breach.progressTick < use.breachEngageTicks) return BreachStep::Waits;
        if (breach.escalations < use.breachEscalations) {
            ++breach.escalations;
            if (!fightersMissing && breach.wanted < use.breachFightersMax && breach.wanted < DoorBreach::fighterSlots) {
                ++breach.wanted;
            } else { // the most fighters are there: the strongest at hand is dropped again
                breach.redrop = true;
                --breach.dropped;
            }
            breach.progressTick = now;
            use.memory->doorBreach(computer, Breach::Escalated, breach, breach.escalations, breach.wanted);
            return BreachStep::Waits;
        }
        if (use.breachCallToArms && !breach.callCast) {
            breach.callCast = true;
            breach.progressTick = now;
            int cast = 0;
            if (dropTile && !callStands(computer) && // only while no call stands
                computer.cplayer->fun_4BAFA0(uint8_t(callToArmsSpell)) == spellAvailable) {
                dk2::Vec3i point{0, 0, 0};
                if (kind == operationDevice) { // on the device's tile when the engine takes the spell there
                    model::tileCentre(point, uint32_t(targetX), uint32_t(targetY));
                    cast = computer.cplayer->fun_4BBD30(callToArmsSpell, &point, nullptr);
                }
                if (!cast) {
                    model::tileCentre(point, uint32_t(dropX), uint32_t(dropY));
                    cast = computer.cplayer->fun_4BBD30(callToArmsSpell, &point, nullptr);
                }
                if (cast) {
                    route.callTag = computer.cplayer->callToArmsTag;
                    route.callRemovals = 0;
                }
            }
            use.memory->doorBreach(computer, Breach::CallToArms, breach, unsigned(cast != 0), route.callTag);
            return BreachStep::Waits;
        }
        use.memory->doorBreach(computer, Breach::NotEngaged, breach, now - breach.startTick, breach.dropped);
        return abandonOperation(computer, use, route, RetreatCause::Failed, 0, 0, end);
    }

    // The removal of an operation's Call to Arms is asked again while the object stands.
    void retryCallRemoval(MyComputerPlayer &computer, const aao::recon::Use &use, RouteState &route) {
        if (!route.callTag || route.breach.active) return;
        if (callRemoved(computer, route.callTag) || (computer.flags & callToArmsInUse) ||
            route.callRemovals >= callRemovalAttempts) {
            route.callTag = 0;
            return;
        }
        const uint32_t now = computer.world->getGameTick();
        if (now >= route.callRemovalTick && now - route.callRemovalTick < callRemovalRetryTicks) return;
        removeBreachCall(computer, use, route);
    }

    // Is a fighter of a retreating operation still exposed: it fights an enemy, stands on ground that is not the
    // keeper's, or stands within defence_steps tiles of the operation's tile (the keeper's own tile beside a hero door
    // is no safe place).
    bool exposedFighter(MyComputerPlayer &computer, const aao::recon::Use &use, const DoorBreach &retreat,
                        const CCreature &creature) {
        if (combatState(computer, creature, use, false) == Combat::Hostile) return true;
        const dk2::Vec3i &position = model::position(creature);
        const int x = position.x >> 12, y = position.y >> 12;
        if (!inMap(computer, x, y)) return false;
        if (ownerAt(computer.world, uint32_t(x), uint32_t(y)) != computer.cplayer->f0_tagId) return true;
        const int dx = x - int(retreat.x), dy = y - int(retreat.y);
        const int steps = int(use.breachDefenceSteps);
        return dx * dx + dy * dy <= steps * steps;
    }

    // -----------------------------------------------------------------------------------------------------------------
    // The route dig's side.

    bool planAtCursor(const MyComputerPlayer &computer, const RoutePlan &plan) {
        return plan.valid && plan.targetX == computer.digRoomAtX && plan.targetY == computer.digRoomAtY &&
            plan.index < plan.length && plan.x[plan.index] == computer.digRoomAtCurrentX &&
            plan.y[plan.index] == computer.digRoomAtCurrentY;
    }

    // May a route cross the hero player's land: with door breaching. A gold route of the native gold search as well as
    // an objective route. A hostile keeper's land stays closed to both.
    bool heroLandRoute(const aao::recon::Use &use) { return use.doorBreach; }

    // Does the route break doors and remove devices on its way (operationStep).
    bool operationRoute(const aao::recon::Use &use, const RouteState &route) {
        return (!route.joining || route.joiningHero) && (!route.attack || use.attackHeroLand);
    }

    // The ground rule of the running route: hero land with door breaching; an attack route crosses no hero land (unless
    // route_hero_land) and passes the attacked keeper's land to the search.
    GroundRule routeRule(MyComputerPlayer &computer, const aao::recon::Use &use, const RouteState &route) {
        // With route_hero_land an attack route crosses the heroes' land as an objective's route does. The passage to a
        // construction site does only when its site was found that way (passage_hero_land).
        const bool heroLand = heroLandRoute(use) && operationRoute(use, route);
        GroundRule rule = groundRule(computer, use, heroLand, false);
        rule.heartRing = route.joining && use.memory->development(computer).joinHeartRing;
        rule.passBy = route.joining ? &use : nullptr;
        rule.attacked = route.attack ? route.attackedTag : uint16_t(0);
        return rule;
    }

    // An attack route's path ends at its first tile whose 3 x 3 square holds hostile land,
    // where the native enemy-land test stores the tunnel; the start is not judged (the test runs before the plan). The
    // cost is not recomputed (the record names the planned path's). Returns the new length.
    unsigned attackBorderPath(MyComputerPlayer &computer, GroundRule &rule, const RouteWindow &window, unsigned length) {
        for (unsigned i = 1; i < length; ++i) {
            const unsigned tile = planPath[i];
            const int x = window.x0 + int(tile % window.width), y = window.y0 + int(tile / window.width);
            // The heroes' land is no border of a route that may cross it.
            if (rule.heroLand ? attackedLandBeside(computer, rule.attacked, x, y) : hostileLandBeside(computer, rule, x, y, 0))
                return i + 1;
        }
        return length;
    }

    RoutePlanned routePlanFor(MyComputerPlayer &computer, const aao::recon::Use &use, bool objective, RouteState &route) {
        RoutePlan &plan = route.plan;
        if (planAtCursor(computer, plan)) return RoutePlanned::Ready;
        const bool again = route.replan;
        route.replan = false;
        plan.valid = false;
        GroundRule rule = routeRule(computer, use, route);
        RouteWindow window;
        uint32_t cost = 0;
        // R4: a route to a gem seam pays for a step under fire.
        setPlanGemRoute(objective && !route.attack && use.infiniteGoldCover &&
            use.memory->objectiveKind(computer) == Objective::InfiniteGold);
        unsigned length = planBetween(computer, use, rule, computer.digRoomAtCurrentX, computer.digRoomAtCurrentY,
            computer.digRoomAtX, computer.digRoomAtY, window, cost);
        setPlanGemRoute(false);
        if (route.attack && !route.resumed && length >= 2) length = attackBorderPath(computer, rule, window, length);
        if (length < 2) return RoutePlanned::NoPath;
        const unsigned passages = planPassagesLast;
        unsigned digs = 0, bridges = 0, doors = 0, walls = 0, newTiles = 0;
        plan.threatIndex = 0;
        for (unsigned i = 0; i < length; ++i) {
            const unsigned tile = planPath[i];
            plan.x[i] = uint16_t(window.x0 + int(tile % window.width));
            plan.y[i] = uint16_t(window.y0 + int(tile / window.width));
            if (i == 0) continue;
            const uint8_t ground = planGround[tile];
            digs += dugGround(ground);
            bridges += builtGround(ground) && !dugGround(ground);
            doors += groundKind(ground) == uint8_t(RouteGround::HostileDoor);
            walls += groundKind(ground) == uint8_t(RouteGround::HostileWall);
            newTiles += groundKind(ground) != uint8_t(RouteGround::OwnFloor);
            if (!plan.threatIndex && (ground & aao::recon::routeThreatened)) plan.threatIndex = uint16_t(i);
        }
        // planned_ground: the line of a device to a tile of the path may cross tiles the path
        // still digs; with them open, the first tile a device (no alarm) reaches may come earlier. Such devices are the
        // record's planned lines.
        unsigned plannedLines = 0;
        if (use.plannedGround && devicesKnown(use) && planDeviceCount) {
            for (unsigned i = 1; i < length; ++i) planToDig(computer, plan.x[i], plan.y[i]);
            for (unsigned d = 0; d < planDeviceCount; ++d) {
                const Device &device = planDevices[d];
                if (alarmDevice(device)) continue;
                bool now = false, planned = false;
                for (unsigned i = 1; i < length; ++i) {
                    const int x = plan.x[i], y = plan.y[i];
                    if (absolute(x - device.x) > deviceScanReach || absolute(y - device.y) > deviceScanReach) continue;
                    if (deviceReaches(computer, device, x, y)) {
                        now = true;
                        break;
                    }
                    plannedOn = true;
                    const bool opened = deviceReaches(computer, device, x, y);
                    plannedOn = false;
                    if (!opened) continue;
                    planned = true;
                    if (!plan.threatIndex || i < plan.threatIndex) plan.threatIndex = uint16_t(i);
                    break;
                }
                plannedLines += !now && planned;
            }
            clearPlannedGround();
        }
        plan.valid = true;
        plan.targetX = computer.digRoomAtX;
        plan.targetY = computer.digRoomAtY;
        plan.length = uint16_t(length);
        plan.index = 0;
        use.memory->routePlanned(computer, objective, length - 1, cost, digs, bridges, doors, again, plannedLines,
            newTiles);
        if (walls) // hostile_wall
            report(computer, use, route.attack ? "MILITARY_POLICY" : "EXPANSION_OBJECTIVE", "ROUTE_THROUGH_WALLS", false, 0,
                "policy=hostile_wall target_x=%u target_y=%u tiles=%u cost=%u wall_tiles=%u doors=%u",
                unsigned(plan.targetX), unsigned(plan.targetY), length - 1, unsigned(cost), walls, doors);
        if (passages) // passage_detour_tiles
            report(computer, use, route.attack ? "MILITARY_POLICY" : "EXPANSION_OBJECTIVE", "PASSAGE_INSTEAD_OF_WALL", false,
                0, "policy=passage_detour target_x=%u target_y=%u tiles=%u cost=%u breaches_avoided=%u wall_tiles=%u doors=%u",
                unsigned(plan.targetX), unsigned(plan.targetY), length - 1, unsigned(cost), passages, walls, doors);
        // The path is known, so its guards are: a gold route of the native search is judged here, an objective route
        // again when its path is made anew, and an attack route too, the attacked keeper's own forces apart, whose
        // strength the attack's readiness judged. Hostile forces of anyone else on its way (the heroes, another keeper)
        // ask for the readiness of a guarded objective, as on any route.
        if (guardsJudged(use, objective ? unsigned(use.memory->objectiveKind(computer)) : 0) && !route.joining &&
            guardedBlocked(computer, use, objective ? unsigned(use.memory->objectiveKind(computer)) : 0,
                computer.digRoomAtX, computer.digRoomAtY, true, route.attack ? route.attackedTag : uint16_t(0))) {
            plan.valid = false;
            if (route.attack) use.memory->attackRoute(computer).guarded = true;
            return RoutePlanned::Guarded;
        }
        return RoutePlanned::Ready;
    }

    // Does the rest of the path, the target apart, hold a tile to dig, a liquid or a hostile door. While it does, the
    // route is not finished by the arrival query: a walkable way round exists, but the planner chose the shorter one,
    // and a route is never finished in front of a door it has to break, nor before the reach of a device the path met
    // when it was made, while devices are removed.
    // A device of the hero player (no alarm) covers a working position of the infinite gold
    // objective the route goes to (with working_positions and removal; one scan around the positions).
    bool workingPositionDevice(MyComputerPlayer &computer, const aao::recon::Use &use, bool objective, int targetX,
                               int targetY, Device &found) {
        if (!use.workingPositions || !use.devicesRemoval || !objective ||
            use.memory->objectiveKind(computer) != Objective::InfiniteGold)
            return false;
        int16_t xs[workingPositionLimit], ys[workingPositionLimit];
        const unsigned count = seamWorkingPositions(computer, targetX, targetY, xs, ys, workingPositionLimit);
        if (!count) return false;
        int x0 = xs[0], y0 = ys[0], x1 = xs[0], y1 = ys[0];
        for (unsigned i = 1; i < count; ++i) {
            x0 = xs[i] < x0 ? xs[i] : x0;
            y0 = ys[i] < y0 ? ys[i] : y0;
            x1 = xs[i] > x1 ? xs[i] : x1;
            y1 = ys[i] > y1 ? ys[i] : y1;
        }
        Device list[deviceLimit];
        const unsigned devices = devicesAround(computer, use, x0, y0, x1, y1, list);
        for (unsigned d = 0; d < devices; ++d) {
            if (alarmDevice(list[d]) || !list[d].hero) continue;
            for (unsigned i = 0; i < count; ++i)
                if (deviceReaches(computer, list[d], xs[i], ys[i])) {
                    found = list[d];
                    return true;
                }
        }
        return false;
    }

    bool workOnPlan(MyComputerPlayer &computer, const aao::recon::Use &use, bool objective, const RouteState &route) {
        const RoutePlan &plan = route.plan;
        const bool operations = operationRoute(use, route); // the route breaks doors and devices
        if (use.devicesRemoval && operations && plan.threatIndex > plan.index) return true;
        Device device;
        if (operations && workingPositionDevice(computer, use, objective, plan.targetX, plan.targetY, device))
            return true; // the hero device that covers the working positions goes first
        const bool heroLand = heroLandRoute(use) && operations;
        for (unsigned i = plan.index + 1u; i + 1u < plan.length; ++i) {
            const int x = plan.x[i], y = plan.y[i];
            if (terrainFlags(computer, x, y) & 0x188) return true; // diggable, water, lava
            if (heroLand && ownerAt(computer.world, uint32_t(x), uint32_t(y)) == dk2::g_goodPlayerId &&
                hostileDoorAt(computer, x, y))
                return true;
        }
        return false;
    }

    // The state of the route the planner serves, or null when the line walker digs this route: a gold route the
    // planner found no path for, remembered by its target.
    RouteState *plannedRouteState(MyComputerPlayer &computer, const aao::recon::Use &use, bool objective) {
        RouteState &route = use.memory->routeState(computer);
        if (route.walker) {
            if (!objective && route.walkerX == computer.digRoomAtX && route.walkerY == computer.digRoomAtY) return nullptr;
            route.walker = false;
        }
        return &route;
    }

    // One step of the cursor along the path. Moved: the cursor took the next tile, or the path has to be made again
    // (the next pass does it). Waits: the route waits at a door; the call ends. Ended: the route was given up.
    PlanMove planMove(MyComputerPlayer &computer, const aao::recon::Use &use, bool objective, RouteState &route) {
        RoutePlan &plan = route.plan;
        const unsigned next = plan.index + 1u;
        if (next >= plan.length) { // cannot happen while the cursor is off the target
            plan.valid = false;
            return PlanMove::Moved;
        }
        const int x = plan.x[next], y = plan.y[next];
        // A breach of a door that is no longer the next tile (the path was made again) is over. A device stage holds
        // the cursor before the device's reach and has no tile of the path.
        if (route.breach.active && route.breach.kind == operationDoor && (route.breach.x != x || route.breach.y != y))
            endBreach(computer, use, route);
        int operation = -1, targetX = x, targetY = y;
        if (route.breach.active) {
            operation = route.breach.kind;
            targetX = route.breach.x;
            targetY = route.breach.y;
        } else if (!operationRoute(use, route)) {
            // An attack route without route_hero_land breaks no door and removes no device: its path crosses no hero
            // land, and the native breach takes over at the attacked keeper's border. A passage to a construction site
            // breaks nothing unless its site was found across the heroes' land.
        } else if (heroLandRoute(use) && ownerAt(computer.world, uint32_t(x), uint32_t(y)) == dk2::g_goodPlayerId &&
                   hostileDoorAt(computer, x, y)) {
            operation = int(operationDoor);
        } else if (use.devicesRemoval) { // the next tile lies inside a hero device's reach
            // Or the next tile is the infinite gold objective's target and a hero device covers
            // one of its working positions.
            Device device;
            // The tiles the path still digs are open to the device's line, as when it was made.
            if (use.plannedGround) {
                for (unsigned i = next; i < plan.length; ++i) planToDig(computer, plan.x[i], plan.y[i]);
                plannedOn = plannedCount != 0;
            }
            const bool reached = deviceReaching(computer, use, x, y, true, device);
            clearPlannedGround();
            if (reached || (next + 1u == plan.length && workingPositionDevice(computer, use, objective, x, y, device))) {
                operation = int(operationDevice);
                targetX = device.x;
                targetY = device.y;
            }
        }
        if (operation >= 0) {
            aao::recon::Memory::RouteEnd end = aao::recon::Memory::RouteEnd::DoorBreachFailed;
            const BreachStep step = operationStep(computer, use, route, unsigned(operation),
                objective ? unsigned(use.memory->objectiveKind(computer)) : 0, targetX, targetY, end);
            if (step == BreachStep::Waits) return PlanMove::Waits;
            if (step == BreachStep::GaveUp) {
                if (route.joining) { // the passage to a site failed here; the room is planned again
                    auto &state = use.memory->development(computer);
                    state.watching = state.joining = false;
                    blockPlotTile(computer, use, x, y);
                    report(computer, use, "CONSTRUCTION_POLICY", "PLOT_REPLANNED", false, 0,
                        "policy=passage_hero_land token=%u x=%d y=%d why=PASSAGE_BLOCKED built_tiles=0",
                        unsigned(computer.currentRoomToBuild), x, y);
                    computer.taskTimeCounter = 0;
                    computer.flags &= 0xFC3FFFFF;
                    return PlanMove::Ended;
                }
                giveUpRoute(computer, use, objective, end);
                return PlanMove::Ended;
            }
            // A device is gone: the tile is looked at again on the next pass (another device may cover it).
            if (operation == int(operationDevice) && step == BreachStep::Destroyed) return PlanMove::Moved;
        }
        if (next + 1u < plan.length) { // the target itself is never judged
            GroundRule rule = routeRule(computer, use, route);
            if (routeGroundAt(computer, rule, x, y) == uint8_t(RouteGround::Blocked)) {
                plan.valid = false; // the tile became impassable: the path is made again from the cursor
                route.replan = true;
                return PlanMove::Moved;
            }
        }
        computer.digRoomAtCurrentX = uint16_t(x);
        computer.digRoomAtCurrentY = uint16_t(y);
        plan.index = uint16_t(next);
        return PlanMove::Moved;
    }

    // [economy] route_dig_ahead under the planner: after the cursor's tile, the next tiles of the path are marked too,
    // up to route_dig_ahead tiles counting the cursor's, by the rules of markRouteAhead (the run stops before the
    // target, at a tile that is not taggable, at the capacity rule or at a refusal; a tile with a task is passed over).
    void markPlanAhead(MyComputerPlayer &computer, const aao::recon::Use &use, const RouteState &route) {
        const RoutePlan &plan = route.plan;
        CPlayer *const player = computer.cplayer;
        for (unsigned tiles = 1; tiles < use.routeDigAhead; ++tiles) {
            const unsigned index = plan.index + tiles;
            if (index + 1u >= plan.length) return;
            const int x = plan.x[index], y = plan.y[index];
            if (!inMap(computer, x, y)) return;
            const uint32_t flags = terrainFlags(computer, x, y);
            const bool taggable = (flags & 8) && !(flags & 2);
            if (!taggable) return;
            if (taskOn(computer, x, y)) continue; // marked already
            if (uint32_t(0x1F4u - player->taskStack->numberOfFreeTasks) >= 0x1C2u) return;
            if (issueDig(computer.world, uint32_t(y) << 16 | uint32_t(x), player->f0_tagId) == 0) return;
            computer.untagGoldCounter = 0xF0;
        }
    }

    // The route state outside a running planned route: a breach whose route is gone is ended (with
    // [operations.retreat] its fighters are brought home), and the removal of a breach's Call to Arms is asked again
    // while the object stands.
    void settleRoute(MyComputerPlayer &computer, const aao::recon::Use &use, bool routeRuns) {
        RouteState &route = use.memory->routeState(computer);
        if (!routeRuns) {
            if (route.breach.active) {
                if (use.retreat && route.breach.fighterCount)
                    beginRetreat(computer, use, route, aao::recon::Memory::RetreatCause::RouteEnded, 0, 0);
                endBreach(computer, use, route);
            }
            route.plan.valid = false;
            route.replan = false;
            route.walker = false;
        }
        retryCallRemoval(computer, use, route);
    }

    // Land of a keeper the keeper is hostile to (not the hero player's) in the 3 x 3 square of a tile: the rule that
    // keeps an objective beside another keeper ineligible when hero land no longer does.
    bool hostileKeeperLand(MyComputerPlayer &computer, int x, int y) {
        const unsigned tag = computer.cplayer->f0_tagId;
        for (int dy = -1; dy <= 1; ++dy)
            for (int dx = -1; dx <= 1; ++dx) {
                if (!inMap(computer, x + dx, y + dy)) continue;
                const unsigned owner = ownerAt(computer.world, uint32_t(x + dx), uint32_t(y + dy));
                if (owner != tag && owner != dk2::g_goodPlayerId && computer.cplayer->fun_4BF390(uint16_t(owner))) return true;
            }
        return false;
    }

    // R-a under the planner: an objective is eligible when a path from its route's start exists now. Without one, the
    // bridge verdicts of the route dig are told apart from a target that cannot be reached at all: a path that exists
    // only with a bridge the keeper cannot build yet is BridgeNotResearched while a bridge type awaits research
    // (004BAB20 answers 2), else BridgesProhibited. No door is judged here; what stands on or beside the path is the
    // guarded objective policy's matter (eligible).
    bool plannedEligible(MyComputerPlayer &computer, const aao::recon::Use &use, int fromX, int fromY, int toX, int toY,
                         aao::recon::Memory::Ineligible &why) {
        using Ineligible = aao::recon::Memory::Ineligible;
        GroundRule rule = groundRule(computer, use, use.doorBreach, false);
        RouteWindow window;
        uint32_t cost = 0;
        unsigned length = planBetween(computer, use, rule, fromX, fromY, toX, toY, window, cost);
        if (!length) {
            why = Ineligible::NoRoute;
            if (!rule.waterBridge || !rule.lavaBridge) {
                GroundRule bridged = groundRule(computer, use, use.doorBreach, true);
                if (planBetween(computer, use, bridged, fromX, fromY, toX, toY, window, cost)) {
                    const bool research = computer.cplayer->fun_4BAB20(8) == 2 || computer.cplayer->fun_4BAB20(0x11) == 2;
                    why = research ? Ineligible::BridgeNotResearched : Ineligible::BridgesProhibited;
                }
            }
            return false;
        }
        return true;
    }
}

// See the header.
char aao::recon::evacuateFighters(MyComputerPlayer &computer, char actionsLeft, const Use &use) {
    if (!use.memory || !use.retreat) return actionsLeft;
    RouteState &route = use.memory->routeState(computer);
    DoorBreach &retreat = route.retreat;
    if (!retreat.active) return actionsLeft;
    retryCallRemoval(computer, use, route);
    if (actionsLeft == 0) return actionsLeft;
    using Breach = Memory::Breach;
    const uint32_t now = computer.world->getGameTick();
    countLosses(computer, use, retreat);
    bool waits = false;
    if (now >= retreat.retreatTick && now - retreat.retreatTick < use.retreatLimitTicks) {
        for (unsigned i = 0; i < retreat.fighterCount && i < DoorBreach::fighterSlots; ++i) {
            if (retreat.fighterState[i] != 0) continue;
            CCreature &creature = *model::creature(retreat.fighters[i]);
            if (!exposedFighter(computer, use, retreat, creature)) continue;
            waits = true;
            // The pick-up tests every creature move makes, the anti-thrash rule apart: a fighter dropped at the
            // operation a moment ago is lifted all the same.
            if (computer.cplayer->hasThingInHand(int16_t(model::tag(creature)))) continue;
            if (model::stateId(creature) == model::stateDropped || creature.fun_48F350()) continue;
            if (!creature._belongsTo(int16_t(computer.cplayer->f0_tagId))) continue;
            dk2::CRoom *heart = nullptr;
            if (!computer.cplayer->findRoomOfType(heartType, &heart)) continue;
            computer.cplayer->fun_4BFBD0(&creature);
            computer.cplayer->takeThingInHand(model::tag(creature));
            const bool held = computer.cplayer->hasThingInHand(int16_t(model::tag(creature)));
            if (held) { // dropped where the native rescue of the wounded drops (004FF4F9): a Lair, else the Heart
                dk2::Vec3i point{0, 0, 0};
                dk2::CRoom *lair = nullptr;
                if (computer.cplayer->findRoomOfType(lairType, &lair)) {
                    point = dropPointAt(*lair);
                } else {
                    const dk2::Pos2us *const position = computer.cplayer->getDungeonHeartPosition();
                    model::tileCentre(point, position->x, position->y);
                    point.x = int32_t(uint32_t(point.x) + dropOffset);
                    point.y = int32_t(uint32_t(point.y) + dropOffset);
                }
                uint16_t angle = 0;
                computer.cplayer->dropThingFromHand(&point, &angle);
                retreat.fighterState[i] = 2;
                ++retreat.recovered;
            }
            use.memory->doorBreach(computer, Breach::FighterRecovered, retreat, retreat.fighters[i], unsigned(held));
            return char(actionsLeft - 1);
        }
        if (waits) return actionsLeft; // an exposed fighter the hand cannot take now
    }
    use.memory->doorBreach(computer, Breach::Retreated, retreat, retreat.recovered, retreat.losses);
    retreat = {};
    return actionsLeft;
}

// ---------------------------------------------------------------------------------------------------------------------
// [attack.army]: the keeper's army.
//
// Why: the Call to Arms recruits by a walk of the creature list (004BDDA0) that passes over every creature of the fight
// state group 0x16, the sparring fighters of the Combat Pit included, and the rest walk through the whole dungeon while
// the removal timer (+0x4EF) runs out; so only three or four fighters arrive before the call is gone.
// Here the hand does the gathering and the Call to Arms keeps the army together at the front:
//   - the attack management 004FECE0 is due (an attacked player, no pause): the native attack front 004FE9C0 names the
//     target; with enough fit fighters the hand carries them, one per unit of the budget and the strongest first, to the
//     keeper's own tile with the shortest walk to the target; then the native function runs and casts;
//   - while the call stands, fit fighters that are not at the front are carried there (reinforcement), and the native
//     removal timer waits while the army is engaged;
//   - when the call is gone, the survivors outside the keeper's land are carried home.
// The target, the cast, the fighting and the removal conditions stay native.
namespace {
    using ArmyOperation = aao::recon::Memory::ArmyOperation;
    using ArmyPhase = ArmyOperation::Phase;
    // How long past the muster limit the native cast is awaited (its mana) before the army goes home again.
    constexpr unsigned armyCastPatience = 480;
    // How long a removed call may still stand before the survivors are taken home all the same.
    constexpr unsigned armyCallGonePatience = 240;
    // Ticks between two looks for an attack that cannot start.
    constexpr unsigned armyRetryTicks = 30;
    constexpr unsigned armyCreatureWalk = 1024;

    void report(MyComputerPlayer &computer, const aao::recon::Use &use, const char *record, const char *reason,
                bool limited, unsigned key, const char *format, ...) {
        if (!use.memory) return;
        char fields[640]; // GUARD_ROOM_NO_SITE and ARMY_WAITS NO_FRONT are long
        va_list arguments;
        va_start(arguments, format);
        std::vsnprintf(fields, sizeof(fields), format, arguments);
        va_end(arguments);
        use.memory->event(computer, record, reason, fields, limited, key);
    }

    bool armyActive(const ArmyOperation &army) {
        return army.phase == ArmyPhase::Mustering || army.phase == ArmyPhase::Fighting;
    }

    bool armySent(MyComputerPlayer &computer, const aao::recon::Use &use, uint16_t tag) {
        if (!use.army || !use.memory || !tag) return false;
        const ArmyOperation &army = use.memory->armyOperation(computer);
        if (!armyActive(army)) return false;
        const uint32_t now = computer.world->getGameTick();
        for (const auto &sent : army.sent)
            if (sent.tag == tag)
                return now >= sent.tick &&
                    now - sent.tick < (army.byHand ? use.armyHandRedeployTicks : use.armyRedeployTicks);
        return false;
    }

    // May the creature fight for the army: no worker, able to act (not unconscious, not held by a captor), at the army's
    // level and health.
    bool armyFit(const MyComputerPlayer &computer, const aao::recon::Use &use, const CCreature &creature) {
        if (model::isWorker(*model::definition(creature))) return false;
        if ((model::stateFlags(creature) & model::flagNeverPicked) || creature.prisonOwner != 0) return false;
        const unsigned level = use.armyMinimumLevel ? use.armyMinimumLevel : model::skillLevel(computer);
        if (unsigned(model::level(creature)) < level) return false;
        return int64_t(model::health(creature)) * 100 >=
            int64_t(model::fullHealth(creature)) * int64_t(use.armyMinimumHealthPercent);
    }

    bool armyNeeds(MyComputerPlayer &computer, const aao::recon::Use &use, const CCreature &creature) {
        return use.army && use.memory && armyActive(use.memory->armyOperation(computer)) &&
            armyFit(computer, use, creature);
    }

    const CRoom *roomOn(const MyComputerPlayer &computer, int x, int y) {
        const unsigned roomId = mapElementAt(computer.world, uint32_t(x), uint32_t(y))->_roomIdFFF & 0xFFF;
        return roomId ? roomObject(roomId) : nullptr;
    }

    // Ground a fighter may be dropped on for a fight: the keeper's own, dry and no room (a creature dropped on a room's
    // tile is put to the room's use: trained, tortured, sent off through a Portal), a bridge apart.
    bool deployGround(MyComputerPlayer &computer, int x, int y) {
        if (ownerAt(computer.world, uint32_t(x), uint32_t(y)) != computer.cplayer->f0_tagId) return false;
        if (terrainFlags(computer, x, y) & 0x181) return false;
        const CRoom *const room = roomOn(computer, x, y);
        return !room || room->typeId == capturedWoodenBridge || room->typeId == capturedStoneBridge;
    }

    // The walk to the front: armySteps[y * planSide + x] is the number of walking steps from the target's tile plus one,
    // over ground that is not solid and not lava; 0 where the walk did not come. It stops `beyond` steps after the first
    // tile of deployGround. False without such a tile.
    uint16_t armySteps[planTileLimit];
    // [attack.army] drop_in_sight: the tiles of deployGround the walk reached, in its order (the nearest
    // the target first), up to the limit; armyDeployCount of them.
    constexpr unsigned armyDeployLimit = 256;
    uint16_t armyDeploy[armyDeployLimit];
    unsigned armyDeployCount = 0;
    bool armyWalk(MyComputerPlayer &computer, int targetX, int targetY, unsigned beyond, int &dropX, int &dropY) {
        static uint16_t queue[planTileLimit];
        std::memset(armySteps, 0, sizeof(armySteps));
        armyDeployCount = 0;
        if (!inMap(computer, targetX, targetY) || targetX >= int(planSide) || targetY >= int(planSide)) return false;
        static constexpr int moves[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
        unsigned head = 0, tail = 0, limit = 0xFFFF;
        bool found = false;
        armySteps[targetY * int(planSide) + targetX] = 1;
        queue[tail++] = uint16_t(targetY * int(planSide) + targetX);
        while (head < tail) {
            const int index = queue[head++];
            const int x = index % int(planSide), y = index / int(planSide);
            const unsigned taken = armySteps[index];
            if (taken > limit) break;
            const bool deploy = deployGround(computer, x, y);
            if (deploy && armyDeployCount < armyDeployLimit) armyDeploy[armyDeployCount++] = uint16_t(index);
            if (!found && deploy) {
                found = true;
                dropX = x;
                dropY = y;
                limit = taken + beyond;
            }
            for (const auto &move : moves) {
                const int nx = x + move[0], ny = y + move[1];
                if (nx < 0 || ny < 0 || nx >= int(planSide) || ny >= int(planSide) || !inMap(computer, nx, ny)) continue;
                const int next = ny * int(planSide) + nx;
                if (armySteps[next] || (terrainFlags(computer, nx, ny) & 0x101)) continue;
                armySteps[next] = uint16_t(taken + 1);
                queue[tail++] = uint16_t(next);
            }
        }
        return found;
    }

    struct ArmySurvey {
        unsigned ready = 0;      // fit fighters away from the front and in no fight with an enemy
        unsigned front = 0;      // fit fighters at the front, or on their way from the drop
        unsigned engaged = 0;    // fit fighters in a fight elsewhere
        unsigned candidates = 0; // of `ready`, those the hand may take now
        unsigned sparring = 0, training = 0; // of `ready`
        CCreature *best = nullptr; // the strongest candidate
        bool drop = false;
        int dropX = 0, dropY = 0;
        unsigned dropSteps = 0; // the walking steps from the front point to the drop tile
        unsigned contact = 0;   // by hand: fit fighters that fight an enemy at the front
        // [attack.army] drop_in_sight, an army by hand: the walk found ground of the keeper (walk), but
        // no tile of it from which a fighter sees an enemy (`drop` is then false); the tile the Imps claim next towards
        // the front (claim, claimX, claimY).
        bool walk = false, sightWanted = false, claim = false;
        int claimX = 0, claimY = 0;
        // With drop_in_sight on both paths, `drop` is a frontline tile and `sightWanted` says the rule applies. What its
        // fighters engage (Engage) and where; the fit fighters within front_tiles of the standing Call to Arms; the
        // values of the strongest candidates (threat at their level times their health share, the strongest first), the
        // reinforcements the hand could still deliver.
        uint8_t engage = 0;
        int engageX = 0, engageY = 0;
        unsigned nearBanner = 0;
        static constexpr unsigned strongestSlots = 16;
        uint32_t strongest[strongestSlots] = {};
        unsigned strongestCount = 0;
    };

    // A creature's strength: the threat of its type at its level (004FBDB0) times its share of full health.
    uint32_t creatureValue(const CCreature &creature) {
        const int32_t threat = model::threatAtLevel(*model::definition(creature), model::level(creature));
        return threat > 0 ? uint32_t(threat) : 0;
    }
    uint32_t standingValue(const CCreature &creature) {
        const int32_t full = model::fullHealth(creature), health = model::health(creature);
        if (full <= 0 || health <= 0) return 0;
        return uint32_t(uint64_t(creatureValue(creature)) * uint64_t(health < full ? health : full) / uint64_t(full));
    }

    // A participant of the army's offensive, once.
    void joinMember(ArmyOperation &army, const CCreature &creature) {
        const uint16_t tag = model::tag(creature);
        for (unsigned i = 0; i < army.memberCount; ++i)
            if (army.members[i].tag == tag) return;
        if (army.memberCount == ArmyOperation::memberSlots) return;
        army.members[army.memberCount++] = {tag, false, creatureValue(creature)};
    }

    // The attacked keepers' player tags (bit n of playersAttackedFlags is
    // player number n), and the player of a tag.
    unsigned attackedTags(MyComputerPlayer &computer, uint16_t attacked, uint16_t *tags, unsigned capacity) {
        unsigned count = 0;
        for (unsigned bit = 0; bit < attackedPlayerBits && count < capacity; ++bit)
            if (attacked & (1u << bit))
                if (const uint16_t tag = playerTagOfNumber(computer, bit)) tags[count++] = tag;
        return count;
    }
    bool tagListed(const uint16_t *tags, unsigned count, unsigned tag) {
        for (unsigned i = 0; i < count; ++i)
            if (tags[i] == tag) return true;
        return false;
    }
    CPlayer *playerOfTag(MyComputerPlayer &computer, uint16_t tag) {
        unsigned walked = 0;
        for (CPlayer *player = static_cast<CPlayer *>(dk2::sceneObjects[computer.cplayer->plist->allocatedList]);
             player && walked < 32; player = static_cast<CPlayer *>(dk2::sceneObjects[player->nextIdx]), ++walked)
            if (player->f0_tagId == tag) return player;
        return nullptr;
    }

    // What a fighter dropped on a frontline tile engages; the order is the preference.
    enum class Engage : uint8_t { None, Land, Device, Creature };
    const char *engageName(unsigned kind) {
        static const char *const names[] = {"none", "land", "device", "creature"};
        return kind < 4 ? names[kind] : "none";
    }
    struct Frontline {
        Engage kind = Engage::None;
        int x = 0, y = 0;
    };
    // The walking steps a fighter dropped on a frontline tile is allowed to engage within: twice its sight.
    constexpr int frontlineReach = 2 * creatureSightTiles;
    constexpr int frontlineSide = 2 * frontlineReach + 1;

    // [attack.army] drop_in_sight. Is (x, y), a tile of the keeper's ground, a frontline tile: does a fighter dropped
    // there see, within creatureSightTiles (DistanceCanSee) in the
    // native line of sight 004512F0 (a shut door blocks it), and reach on foot within frontlineReach steps, a creature of
    // an attacked keeper (conscious and free), a standing door or trap of one, or a tile of its land that is not solid.
    // Sight alone is not enough. A creature, door or trap is reached over water too (creatures walk on it, and a ranged
    // fight crosses it); the land only over dry ground or a bridge, so enemy land seen across an unfinished water or lava
    // crossing is no frontline. Lava and solid ground stop every walk. Creatures first, then doors and traps, then land;
    // of a kind the nearest. No walk to the enemy Heart is asked for.
    bool frontlineFrom(MyComputerPlayer &computer, const uint16_t *tags, unsigned tagCount, int x, int y,
                       Frontline &line) {
        line = {};
        if (!tagCount) return false;
        static uint8_t wet[frontlineSide * frontlineSide], dry[frontlineSide * frontlineSide];
        static uint16_t queue[frontlineSide * frontlineSide];
        static constexpr int moves[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
        bool walked = false;
        const auto walk = [&](uint8_t *steps, uint32_t blocked) {
            std::memset(steps, 0, sizeof(wet));
            unsigned head = 0, tail = 0;
            const int centre = frontlineReach * frontlineSide + frontlineReach;
            steps[centre] = 1;
            queue[tail++] = uint16_t(centre);
            while (head < tail) {
                const int index = queue[head++];
                if (steps[index] > frontlineReach) continue;
                const int lx = index % frontlineSide, ly = index / frontlineSide;
                for (const auto &move : moves) {
                    const int nx = lx + move[0], ny = ly + move[1];
                    if (nx < 0 || ny < 0 || nx >= frontlineSide || ny >= frontlineSide) continue;
                    const int next = ny * frontlineSide + nx;
                    if (steps[next]) continue;
                    const int mx = x + nx - frontlineReach, my = y + ny - frontlineReach;
                    if (mx < 0 || my < 0 || !inMap(computer, mx, my) || (terrainFlags(computer, mx, my) & blocked)) continue;
                    steps[next] = uint8_t(steps[index] + 1);
                    queue[tail++] = uint16_t(next);
                }
            }
        };
        const auto reached = [&](const uint8_t *steps, int tx, int ty) { // the tile or a neighbour
            const int lx = tx - x + frontlineReach, ly = ty - y + frontlineReach;
            if (steps[ly * frontlineSide + lx]) return true;
            for (const auto &move : moves) {
                const int nx = lx + move[0], ny = ly + move[1];
                if (nx >= 0 && ny >= 0 && nx < frontlineSide && ny < frontlineSide && steps[ny * frontlineSide + nx])
                    return true;
            }
            return false;
        };
        int best = 0x7FFFFFFF;
        for (int dy = -creatureSightTiles; dy <= creatureSightTiles; ++dy)
            for (int dx = -creatureSightTiles; dx <= creatureSightTiles; ++dx) {
                const int distance = dx * dx + dy * dy;
                if (distance > creatureSightTiles * creatureSightTiles) continue;
                const int tx = x + dx, ty = y + dy;
                if (tx < 0 || ty < 0 || !inMap(computer, tx, ty)) continue;
                Engage kind = Engage::None;
                const dk2::MyMapElement *const element = mapElementAt(computer.world, uint32_t(tx), uint32_t(ty));
                unsigned things = 0;
                for (dk2::CThing *thing = model::firstOnTile(*element); thing && things < 64 && kind != Engage::Creature;
                     thing = model::nextOnTile(*thing), ++things) {
                    if (!tagListed(tags, tagCount, model::owner(*thing))) continue;
                    const uint32_t type = model::thingType(*thing);
                    if (type == model::thingIsCreature) {
                        const auto *const creature = static_cast<const CCreature *>(thing);
                        if (!(model::stateFlags(*creature) & model::flagNeverPicked) && creature->prisonOwner == 0)
                            kind = Engage::Creature;
                    } else if (type == model::thingIsTrap) {
                        if (model::trapStands(*static_cast<const dk2::CTrap *>(thing))) kind = Engage::Device;
                    } else if (type == model::thingIsDoor) {
                        if (model::doorHealth(*static_cast<const dk2::CPhysicalThing *>(thing)) > 0) kind = Engage::Device;
                    }
                }
                if (kind == Engage::None && !(terrainFlags(computer, tx, ty) & 1) &&
                    tagListed(tags, tagCount, ownerAt(computer.world, uint32_t(tx), uint32_t(ty))))
                    kind = Engage::Land;
                if (kind == Engage::None || kind < line.kind || (kind == line.kind && distance >= best)) continue;
                if (!walked) {
                    walk(wet, 0x101); // solid ground and lava
                    walk(dry, 0x181); // and water
                    walked = true;
                }
                if (!reached(kind == Engage::Land ? dry : wet, tx, ty)) continue;
                if (!aao::recon::lineOfSight(x, y, tx, ty,
                        [&](int bx, int by) { return sightBlocked(computer, bx, by, true); }))
                    continue;
                line.kind = kind;
                line.x = tx;
                line.y = ty;
                best = distance;
            }
        return line.kind != Engage::None;
    }

    // With drop_in_sight (both paths: the attack by hand and with the Call to Arms) the drop tile is the frontline tile
    // nearest the front (frontlineFrom), among the tiles of deployGround the walk reached within front_tiles of the
    // first. The army's front is then measured from that tile. `join`: the running army, whose participants the survey
    // records.
    void armySurvey(MyComputerPlayer &computer, const aao::recon::Use &use, int targetX, int targetY,
                    ArmySurvey &survey, ArmyOperation *join = nullptr) {
        survey = {};
        survey.drop = armyWalk(computer, targetX, targetY, use.armyFrontTiles, survey.dropX, survey.dropY);
        survey.walk = survey.drop;
        if (use.armyDropInSight && survey.drop) {
            survey.sightWanted = true;
            const int nearestX = survey.dropX, nearestY = survey.dropY;
            uint16_t tags[attackedPlayerBits];
            const unsigned tagCount = attackedTags(computer, computer.playersAttackedFlags, tags, attackedPlayerBits);
            survey.drop = false;
            for (unsigned i = 0; i < armyDeployCount && !survey.drop; ++i) {
                const int x = armyDeploy[i] % int(planSide), y = armyDeploy[i] / int(planSide);
                Frontline line;
                if (!frontlineFrom(computer, tags, tagCount, x, y, line)) continue;
                survey.drop = true;
                survey.dropX = x;
                survey.dropY = y;
                survey.engage = uint8_t(line.kind);
                survey.engageX = line.x;
                survey.engageY = line.y;
            }
            // The tile one step nearer the front beside the frontline tile (the Imps advance under the army's
            // protection) or, without one, beside the nearest ground, that is not the keeper's: the Imps claim it.
            const int fromX = survey.drop ? survey.dropX : nearestX, fromY = survey.drop ? survey.dropY : nearestY;
            const unsigned from = armySteps[fromY * int(planSide) + fromX];
            static constexpr int moves[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
            for (const auto &move : moves) {
                const int x = fromX + move[0], y = fromY + move[1];
                if (x < 0 || y < 0 || x >= int(planSide) || y >= int(planSide) || !inMap(computer, x, y)) continue;
                if (armySteps[y * int(planSide) + x] + 1u != from) continue;
                if (ownerAt(computer.world, uint32_t(x), uint32_t(y)) == computer.cplayer->f0_tagId) continue;
                survey.claim = true;
                survey.claimX = x;
                survey.claimY = y;
                break;
            }
            if (!survey.drop) {
                survey.dropX = nearestX; // for the records: the nearest ground, no drop tile
                survey.dropY = nearestY;
            }
        }
        const bool banner = join && (computer.flags & attackCallToArmsInUse) && callStands(computer);
        const int bannerX = computer.callToArmsPos.x >> 12, bannerY = computer.callToArmsPos.y >> 12;
        const unsigned dropSteps = survey.walk ? armySteps[survey.dropY * int(planSide) + survey.dropX] : 0;
        survey.dropSteps = dropSteps ? dropSteps - 1 : 0;
        const uint32_t owned = ownRoomTypes(computer);
        const unsigned tag = computer.cplayer->f0_tagId;
        uint32_t strongest = 0;
        // Nothing leads a fighter of an army without a Call to Arms onwards: at the front is who was dropped a moment
        // ago or fights there; every other one is dropped at the front again.
        const bool byHand = use.memory->armyOperation(computer).byHand;
        unsigned walked = 0;
        for (CCreature *creature = model::firstCreature(*computer.cplayer); creature && walked < armyCreatureWalk;
             creature = model::nextOwned(*creature), ++walked) {
            if (!armyFit(computer, use, *creature)) continue;
            uint32_t rooms = 0;
            if (expulsionPending(computer, *creature, use, owned, rooms)) continue;
            const dk2::Vec3i &position = model::position(*creature);
            const int x = position.x >> 12, y = position.y >> 12;
            if (!inMap(computer, x, y)) continue;
            const CRoom *const room = roomOn(computer, x, y);
            if (room && room->playerId != tag && room->typeId == uint8_t(prisonType)) continue;
            const bool sent = armySent(computer, use, model::tag(*creature));
            const Combat state = combatState(computer, *creature, use);
            if (state == Combat::Operation && !sent) continue; // a door breach's or a device removal's
            const unsigned steps = x < int(planSide) && y < int(planSide) ? armySteps[y * int(planSide) + x] : 0;
            if (banner) { // the fit fighters near the standing Call to Arms
                const int bx = x - bannerX, by = y - bannerY;
                if (bx * bx + by * by <= int(use.armyFrontTiles * use.armyFrontTiles)) ++survey.nearBanner;
            }
            // [attack.army] contact_limit_ticks: a fighter of an attack by hand, sent or not, that fights an enemy
            // between the front point and front_tiles behind the drop tile; of an army with the Call to Arms too.
            // Measured from the walk's tile (`walk`), so that an army by hand that waits for a tile in sight of an enemy
            // still counts its fighters at the front (equal to `drop` without drop_in_sight).
            if (survey.walk && steps != 0 && steps <= dropSteps + use.armyFrontTiles &&
                combatState(computer, *creature, use, false) == Combat::Hostile)
                ++survey.contact;
            // At the front: sent there a moment ago; nearer the target than the drop tile; or answering the call within
            // front_tiles behind it.
            if (byHand && !sent && state == Combat::Hostile && survey.walk && steps != 0 &&
                steps <= dropSteps + use.armyFrontTiles) {
                ++survey.front;
                continue;
            }
            if (sent || (!byHand && survey.walk && steps != 0 && (steps <= dropSteps ||
                (state == Combat::CallToArms && steps <= dropSteps + use.armyFrontTiles)))) {
                // Who was dropped, and who came to the call, takes part.
                if (join && (sent || state == Combat::CallToArms)) joinMember(*join, *creature);
                ++survey.front;
                continue;
            }
            if (state == Combat::Hostile) {
                ++survey.engaged;
                continue;
            }
            ++survey.ready;
            survey.sparring += state == Combat::Sparring;
            survey.training += room && room->playerId == tag && room->typeId == uint8_t(trainingRoomType);
            // The pick-up tests of every creature move, the anti-thrash rule apart: the army takes a fighter the hand
            // has just put to train.
            if (!survey.drop || computer.cplayer->hasThingInHand(int16_t(model::tag(*creature)))) continue;
            if (model::stateId(*creature) == model::stateDropped || creature->fun_48F350()) continue;
            if (model::stateKind(model::stateId(*creature)) == stateKindNeverMoved) continue;
            if (!creature->_belongsTo(int16_t(tag))) continue;
            ++survey.candidates;
            const int32_t threat = model::threatAtLevel(*model::definition(*creature), model::level(*creature));
            const uint32_t strength = threat > 0 ? uint32_t(threat) : 0;
            if (!survey.best || strength > strongest) {
                survey.best = creature;
                strongest = strength;
            }
            // The strongest candidates' values, the strongest first.
            const uint32_t value = standingValue(*creature);
            unsigned at = survey.strongestCount < ArmySurvey::strongestSlots ? survey.strongestCount++
                                                                             : ArmySurvey::strongestSlots;
            if (at == ArmySurvey::strongestSlots) {
                if (value <= survey.strongest[at - 1]) continue;
                at = ArmySurvey::strongestSlots - 1;
            }
            while (at > 0 && survey.strongest[at - 1] < value) {
                survey.strongest[at] = survey.strongest[at - 1];
                --at;
            }
            survey.strongest[at] = value;
        }
    }

    bool armyEnough(const MyComputerPlayer &computer, const aao::recon::Use &use, unsigned fighters) {
        return use.armyMinimumFighters ? fighters >= use.armyMinimumFighters
                                       : fighters > unsigned(computer.iAMinimumCreatures);
    }

    // The fighters of the survey the reserve leaves for the front.
    unsigned armyShare(const aao::recon::Use &use, const ArmySurvey &survey) {
        const unsigned all = survey.ready + survey.front;
        return all > use.armyReserveFighters ? all - use.armyReserveFighters : 0;
    }

    // Keeps when the fighter was sent: its own entry, else a free one, else the oldest.
    void rememberSent(ArmyOperation &army, uint16_t tag, uint32_t tick) {
        ArmyOperation::Sent *slot = nullptr;
        for (auto &sent : army.sent) {
            if (sent.tag == tag) {
                slot = &sent;
                break;
            }
            if (!slot || (slot->tag != 0 && (sent.tag == 0 || sent.tick < slot->tick))) slot = &sent;
        }
        slot->tag = tag;
        slot->tick = tick;
    }

    void armyReturns(MyComputerPlayer &computer, const aao::recon::Use &use, ArmyOperation &army, const char *why) {
        army.phase = ArmyPhase::Returning;
        army.phaseTick = computer.world->getGameTick();
        report(computer, use, "MILITARY_POLICY", "ARMY_RETURNS", false, 0,
            "policy=attack.army cause=%s target_x=%u target_y=%u deployed=%u reinforced=%u ticks=%u drop_x=%u drop_y=%u "
            "drop_steps=%u contact=%u", why, unsigned(army.targetX), unsigned(army.targetY), army.deployed,
            army.reinforced, unsigned(army.phaseTick - army.startTick), unsigned(army.dropX), unsigned(army.dropY),
            unsigned(army.dropSteps), unsigned(army.contact));
    }

    // [attack.army] contact_retry_ticks. Two corner points of the native attack front (2 tiles off the
    // Heart's centre in x and y, 004FE9C0, a random corner at each call) lie at most 8 tiles apart, so the drop tile of
    // one call can be up to that much nearer than the same drop measured from another corner: a drop tile is nearer the
    // front only by more than that (an approximation: walls between the corners would widen it).
    constexpr unsigned frontPointSpread = 8;

    // May the hand not start an attack from this drop tile: the last attack by hand against the same players found no
    // contact less than contact_retry_ticks ago, and the drop tile is that one or not nearer the front.
    bool handFutile(MyComputerPlayer &computer, const aao::recon::Use &use, const ArmySurvey &survey) {
        auto &front = use.memory->development(computer).handFront;
        if (!front.futile || !use.armyContactRetryTicks) return false;
        const uint32_t now = computer.world->getGameTick();
        if (now < front.tick || now - front.tick >= use.armyContactRetryTicks ||
            front.attacked != computer.playersAttackedFlags) {
            front.futile = false;
            return false;
        }
        if (survey.dropX == int(front.x) && survey.dropY == int(front.y)) return true;
        return survey.dropSteps + frontPointSpread >= front.steps;
    }

    // Diagnostics only: the attack front found no way to the attacked
    // keeper. The step, the walker and the point are those of the last call (FrontProbe); the walker's type, flags and
    // tile are read now, in the same tick. Once per reportInterval for each source and step (a new step is written at
    // once). `army`: the army step asked (armyAttack); else the open-route test of the attack planner (attackWayOpen).
    void frontMissing(MyComputerPlayer &computer, const aao::recon::Use &use, bool army) {
        using aao::recon::FrontStep;
        const auto &probe = aao::recon::lastFront();
        static const char *const steps[] = {"original", "no_attacked_player", "no_player", "no_heart", "no_walker",
            "no_walk", "no_call_route", "too_few_near", "found"};
        const unsigned step = unsigned(probe.step) < sizeof(steps) / sizeof(steps[0]) ? unsigned(probe.step) : 0;
        unsigned type = 0, flags = 0, walkerX = 0, walkerY = 0;
        if (probe.walker) {
            if (const CCreature *const walker = model::creature(probe.walker)) {
                type = walker->typeId;
                if (const dk2::MyCreatureDataObj *const definition = model::definition(*walker))
                    flags = model::definitionFlags(*definition);
                walkerX = uint32_t(model::position(*walker).x) >> 12;
                walkerY = uint32_t(model::position(*walker).y) >> 12;
            }
        }
        report(computer, use, "MILITARY_POLICY", "ARMY_WAITS", true, (army ? 0x100u : 0x200u) | step,
            "policy=attack.army cause=NO_FRONT source=%s front_step=%s attacked_player=%d players_tried=%u walker=%u "
            "walker_type=%u walker_flags=0x%02X walker_x=%u walker_y=%u target_x=%d target_y=%d attacked_flags=0x%X",
            // The attacked player's number is the bit (its list element is bit - 1).
            army ? "army" : "route", steps[step], probe.step == FrontStep::NotRun ? -1 : int(probe.bit),
            unsigned(probe.tried), unsigned(probe.walker), type, flags, walkerX, walkerY, int(probe.pointX),
            int(probe.pointY), unsigned(computer.playersAttackedFlags));
    }

    // [attack.army] drop_in_sight: an army has ground at the front, but no frontline tile on it from which a fighter
    // can engage an enemy. It is not dropped; the tile the Imps claim next towards the front is remembered for the
    // Imp relocation, which carries Imps there ([creatures.imp_relocation]); the native claim does the rest.
    constexpr uint32_t frontClaimTicks = 600; // a wish of the army older than this is no work for the relocation
    // The rule of both paths (cause NO_FRONTLINE); `quiet` while the army fights at a frontline and the Imps claim the
    // ground beyond it (no wait).
    void frontClaimWanted(MyComputerPlayer &computer, const aao::recon::Use &use, const ArmySurvey &survey, int targetX,
                          int targetY, bool quiet = false) {
        auto &claim = use.memory->development(computer).frontClaim;
        if (quiet && !survey.claim) return; // an earlier wish runs out by itself (frontClaimTicks)
        claim.wanted = survey.claim;
        claim.x = uint16_t(survey.claimX);
        claim.y = uint16_t(survey.claimY);
        claim.tick = computer.world->getGameTick();
        if (quiet) return;
        report(computer, use, "MILITARY_POLICY", "ARMY_WAITS", true, 0x400,
            "policy=attack.army cause=NO_FRONTLINE target_x=%d target_y=%d nearest_x=%d nearest_y=%d drop_steps=%u "
            "claim=%u claim_x=%d claim_y=%d sight_tiles=%d reach_steps=%d deploy_tiles=%u", targetX, targetY, survey.dropX,
            survey.dropY, survey.dropSteps, unsigned(survey.claim), survey.claimX, survey.claimY, creatureSightTiles,
            frontlineReach, armyDeployCount);
    }

    // The attack front for the army. The native front 004FE9C0 (its point, callToArmsPos);
    // when it found no walk for its walker (the reconstruction's probe: the point is known), with drop_in_sight its point
    // all the same: a frontline does not need a complete walk to the enemy Heart (`fallback`; the army then goes by hand,
    // the native function casting nothing without its front).
    bool armyFront(MyComputerPlayer &computer, const aao::recon::Use &use, bool army, int &x, int &y, bool &fallback) {
        fallback = false;
        if (aao::recon::findAttackFront(computer, use)) {
            x = computer.callToArmsPos.x >> 12;
            y = computer.callToArmsPos.y >> 12;
            return true;
        }
        frontMissing(computer, use, army); // diagnostics only
        const auto &probe = aao::recon::lastFront();
        if (!use.armyDropInSight || probe.step != aao::recon::FrontStep::NoWalk) return false;
        x = probe.pointX;
        y = probe.pointY;
        fallback = true;
        return true;
    }

    dk2::Vec3i tilePoint(int x, int y); // below

    // The army removes its own Call to Arms (a move forward, a retreat, an end without contact or frontline): action
    // 0x3F as the native removal 004FEFC0 sends it, without the attack pause (the keeper's defence keeps its call). The
    // removal is confirmed: until the banner is gone it is asked again,
    // every armyRetryTicks, for callToArmsConfirmTicks at most.
    void sendArmyCallRemoval(MyComputerPlayer &computer, uint16_t tag) {
        dk2::GameAction action{};
        action.data1 = tag;
        action.data2 = 0;
        action.data3 = 0;
        action.actionKind = callToArmsRemovalAction;
        action.playerTagId = computer.cplayer->f0_tagId;
        computer.world->callActionHandler(&action);
    }
    void removeArmyCall(MyComputerPlayer &computer, ArmyOperation &army) {
        if (!(computer.flags & attackCallToArmsInUse)) return;
        computer.flags &= ~attackCallToArmsInUse;
        army.callTag = computer.cplayer->callToArmsTag;
        army.callRemovalTick = computer.world->getGameTick();
        if (callStands(computer)) sendArmyCallRemoval(computer, army.callTag);
    }
    void confirmArmyCallRemoval(MyComputerPlayer &computer, const aao::recon::Use &use, ArmyOperation &army) {
        const uint32_t now = computer.world->getGameTick();
        const unsigned window = use.callToArmsConfirmTicks ? use.callToArmsConfirmTicks : armyCallGonePatience;
        if (callRemoved(computer, army.callTag) || (computer.flags & attackCallToArmsInUse) || now < army.callRemovalTick ||
            now - army.callRemovalTick >= window) {
            army.callTag = 0;
            return;
        }
        if ((now - army.callRemovalTick) % armyRetryTicks == 0) sendArmyCallRemoval(computer, army.callTag);
    }

    // The strength of the creatures of the players with the tags
    // (conscious and free; standingValue), and the strength of the keeper's fit army (armyFit, no expel pending).
    uint32_t enemyStrength(MyComputerPlayer &computer, const uint16_t *tags, unsigned count) {
        uint64_t sum = 0;
        for (unsigned i = 0; i < count; ++i) {
            CPlayer *const player = playerOfTag(computer, tags[i]);
            if (!player) continue;
            unsigned walked = 0;
            for (CCreature *creature = model::firstCreature(*player); creature && walked < armyCreatureWalk;
                 creature = model::nextOwned(*creature), ++walked) {
                if ((model::stateFlags(*creature) & model::flagNeverPicked) || creature->prisonOwner != 0) continue;
                sum += standingValue(*creature);
            }
        }
        return uint32_t(sum > 0xFFFFFFFFu ? 0xFFFFFFFFu : sum);
    }
    uint32_t armyStrength(MyComputerPlayer &computer, const aao::recon::Use &use) {
        const uint32_t owned = ownRoomTypes(computer);
        uint64_t sum = 0;
        unsigned walked = 0;
        for (CCreature *creature = model::firstCreature(*computer.cplayer); creature && walked < armyCreatureWalk;
             creature = model::nextOwned(*creature), ++walked) {
            if (!armyFit(computer, use, *creature)) continue;
            uint32_t rooms = 0;
            if (expulsionPending(computer, *creature, use, owned, rooms)) continue;
            sum += standingValue(*creature);
        }
        return uint32_t(sum > 0xFFFFFFFFu ? 0xFFFFFFFFu : sum);
    }

    bool attackHeld(MyComputerPlayer &computer, const aao::recon::Use &use) {
        if (!use.armyRetreat || !use.memory) return false;
        auto &recovery = use.memory->development(computer).recovery;
        if (!recovery.active) return false;
        const uint32_t now = computer.world->getGameTick();
        if (now < recovery.tick) { // another match's
            recovery = {};
            return false;
        }
        return now < recovery.holdUntil;
    }

    // After the hold, against a player the army retreated from, the fit army's
    // strength must reach the defence that defeated it, scaled by that player's whole strength now against then (the
    // creatures the native planner's strength test 004FAC40 reads as well). Against another player the usual readiness
    // decides alone.
    bool armyRecovered(MyComputerPlayer &computer, const aao::recon::Use &use) {
        if (!use.armyRetreat) return true;
        auto &recovery = use.memory->development(computer).recovery;
        if (!recovery.active) return true;
        const uint16_t same = uint16_t(computer.playersAttackedFlags & recovery.attacked);
        if (!same) return true;
        uint16_t tags[attackedPlayerBits];
        const unsigned count = attackedTags(computer, same, tags, attackedPlayerBits);
        const uint32_t enemyNow = enemyStrength(computer, tags, count);
        const uint64_t scaled = recovery.enemyThen ? uint64_t(recovery.defence) * enemyNow / recovery.enemyThen
                                                   : uint64_t(recovery.defence);
        const uint32_t needed = uint32_t(scaled > 0xFFFFFFFFu ? 0xFFFFFFFFu : scaled);
        const uint32_t own = armyStrength(computer, use);
        const uint32_t now = computer.world->getGameTick();
        if (own >= needed) {
            report(computer, use, "MILITARY_POLICY", "ARMY_RECOVERED", false, 0,
                "policy=operations.retreat army=%u needed=%u defence=%u enemy_now=%u enemy_then=%u ticks_since_retreat=%u",
                own, needed, recovery.defence, enemyNow, recovery.enemyThen, unsigned(now - recovery.tick));
            recovery = {};
            return true;
        }
        report(computer, use, "MILITARY_POLICY", "ARMY_WAITS", true, 0x500,
            "policy=operations.retreat cause=NOT_RECOVERED army=%u needed=%u defence=%u enemy_now=%u enemy_then=%u "
            "attacked_flags=0x%X", own, needed, recovery.defence, enemyNow, recovery.enemyThen,
            unsigned(computer.playersAttackedFlags));
        return false;
    }

    // The attack management under the army policy. Without a use of the Call to Arms in the profile (+0x4B6 bits 26 and
    // 27) there is no call to gather for, and while a call stands the native function tests its removal: both run the
    // function as it is.
    // With drop_in_sight the army starts only at a frontline, on both paths; its own call is cast after the muster at
    // the engagement point, and cast again further forward (the army goes by hand while the call is away, `moving`). No
    // offensive starts during a retreat's hold, nor, against the player it retreated from, before the army has
    // recovered.
    // May the army cast its own Call to Arms now. The spell must be
    // ready; with [attack.army] without_call_to_arms (the attack then goes by hand, and the call joins it later) the
    // keeper must also keep the spell's cost again after the cast (armyCallManaFactor), for the Heal and the lightning of
    // the battle that follows: cast at the first tick the mana reaches its cost (10,000), the call would leave almost no
    // mana. The defence's Call to Arms (the battle step) is not held.
    constexpr unsigned armyCallManaFactor = 2;
    bool armyCallAffordable(MyComputerPlayer &computer, const aao::recon::Use &use) {
        if (!use.armyWithoutCall) return true;
        const auto *const data = reinterpret_cast<const dk2::MyKeeperSpellDataObj *>(
            computer.world->v_fun_50DD60(attackCallToArmsSpell));
        if (!data) return true;
        const int64_t cost = int64_t(data->f58), mana = int64_t(computer.cplayer->mana);
        if (mana >= cost * int64_t(armyCallManaFactor)) return true;
        report(computer, use, "MILITARY_POLICY", "ARMY_CALL_HELD_FOR_MANA", true, 0xA00,
            "policy=without_call_to_arms mana=%d cost=%d needed=%d", int(mana), int(cost),
            int(cost * int64_t(armyCallManaFactor)));
        return false;
    }

    char armyAttack(MyComputerPlayer &computer, char actionsLeft, const aao::recon::Use &use) {
        const auto native = [&]() -> char {
            return attackManagementOnce(computer, actionsLeft, use);
        };
        if (!(computer.flags2 & callToArmsUseMask) || (computer.flags & attackCallToArmsInUse)) return native();
        if (computer.cannotAttackCounter != 0) return actionsLeft;
        ArmyOperation &army = use.memory->armyOperation(computer);
        const uint32_t now = computer.world->getGameTick();
        // Under the frontline rule the army casts its own call only where it chooses the point (armyCastAtFront).
        const bool mayCast = !use.armyDropInSight || use.armyCastAtFront;
        const auto cast = [&]() -> char {
            if (!use.armyCastAtFront || !army.frontline) return native();
            const dk2::Vec3i point = army.castAtDrop && (army.dropX || army.dropY) ? tilePoint(army.dropX, army.dropY)
                                                                                  : tilePoint(army.engageX, army.engageY);
            castPointOverride = &point;
            const char unspent = native();
            castPointOverride = nullptr;
            // The engine refused the spell at the point: the next try casts on the drop tile (and back).
            if (!(computer.flags & attackCallToArmsInUse) && unspent != actionsLeft) army.castAtDrop = !army.castAtDrop;
            return unspent;
        };
        if (army.phase == ArmyPhase::Fighting && army.byHand) {
            // without_call_to_arms: the call joins the running attack as soon as it can be cast. A moved call is cast
            // again the same way; under the frontline rule only at a frontline.
            if (!mayCast || now - army.castTryTick < armyRetryTicks ||
                computer.cplayer->fun_4BAFA0(attackCallToArmsSpell) != callToArmsReady ||
                !armyCallAffordable(computer, use) ||
                (use.armyDropInSight && !army.frontline))
                return actionsLeft;
            army.castTryTick = now;
            const char unspent = cast();
            if (computer.flags & attackCallToArmsInUse) {
                const bool moved = army.moving;
                army.byHand = false;
                army.moving = false;
                army.castAtDrop = false;
                army.castTick = now;
                report(computer, use, "MILITARY_POLICY", moved ? "ARMY_CALL_MOVED" : "ARMY_CALL_JOINS", false, 0,
                    "policy=%s x=%d y=%d engage=%s ticks=%u reinforced=%u moves=%u",
                    moved ? "attack.army" : "without_call_to_arms", computer.callToArmsPos.x >> 12,
                    computer.callToArmsPos.y >> 12, engageName(army.engageKind), unsigned(now - army.startTick),
                    army.reinforced, army.moves);
            }
            return unspent;
        }
        if (army.phase == ArmyPhase::Fighting) return actionsLeft; // the army step sees the call's end first
        if (army.phase != ArmyPhase::Mustering) {
            if (army.nextTryTick > now && army.nextTryTick - now <= armyRetryTicks) return actionsLeft;
            army.nextTryTick = now + armyRetryTicks;
            // No new offensive while a retreat's hold lasts; the defence is not held.
            if (attackHeld(computer, use)) {
                const auto &recovery = use.memory->development(computer).recovery;
                report(computer, use, "MILITARY_POLICY", "ARMY_WAITS", true, 0x600,
                    "policy=operations.retreat cause=RECOVERING hold_ticks_left=%u attacked_flags=0x%X",
                    unsigned(recovery.holdUntil - now), unsigned(computer.playersAttackedFlags));
                return actionsLeft;
            }
            int x = 0, y = 0;
            bool fallback = false;
            if (!armyFront(computer, use, true, x, y, fallback)) return actionsLeft;
            const bool ready = mayCast && !fallback &&
                computer.cplayer->fun_4BAFA0(attackCallToArmsSpell) == callToArmsReady && armyCallAffordable(computer, use);
            ArmySurvey survey;
            armySurvey(computer, use, x, y, survey);
            if (use.attackOpenRoute) { // with drop_in_sight only at a frontline
                auto &state = use.memory->development(computer);
                state.frontKnown = !use.armyDropInSight || survey.drop;
                if (state.frontKnown) state.frontTick = now;
            }
            const unsigned share = armyShare(use, survey);
            // without_call_to_arms: the hand gathers the army all the same; it needs ground to drop it on.
            const bool byHand = !ready && use.armyWithoutCall && survey.drop;
            // Without a frontline nobody is mustered and nothing is cast, with
            // the Call to Arms too; the Imps claim towards the front meanwhile (frontClaimWanted).
            if (survey.sightWanted && !survey.drop) {
                frontClaimWanted(computer, use, survey, x, y);
                return actionsLeft;
            }
            // recovery: against the player it retreated from, not before the army has recovered.
            if (!armyRecovered(computer, use)) return actionsLeft;
            // [attack.army] contact_retry_ticks: not from a drop tile where the last attack by hand found
            // nobody to fight, until it is nearer the front or the time has passed (the Call to Arms is not held back).
            if (byHand && handFutile(computer, use, survey)) {
                const auto &front = use.memory->development(computer).handFront;
                report(computer, use, "MILITARY_POLICY", "ARMY_WAITS", true, 0x300,
                    "policy=attack.army cause=DROP_WITHOUT_CONTACT target_x=%d target_y=%d drop_x=%d drop_y=%d "
                    "drop_steps=%u futile_x=%u futile_y=%u futile_steps=%u retry_ticks_left=%u", x, y, survey.dropX,
                    survey.dropY, survey.dropSteps, unsigned(front.x), unsigned(front.y), unsigned(front.steps),
                    unsigned(use.armyContactRetryTicks - (now - front.tick)));
                return actionsLeft;
            }
            if ((!ready && !byHand) || !armyEnough(computer, use, share)) {
                const char *const cause = ready || byHand ? "TOO_FEW_FIGHTERS"
                    : use.armyWithoutCall                 ? "NO_GROUND_AT_THE_FRONT"
                                                          : "CALL_TO_ARMS_NOT_READY";
                report(computer, use, "MILITARY_POLICY", "ARMY_WAITS", true, ready,
                    "policy=attack.army cause=%s ready=%u front=%u engaged=%u reserve=%u minimum=%u minimum_creatures=%u",
                    cause, survey.ready, survey.front, survey.engaged,
                    use.armyReserveFighters, use.armyMinimumFighters, unsigned(computer.iAMinimumCreatures));
                return actionsLeft;
            }
            army = {};
            army.phase = ArmyPhase::Mustering;
            army.handMuster = byHand;
            army.startTick = army.phaseTick = now;
            army.targetX = uint16_t(x);
            army.targetY = uint16_t(y);
            army.ready = share;
            army.dropSteps = uint16_t(survey.dropSteps);
            army.frontline = survey.drop;
            army.engageKind = survey.engage;
            army.engageX = uint16_t(survey.engageX);
            army.engageY = uint16_t(survey.engageY);
            army.frontSteps = army.bestFrontSteps = army.judgedSteps = uint16_t(survey.dropSteps);
            report(computer, use, "MILITARY_POLICY", "ARMY_MUSTERS", false, 0,
                "policy=attack.army target_x=%d target_y=%d drop_x=%d drop_y=%d drop_steps=%u ready=%u front=%u engaged=%u "
                "sparring=%u training=%u share=%u frontline=%u engage=%s engage_x=%d engage_y=%d front_fallback=%u "
                "attacked_flags=0x%X", x, y, survey.dropX, survey.dropY, survey.dropSteps, survey.ready, survey.front,
                survey.engaged, survey.sparring, survey.training, share, unsigned(survey.sightWanted),
                engageName(survey.engage), survey.engageX, survey.engageY, unsigned(fallback),
                unsigned(computer.playersAttackedFlags));
        }
        if (!army.mustered && now - army.startTick < use.armyMusterLimitTicks) return actionsLeft;
        // The call is cast, and the attack by hand begins, only at a frontline.
        if (use.armyDropInSight && !army.frontline) return actionsLeft;
        // Without a call the hand can cast the army fights by itself (commandArmy).
        const bool noCall = !mayCast ||
            (use.armyWithoutCall && (computer.cplayer->fun_4BAFA0(attackCallToArmsSpell) != callToArmsReady ||
                                     !armyCallAffordable(computer, use)));
        const char unspent = noCall ? actionsLeft : cast();
        if (!(computer.flags & attackCallToArmsInUse) && use.armyWithoutCall &&
            (noCall || now - army.startTick >= use.armyMusterLimitTicks + armyRetryTicks)) {
            army.phase = ArmyPhase::Fighting;
            army.byHand = true;
            army.castTick = army.phaseTick = army.castTryTick = now;
            report(computer, use, "MILITARY_POLICY", "ARMY_ATTACKS_BY_HAND", false, 0,
                "policy=without_call_to_arms cause=%s target_x=%u target_y=%u deployed=%u share=%u muster_ticks=%u "
                "engage=%s engage_x=%u engage_y=%u",
                noCall ? "CALL_TO_ARMS_NOT_READY" : "CALL_TO_ARMS_NOT_CAST", unsigned(army.targetX), unsigned(army.targetY),
                army.deployed, army.ready, unsigned(now - army.startTick), engageName(army.engageKind),
                unsigned(army.engageX), unsigned(army.engageY));
            return unspent;
        }
        if (computer.flags & attackCallToArmsInUse) {
            army.phase = ArmyPhase::Fighting;
            army.castTick = army.phaseTick = now;
            report(computer, use, "MILITARY_POLICY", "ARMY_ATTACKS", false, 0,
                "policy=attack.army target_x=%u target_y=%u deployed=%u share=%u muster_ticks=%u engage=%s",
                unsigned(computer.callToArmsPos.x >> 12), unsigned(computer.callToArmsPos.y >> 12), army.deployed,
                army.ready, unsigned(now - army.startTick), engageName(army.engageKind));
        }
        return unspent;
    }

    // The native removal timer +0x4EF counts down to the removal whatever the army does. While the army is engaged, for
    // at most armyCallHoldTicks after the cast, the counter is kept above the 0 the removal test asks for. The other two
    // conditions of 004FEFC0 (no enemy near the call, too few own creatures) remove the call as natively.
    void armyHoldsCall(MyComputerPlayer &computer, const aao::recon::Use &use) {
        ArmyOperation &army = use.memory->armyOperation(computer);
        if (army.phase != ArmyPhase::Fighting || !(computer.flags & attackCallToArmsInUse)) return;
        if (computer.callToArmsCounter >= 2) return;
        const uint32_t now = computer.world->getGameTick();
        if (now < army.castTick || now - army.castTick >= use.armyCallHoldTicks) return;
        unsigned engaged = 0, walked = 0;
        for (const CCreature *creature = model::firstCreature(*computer.cplayer); creature && walked < armyCreatureWalk;
             creature = model::nextOwned(*creature), ++walked)
            if (!model::isWorker(*model::definition(*creature)) && combatEngaged(combatState(computer, *creature, use)))
                ++engaged;
        if (!engaged) return;
        computer.callToArmsCounter = 2;
        if (army.holdReported) return;
        army.holdReported = true;
        report(computer, use, "MILITARY_POLICY", "ARMY_HOLDS_CALL", false, 0,
            "policy=attack.army native_function=004FEFC0 engaged=%u ticks_since_cast=%u hold_ticks=%u", engaged,
            unsigned(now - army.castTick), use.armyCallHoldTicks);
    }

    // Where the native rescue of the wounded drops (004FF4F9): a Lair, else the Heart.
    dk2::Vec3i homePoint(MyComputerPlayer &computer) {
        dk2::CRoom *lair = nullptr;
        if (computer.cplayer->findRoomOfType(lairType, &lair)) return dropPointAt(*lair);
        dk2::Vec3i point{0, 0, 0};
        const dk2::Pos2us *const heart = computer.cplayer->getDungeonHeartPosition();
        model::tileCentre(point, heart->x, heart->y);
        point.x = int32_t(uint32_t(point.x) + dropOffset);
        point.y = int32_t(uint32_t(point.y) + dropOffset);
        return point;
    }

    dk2::Vec3i tilePoint(int x, int y) {
        dk2::Vec3i point{0, 0, 0};
        model::tileCentre(point, uint32_t(x), uint32_t(y));
        point.x = int32_t(uint32_t(point.x) + dropOffset);
        point.y = int32_t(uint32_t(point.y) + dropOffset);
        return point;
    }

    // The keeper's hand takes the creature and drops it on the point. False when the hand did not take it.
    bool carry(MyComputerPlayer &computer, CCreature &creature, dk2::Vec3i point) {
        computer.cplayer->fun_4BFBD0(&creature);
        computer.cplayer->takeThingInHand(model::tag(creature));
        if (!computer.cplayer->hasThingInHand(int16_t(model::tag(creature)))) return false;
        uint16_t angle = 0;
        computer.cplayer->dropThingFromHand(&point, &angle);
        return true;
    }

    // The survivors: a fighter outside the keeper's land is carried home, one per call. One in a fight with an enemy is
    // waited for; a fighter of a door breach or a device removal is that operation's.
    // In a retreat every conscious fighter still out there is lifted, one in a fight too, for retreat_limit_ticks
    // (unconscious ones are left to the Imps, as in the retreat of an operation).
    char armyGoesHome(MyComputerPlayer &computer, char actionsLeft, const aao::recon::Use &use, ArmyOperation &army) {
        const uint32_t now = computer.world->getGameTick();
        bool waits = false;
        const unsigned limit = army.retreating ? use.retreatLimitTicks : use.armyReturnLimitTicks;
        if ((use.armyReturn || army.retreating) && now - army.phaseTick < limit) {
            unsigned walked = 0;
            for (CCreature *creature = model::firstCreature(*computer.cplayer); creature && walked < armyCreatureWalk;
                 creature = model::nextOwned(*creature), ++walked) {
                if (model::isWorker(*model::definition(*creature))) continue;
                if ((model::stateFlags(*creature) & model::flagNeverPicked) || creature->prisonOwner != 0) continue;
                const dk2::Vec3i &position = model::position(*creature);
                const int x = position.x >> 12, y = position.y >> 12;
                if (!inMap(computer, x, y)) continue;
                if (ownerAt(computer.world, uint32_t(x), uint32_t(y)) == computer.cplayer->f0_tagId) continue;
                const Combat state = combatState(computer, *creature, use);
                if (state == Combat::Operation) continue;
                waits = true;
                if ((state == Combat::Hostile && !army.retreating) || actionsLeft == 0) continue;
                if (computer.cplayer->hasThingInHand(int16_t(model::tag(*creature)))) continue;
                if (model::stateId(*creature) == model::stateDropped || creature->fun_48F350()) continue;
                if (!creature->_belongsTo(int16_t(computer.cplayer->f0_tagId))) continue;
                if (carry(computer, *creature, homePoint(computer))) ++army.returned;
                return char(actionsLeft - 1);
            }
        }
        if (waits) return actionsLeft;
        report(computer, use, "MILITARY_POLICY", "ARMY_DISBANDED", false, 0,
            "policy=attack.army returned=%u ticks=%u retreat=%u", army.returned, unsigned(now - army.phaseTick),
            unsigned(army.retreating));
        const uint16_t callTag = army.callTag; // a removal still to be confirmed outlives the army
        const uint32_t callRemovalTick = army.callRemovalTick;
        army = {};
        army.callTag = callTag;
        army.callRemovalTick = callRemovalTick;
        return actionsLeft;
    }
}

// [attack] use_open_route. A way to the enemy is open while the army is gathered or fights, or while the
// native attack front 004FE9C0 found one a moment ago; else the front is asked again, at most every armyRetryTicks. It is the
// question the attack management asks at the same interval itself, with the same draws from the world's random sequence.
namespace {
    // The work of an arrived attack route (follows [attack] resume_first_tunnel with [attack.army] drop_in_sight). An
    // attack route whose cursor arrived is not done while the keeper has no frontline: otherwise the planner would start
    // the next route at once, from another room, and leave each tunnel unfinished. The work of the arrived route is
    // finished first: no other route is planned until the keeper has a frontline, or until the walk from its ground to
    // the front has not become shorter for [expansion] stall_ticks (the route is then given up, and the planner may dig
    // elsewhere). The Imps are carried to the claim meanwhile (frontClaimWanted).
    void attackWorkDone(MyComputerPlayer &computer, const aao::recon::Use &use, const char *how) {
        auto &work = use.memory->development(computer).attackWork;
        if (!work.active) return;
        const uint32_t now = computer.world->getGameTick();
        report(computer, use, "MILITARY_POLICY", "ATTACK_ROUTE_WORK_DONE", false, 0,
            "policy=resume_first_tunnel attacked_player=%u by=%s ticks=%u best_steps=%u", unsigned(work.number), how,
            now >= work.tick ? unsigned(now - work.tick) : 0u, unsigned(work.bestSteps));
        work = {};
    }

    bool attackWorkPending(MyComputerPlayer &computer, const aao::recon::Use &use) {
        if (!use.memory || !use.attackResumeFirst || !use.armyDropInSight) return false;
        auto &work = use.memory->development(computer).attackWork;
        if (!work.active) return false;
        const uint32_t now = computer.world->getGameTick();
        if (now < work.tick || !computer.playersAttackedFlags) { // another match's, or nobody is attacked any more
            work = {};
            return false;
        }
        const unsigned limit = use.expansionStallTicks ? use.expansionStallTicks : 1200;
        if (now - work.progressTick >= limit) {
            report(computer, use, "MILITARY_POLICY", "ATTACK_ROUTE_WORK_STALLED", false, 0,
                "policy=resume_first_tunnel attacked_player=%u ticks=%u best_steps=%u stall_ticks=%u",
                unsigned(work.number), unsigned(now - work.tick), unsigned(work.bestSteps), limit);
            work = {};
            return false;
        }
        report(computer, use, "MILITARY_POLICY", "ATTACK_ROUTE_WORK_WAITS", true, 0x900,
            "policy=resume_first_tunnel attacked_player=%u ticks=%u best_steps=%u ticks_without_progress=%u stall_ticks=%u",
            unsigned(work.number), unsigned(now - work.tick), unsigned(work.bestSteps),
            unsigned(now - work.progressTick), limit);
        return true;
    }

    bool attackWayOpen(MyComputerPlayer &computer, const aao::recon::Use &use) {
        if (!use.army || !use.memory || !computer.playersAttackedFlags) return false;
        if (armyActive(use.memory->armyOperation(computer))) {
            attackWorkDone(computer, use, "army");
            return true;
        }
        auto &state = use.memory->development(computer);
        const uint32_t now = computer.world->getGameTick();
        if (state.frontKnown && now >= state.frontTick && now - state.frontTick <= 2 * armyRetryTicks) return true;
        if (computer.cannotAttackCounter != 0 || (computer.flags & attackCallToArmsInUse)) return false; // none is launched
        if (state.frontTryTick != 0 && now >= state.frontTryTick && now - state.frontTryTick < armyRetryTicks) return false;
        state.frontTryTick = now;
        // With drop_in_sight a way is open only with a frontline tile; any
        // walk is not enough, and without one the planner plans the route (bridges included) that gives it.
        int x = 0, y = 0;
        bool fallback = false;
        state.frontKnown = armyFront(computer, use, false, x, y, fallback);
        if (!state.frontKnown) return false;
        ArmySurvey survey;
        if (use.armyDropInSight) {
            armySurvey(computer, use, x, y, survey);
            if (!survey.drop) {
                state.frontKnown = false;
                if (state.attackWork.active && survey.dropSteps < state.attackWork.bestSteps) { // progress
                    state.attackWork.bestSteps = uint16_t(survey.dropSteps);
                    state.attackWork.progressTick = now;
                }
                report(computer, use, "MILITARY_POLICY", "ATTACK_WAY_CLOSED", true, 17,
                    "policy=use_open_route cause=NO_FRONTLINE x=%d y=%d walk=%u nearest_x=%d nearest_y=%d drop_steps=%u",
                    x, y, unsigned(survey.walk), survey.dropX, survey.dropY, survey.dropSteps);
                return false;
            }
        }
        state.frontTick = now;
        attackWorkDone(computer, use, "frontline");
        report(computer, use, "MILITARY_POLICY", "ATTACK_WAY_OPEN", true, 16,
            "policy=use_open_route source=front x=%d y=%d frontline=%u drop_x=%d drop_y=%d engage=%s",
            x, y, unsigned(use.armyDropInSight), survey.dropX, survey.dropY, engageName(survey.engage));
        return true;
    }
}

// Could the attack planner 004FAEF0 hand over a new attack route
// now, as far as can be told without running it: its three gates (attack_never, the attack pause, the keeper's Call
// to Arms), its readiness by the count of combat-ready creatures (attackPlanning), the waits for every room and for
// research, the attacker mode without an attacker, and, with use_open_route, a way known to be open (attackWayOpen
// without its own look at the front, which draws from the world's random sequence). The target search (the threat
// superiority) is not asked: a "yes" may still give no route. Reads the game state only: no draw, no level grant, no
// record. Without the counted readiness ([attack] readiness = "native") the answer is no: the original readiness
// test 004FAB10 grants levels and cannot be asked twice.
bool aao::recon::attackMayLaunch(MyComputerPlayer &computer, const Use &use) {
    if (!use.attackReadinessCount || !use.memory) return false;
    if ((computer.flags2 & attackNever) || computer.cannotAttackCounter != 0 ||
        (computer.flags & attackCallToArmsInUse))
        return false;
    if (attackHeld(computer, use)) return false; // no new attack during the hold
    if (use.attackOpenRoute && use.army && computer.playersAttackedFlags) {
        if (armyActive(use.memory->armyOperation(computer))) return false;
        const auto &state = use.memory->development(computer);
        const uint32_t now = computer.world->getGameTick();
        if (state.frontKnown && now >= state.frontTick && now - state.frontTick <= 2 * armyRetryTicks) return false;
    }
    ArmyCount army;
    countArmy(computer, use, model::skillLevel(computer), army);
    if (int(army.creatures) <= int(computer.iAMinimumCreatures)) return false;
    const uint32_t build = computer.buildFlags;
    if ((build & attackAfterAllRooms) && !(uint8_t(computer.flags) & allRoomsBuilt)) return false;
    if (build & attackAfterResearch) {
        const int spells = computer.world->v_getAvailableSpellCount();
        for (int spell = 1; spell <= spells; ++spell)
            if (computer.cplayer->fun_4BAFA0(uint8_t(spell)) == spellAwaitingResearch) return false;
    }
    return !(build & attackOnlyAttackers) || (computer.flags & attackedByPlayer) != 0;
}

namespace {

    // Diagnostics only. No objective is judged while an attack route
    // holds the task slot; this sample shows when the keeper became ready for the guarded objectives ranked before the
    // attack: every guardedSampleTicks of the route, one GUARDED_READINESS_SAMPLE for each listed kind, its test as
    // guardedArmyTest makes it. Reads the game state only; nothing reads the sample.
    constexpr unsigned guardedSampleTicks = 600;
    void guardedSample(MyComputerPlayer &computer, const aao::recon::Use &use) {
        if (!use.memory || !use.expansion || !use.guardedObjectives || !use.attackRank) return;
        auto &route = use.memory->attackRoute(computer);
        const uint32_t now = computer.world->getGameTick();
        const uint32_t last = route.sampleTick ? route.sampleTick : route.startTick;
        if (now < last || now - last < guardedSampleTicks) return;
        route.sampleTick = now;
        static const char *const failures[] = {"none", "rooms", "creatures", "levels"};
        constexpr unsigned kinds = aao::recon::Memory::objectiveKinds;
        const unsigned count = use.objectiveCount < kinds ? use.objectiveCount : kinds;
        for (unsigned i = 0; i < count; ++i) {
            const unsigned kind = use.objectives[i];
            const unsigned rank = kind <= kinds && use.objectiveRank[kind] ? use.objectiveRank[kind] : i + 1;
            if (rank >= use.attackRank || kind == unsigned(Objective::FiniteGold) || kind > kinds) continue;
            aao::recon::Memory::GuardedArmy army;
            const bool ready = guardedArmyTest(computer, use, kind, army);
            static const char *const names[] = {"gold_route", "portal", "infinite_gold", "finite_gold", "mana_vault",
                "neutral_creature", "magic_item"};
            report(computer, use, "MILITARY_POLICY", "GUARDED_READINESS_SAMPLE", false, 0,
                "policy=guarded_objectives source=attack_route objective=%s ready=%u failed=%s creatures=%u level_sum=%u "
                "minimum_creatures=%u minimum_average_level=%u strongest_level_sum=%u needed_level_sum=%u "
                "missing_room_type=%u attacked_player=%u ticks_on_route=%u", names[kind], unsigned(ready),
                failures[unsigned(army.failed)], army.creatures, army.levelSum, army.minimumCreatures,
                army.minimumAverageLevel, army.strongestLevelSum, army.neededLevelSum, army.missingRoom,
                unsigned(route.number), unsigned(now - route.startTick));
        }
    }
}

// The battle of the army's offensive, its reassessment, its organised
// retreat and the move of its banner.
namespace {
    // The radius of the battle the offensive is judged in, in tiles: the native battle radius of the keeper's fight
    // step (00503060).
    constexpr int battleTiles = 12;

    // The point of the battle: the army's engagement point, else its drop tile, else its front point.
    void battlePoint(const ArmyOperation &army, int &x, int &y) {
        if (army.engageKind) {
            x = army.engageX;
            y = army.engageY;
        } else if (army.dropX || army.dropY) {
            x = army.dropX;
            y = army.dropY;
        } else {
            x = army.targetX;
            y = army.targetY;
        }
    }

    // An enemy creature is lost to its keeper: gone, the keeper's own now (converted), unconscious or captive.
    bool foeLost(const MyComputerPlayer &computer, uint16_t tag) {
        const CCreature *const creature = model::creature(tag);
        if (!creature || model::thingType(*creature) != model::thingIsCreature) return true;
        if (model::owner(*creature) == computer.cplayer->f0_tagId) return true;
        if (model::stateFlags(*creature) & model::flagNeverPicked) return true;
        return creature->prisonOwner != 0;
    }

    // A door or trap still stands under its tag.
    bool postStands(uint16_t tag) {
        if (!tag) return false;
        const dk2::CThing *const thing = model::thing(tag);
        if (!thing) return false;
        const uint32_t type = model::thingType(*thing);
        if (type == model::thingIsTrap) return model::trapStands(*static_cast<const dk2::CTrap *>(thing));
        if (type == model::thingIsDoor) return model::doorHealth(*static_cast<const dk2::CPhysicalThing *>(thing)) > 0;
        return false;
    }

    void listOnce(ArmyOperation::Member *list, unsigned &count, unsigned capacity, uint16_t tag, uint32_t value) {
        for (unsigned i = 0; i < count; ++i)
            if (list[i].tag == tag) return;
        if (count < capacity) list[count++] = {tag, false, value};
    }

    // The losses of both sides since the last call, each counted once; every armyRetryTicks the attacked keepers'
    // creatures, doors and traps within battleTiles of the battle are listed (their doors and traps are the defensive
    // structures whose destruction is progress). A destroyed one starts the army's contact clock again.
    void armyBattle(MyComputerPlayer &computer, const aao::recon::Use &use, ArmyOperation &army) {
        const uint32_t now = computer.world->getGameTick();
        for (unsigned i = 0; i < army.memberCount; ++i) {
            auto &member = army.members[i];
            if (member.lost || !fighterLost(computer, member.tag)) continue;
            member.lost = true;
            ++army.losses;
            army.lostValue += member.value;
            report(computer, use, "MILITARY_POLICY", "ARMY_FIGHTER_LOST", false, 0,
                "policy=operations.retreat creature=%u value=%u losses=%u lost_value=%u foe_losses=%u foe_lost_value=%u",
                unsigned(member.tag), member.value, army.losses, army.lostValue, army.foeLosses, army.foeLostValue);
        }
        for (unsigned i = 0; i < army.foeCount; ++i) {
            auto &foe = army.foes[i];
            if (foe.lost || !foeLost(computer, foe.tag)) continue;
            foe.lost = true;
            ++army.foeLosses;
            army.foeLostValue += foe.value;
        }
        for (unsigned i = 0; i < army.postCount; ++i) {
            auto &post = army.posts[i];
            if (post.lost || postStands(post.tag)) continue;
            post.lost = true;
            ++army.postsDestroyed;
            army.contactTick = now;
            report(computer, use, "MILITARY_POLICY", "ARMY_POST_DESTROYED", false, 0,
                "policy=attack.army post=%u destroyed=%u", unsigned(post.tag), army.postsDestroyed);
        }
        if (now >= army.battleTick && now - army.battleTick < armyRetryTicks) return;
        army.battleTick = now;
        uint16_t tags[attackedPlayerBits];
        const unsigned count = attackedTags(computer, computer.playersAttackedFlags, tags, attackedPlayerBits);
        if (!count) return;
        int bx = 0, by = 0;
        battlePoint(army, bx, by);
        for (int dy = -battleTiles; dy <= battleTiles; ++dy)
            for (int dx = -battleTiles; dx <= battleTiles; ++dx) {
                if (dx * dx + dy * dy > battleTiles * battleTiles) continue;
                const int x = bx + dx, y = by + dy;
                if (x < 0 || y < 0 || !inMap(computer, x, y)) continue;
                const dk2::MyMapElement *const element = mapElementAt(computer.world, uint32_t(x), uint32_t(y));
                unsigned things = 0;
                for (dk2::CThing *thing = model::firstOnTile(*element); thing && things < 64;
                     thing = model::nextOnTile(*thing), ++things) {
                    if (!tagListed(tags, count, model::owner(*thing))) continue;
                    const uint32_t type = model::thingType(*thing);
                    if (type == model::thingIsCreature) {
                        const auto *const creature = static_cast<const CCreature *>(thing);
                        if (!foeLost(computer, model::tag(*creature)))
                            listOnce(army.foes, army.foeCount, ArmyOperation::memberSlots, model::tag(*creature),
                                creatureValue(*creature));
                    } else if ((type == model::thingIsTrap || type == model::thingIsDoor) && postStands(model::tag(*thing))) {
                        listOnce(army.posts, army.postCount, ArmyOperation::postSlots, model::tag(*thing), 0);
                    }
                }
            }
    }

    // The force and the defence of the battle. The force: the standing participants within battleTiles of the
    // battle, at their health, and the reinforcements the hand could deliver there together now (with a frontline and
    // reinforce, the strongest candidates the army's share still lacks; never the whole army). The defence: the attacked
    // keepers' conscious, free creatures there at their health, and their standing traps with their native threat word
    // (data +0x8C, as the strength test 004FAC40 counts traps).
    void battleStrength(MyComputerPlayer &computer, const aao::recon::Use &use, const ArmyOperation &army,
                        const ArmySurvey &survey, unsigned &survivors, uint32_t &members, uint32_t &reinforcement,
                        uint32_t &defence) {
        int bx = 0, by = 0;
        battlePoint(army, bx, by);
        survivors = 0;
        uint64_t own = 0, more = 0, against = 0;
        for (unsigned i = 0; i < army.memberCount; ++i) {
            if (army.members[i].lost) continue;
            ++survivors;
            const CCreature *const creature = model::creature(army.members[i].tag);
            if (!creature) continue;
            const int dx = (model::position(*creature).x >> 12) - bx, dy = (model::position(*creature).y >> 12) - by;
            if (dx * dx + dy * dy <= battleTiles * battleTiles) own += standingValue(*creature);
        }
        if (use.armyReinforce && survey.drop) {
            const unsigned share = armyShare(use, survey);
            const unsigned lacking = share > survey.front ? share - survey.front : 0;
            for (unsigned i = 0; i < survey.strongestCount && i < lacking; ++i) more += survey.strongest[i];
        }
        uint16_t tags[attackedPlayerBits];
        const unsigned count = attackedTags(computer, computer.playersAttackedFlags, tags, attackedPlayerBits);
        for (int dy = -battleTiles; dy <= battleTiles && count; ++dy)
            for (int dx = -battleTiles; dx <= battleTiles; ++dx) {
                if (dx * dx + dy * dy > battleTiles * battleTiles) continue;
                const int x = bx + dx, y = by + dy;
                if (x < 0 || y < 0 || !inMap(computer, x, y)) continue;
                const dk2::MyMapElement *const element = mapElementAt(computer.world, uint32_t(x), uint32_t(y));
                unsigned things = 0;
                for (dk2::CThing *thing = model::firstOnTile(*element); thing && things < 64;
                     thing = model::nextOnTile(*thing), ++things) {
                    if (!tagListed(tags, count, model::owner(*thing))) continue;
                    const uint32_t type = model::thingType(*thing);
                    if (type == model::thingIsCreature) {
                        const auto *const creature = static_cast<const CCreature *>(thing);
                        if (!(model::stateFlags(*creature) & model::flagNeverPicked) && creature->prisonOwner == 0)
                            against += standingValue(*creature);
                    } else if (type == model::thingIsTrap) {
                        const auto *const trap = static_cast<const dk2::CTrap *>(thing);
                        if (model::trapStands(*trap) && model::trapThreat(*trap) > 0)
                            against += uint32_t(model::trapThreat(*trap));
                    }
                }
            }
        const auto clamp = [](uint64_t value) { return uint32_t(value > 0xFFFFFFFFu ? 0xFFFFFFFFu : value); };
        members = clamp(own);
        reinforcement = clamp(more);
        defence = clamp(against);
    }

    // The reassessment: from retreat_after_losses losses on, at each new loss. Progress since the last reassessment is
    // any of: the attacked keepers lost at least the value the army lost (values, not counts: trained fighters weigh
    // more than recruits); a door or trap of theirs destroyed; a frontline more than frontPointSpread walking steps
    // nearer the front (real territorial advance). The army retreats when no participant stands, or when its force is
    // below the defence (retreatDue, the rule of the door breaches and device removals) and it made no progress. A
    // successful offensive goes on despite its losses.
    bool armyReassess(MyComputerPlayer &computer, const aao::recon::Use &use, ArmyOperation &army,
                      const ArmySurvey &survey, uint32_t &force, uint32_t &defence) {
        unsigned survivors = 0;
        uint32_t members = 0, reinforcement = 0;
        battleStrength(computer, use, army, survey, survivors, members, reinforcement, defence);
        const uint64_t sum = uint64_t(members) + reinforcement;
        force = uint32_t(sum > 0xFFFFFFFFu ? 0xFFFFFFFFu : sum);
        const uint32_t lost = army.lostValue - army.judgedLostValue, foeLost = army.foeLostValue - army.judgedFoeLostValue;
        const bool valueProgress = foeLost > 0 && foeLost >= lost;
        const bool postProgress = army.postsDestroyed > army.judgedPosts;
        const bool groundProgress = survey.drop && army.judgedSteps && survey.dropSteps + frontPointSpread < army.judgedSteps;
        const bool progress = valueProgress || postProgress || groundProgress;
        const bool retreat = aao::recon::retreatDue(army.losses, use.retreatAfterLosses, survivors, force, defence) &&
            (survivors == 0 || !progress);
        ++army.reassessments;
        report(computer, use, "MILITARY_POLICY", "ARMY_REASSESSED", false, 0,
            "policy=operations.retreat verdict=%s losses=%u after_losses=%u survivors=%u force=%u members=%u "
            "reinforcement=%u defence=%u lost_value=%u foe_losses=%u foe_lost_value=%u posts_destroyed=%u "
            "frontline_steps=%u judged_steps=%u progress=%s%s%s reassessments=%u",
            retreat ? "retreat" : "continue", army.losses, use.retreatAfterLosses, survivors, force, members,
            reinforcement, defence, lost, army.foeLosses, foeLost, army.postsDestroyed - army.judgedPosts,
            survey.drop ? unsigned(survey.dropSteps) : 0u, unsigned(army.judgedSteps),
            progress ? "" : "none", valueProgress ? "value" : "",
            postProgress ? (groundProgress ? "+posts+ground" : "+posts") : (groundProgress ? "+ground" : ""),
            army.reassessments);
        army.judgedLosses = army.losses;
        army.judgedLostValue = army.lostValue;
        army.judgedFoeLostValue = army.foeLostValue;
        army.judgedPosts = army.postsDestroyed;
        if (survey.drop) army.judgedSteps = uint16_t(survey.dropSteps);
        return retreat;
    }

    // The organised retreat. No further reinforcement (the army returns); its call is removed without the
    // native attack pause; every conscious participant still out there is lifted home (armyGoesHome); no new offensive
    // for retreat_hold_ticks, and against the same players not before the army has recovered (armyRecovered). Bridges,
    // tunnels and claimed ground stay.
    void armyRetreats(MyComputerPlayer &computer, const aao::recon::Use &use, ArmyOperation &army, uint32_t force,
                      uint32_t defence) {
        const uint32_t now = computer.world->getGameTick();
        removeArmyCall(computer, army);
        uint16_t tags[attackedPlayerBits];
        const unsigned count = attackedTags(computer, computer.playersAttackedFlags, tags, attackedPlayerBits);
        auto &recovery = use.memory->development(computer).recovery;
        recovery = {};
        recovery.active = true;
        recovery.attacked = uint16_t(computer.playersAttackedFlags);
        recovery.tick = now;
        recovery.holdUntil = now + use.retreatHoldTicks;
        recovery.defence = defence;
        recovery.enemyThen = enemyStrength(computer, tags, count);
        report(computer, use, "MILITARY_POLICY", "ARMY_RETREAT_STARTED", false, 0,
            "policy=operations.retreat operation=attack losses=%u lost_value=%u foe_losses=%u foe_lost_value=%u "
            "posts_destroyed=%u force=%u defence=%u hold_ticks=%u enemy_then=%u attacked_flags=0x%X deployed=%u "
            "reinforced=%u ticks=%u", army.losses, army.lostValue, army.foeLosses, army.foeLostValue,
            army.postsDestroyed, force, defence, use.retreatHoldTicks, recovery.enemyThen,
            unsigned(computer.playersAttackedFlags), army.deployed, army.reinforced, unsigned(now - army.startTick));
        army.retreating = true;
        army.byHand = false;
        army.moving = false;
        armyReturns(computer, use, army, "RETREAT");
    }

    // May the banner move forward. Nothing still to fight at it: no hostile creature and no Heart within
    // remove_call_to_arms_range of it (the native removal's own test, 004FEFC0), no standing door or trap of an attacked
    // keeper there (defences the army may still be attacking), and no fighter of the keeper in a fight there (an
    // unfinished engagement is not left).
    bool bannerFree(MyComputerPlayer &computer, const aao::recon::Use &use) {
        const int range = int(computer.removeCallToArmsWithinRange);
        const int cx = computer.callToArmsPos.x >> 12, cy = computer.callToArmsPos.y >> 12;
        const unsigned own = computer.cplayer->f0_tagId;
        uint16_t tags[attackedPlayerBits];
        const unsigned count = attackedTags(computer, computer.playersAttackedFlags, tags, attackedPlayerBits);
        for (int dy = -range; dy <= range; ++dy)
            for (int dx = -range; dx <= range; ++dx) {
                if (dx * dx + dy * dy >= range * range) continue;
                const int x = cx + dx, y = cy + dy;
                if (x < 0 || y < 0 || !inMap(computer, x, y)) continue;
                const dk2::MyMapElement *const element = mapElementAt(computer.world, uint32_t(x), uint32_t(y));
                unsigned things = 0;
                for (dk2::CThing *thing = model::firstOnTile(*element); thing && things < 64;
                     thing = model::nextOnTile(*thing), ++things) {
                    const uint32_t type = model::thingType(*thing);
                    const unsigned owner = model::owner(*thing);
                    if (type == model::thingIsCreature) {
                        const auto *const creature = static_cast<const CCreature *>(thing);
                        if (owner == own) {
                            if (!model::isWorker(*model::definition(*creature)) &&
                                combatState(computer, *creature, use, false) == Combat::Hostile)
                                return false;
                        } else if (computer.cplayer->fun_4BF390(owner) &&
                                   model::mapWhoType(*creature) != model::mapWhoPassedOver) {
                            return false;
                        }
                    } else if ((type == model::thingIsTrap || type == model::thingIsDoor) && tagListed(tags, count, owner) &&
                               postStands(model::tag(*thing))) {
                        return false;
                    }
                }
            }
        unsigned walked = 0;
        for (CPlayer *player = static_cast<CPlayer *>(dk2::sceneObjects[computer.cplayer->plist->allocatedList]);
             player && walked < 32; player = static_cast<CPlayer *>(dk2::sceneObjects[player->nextIdx]), ++walked) {
            if (!computer.cplayer->fun_4BF390(player->f0_tagId)) continue;
            CRoom *heart = nullptr;
            if (!player->findRoomOfType(heartType, &heart) || !heart) continue;
            const uint32_t centre = load32(&heart->centrePos);
            const int dx = int(centre & 0xFFFF) - cx, dy = int(centre >> 16) - cy;
            if (dx * dx + dy * dy < range * range) return false;
        }
        return true;
    }

    // The army's own call stands at its engagement point, not beside the enemy Heart, so the native removal
    // 004FEFC0 would end the offensive as soon as the first fight there is won (too few enemies near the call). Before
    // the native test judges the army's own call, the army step decides that criterion:
    //  - the counter has run out (no fight held it: call_to_arms_hold_ticks, armyHoldsCall) or too few own creatures are
    //    left: the native test runs;
    //  - something is still to be fought at the banner (bannerFree): the call is kept, an unfinished engagement is not
    //    left;
    //  - nothing is: with a frontline whose engagement point lies beyond remove_call_to_arms_range, the call is removed
    //    (no attack pause) once muster_percent of the army's fighters at the front stand within front_tiles of it, or
    //    armyCastPatience after the banner became free, and cast again there by the attack management (the army goes
    //    by hand meanwhile, `moving`; without mana it goes on by hand, and the call joins when it can be cast);
    //    with a frontline at the banner (enemy land, the Imps claiming) the call is kept until its counter runs out or
    //    the contact limit ends the offensive; without a frontline the native test runs.
    bool armyKeepsCall(MyComputerPlayer &computer, const aao::recon::Use &use) {
        ArmyOperation &army = use.memory->armyOperation(computer);
        if (army.phase != ArmyPhase::Fighting || army.byHand || army.retreating ||
            !(computer.flags & attackCallToArmsInUse) || !use.armyDropInSight)
            return false;
        const uint32_t now = computer.world->getGameTick();
        if (army.bannerTestTick == now) return army.bannerKept; // the attack management and the tick both ask
        army.bannerTestTick = now;
        army.bannerKept = false;
        army.bannerLeaving = false;
        if (computer.callToArmsCounter == 0) return false;
        unsigned own = 0, walked = 0;
        for (const CCreature *creature = model::firstCreature(*computer.cplayer); creature && walked < armyCreatureWalk;
             creature = model::nextOwned(*creature), ++walked) {
            if (model::definitionFlags(*model::definition(*creature)) & model::definitionWorker) continue;
            if (model::mapWhoType(*creature) == model::mapWhoPassedOver) continue;
            ++own;
        }
        if (own < unsigned(computer.removeCallToArmsOwnCreatures)) return false;
        if (!bannerFree(computer, use)) {
            army.bannerFreeTick = 0;
            army.bannerKept = true;
            return true;
        }
        if (!army.bannerFreeTick) army.bannerFreeTick = now ? now : 1;
        ArmySurvey survey;
        armySurvey(computer, use, army.targetX, army.targetY, survey);
        if (!survey.drop) return false;
        army.bannerKept = true;
        const int cx = computer.callToArmsPos.x >> 12, cy = computer.callToArmsPos.y >> 12;
        const int ex = survey.engageX - cx, ey = survey.engageY - cy;
        const int range = int(computer.removeCallToArmsWithinRange);
        if (ex * ex + ey * ey <= range * range) return true;
        const bool gathered = survey.front && survey.nearBanner * 100 >= survey.front * use.armyMusterPercent;
        // The banner is free (nothing is fought around it) and the frontline lies beyond it. Kept longer, the old banner
        // would call the fighters the hand drops at the new frontline back to it. So it is removed as soon as it has
        // been free for armyRetryTicks (so that a pause between two fights does not move it), before any further drop.
        army.bannerLeaving = true;
        if (now - army.bannerFreeTick < armyRetryTicks) return true;
        army.bannerLeaving = false;
        removeArmyCall(computer, army);
        army.byHand = true;
        army.moving = true;
        army.moveTick = now;
        army.bannerFreeTick = 0;
        ++army.moves;
        army.castTryTick = now - armyRetryTicks; // the new cast is tried at the next run of the attack management
        report(computer, use, "MILITARY_POLICY", "ARMY_CALL_MOVES", false, 0,
            "policy=attack.army from_x=%d from_y=%d to_x=%d to_y=%d engage=%s near_banner=%u front=%u gathered=%u "
            "moves=%u", cx, cy, survey.engageX, survey.engageY, engageName(survey.engage), survey.nearBanner,
            survey.front, unsigned(gathered), army.moves);
        return true;
    }
}

// [attack.army]. See the header.
// The army step also keeps the frontline of the offensive, counts the battle's losses and reassesses it, ends it
// without contact or frontline on both paths, retreats in order and moves its banner forward.
char aao::recon::commandArmy(MyComputerPlayer &computer, char actionsLeft, const Use &use) {
    if (!use.army || !use.memory) return actionsLeft;
    ArmyOperation &army = use.memory->armyOperation(computer);
    if (army.callTag) confirmArmyCallRemoval(computer, use, army);
    if (army.phase == ArmyPhase::Idle) return actionsLeft;
    const uint32_t now = computer.world->getGameTick();
    if (now < army.startTick || now < army.phaseTick) { // another match's operation
        army = {};
        return actionsLeft;
    }
    const auto handEnds = [&](const char *why) { // with the pause the native removal of the call sets
        computer.cannotAttackCounter = int(uint32_t(computer.waitBeforeAttackingAgain) << attackWaitShift);
        army.byHand = false;
        army.moving = false;
        armyReturns(computer, use, army, why);
    };
    // An offensive whose call stands ends as the native removal ends it: the call is
    // removed, and the native pause follows.
    const auto offensiveEnds = [&](const char *why) {
        removeArmyCall(computer, army);
        handEnds(why);
    };
    if (army.phase == ArmyPhase::Fighting && army.byHand && !(computer.flags & attackCallToArmsInUse)) {
        if (!computer.playersAttackedFlags) handEnds("NO_ATTACKED_PLAYER");
        else if (now - army.castTick >= use.armyCallHoldTicks) handEnds("HAND_LIMIT");
    } else if (army.phase == ArmyPhase::Fighting && !(computer.flags & attackCallToArmsInUse)) {
        if (!army.callGone) {
            army.callGone = true;
            army.callGoneTick = now;
        }
        if (callStands(computer) && now - army.callGoneTick < armyCallGonePatience) return actionsLeft;
        armyReturns(computer, use, army, "CALL_TO_ARMS_ENDED");
    } else if (army.phase == ArmyPhase::Fighting) {
        army.callGone = false; // the removal was lost and is repeated
        // The front moves with the call. With armyCastAtFront the call stands at the engagement point and
        // the front stays the attack front's point, so that the frontline is still looked for towards the enemy.
        if (!use.armyCastAtFront) {
            army.targetX = uint16_t(computer.callToArmsPos.x >> 12);
            army.targetY = uint16_t(computer.callToArmsPos.y >> 12);
        }
    } else if (army.phase == ArmyPhase::Mustering) {
        if (!computer.playersAttackedFlags) {
            armyReturns(computer, use, army, "NO_ATTACKED_PLAYER");
        } else if (now - army.startTick >= use.armyMusterLimitTicks + armyCastPatience) {
            computer.cannotAttackCounter = int(uint32_t(computer.waitBeforeAttackingAgain) << attackWaitShift);
            armyReturns(computer, use, army, "CALL_TO_ARMS_NOT_CAST");
        }
    }
    if (army.phase == ArmyPhase::Returning) return armyGoesHome(computer, actionsLeft, use, army);
    if (army.moving && now - army.moveTick >= armyCastPatience) army.moving = false; // it goes on by hand

    ArmySurvey survey;
    armySurvey(computer, use, army.targetX, army.targetY, survey, &army);
    // Without a frontline nobody is dropped and the Imps claim towards
    // the front; at a frontline they claim the ground beyond it, under the army's protection.
    if (survey.sightWanted) frontClaimWanted(computer, use, survey, army.targetX, army.targetY, survey.drop);
    army.frontline = survey.drop;
    if (survey.drop && survey.sightWanted) { // each later drop uses the frontline of its own call
        army.engageKind = survey.engage;
        army.engageX = uint16_t(survey.engageX);
        army.engageY = uint16_t(survey.engageY);
        army.frontSteps = uint16_t(survey.dropSteps);
    }
    armyBattle(computer, use, army);
    if (army.phase == ArmyPhase::Fighting) {
        // An army that protects advancing Imps makes progress; a frontline nearer the front than any before starts
        // its contact clock again.
        if (survey.drop && survey.sightWanted && survey.dropSteps + frontPointSpread < army.bestFrontSteps) {
            report(computer, use, "MILITARY_POLICY", "ARMY_FRONTLINE_ADVANCED", true, 0x700,
                "policy=attack.army drop_x=%d drop_y=%d drop_steps=%u best_steps=%u engage=%s engage_x=%d engage_y=%d",
                survey.dropX, survey.dropY, survey.dropSteps, unsigned(army.bestFrontSteps), engageName(survey.engage),
                survey.engageX, survey.engageY);
            army.bestFrontSteps = uint16_t(survey.dropSteps);
            army.contactTick = now;
        }
        // An offensive that has lost its frontline (its bridge gone, its ground taken back) and fights nobody does
        // not go on.
        if (use.armyDropInSight && !survey.drop) {
            if (!army.noFrontTick) {
                army.noFrontTick = now ? now : 1;
            } else if (now - army.noFrontTick >= armyCallGonePatience && !survey.contact) {
                offensiveEnds("NO_FRONTLINE");
                return armyGoesHome(computer, actionsLeft, use, army);
            }
        } else {
            army.noFrontTick = 0;
        }
    }
    // The reassessment, from retreat_after_losses losses on, at each new loss.
    if (use.armyRetreat && army.losses && army.losses >= use.retreatAfterLosses && army.losses > army.judgedLosses) {
        uint32_t force = 0, defence = 0;
        if (armyReassess(computer, use, army, survey, force, defence)) {
            armyRetreats(computer, use, army, force, defence);
            return armyGoesHome(computer, actionsLeft, use, army);
        }
    }
    if (army.byHand) { // below the native limit of own creatures, under which a call is removed, it ends
        const unsigned least = computer.removeCallToArmsOwnCreatures ? unsigned(computer.removeCallToArmsOwnCreatures) : 1;
        if (survey.ready + survey.front + survey.engaged < least) {
            handEnds("TOO_FEW_LEFT");
            return actionsLeft;
        }
    }
    // [attack.army] contact_limit_ticks. Nothing leads a fighter the hand dropped onwards: from a drop tile far from the
    // enemy it goes back to its work, and the hand drops it again and again, with nobody killed. When no fighter has
    // fought an enemy at the front for contact_limit_ticks, the attack ends as the native removal of the call ends one
    // (with its pause), and its drop tile is remembered (handFutile). With the Call to Arms too (its call is removed).
    // The clock starts when the army fights (after its muster), and progress starts it again (a frontline nearer the
    // front, a door or trap destroyed).
    if (use.armyContactLimitTicks && army.phase == ArmyPhase::Fighting) {
        auto &front = use.memory->development(computer).handFront;
        if (survey.contact) {
            army.contact = true;
            army.contactTick = now;
            front.futile = false;
        } else if (now - (army.contactTick > army.castTick ? army.contactTick : army.castTick) >=
                   use.armyContactLimitTicks) {
            if (army.byHand) {
                front.futile = survey.drop;
                front.x = uint16_t(survey.dropX);
                front.y = uint16_t(survey.dropY);
                front.steps = uint16_t(survey.dropSteps);
                front.attacked = computer.playersAttackedFlags;
                front.tick = now;
            }
            army.dropSteps = uint16_t(survey.dropSteps);
            offensiveEnds("NO_CONTACT");
            return armyGoesHome(computer, actionsLeft, use, army); // as every other end of the operation
        }
    }
    if (army.phase == ArmyPhase::Fighting && !use.armyReinforce) return actionsLeft;
    if (actionsLeft == 0) return actionsLeft;
    const unsigned share = armyShare(use, survey);
    const bool complete = !survey.best || survey.front >= share;
    if (army.phase == ArmyPhase::Mustering && (complete || survey.front * 100 >= share * use.armyMusterPercent))
        army.mustered = true;
    if (complete) return actionsLeft;
    // The old banner goes first; nobody is dropped at the new frontline while it still stands.
    if (army.bannerLeaving && (computer.flags & attackCallToArmsInUse)) return actionsLeft;
    const uint16_t tag = model::tag(*survey.best);
    const bool dropped = carry(computer, *survey.best, tilePoint(survey.dropX, survey.dropY));
    rememberSent(army, tag, now); // one the hand could not take is not tried again at once either
    if (dropped) {
        army.dropX = uint16_t(survey.dropX);
        army.dropY = uint16_t(survey.dropY);
        ++(army.phase == ArmyPhase::Mustering ? army.deployed : army.reinforced);
        joinMember(army, *survey.best);
    }
    report(computer, use, "MILITARY_POLICY", army.phase == ArmyPhase::Mustering ? "ARMY_DEPLOYED" : "ARMY_REINFORCED",
        true, 0, "policy=attack.army creature=%u dropped=%u x=%d y=%d front=%u candidates=%u deployed=%u reinforced=%u "
        "in_sight=%u engage=%s engage_x=%d engage_y=%d", unsigned(tag), unsigned(dropped), survey.dropX, survey.dropY,
        survey.front, survey.candidates, army.deployed, army.reinforced, unsigned(survey.sightWanted),
        engageName(survey.engage), survey.engageX, survey.engageY);
    return char(actionsLeft - 1);
}

// ---------------------------------------------------------------------------------------------------------------------
// [creatures.rescue]: the rescue of the keeper's unconscious creatures by Imps. The rescue itself is the
// engine's: a worker that was dropped looks for work within two tiles of where it stands (state 11, then 00463DF0 with
// the evaluator 00469240), and 0046D810 gives it an unconscious creature on its owner's land, not dragged, to carry to
// its Lair (0046E610). Natively a worker that was not dropped looks for bodies after its other work only (00463DF0,
// 00698658). The step puts an Imp beside the body; on land that is not the keeper's it puts the Imp on the nearest
// ground of the keeper, from where the Imp claims towards the body and takes it once its tile is claimed.
namespace {
    using Rescue = aao::recon::Memory::Rescue;

    // Ground an Imp may be dropped on to look for work: the keeper's own, dry, and no room that gives a dropped Imp
    // another order first (0046EAB0: the Workshop, the Casino, room type 13).
    bool rescueGround(MyComputerPlayer &computer, int x, int y) {
        if (ownerAt(computer.world, uint32_t(x), uint32_t(y)) != computer.cplayer->f0_tagId) return false;
        if (terrainFlags(computer, x, y) & 0x181) return false;
        const CRoom *const room = roomOn(computer, x, y);
        return !room || (room->typeId != 10 && room->typeId != 12 && room->typeId != 13);
    }

    // The walk from the body over ground that is neither solid nor lava to the nearest rescueGround, at most `limit`
    // steps away.
    bool rescueDrop(MyComputerPlayer &computer, int bodyX, int bodyY, unsigned limit, int &dropX, int &dropY,
                    unsigned &steps) {
        static uint16_t queue[planTileLimit];
        static uint16_t seen[planTileLimit];
        std::memset(seen, 0, sizeof(seen));
        if (bodyX >= int(planSide) || bodyY >= int(planSide)) return false;
        static constexpr int moves[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
        unsigned head = 0, tail = 0;
        seen[bodyY * int(planSide) + bodyX] = 1;
        queue[tail++] = uint16_t(bodyY * int(planSide) + bodyX);
        while (head < tail) {
            const int index = queue[head++];
            const int x = index % int(planSide), y = index / int(planSide);
            const unsigned taken = seen[index];
            if (rescueGround(computer, x, y)) {
                dropX = x;
                dropY = y;
                steps = taken - 1;
                return true;
            }
            if (taken > limit) continue;
            for (const auto &move : moves) {
                const int nx = x + move[0], ny = y + move[1];
                if (nx < 0 || ny < 0 || nx >= int(planSide) || ny >= int(planSide) || !inMap(computer, nx, ny)) continue;
                const int next = ny * int(planSide) + nx;
                if (seen[next] || (terrainFlags(computer, nx, ny) & 0x101)) continue;
                seen[next] = uint16_t(taken + 1);
                queue[tail++] = uint16_t(next);
            }
        }
        return false;
    }

    // Of a creature that is no worker: lies unconscious, not in a prison or another room that holds it.
    bool unconsciousHere(const CCreature &creature) {
        return (model::stateFlags(creature) & model::flagNeverPicked) && model::health(creature) > 0 &&
            model::roomTag(creature) == 0;
    }

    // What became of the creatures Imps were sent to: one record each.
    void rescueOutcomes(MyComputerPlayer &computer, const aao::recon::Use &use, Rescue &rescue, uint32_t now) {
        for (auto &sent : rescue.sent) {
            if (!sent.imp || !sent.open) continue;
            const char *outcome = nullptr;
            const CCreature *const body = model::creature(sent.body);
            if (!body || model::thingType(*body) != model::thingIsCreature || body->prisonOwner != 0 ||
                model::owner(*body) != computer.cplayer->f0_tagId || model::health(*body) <= 0) {
                outcome = "LOST";
                ++rescue.lost;
            } else if (model::isDragged(*body)) {
                bool own = false;
                unsigned walked = 0;
                for (const CCreature *imp = model::firstCreature(*computer.cplayer); imp && walked < armyCreatureWalk && !own;
                     imp = model::nextOwned(*imp), ++walked)
                    own = model::draggedThing(*imp) == sent.body;
                outcome = own ? "CARRIED" : "TAKEN_BY_ENEMY";
                ++(own ? rescue.carried : rescue.lost);
            } else if (!(model::stateFlags(*body) & model::flagNeverPicked)) {
                outcome = "RECOVERED";
            }
            if (!outcome) continue;
            for (auto &other : rescue.sent)
                if (other.imp && other.body == sent.body) other.open = false;
            report(computer, use, "CREATURE_POLICY", "RESCUE_ENDED", false, 0,
                "policy=creatures.rescue creature=%u outcome=%s imp=%u ticks=%u dropped=%u carried=%u lost=%u",
                unsigned(sent.body), outcome, unsigned(sent.imp), unsigned(now - sent.tick), rescue.dropped,
                rescue.carried, rescue.lost);
        }
    }
}

// See the header.
char aao::recon::rescueFallen(MyComputerPlayer &computer, char actionsLeft, const Use &use) {
    if (!use.rescue || !use.memory) return actionsLeft;
    Rescue &rescue = use.memory->rescueState(computer);
    const uint32_t now = computer.world->getGameTick();
    for (auto &sent : rescue.sent)
        if (sent.imp && now < sent.tick) sent = {}; // another match's
    rescueOutcomes(computer, use, rescue, now);
    if (actionsLeft == 0) return actionsLeft;

    // The keeper's creatures: the unconscious ones, the Imps, a fight with an enemy.
    constexpr unsigned bodyList = 64, impList = 256;
    CCreature *bodies[bodyList], *imps[impList];
    unsigned bodyCount = 0, impCount = 0, busy = 0, walked = 0;
    bool fight = false;
    for (CCreature *creature = model::firstCreature(*computer.cplayer); creature && walked < armyCreatureWalk;
         creature = model::nextOwned(*creature), ++walked) {
        if (model::isWorker(*model::definition(*creature))) {
            if (model::health(*creature) > 0 && impCount < impList) imps[impCount++] = creature;
            continue;
        }
        if (!use.rescueDuringCombat && combatState(computer, *creature, use) == Combat::Hostile) fight = true;
        if (bodyCount < bodyList && unconsciousHere(*creature) && !model::isDragged(*creature)) bodies[bodyCount++] = creature;
    }
    if (!bodyCount) return actionsLeft;
    const auto waits = [&](const char *cause, unsigned key) {
        report(computer, use, "CREATURE_POLICY", "RESCUE_WAITS", true, key,
            "policy=creatures.rescue cause=%s creatures=%u imps=%u imps_on_rescue=%u keep_imps=%u", cause, bodyCount,
            impCount, busy, use.rescueKeepImps);
        return actionsLeft;
    };
    if (fight) return waits("IN_COMBAT", 1);

    // An Imp on a rescue: sent within retry_ticks, or on the native job.
    const auto sentTo = [&](const CCreature &imp) -> unsigned {
        for (const auto &sent : rescue.sent)
            if (sent.imp == model::tag(imp) && now - sent.tick < use.rescueRetryTicks) return sent.body;
        return 0;
    };
    const auto onRescue = [&](const CCreature &imp) {
        return sentTo(imp) != 0 || model::draggedThing(imp) != 0 ||
            (model::workerJob(imp) == model::workerDragJob && !model::workerIdle(imp));
    };
    for (unsigned i = 0; i < impCount; ++i) busy += onRescue(*imps[i]);

    // The strongest creature still without its Imps, with ground to drop one on.
    dk2::CRoom *lair = nullptr;
    const bool lairs = computer.cplayer->findRoomOfType(lairType, &lair) != 0;
    CCreature *chosen = nullptr;
    int32_t strongest = 0;
    int dropX = 0, dropY = 0;
    unsigned steps = 0, homeless = 0, outOfReach = 0;
    for (unsigned i = 0; i < bodyCount; ++i) {
        CCreature &body = *bodies[i];
        const dk2::Vec3i &position = model::position(body);
        const int x = position.x >> 12, y = position.y >> 12;
        if (!inMap(computer, x, y)) continue;
        const int32_t threat = model::threatAtLevel(*model::definition(body), model::level(body));
        if (chosen && threat <= strongest) continue;
        unsigned coming = 0;
        for (unsigned k = 0; k < impCount; ++k) {
            if (const unsigned target = sentTo(*imps[k])) {
                coming += target == model::tag(body);
                continue;
            }
            // One that comes by itself counts when it is as near as the hand could put one.
            int jobX = 0, jobY = 0;
            model::workerJobTile(*imps[k], jobX, jobY);
            if (model::workerJob(*imps[k]) != model::workerDragJob || model::workerIdle(*imps[k]) ||
                model::draggedThing(*imps[k]) || jobX != x || jobY != y)
                continue;
            const dk2::Vec3i &at = model::position(*imps[k]);
            const int dx = (at.x >> 12) - x, dy = (at.y >> 12) - y;
            coming += unsigned((dx < 0 ? -dx : dx) + (dy < 0 ? -dy : dy)) <= use.rescueDistance;
        }
        if (coming >= use.rescueImpsPerCreature) continue;
        if (!lairs && model::lairTag(body) == 0) {
            ++homeless; // 0046E610: without a Lair it is left where it is
            continue;
        }
        int bx = 0, by = 0;
        unsigned walk = 0;
        if (!rescueDrop(computer, x, y, use.rescueDistance, bx, by, walk)) {
            ++outOfReach;
            continue;
        }
        chosen = &body;
        strongest = threat;
        dropX = bx;
        dropY = by;
        steps = walk;
    }
    if (!chosen) {
        if (homeless) return waits("NO_LAIR", 2);
        if (outOfReach) return waits("OUT_OF_REACH", 3);
        return actionsLeft;
    }
    if (impCount < busy + use.rescueKeepImps + 1) return waits("TOO_FEW_IMPS", 4);

    // The Imp: an idle one, else the one nearest to the creature.
    const dk2::Vec3i &position = model::position(*chosen);
    CCreature *imp = nullptr;
    uint64_t best = 0;
    for (unsigned k = 0; k < impCount; ++k) {
        CCreature &candidate = *imps[k];
        if (onRescue(candidate)) continue;
        // The pick-up tests of every creature move, the anti-thrash rule apart.
        if (computer.cplayer->hasThingInHand(int16_t(model::tag(candidate)))) continue;
        if (model::stateId(candidate) == model::stateDropped || candidate.fun_48F350()) continue;
        if (model::stateKind(model::stateId(candidate)) == stateKindNeverMoved) continue;
        if (!candidate._belongsTo(int16_t(computer.cplayer->f0_tagId))) continue;
        const dk2::Vec3i &at = model::position(candidate);
        const int64_t dx = int64_t(at.x) - position.x, dy = int64_t(at.y) - position.y;
        const uint64_t rank = uint64_t(dx * dx + dy * dy) + (model::workerIdle(candidate) ? 0 : uint64_t(1) << 62);
        if (imp && rank >= best) continue;
        imp = &candidate;
        best = rank;
    }
    if (!imp) return waits("NO_IMP_TO_LIFT", 5);
    const bool idle = model::workerIdle(*imp);
    const bool dropped = carry(computer, *imp, tilePoint(dropX, dropY));
    Rescue::Sent *slot = &rescue.sent[0];
    for (auto &sent : rescue.sent) {
        if (!sent.imp || sent.imp == model::tag(*imp)) {
            slot = &sent;
            break;
        }
        if (sent.tick < slot->tick) slot = &sent;
    }
    *slot = {model::tag(*imp), model::tag(*chosen), now, dropped};
    rescue.dropped += dropped;
    report(computer, use, "CREATURE_POLICY", "RESCUE_IMP_SENT", false, 0,
        "policy=creatures.rescue creature=%u creature_type=%u level=%u imp=%u imp_idle=%u dropped=%u x=%d y=%d "
        "body_x=%d body_y=%d distance=%u creatures=%u imps=%u imps_on_rescue=%u", unsigned(model::tag(*chosen)),
        unsigned(chosen->typeId), unsigned(model::level(*chosen)), unsigned(model::tag(*imp)), unsigned(idle),
        unsigned(dropped), dropX, dropY, position.x >> 12, position.y >> 12, steps, bodyCount, impCount, busy);
    return char(actionsLeft - 1);
}

// ---------------------------------------------------------------------------------------------------------------------
// The scan of the cover of infinite gold mining sites.

namespace {
    constexpr unsigned coverReleasePerScan = 4; // R5: a few per scan
    constexpr unsigned coverLineBudget = 4096;         // line tests of one scan's cover list
    constexpr unsigned coverBlockersPerLine = 16;

    // Remembers a firing position (a creature's tile and type, or a device): an entry of the same tile and type is
    // refreshed; a full list gives up its oldest creature position. True when the entry is new.
    bool rememberPosition(aao::recon::Memory::InfiniteGoldCover &cover, const FiringPosition &position) {
        for (unsigned i = 0; i < cover.positionCount && i < CoverState::positionCapacity; ++i) {
            FiringPosition &known = cover.positions[i];
            if (known.x != position.x || known.y != position.y || known.device != position.device ||
                known.type != position.type)
                continue;
            if (position.reach > known.reach) known.reach = position.reach;
            known.seen = position.seen;
            return false;
        }
        if (cover.positionCount < CoverState::positionCapacity) {
            cover.positions[cover.positionCount++] = position;
            return true;
        }
        unsigned oldest = CoverState::positionCapacity;
        for (unsigned i = 0; i < CoverState::positionCapacity; ++i)
            if (!cover.positions[i].device && (oldest == CoverState::positionCapacity ||
                                               cover.positions[i].seen < cover.positions[oldest].seen))
                oldest = i;
        if (oldest == CoverState::positionCapacity) return false;
        cover.positions[oldest] = position;
        return true;
    }

    void addCoverTile(CoverState &cover, int x, int y, const aao::recon::Memory::WorkPosition &work,
                      const FiringPosition &from) {
        for (unsigned i = 0; i < cover.coverCount; ++i)
            if (cover.cover[i].x == x && cover.cover[i].y == y) {
                cover.cover[i].removable = cover.cover[i].removable && from.removable;
                return;
            }
        if (cover.coverCount >= CoverState::tileCapacity) return;
        auto &tile = cover.cover[cover.coverCount++];
        tile.x = uint16_t(x);
        tile.y = uint16_t(y);
        tile.workX = work.x;
        tile.workY = work.y;
        tile.fireX = from.x;
        tile.fireY = from.y;
        tile.type = from.type;
        tile.removable = from.removable;
    }
}

void aao::recon::scanInfiniteGoldCover(MyComputerPlayer &computer, const Use &use) {
    if (!coverActive(use)) return;
    CoverState &cover = use.memory->infiniteGoldCover(computer);
    const uint32_t now = computer.world->getGameTick();
    if (cover.scanned && now >= cover.scannedTick && now - cover.scannedTick < coverScanTicks) return;
    cover.scanned = true;
    cover.scannedTick = now;
    // 1. A creature's firing position expires memory_ticks after a creature was last seen on it; the devices are
    //    scanned afresh.
    unsigned kept = 0, expired = 0;
    for (unsigned i = 0; i < cover.positionCount && i < CoverState::positionCapacity; ++i) {
        const FiringPosition position = cover.positions[i];
        if (position.device) continue;
        if (now < position.seen || now - position.seen >= use.coverMemoryTicks) {
            ++expired;
            continue;
        }
        cover.positions[kept++] = position;
    }
    cover.positionCount = uint8_t(kept);
    // 2. Around every protected site, within the farthest reach plus the margin: the hostile ranged creatures (a fighter
    //    of a hostile player, no worker, conscious and free, with a native ranged reach; never one of the neutral
    //    player) and the devices (alarms apart; fixed firing positions).
    unsigned added = 0, devices = 0;
    const int margin = deviceScanReach + int(use.coverRangeMargin);
    for (unsigned s = 0; s < cover.siteCount && s < CoverState::siteCapacity; ++s) {
        int x0 = 0, y0 = 0, x1 = -1, y1 = -1;
        for (unsigned w = 0; w < cover.workCount && w < CoverState::workCapacity; ++w) {
            if (cover.work[w].site != s) continue;
            const int x = cover.work[w].x, y = cover.work[w].y;
            if (x1 < x0) {
                x0 = x1 = x;
                y0 = y1 = y;
            }
            x0 = x < x0 ? x : x0;
            y0 = y < y0 ? y : y0;
            x1 = x > x1 ? x : x1;
            y1 = y > y1 ? y : y1;
        }
        if (x1 < x0) continue;
        for (int y = y0 - margin; y <= y1 + margin; ++y)
            for (int x = x0 - margin; x <= x1 + margin; ++x) {
                if (x < 0 || y < 0 || !inMap(computer, x, y)) continue;
                const dk2::MyMapElement *const element = mapElementAt(computer.world, uint32_t(x), uint32_t(y));
                if (!element->sceneObjIdx) continue;
                Device device;
                if (hostileDeviceOn(computer, use, x, y, device) && !alarmDevice(device)) {
                    FiringPosition position;
                    position.x = uint16_t(x);
                    position.y = uint16_t(y);
                    position.reach = uint8_t(device.range);
                    position.type = device.type;
                    position.device = true;
                    position.removable = device.hero && use.devicesRemoval && use.workingPositions;
                    position.kind = device.kind;
                    position.seen = now;
                    if (rememberPosition(cover, position)) ++devices;
                }
                unsigned things = 0;
                for (dk2::CThing *thing = model::firstOnTile(*element); thing && things < 64;
                     thing = model::nextOnTile(*thing), ++things) {
                    if (!hostileFighter(computer, *thing) || model::owner(*thing) == dk2::g_neutralPlayerId) continue;
                    const auto &creature = static_cast<const CCreature &>(*thing);
                    const unsigned reach = creatureRangedReach(*computer.world, creature);
                    if (!reach) continue;
                    FiringPosition position;
                    position.x = uint16_t(x);
                    position.y = uint16_t(y);
                    const unsigned wide = reach + use.coverRangeMargin;
                    position.reach = uint8_t(wide > unsigned(deviceScanReach) + 3u ? unsigned(deviceScanReach) + 3u : wide);
                    position.type = creature.typeId;
                    position.seen = now;
                    added += rememberPosition(cover, position);
                }
            }
    }
    // 3. The cover list (R4, R5): for each working position out of fire and each firing position within reach of it,
    //    the solid tiles its line enters whose removal alone would open the line; and the diggable tiles
    //    in the ground around every working position that fire would reach once they are opened.
    cover.coverCount = 0;
    for (unsigned w = 0; cover.positionCount && w < cover.workCount && w < CoverState::workCapacity; ++w) {
        const auto &work = cover.work[w];
        for (int y = int(work.y) - coverGroundTiles; y <= int(work.y) + coverGroundTiles; ++y)
            for (int x = int(work.x) - coverGroundTiles; x <= int(work.x) + coverGroundTiles; ++x) {
                if (!inMap(computer, x, y) || (terrainFlags(computer, x, y) & 0xB) != 9) continue; // solid, diggable
                if (terrainAt(computer.world, uint32_t(x), uint32_t(y)) == gemTerrain) continue;
                bool listed = false;
                for (unsigned i = 0; i < cover.coverCount && !listed; ++i)
                    listed = cover.cover[i].x == x && cover.cover[i].y == y;
                unsigned fire = 0;
                if (!listed && (underFire(computer, cover, x, y, &fire, false) || underFire(computer, cover, x, y, &fire)))
                    addCoverTile(cover, x, y, work, cover.positions[fire]);
            }
    }
    unsigned lines = 0;
    for (unsigned w = 0; w < cover.workCount && w < CoverState::workCapacity && lines < coverLineBudget; ++w) {
        const auto &work = cover.work[w];
        if (underFire(computer, cover, work.x, work.y)) continue; // listed above when it is solid
        for (unsigned f = 0; f < cover.positionCount && lines < coverLineBudget; ++f) {
            const FiringPosition &from = cover.positions[f];
            if (!withinReach(from, work.x, work.y)) continue;
            int blockersX[coverBlockersPerLine], blockersY[coverBlockersPerLine];
            unsigned blockers = 0;
            aao::recon::lineOfSight(from.x, from.y, work.x, work.y, [&](int tx, int ty) {
                if (blockers < coverBlockersPerLine && inMap(computer, tx, ty) && (terrainFlags(computer, tx, ty) & 1)) {
                    blockersX[blockers] = tx;
                    blockersY[blockers++] = ty;
                }
                return false;
            });
            for (unsigned b = 0; b < blockers && lines < coverLineBudget; ++b, ++lines) {
                sightOpenX = blockersX[b];
                sightOpenY = blockersY[b];
                const bool opened = positionReaches(computer, from, work.x, work.y);
                sightOpenX = sightOpenY = -1;
                if (opened) addCoverTile(cover, blockersX[b], blockersY[b], work, from);
            }
        }
    }
    // 4. A tile reported as kept that is no cover any more is released.
    unsigned keep = 0;
    for (unsigned i = 0; i < cover.keptCount && i < CoverState::tileCapacity; ++i) {
        const auto tile = cover.kept[i];
        unsigned work = 0, fire = 0;
        if (coverTile(computer, cover, tile.x, tile.y, work, fire)) {
            cover.kept[keep++] = tile;
            continue;
        }
        use.memory->coverEvent(computer, Cover::Released, tile.x, tile.y, tile.workX, tile.workY, tile.fireX, tile.fireY,
            tile.type);
    }
    cover.keptCount = uint8_t(keep);
    // 5. R5: the keeper's dig marks (task list 2, the list the native untag 004FA7C0 walks) on a tile R1 or R2 refuses are
    //    released with the native untag action 0x29, a few per scan.
    unsigned released = 0;
    dk2::MyTask mark;
    if (cover.positionCount && computer.cplayer->taskStack->getTaskByListHeadIdx(2, reinterpret_cast<char *>(&mark))) {
        do {
            if (released >= coverReleasePerScan) break;
            const int x = mark.positionX, y = mark.positionY;
            if (!inMap(computer, x, y)) continue;
            int workX = 0, workY = 0;
            unsigned work = 0, fire = 0;
            bool refused = false;
            if (terrainAt(computer.world, uint32_t(x), uint32_t(y)) == gemTerrain) {
                refused = gemHeld(computer, cover, x, y, workX, workY, fire);
            } else if (coverTile(computer, cover, x, y, work, fire)) {
                refused = true;
                workX = cover.work[work].x;
                workY = cover.work[work].y;
            }
            if (!refused) continue;
            const uint32_t tile = load32(&mark.positionX);
            dk2::GameAction release{};
            release.data1 = tile;
            release.data2 = tile;
            release.data3 = 0;
            release.actionKind = 0x29; // the native untag
            release.playerTagId = computer.cplayer->f0_tagId;
            computer.world->callActionHandler(&release);
            const FiringPosition &from = cover.positions[fire];
            use.memory->coverEvent(computer, Cover::MarkReleased, unsigned(x), unsigned(y), unsigned(workX),
                unsigned(workY), from.x, from.y, from.type);
            ++released;
        } while (computer.cplayer->taskStack->getTaskByIdx(mark.id, &mark));
    }
    use.memory->rangedPositions(computer, cover.positionCount, added, expired, devices, cover.siteCount,
        cover.coverCount);
    // Which tiles are kept, written when the list is another one than before (at most one per interval and list).
    if (cover.coverCount) {
        char tiles[300];
        size_t length = 0;
        unsigned list = 2166136261u;
        for (unsigned i = 0; i < cover.coverCount; ++i) {
            list = (list ^ (unsigned(cover.cover[i].y) << 16 | cover.cover[i].x)) * 16777619u;
            if (length + 16 < sizeof(tiles))
                length += size_t(std::snprintf(tiles + length, sizeof(tiles) - length, "%s%u:%u", length ? "," : "",
                    unsigned(cover.cover[i].x), unsigned(cover.cover[i].y)));
        }
        report(computer, use, "ECONOMY_CORRECTION", "INFINITE_GOLD_COVER_TILES", true, list,
            "policy=infinite_gold_cover sites=%u count=%u tiles=%s", unsigned(cover.siteCount), unsigned(cover.coverCount),
            tiles);
    }
}

// ---------------------------------------------------------------------------------------------------------------------
// Gameplay stabilization: the policy branches and steps below (neutral room claims, room upkeep, mining relief, creature
// welfare). None runs under the native policy: every entry point returns at once without its Use switch, and none draws
// from the random sequence.
namespace {
    using Development = aao::recon::Memory::Development;

    uint32_t taskPhaseOf(const MyComputerPlayer &computer) { return (computer.flags >> 22) & 0xF; }

    // -----------------------------------------------------------------------------------------------------------------
    // [rooms.placement] neutral_room_claim_ticks. Room planning 004FC690 does not build a room while a neutral room of
    // the type can be claimed (004FC742): it starts a claim route, or waits while the keeper has claim tasks. On Caverns
    // a neutral Graveyard can be wanted so for the whole match, and the Prison and the Torture Chamber behind it in the
    // order are never planned. The clock runs from the first time the claim is wanted for a type.
    bool neutralClaimGivenUp(MyComputerPlayer &computer, const aao::recon::Use &use, bool wanted) {
        if (!use.neutralClaimTicks || !use.memory) return false;
        const unsigned type = computer.currentRoomToBuild & 0x7F;
        if (type == 0 || type >= 32) return false;
        auto &claim = use.memory->development(computer).neutralClaim;
        const uint32_t bit = 1u << type, now = computer.world->getGameTick();
        if (claim.givenUp & bit) return true;
        if (!wanted) return false;
        if (!(claim.known & bit) || now < claim.tick[type]) {
            claim.known |= bit;
            claim.tick[type] = now;
            return false;
        }
        if (now - claim.tick[type] < use.neutralClaimTicks) return false;
        claim.givenUp |= bit;
        report(computer, use, "CONSTRUCTION_POLICY", "NEUTRAL_ROOM_CLAIM_GIVEN_UP", false, 0,
            "policy=neutral_room_claim_ticks room=%u waited_ticks=%u limit_ticks=%u", type,
            unsigned(now - claim.tick[type]), use.neutralClaimTicks);
        return true;
    }

    // -----------------------------------------------------------------------------------------------------------------
    // [rooms.placement] clear_own_devices. The engine's rule for a room tile (0044F630 through world slot 0x22C) refuses
    // a tile on which any door or trap stands (0044F800: a thing of type 3 or 4), the keeper's own included. The sale is
    // the player's own (the sell click 004075E0: action 0x33 for a door, 0x35 for a trap, the tile in the first datum).
    uint32_t ownDeviceOn(MyComputerPlayer &computer, int x, int y) {
        const dk2::MyMapElement *const element = mapElementAt(computer.world, uint32_t(x), uint32_t(y));
        unsigned things = 0;
        for (dk2::CThing *thing = model::firstOnTile(*element); thing && things < 64;
             thing = model::nextOnTile(*thing), ++things) {
            const uint32_t type = model::thingType(*thing);
            if ((type == model::thingIsDoor || type == model::thingIsTrap) &&
                model::owner(*thing) == computer.cplayer->f0_tagId)
                return type;
        }
        return 0;
    }

    bool clearOwnDevice(MyComputerPlayer &computer, const aao::recon::Use &use) {
        const int x = computer.digRoomAtCurrentX, y = computer.digRoomAtCurrentY;
        if (!inMap(computer, x, y) || (mapElementAt(computer.world, uint32_t(x), uint32_t(y))->_roomIdFFF & 0xFFF))
            return false;
        const uint32_t type = ownDeviceOn(computer, x, y);
        if (!type) return false;
        dk2::GameAction sale{};
        sale.data1 = uint32_t(y) << 16 | uint32_t(x);
        sale.data2 = 0;
        sale.data3 = 0;
        sale.actionKind = type == model::thingIsDoor ? 0x33 : 0x35;
        sale.playerTagId = computer.cplayer->f0_tagId;
        const int gold = computer.cplayer->money;
        computer.world->callActionHandler(&sale);
        // Sold: the device is gone or its refund has arrived. A refused sale leaves the tile to the cursor's step.
        const bool sold = ownDeviceOn(computer, x, y) == 0 || computer.cplayer->money != gold;
        report(computer, use, "CONSTRUCTION_POLICY", sold ? "PLOT_DEVICE_SOLD" : "PLOT_DEVICE_SALE_REFUSED", !sold,
            unsigned(y) << 16 | unsigned(x), "policy=clear_own_devices token=%u x=%d y=%d device=%s gold_change=%d",
            unsigned(computer.currentRoomToBuild), x, y, type == model::thingIsDoor ? "door" : "trap",
            int(computer.cplayer->money) - gold);
        return sold;
    }

    // -----------------------------------------------------------------------------------------------------------------
    // [rooms.upkeep]. A step beside the Guard Room step, with the task slot free: one room of the
    // keeper that has lost tiles, or is smaller or narrower than its configured plot (plotSides), gets a rectangle that
    // holds it, and the native plot dig and tile build complete it with the expansion token (a tile of the room is passed
    // over by both). Nothing is ever taken from a room.
    //   - A room is known again by its type and its ground. The most tiles it ever had are what it is meant to have; a
    //     room with tiles waiting for the sale of [rooms.captured] is meant to have what the sale leaves.
    //   - A local Treasury (any Treasury but the one nearest the Heart) is restored but not grown; a Lair or Hatchery that
    //     supports a far Guard Room grows to its support size; a Guard Room to [defence.guard_room] tiles.
    //   - No room is completed within safe_distance_tiles of a hostile fighter, and none that lost a tile less than
    //     quiet_ticks ago, so nothing is rebuilt under an attack.
    //   - The keeper holds the whole price of the tiles to add (no free tile is asked for).
    struct UpkeepBox {
        uint16_t x0, y0, x1, y1, tiles;
        uint8_t selling;
    };
    UpkeepBox upkeepBoxes[4096]; // by room tag
    constexpr int upkeepSpan = 40, upkeepSideLimit = 16;
    constexpr unsigned upkeepAttempts = 3, upkeepRetryTicks = 2400;
    enum UpkeepSum { UpkeepGain, UpkeepBad, UpkeepSolid, UpkeepSumCount };
    uint16_t upkeepSums[UpkeepSumCount][(upkeepSpan + 1) * (upkeepSpan + 1)];

    unsigned upkeepSum(UpkeepSum which, int x0, int y0, int x1, int y1) { // window tiles [x0, x1) x [y0, y1)
        const uint16_t *const sum = upkeepSums[which];
        const auto at = [&](int x, int y) { return unsigned(sum[size_t(y) * (upkeepSpan + 1) + size_t(x)]); };
        return at(x1, y1) + at(x0, y0) - at(x0, y1) - at(x1, y0);
    }

    // The tiles a room of the keeper is meant to have by the configuration; 0: it is not grown.
    unsigned upkeepTarget(MyComputerPlayer &computer, const aao::recon::Use &use, const CRoom &room, int heartX,
                          int heartY) {
        const uint8_t type = room.typeId; // the Guard Room too, by its [rooms.size] entry
        if (type >= 32 || !((use.upkeepRooms >> type) & 1)) return 0;
        const bool main = roomNearestHeart(computer, type) == &room;
        if (type == treasuryType && !main) return 0; // a local Treasury keeps its size ([economy.local_treasury])
        if (use.guardRooms && !main && (type == uint8_t(lairType) || type == hatcheryType)) {
            const uint32_t centre = load32(&room.centrePos);
            const int x = int(centre & 0xFFFF), y = int(centre >> 16), reach = int(use.guardSupportDistance) + 1;
            unsigned walked = 0;
            for (CRoom *guard = roomObject(computer.cplayer->roomList); guard && walked < roomWalkLimit;
                 guard = roomObject(guard->playerRoomListNodeY), ++walked) {
                if (guard->typeId != guardRoomType || model::roomDestroyed(*guard)) continue;
                const uint32_t at = load32(&guard->centrePos);
                const int gx = int(at & 0xFFFF), gy = int(at >> 16);
                if (tiles(uint32_t((gx - heartX) * (gx - heartX) + (gy - heartY) * (gy - heartY))) <= use.guardHeartDistance)
                    continue;
                if ((gx - x) * (gx - x) + (gy - y) * (gy - y) <= reach * reach)
                    return type == hatcheryType ? use.guardHatcheryTiles : use.guardLairTiles;
            }
        }
        return use.roomTargetArea[type] ? unsigned(use.roomTargetArea[type]) : unsigned(computer.defaultRoomSize);
    }

    // [rooms.upkeep] required_rooms: the room a requirement (a bit of Use::upkeepRequired) waits for, or 0 when the
    // keeper has it, may not build it (availability 3) or its room order does not hold it. The order is what the first
    // scan of the room selection 004F93B0 reads: the entries +0x4C6..+0x4D4, and the types 16..26 themselves. Bit 30
    // (training_room_or_combat_pit) is met by a Combat Pit, or by a Training Room unless upkeepPreferPit asks for a Combat
    // Pit the keeper may build. The rooms are walked here, not asked of 004C6460 (which draws from the game's random
    // sequence); a destroyed room does not count, as for the selection.
    constexpr unsigned trainingOrPitBit = 30;
    uint8_t requiredRoomWanted(MyComputerPlayer &computer, const aao::recon::Use &use, unsigned bit) {
        const uint8_t *const profile = raw(computer);
        const auto buildable = [&](uint8_t type) {
            if (computer.cplayer->fun_4BAB20(type) != 3) return false;
            if (type >= 16) return true;
            for (unsigned i = 0; i < 15; ++i)
                if (profile[0x4C6 + i] == type) return true;
            return false;
        };
        const auto standing = [&](uint8_t type) {
            unsigned walked = 0;
            for (CRoom *room = roomObject(computer.cplayer->roomList); room && walked < roomWalkLimit;
                 room = roomObject(room->playerRoomListNodeY), ++walked)
                if (room->typeId == type && !model::roomDestroyed(*room)) return true;
            return false;
        };
        if (bit != trainingOrPitBit) return !standing(uint8_t(bit)) && buildable(uint8_t(bit)) ? uint8_t(bit) : 0;
        constexpr uint8_t pit = 16, training = 7;
        if (standing(pit)) return 0;
        const bool pitBuildable = buildable(pit);
        if (use.upkeepPreferPit && pitBuildable) return pit;
        if (standing(training)) return 0;
        return pitBuildable ? pit : buildable(training) ? training : 0;
    }

    bool startRoomUpkeep(MyComputerPlayer &computer, const aao::recon::Use &use) {
        if (!use.memory || !use.validatePlots || taskPhaseOf(computer) != 0) return false;
        Development &development = use.memory->development(computer);
        Development::Upkeep &state = development.upkeep;
        const uint32_t now = computer.world->getGameTick();
        if (state.known && now >= state.tick && now - state.tick < use.upkeepCheckTicks) return false;
        state.known = true;
        state.tick = now;
        if (!use.freeRoomTiles && use.memory->plot(computer).held) return false; // an unfinished plot goes first
        const int width = int(computer.world->cmap.width), height = int(computer.world->cmap.height);
        if (width <= 2 || height <= 2 || width > int(siteSide) || height > int(siteSide)) return false;
        const unsigned tag = computer.cplayer->f0_tagId;

        // 0. required_rooms: the first room a growth waits for (heldBy). Each requirement waits at most
        // upkeepRequiredWaitTicks from the check that first found its room missing; a room that is built, or that the
        // keeper may no longer build, ends its wait, and a requirement that waits for another room starts again.
        uint8_t heldBy = 0;
        for (unsigned bit = 1; bit < 32 && use.upkeepRequired; ++bit) {
            const uint32_t mask = 1u << bit;
            if (!(use.upkeepRequired & mask)) continue;
            const uint8_t wanted = requiredRoomWanted(computer, use, bit);
            if (!wanted) {
                state.requiredMissing &= ~mask;
                state.requiredGivenUp &= ~mask;
                continue;
            }
            if (!(state.requiredMissing & mask) || state.requiredType[bit] != wanted || now < state.requiredSince[bit]) {
                state.requiredMissing |= mask;
                state.requiredGivenUp &= ~mask;
                state.requiredType[bit] = wanted;
                state.requiredSince[bit] = now;
            }
            if (now - state.requiredSince[bit] >= use.upkeepRequiredWaitTicks) {
                if (!(state.requiredGivenUp & mask)) {
                    state.requiredGivenUp |= mask;
                    report(computer, use, "CONSTRUCTION_POLICY", "ROOM_EXPANSION_REQUIREMENT_GIVEN_UP", false, 0,
                        "policy=rooms.upkeep required=%u room=%u waited_ticks=%u limit_ticks=%u", bit, unsigned(wanted),
                        unsigned(now - state.requiredSince[bit]), use.upkeepRequiredWaitTicks);
                }
                continue;
            }
            if (!heldBy) heldBy = wanted;
        }

        // 1. The ground of every room of the keeper, and the rooms with a tile that waits for its sale.
        std::memset(upkeepBoxes, 0, sizeof(upkeepBoxes));
        const aao::recon::Memory::CapturedRooms *captured = nullptr;
        if (use.sellCapturedEnemy || use.sellCapturedNeutral) {
            captured = &use.memory->capturedRooms(computer, unsigned(width), unsigned(height));
            if (!captured->tiles || captured->width != width || captured->height != height) captured = nullptr;
        }
        for (int y = 0; y < height; ++y)
            for (int x = 0; x < width; ++x) {
                const dk2::MyMapElement *const element = mapElementAt(computer.world, uint32_t(x), uint32_t(y));
                const unsigned id = element->_roomIdFFF & 0xFFF;
                if (!id || unsigned(uint16_t(element->_playerIdFFF) & 0xFFF) != tag) continue;
                UpkeepBox &box = upkeepBoxes[id];
                if (!box.tiles) {
                    box.x0 = box.x1 = uint16_t(x);
                    box.y0 = box.y1 = uint16_t(y);
                } else {
                    if (x < box.x0) box.x0 = uint16_t(x);
                    if (x > box.x1) box.x1 = uint16_t(x);
                    if (y > box.y1) box.y1 = uint16_t(y);
                }
                ++box.tiles;
                if (captured && (captured->tiles[size_t(y) * size_t(width) + size_t(x)] & aao::recon::CapturedTile::pending))
                    box.selling = 1;
            }

        for (auto &entry : state.rooms) entry.seen = false;
        int heartX, heartY;
        heartTile(computer, heartX, heartY);
        bool surveyed = false;
        struct Choice {
            bool found = false, restore = false;
            CRoom *room = nullptr;
            Development::Upkeep::Room *entry = nullptr;
            int x = 0, y = 0, width = 0, height = 0;
            unsigned gain = 0, solid = 0, has = 0, meant = 0, target = 0, benefit = 0;
        } best;
        unsigned walked = 0;
        for (CRoom *room = roomObject(computer.cplayer->roomList); room && walked < roomWalkLimit;
             room = roomObject(room->playerRoomListNodeY), ++walked) {
            if (model::roomDestroyed(*room)) continue;
            const unsigned id = model::tag(*room) & 0xFFF;
            const UpkeepBox &box = upkeepBoxes[id];
            const uint8_t type = room->typeId;
            // No Portal, Heart or bridge: the keeper builds none of them as a room of tiles.
            if (!box.tiles || type == 0 || type >= 32 || bridgeRoom(type) || type == 3 || type == 5) continue;

            // 2. The memory of the room.
            Development::Upkeep::Room *entry = nullptr, *spare = nullptr;
            for (auto &candidate : state.rooms) {
                if (!candidate.used) {
                    if (!spare) spare = &candidate;
                    continue;
                }
                if (candidate.seen || candidate.type != type || candidate.x0 > box.x1 || candidate.x1 < box.x0 ||
                    candidate.y0 > box.y1 || candidate.y1 < box.y0)
                    continue;
                entry = &candidate;
                break;
            }
            const auto remember = [&](Development::Upkeep::Room &known) {
                known.x0 = box.x0;
                known.y0 = box.y0;
                known.x1 = box.x1;
                known.y1 = box.y1;
                known.tiles = box.tiles;
                known.lossTick = 0;
                known.selling = false;
            };
            if (!entry && spare) {
                entry = spare;
                *entry = {};
                entry->used = true;
                entry->type = type;
                remember(*entry);
                entry->last = box.tiles;
            }
            bool lost = false;
            if (entry) {
                entry->seen = true;
                if (box.selling) { // the sale decides what the room is meant to have
                    entry->selling = true;
                    entry->last = box.tiles;
                    continue;
                }
                if (entry->selling || box.tiles >= entry->tiles) {
                    remember(*entry);
                } else {
                    if (box.tiles < entry->last || !entry->lossTick) {
                        report(computer, use, "CONSTRUCTION_POLICY", "ROOM_DAMAGED", false, 0,
                            "policy=rooms.upkeep room=%u x=%u y=%u tiles=%u meant_tiles=%u lost_now=%u", unsigned(type),
                            unsigned(box.x0), unsigned(box.y0), unsigned(box.tiles), unsigned(entry->tiles),
                            unsigned(entry->last > box.tiles ? entry->last - box.tiles : 0));
                        entry->lossTick = now ? now : 1;
                    }
                    lost = true;
                }
                entry->last = box.tiles;
            } else if (box.selling) {
                continue;
            }

            // 3. What the room wants: its lost ground back, and the configured plot.
            const bool restore = use.restoreRooms && lost;
            int bx0 = box.x0, by0 = box.y0, bx1 = box.x1, by1 = box.y1;
            if (restore) {
                if (entry->x0 < bx0) bx0 = entry->x0;
                if (entry->y0 < by0) by0 = entry->y0;
                if (entry->x1 > bx1) bx1 = entry->x1;
                if (entry->y1 > by1) by1 = entry->y1;
            }
            const unsigned target = use.expandRooms ? upkeepTarget(computer, use, *room, heartX, heartY) : 0;
            unsigned shortSide = 0, longSide = 0;
            if (target) aao::recon::plotSides(target, shortSide, longSide);
            const int bw = bx1 - bx0 + 1, bh = by1 - by0 + 1;
            const unsigned wantTiles = shortSide * longSide;
            const bool smaller = target && unsigned(box.tiles) < wantTiles;
            const bool narrow = target && unsigned(bw < bh ? bw : bh) < shortSide;
            if (!restore && !smaller && !narrow) continue;
            if (bw > upkeepSideLimit || bh > upkeepSideLimit) continue;
            const auto waits = [&](const char *cause, unsigned need) {
                report(computer, use, "CONSTRUCTION_POLICY", restore ? "ROOM_RESTORE_WAITS" : "ROOM_EXPANSION_WAITS", true,
                    (id << 8) ^ unsigned(cause[0]) ^ (unsigned(cause[1]) << 4),
                    "policy=rooms.upkeep room=%u x=%u y=%u tiles=%u meant_tiles=%u target_tiles=%u cause=%s need=%u money=%d",
                    unsigned(type), unsigned(box.x0), unsigned(box.y0), unsigned(box.tiles),
                    unsigned(entry ? entry->tiles : box.tiles), wantTiles, cause, need, int(computer.cplayer->money));
            };
            if (computer.cplayer->fun_4BAB20(type) != 3) continue; // the keeper may not build this room
            if (!restore && heldBy) { // a growth waits for the required room; a repair never does
                waits("MISSING_ROOMS", heldBy);
                continue;
            }
            if (restore && now - entry->lossTick < use.upkeepQuietTicks) {
                waits("RECENT_LOSS", unsigned(use.upkeepQuietTicks - (now - entry->lossTick)));
                continue;
            }
            if (!surveyed) {
                surveyGuards(computer, use.upkeepSafeTiles);
                surveyed = true;
            }
            bool threatened = false;
            for (int y = by0; y <= by1 && !threatened; ++y)
                for (int x = bx0; x <= bx1 && !threatened; ++x) threatened = guardNearTile(x, y);
            if (threatened) {
                waits("ENEMY_NEAR", use.upkeepSafeTiles);
                continue;
            }

            // A completion that added nothing is tried again after a while, and three times at most.
            if (entry && entry->attempts) {
                if (entry->startTiles != box.tiles) entry->attempts = 0;
                else if (entry->attempts >= upkeepAttempts || now - entry->startTick < upkeepRetryTicks) continue;
            }

            // 4. The rectangles that hold the room, on a window of ground around it.
            const int growW = target && int(longSide) > bw ? int(longSide) - bw : 0;
            const int growH = target && int(longSide) > bh ? int(longSide) - bh : 0;
            const int ox = bx0 - growW, oy = by0 - growH, ww = bw + 2 * growW, wh = bh + 2 * growH;
            if (ww > upkeepSpan || wh > upkeepSpan) continue;
            for (unsigned which = 0; which < UpkeepSumCount; ++which)
                std::memset(upkeepSums[which], 0, (upkeepSpan + 1) * sizeof(uint16_t));
            for (int wy = 0; wy < wh; ++wy) {
                uint16_t row[UpkeepSumCount] = {};
                for (unsigned which = 0; which < UpkeepSumCount; ++which)
                    upkeepSums[which][size_t(wy + 1) * (upkeepSpan + 1)] = 0;
                for (int wx = 0; wx < ww; ++wx) {
                    const int x = ox + wx, y = oy + wy;
                    bool gain = false, bad = true, solid = false;
                    if (x > 0 && y > 0 && x < width - 1 && y < height - 1) {
                        const dk2::MyMapElement *const element = mapElementAt(computer.world, uint32_t(x), uint32_t(y));
                        const unsigned roomId = element->_roomIdFFF & 0xFFF;
                        if (roomId == id && unsigned(uint16_t(element->_playerIdFFF) & 0xFFF) == tag) {
                            bad = false;
                        } else if (plotTileUsable(computer, use, unsigned(type) | 0x80u, x, y)) {
                            // A tile of another room of the type joins the room; a new tile leaves gems their sides.
                            bad = !roomId && type != treasuryType && besideGem(computer, x, y);
                            gain = !roomId && !bad;
                            solid = gain && (terrainFlags(computer, x, y) & 1) != 0;
                        }
                    }
                    row[UpkeepGain] = uint16_t(row[UpkeepGain] + gain);
                    row[UpkeepBad] = uint16_t(row[UpkeepBad] + bad);
                    row[UpkeepSolid] = uint16_t(row[UpkeepSolid] + solid);
                    for (unsigned which = 0; which < UpkeepSumCount; ++which)
                        upkeepSums[which][size_t(wy + 1) * (upkeepSpan + 1) + size_t(wx + 1)] =
                            uint16_t(upkeepSums[which][size_t(wy) * (upkeepSpan + 1) + size_t(wx + 1)] + row[which]);
                }
            }
            const unsigned meant = restore && entry->tiles > wantTiles ? entry->tiles : wantTiles;
            const unsigned missing = meant > box.tiles ? meant - box.tiles : 0;
            const unsigned areaLimit = 2 * wantTiles > unsigned(bw * bh) ? 2 * wantTiles : unsigned(bw * bh);
            Choice own;
            uint32_t ownDistance = 0;
            for (unsigned turned = 0; turned < 2; ++turned) {
                const int sideW = int(turned ? shortSide : longSide), sideH = int(turned ? longSide : shortSide);
                const int maxW = sideW > bw ? sideW : bw, maxH = sideH > bh ? sideH : bh;
                for (int h = bh; h <= maxH; ++h)
                    for (int w = bw; w <= maxW; ++w) {
                        const bool same = w == bw && h == bh;
                        if (unsigned(w * h) > areaLimit) continue;
                        for (int y = by1 - h + 1; y <= by0; ++y)
                            for (int x = bx1 - w + 1; x <= bx0; ++x) {
                                const int wx = x - ox, wy = y - oy;
                                if (wx < 0 || wy < 0 || wx + w > ww || wy + h > wh) continue;
                                const unsigned gain = upkeepSum(UpkeepGain, wx, wy, wx + w, wy + h);
                                if (!gain) continue;
                                // Lost ground that is another's now is waited for; new ground must all be usable.
                                if (upkeepSum(UpkeepBad, wx, wy, wx + w, wy + h) && !(same && restore)) continue;
                                if (!restore && (!insideBuildArea(computer, x, y) ||
                                                 !insideBuildArea(computer, x + w - 1, y + h - 1)))
                                    continue;
                                const unsigned benefit = missing && gain > missing ? missing : gain;
                                const unsigned solid = upkeepSum(UpkeepSolid, wx, wy, wx + w, wy + h);
                                const int dx = 2 * x + w - 1 - 2 * heartX, dy = 2 * y + h - 1 - 2 * heartY;
                                const uint32_t distance = uint32_t(dx * dx + dy * dy);
                                if (own.found) {
                                    if (benefit != own.benefit) {
                                        if (benefit < own.benefit) continue;
                                    } else if (w * h != own.width * own.height) {
                                        if (w * h > own.width * own.height) continue;
                                    } else if (solid != own.solid) {
                                        if (solid > own.solid) continue;
                                    } else if (distance >= ownDistance) {
                                        continue;
                                    }
                                }
                                own.found = true;
                                own.x = x;
                                own.y = y;
                                own.width = w;
                                own.height = h;
                                own.gain = gain;
                                own.solid = solid;
                                own.benefit = benefit;
                                ownDistance = distance;
                            }
                    }
            }
            if (!own.found) {
                waits("NO_GROUND", missing);
                continue;
            }
            const uint32_t price = tilePrice(computer, type) * own.gain;
            if (uint32_t(computer.cplayer->money > 0 ? computer.cplayer->money : 0) < price) {
                waits("GOLD", price);
                continue;
            }
            // Lost ground goes before a room that was never larger; then the larger gain.
            if (best.found && (best.restore != restore ? best.restore : best.benefit >= own.benefit)) continue;
            best = own;
            best.restore = restore;
            best.room = room;
            best.entry = entry;
            best.has = box.tiles;
            best.meant = entry ? entry->tiles : box.tiles;
            best.target = wantTiles;
        }
        for (auto &entry : state.rooms)
            if (entry.used && !entry.seen) entry = {}; // the room is gone: a new one is room planning's
        if (!best.found) return false;

        // 5. The plan, as the site search writes one for a plot without a passage; the expansion token.
        const uint8_t type = best.room->typeId;
        development.watching = false;
        development.joining = false;
        computer.currentRoomToBuild = uint8_t(type | 0x80);
        computer.digRoomAtX = uint16_t(best.x);
        computer.digRoomAtY = uint16_t(best.y);
        computer.digRoomAtCurrentX = uint16_t(best.x);
        computer.digRoomAtCurrentY = uint16_t(best.y);
        store32(&computer.joinPathStartX, uint32_t(best.y) << 16 | uint32_t(best.x));
        store32(&computer.joinPathEndX, uint32_t(best.y) << 16 | uint32_t(best.x));
        computer.digDX = 1;
        computer.digDY = 1;
        computer.innerLoopXOrY = 1;
        computer.maxX = char(best.width);
        computer.maxY = char(best.height);
        computer.squaresTarget = char(best.width * best.height);
        computer.squaresCurrent = 0;
        computer.taskTimeCounter = 0;
        computer.flags = (computer.flags & 0xFCBFFFFF) | 0x800000; // as 004FCE70 after a site: phase 2
        ++(best.restore ? state.restored : state.expanded);
        if (best.entry) {
            best.entry->startTiles = uint16_t(best.has);
            best.entry->startTick = now;
            ++best.entry->attempts;
        }
        developmentRan(computer, use, true);
        report(computer, use, "CONSTRUCTION_POLICY", best.restore ? "ROOM_RESTORE_STARTED" : "ROOM_EXPANSION_STARTED", false, 0,
            "policy=rooms.upkeep room=%u tiles=%u meant_tiles=%u target_tiles=%u x=%d y=%d width=%d height=%d new_tiles=%u "
            "to_dig=%u price=%u money=%d restored=%u expanded=%u", unsigned(type), best.has, best.meant, best.target, best.x,
            best.y, best.width, best.height, best.gain, best.solid, tilePrice(computer, type) * best.gain,
            int(computer.cplayer->money), state.restored, state.expanded);
        return true;
    }
}

namespace {
    // -----------------------------------------------------------------------------------------------------------------
    // [economy.mining_relief]. A gem seam is never mined out, so its marks keep every Imp near it at work, and when the
    // Treasury beside it is full the gold is carried to the next one, however far (on Caverns, seven Imps can haul on a
    // way of about 95 tiles for thousands of ticks, claiming nothing, while the keeper's gold keeps rising). The relief
    // holds while the keeper has reserve_gold and other work waits: a gem with no Treasury that has room within
    // haul_distance_tiles loses its mark and gets none. A gem beside a Treasury with room is always worked.

    // The gold one Treasury tile holds (Obj6F2550 +0x54, the limit the Treasury report of the diagnostics uses).
    uint32_t treasuryTileGold() {
        if (!dk2::g_pObj6F2550) return 0;
        const int32_t gold = int32_t(model::rawDword(dk2::g_pObj6F2550, 0x54));
        return gold > 0 ? uint32_t(gold) : 0;
    }

    // A Treasury of the keeper with room for gold whose centre is within `reach` tiles of the tile. An unknown tile
    // capacity counts as room, so nothing is ever held back for it. `full` counts the Treasuries without room.
    bool treasurySpaceNear(MyComputerPlayer &computer, int x, int y, unsigned reach, unsigned *full = nullptr) {
        const uint32_t perTile = treasuryTileGold();
        if (!perTile) return true;
        bool space = false;
        unsigned walked = 0;
        for (CRoom *room = roomObject(computer.cplayer->roomList); room && walked < roomWalkLimit;
             room = roomObject(room->playerRoomListNodeY), ++walked) {
            if (room->typeId != treasuryType || model::roomDestroyed(*room)) continue;
            if (uint64_t(model::roomGold(*room)) >= uint64_t(perTile) * room->size) {
                if (full) ++*full;
                continue;
            }
            const uint32_t centre = load32(&room->centrePos);
            const int dx = int(centre & 0xFFFF) - x, dy = int(centre >> 16) - y;
            if (uint32_t(dx * dx + dy * dy) <= reach * reach) space = true;
        }
        return space;
    }

    bool miningRelieved(MyComputerPlayer &computer, const aao::recon::Use &use, int x, int y) {
        if (!use.miningRelief || !use.memory || !inMap(computer, x, y) ||
            terrainAt(computer.world, uint32_t(x), uint32_t(y)) != gemTerrain)
            return false;
        if (!use.memory->development(computer).miningRelief.suspended) return false;
        return !treasurySpaceNear(computer, x, y, use.reliefHaulTiles);
    }

    constexpr unsigned reliefQuietChecks = 4;   // checks in a row without other work: the Imps may mine again
    constexpr unsigned reliefReleasePerCheck = 16;

    void judgeMiningRelief(MyComputerPlayer &computer, const aao::recon::Use &use, uint32_t now) {
        Development::MiningRelief &relief = use.memory->development(computer).miningRelief;
        if (relief.known && now >= relief.tick && now - relief.tick < use.reliefCheckTicks) return;
        relief.known = true;
        relief.tick = now;
        // The keeper's dig marks (task list 2): gems far from a Treasury with room, other gems, other digs.
        uint32_t farGems[reliefReleasePerCheck];
        unsigned farCount = 0, gems = 0, farMarks = 0, otherDigs = 0, walked = 0, full = 0;
        treasurySpaceNear(computer, 0, 0, 0, &full);
        dk2::MyTaskStack &tasks = *computer.cplayer->taskStack;
        dk2::MyTask mark;
        if (tasks.getTaskByListHeadIdx(2, reinterpret_cast<char *>(&mark))) {
            do {
                const int x = mark.positionX, y = mark.positionY;
                if (!inMap(computer, x, y)) continue;
                if (terrainAt(computer.world, uint32_t(x), uint32_t(y)) != gemTerrain) {
                    ++otherDigs;
                    continue;
                }
                ++gems;
                if (treasurySpaceNear(computer, x, y, use.reliefHaulTiles)) continue;
                ++farMarks;
                if (farCount < reliefReleasePerCheck) farGems[farCount++] = uint32_t(y) << 16 | uint32_t(x);
            } while (++walked < 500 && tasks.getTaskByIdx(mark.id, &mark));
        }
        const int money = computer.cplayer->money;
        const bool work = taskPhaseOf(computer) != 0 || tasks.numberInTaskList[1] != 0 || otherDigs != 0;
        if (!relief.suspended) {
            if (!farMarks || money < int(use.reliefReserveGold) || !work) return;
            relief.suspended = true;
            relief.sinceTick = now;
            relief.quietChecks = 0;
            relief.released = 0;
            ++relief.suspensions;
            report(computer, use, "ECONOMY_CORRECTION", "MINING_SUSPENDED", false, 0,
                "policy=mining_relief gold=%d reserve_gold=%u gem_marks=%u far_marks=%u haul_tiles=%u full_treasuries=%u "
                "other_digs=%u claims=%u task_phase=%u suspensions=%u", money, use.reliefReserveGold, gems, farMarks,
                use.reliefHaulTiles, full, otherDigs, unsigned(tasks.numberInTaskList[1]), unsigned(taskPhaseOf(computer)),
                relief.suspensions);
        } else {
            relief.quietChecks = work ? 0 : relief.quietChecks + 1;
            const char *const cause = money < int(use.reliefResumeGold) ? "GOLD_LOW"
                : relief.quietChecks >= reliefQuietChecks ? "NO_OTHER_WORK" : nullptr;
            if (cause) {
                relief.suspended = false;
                report(computer, use, "ECONOMY_CORRECTION", "MINING_RESUMED", false, 0,
                    "policy=mining_relief cause=%s gold=%d resume_gold=%u suspended_ticks=%u marks_released=%u", cause, money,
                    use.reliefResumeGold, unsigned(now - relief.sinceTick), relief.released);
                return;
            }
        }
        // The marks are released with the native untag action 0x29, after the walk of the list.
        for (unsigned i = 0; i < farCount; ++i) {
            dk2::GameAction release{};
            release.data1 = farGems[i];
            release.data2 = farGems[i];
            release.data3 = 0;
            release.actionKind = 0x29;
            release.playerTagId = computer.cplayer->f0_tagId;
            computer.world->callActionHandler(&release);
        }
        relief.released += farCount;
        if (farCount)
            report(computer, use, "ECONOMY_CORRECTION", "MINING_MARKS_RELEASED", true, 0,
                "policy=mining_relief released=%u released_total=%u far_marks=%u gold=%d", farCount, relief.released,
                farMarks, money);
    }

    // -----------------------------------------------------------------------------------------------------------------
    // [creatures.imp_relocation]. An Imp looks for work around where it stands, so the Imps of a distant site do not
    // come back for a plot or a route at the other end of the dungeon. While fewer than imps_at_work Imps are within
    // work_distance_tiles of the tile the keeper's task waits at, the hand carries one there: an idle Imp first, else
    // the one farthest away. An Imp that carries gold or a creature, or was sent to a rescue, is left alone.
    constexpr unsigned relocationDropSteps = 6;

    bool relocateImp(MyComputerPlayer &computer, const aao::recon::Use &use, uint32_t now) {
        Development::ImpRelocation &state = use.memory->development(computer).impRelocation;
        if (state.known && now >= state.tick && now - state.tick < use.relocationCheckTicks) return false;
        state.known = true;
        state.tick = now;
        if (model::handCount(*computer.cplayer) != 0) return false;
        const unsigned tag = computer.cplayer->f0_tagId;
        // Where the work waits: the cursor of a plot or a route on a tile still to be dug or claimed, else a dig mark.
        int workX = 0, workY = 0;
        const char *work = nullptr;
        const uint32_t phase = taskPhaseOf(computer);
        if (phase == 2 || phase == 3 || phase == 7) {
            workX = computer.digRoomAtCurrentX;
            workY = computer.digRoomAtCurrentY;
            if (workX > 0 && workY > 0 && workX < int(planSide) && workY < int(planSide) && inMap(computer, workX, workY) &&
                ((terrainFlags(computer, workX, workY) & 1) ||
                 ownerAt(computer.world, uint32_t(workX), uint32_t(workY)) != tag))
                work = phase == 7 ? "route" : "plot";
        }
        // [attack.army] drop_in_sight: the ground towards the front that an army waits for.
        if (!work && use.armyDropInSight) {
            const auto &claim = use.memory->development(computer).frontClaim;
            if (claim.wanted && now >= claim.tick && now - claim.tick < frontClaimTicks &&
                inMap(computer, claim.x, claim.y) && ownerAt(computer.world, claim.x, claim.y) != tag) {
                workX = claim.x;
                workY = claim.y;
                work = "front";
            }
        }
        if (!work) {
            dk2::MyTaskStack &tasks = *computer.cplayer->taskStack;
            dk2::MyTask mark;
            unsigned walked = 0;
            if (tasks.getTaskByListHeadIdx(2, reinterpret_cast<char *>(&mark))) {
                do {
                    const int x = mark.positionX, y = mark.positionY;
                    if (x <= 0 || y <= 0 || x >= int(planSide) || y >= int(planSide) || !inMap(computer, x, y)) continue;
                    const uint8_t terrain = terrainAt(computer.world, uint32_t(x), uint32_t(y));
                    if (terrain == gemTerrain || terrain == finiteGoldTerrain) continue;
                    workX = x;
                    workY = y;
                    work = "dig_mark";
                    break;
                } while (++walked < 500 && tasks.getTaskByIdx(mark.id, &mark));
            }
        }
        if (!work) return false;

        const Rescue *const rescue = use.rescue ? &use.memory->rescueState(computer) : nullptr;
        const int reach = int(use.relocationWorkTiles);
        CCreature *imp = nullptr;
        uint64_t best = 0;
        unsigned imps = 0, atWork = 0, walked = 0, busy = 0;
        for (CCreature *creature = model::firstCreature(*computer.cplayer); creature && walked < armyCreatureWalk;
             creature = model::nextOwned(*creature), ++walked) {
            if (!model::isWorker(*model::definition(*creature)) || model::health(*creature) <= 0) continue;
            ++imps;
            const dk2::Vec3i &at = model::position(*creature);
            const int dx = (at.x >> 12) - workX, dy = (at.y >> 12) - workY;
            if (dx * dx + dy * dy <= reach * reach) {
                ++atWork;
                continue;
            }
            bool sent = false;
            for (unsigned i = 0; rescue && i < Rescue::slots && !sent; ++i)
                sent = rescue->sent[i].imp == model::tag(*creature) && now - rescue->sent[i].tick < use.rescueRetryTicks;
            if (sent || model::draggedThing(*creature) != 0 || creature->goldHeld > 0 ||
                (model::workerJob(*creature) == model::workerDragJob && !model::workerIdle(*creature))) {
                ++busy;
                continue;
            }
            // The pick-up tests of every creature move.
            if (heldByAntiThrash(computer, *creature)) continue;
            if (computer.cplayer->hasThingInHand(int16_t(model::tag(*creature)))) continue;
            if (model::stateId(*creature) == model::stateDropped || creature->fun_48F350()) continue;
            if (model::stateKind(model::stateId(*creature)) == stateKindNeverMoved) continue;
            if (!creature->_belongsTo(int16_t(computer.cplayer->f0_tagId))) continue;
            const uint64_t rank = uint64_t(dx * dx + dy * dy) + (model::workerIdle(*creature) ? uint64_t(1) << 40 : 0);
            if (imp && rank <= best) continue;
            imp = creature;
            best = rank;
        }
        if (atWork >= use.relocationImpsAtWork) return false;
        const auto waits = [&](const char *cause) {
            report(computer, use, "CREATURE_POLICY", "IMP_RELOCATION_WAITS", true, unsigned(cause[0]) << 8 | unsigned(cause[3]),
                "policy=imp_relocation cause=%s work=%s x=%d y=%d imps=%u imps_at_work=%u wanted=%u busy=%u", cause, work,
                workX, workY, imps, atWork, use.relocationImpsAtWork, busy);
            return false;
        };
        if (!imp) return waits("NO_IMP_TO_LIFT");
        int dropX = 0, dropY = 0;
        unsigned steps = 0;
        if (!rescueDrop(computer, workX, workY, relocationDropSteps, dropX, dropY, steps)) return waits("NO_GROUND_AT_WORK");
        surveyGuards(computer, relocationDropSteps);
        if (guardNearTile(dropX, dropY)) return waits("ENEMY_NEAR");
        const dk2::Vec3i &from = model::position(*imp);
        const int fromX = from.x >> 12, fromY = from.y >> 12;
        const bool idle = model::workerIdle(*imp);
        const bool dropped = carry(computer, *imp, tilePoint(dropX, dropY));
        state.moved += dropped;
        report(computer, use, "CREATURE_POLICY", "IMP_RELOCATED", false, 0,
            "policy=imp_relocation imp=%u imp_idle=%u dropped=%u work=%s work_x=%d work_y=%d x=%d y=%d from_x=%d from_y=%d "
            "distance=%u imps=%u imps_at_work=%u wanted=%u moved=%u", unsigned(model::tag(*imp)), unsigned(idle),
            unsigned(dropped), work, workX, workY, dropX, dropY, fromX, fromY,
            tiles(uint32_t((fromX - workX) * (fromX - workX) + (fromY - workY) * (fromY - workY))), imps, atWork,
            use.relocationImpsAtWork, state.moved);
        return true;
    }
}

namespace {
    // -----------------------------------------------------------------------------------------------------------------
    // Trapped Imps (part of [creatures.imp_relocation]). An Imp sometimes stays inside a newly built Combat Pit or
    // Prison for the rest of the match. An Imp that stays in such a room is taken with the hand and put on open ground
    // of the keeper, for these two rooms only:
    //   - every trappedLookTicks the keeper's Imps are looked at; one standing in a Combat Pit or a Prison of the keeper
    //     is remembered with the room, and forgotten as soon as a look finds it elsewhere (it can leave by itself);
    //   - an Imp found in the same room at every look for trappedTicks is taken and dropped on the nearest ground of
    //     the keeper outside every room (a walk of at most trappedDropSteps over ground that is not solid);
    //   - an Imp that drags a creature, fights an enemy or cannot be taken now is left; after trappedAttempts releases
    //     the same Imp is left alone for trappedHoldTicks, so that no pick-up loop arises.
    // The values (600, 2 and 1800 ticks) are constants of this rule, not entries.
    constexpr unsigned trappedLookTicks = 60, trappedTicks = 600, trappedHoldTicks = 1800, trappedAttempts = 2;
    constexpr unsigned trappedDropSteps = 10;
    constexpr uint8_t trapPrisonType = 11, trapCombatPitType = 16;

    bool openGroundNear(MyComputerPlayer &computer, int fromX, int fromY, unsigned limit, int &dropX, int &dropY) {
        static uint16_t queue[planTileLimit];
        static uint16_t seen[planTileLimit];
        std::memset(seen, 0, sizeof(seen));
        if (fromX < 0 || fromY < 0 || fromX >= int(planSide) || fromY >= int(planSide)) return false;
        static constexpr int moves[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
        const unsigned tag = computer.cplayer->f0_tagId;
        unsigned head = 0, tail = 0;
        seen[fromY * int(planSide) + fromX] = 1;
        queue[tail++] = uint16_t(fromY * int(planSide) + fromX);
        while (head < tail) {
            const int index = queue[head++];
            const int x = index % int(planSide), y = index / int(planSide);
            const unsigned taken = seen[index];
            if (ownerAt(computer.world, uint32_t(x), uint32_t(y)) == tag && !(terrainFlags(computer, x, y) & 0x181) &&
                !roomOn(computer, x, y)) {
                dropX = x;
                dropY = y;
                return true;
            }
            if (taken >= limit + 1) continue; // the walk's reach
            for (const auto &move : moves) {
                const int nx = x + move[0], ny = y + move[1];
                if (nx < 0 || ny < 0 || nx >= int(planSide) || ny >= int(planSide) || !inMap(computer, nx, ny)) continue;
                const int next = ny * int(planSide) + nx;
                if (seen[next] || (terrainFlags(computer, nx, ny) & 0x101)) continue;
                seen[next] = uint16_t(taken + 1);
                queue[tail++] = uint16_t(next);
            }
        }
        return false;
    }

    bool releaseTrappedImp(MyComputerPlayer &computer, const aao::recon::Use &use, uint32_t now) {
        using Trapped = Development::TrappedImps;
        Trapped &state = use.memory->development(computer).trappedImps;
        if (state.known && now >= state.tick && now - state.tick < trappedLookTicks) return false;
        if (state.known && now < state.tick) state = {}; // another match's
        state.known = true;
        state.tick = now;
        const unsigned tag = computer.cplayer->f0_tagId;
        CCreature *chosen = nullptr;
        Trapped::Entry *chosenEntry = nullptr;
        const CRoom *chosenRoom = nullptr;
        unsigned walked = 0;
        for (CCreature *creature = model::firstCreature(*computer.cplayer); creature && walked < armyCreatureWalk;
             creature = model::nextOwned(*creature), ++walked) {
            if (!model::isWorker(*model::definition(*creature)) || model::health(*creature) <= 0) continue;
            if (model::stateFlags(*creature) & model::flagNeverPicked) continue;
            const dk2::Vec3i &at = model::position(*creature);
            const int x = at.x >> 12, y = at.y >> 12;
            if (x <= 0 || y <= 0 || x >= int(planSide) || y >= int(planSide) || !inMap(computer, x, y)) continue;
            const CRoom *const room = roomOn(computer, x, y);
            if (!room || (room->typeId != trapPrisonType && room->typeId != trapCombatPitType) ||
                ownerAt(computer.world, uint32_t(x), uint32_t(y)) != tag)
                continue;
            const uint16_t imp = model::tag(*creature), roomTag = uint16_t(room->f0_tagId);
            Trapped::Entry *entry = nullptr, *spare = nullptr;
            for (auto &candidate : state.entries) {
                if (candidate.imp == imp) entry = &candidate;
                else if (!candidate.imp && !spare) spare = &candidate;
            }
            if (!entry) {
                if (!spare) continue;
                entry = spare;
                *entry = {};
                entry->imp = imp;
            }
            if (entry->room != roomTag) { // first seen here
                entry->room = roomTag;
                entry->since = now;
            }
            entry->seen = now;
            if (chosen || now - entry->since < trappedTicks || now < entry->hold) continue;
            if (model::draggedThing(*creature) != 0 || combatState(computer, *creature, use) == Combat::Hostile) continue;
            if (computer.cplayer->hasThingInHand(int16_t(imp))) continue;
            if (model::stateId(*creature) == model::stateDropped || creature->fun_48F350()) continue;
            if (!creature->_belongsTo(int16_t(tag))) continue;
            chosen = creature;
            chosenEntry = entry;
            chosenRoom = room;
        }
        for (auto &entry : state.entries) // an Imp this look did not find in such a room has left it
            if (entry.imp && entry.seen != now && now >= entry.hold) entry = {};
        if (!chosen || model::handCount(*computer.cplayer) != 0) return false;
        const dk2::Vec3i &from = model::position(*chosen);
        const int fromX = from.x >> 12, fromY = from.y >> 12;
        const unsigned inside = now - chosenEntry->since;
        int dropX = 0, dropY = 0;
        if (!openGroundNear(computer, fromX, fromY, trappedDropSteps, dropX, dropY)) {
            report(computer, use, "CREATURE_POLICY", "TRAPPED_IMP_WAITS", true, chosenEntry->imp,
                "policy=imp_relocation cause=NO_OPEN_GROUND imp=%u room=%s x=%d y=%d ticks_inside=%u",
                unsigned(chosenEntry->imp), chosenRoom->typeId == trapPrisonType ? "prison" : "combat_pit", fromX, fromY,
                inside);
            chosenEntry->since = now; // looked for again after another full period
            return false;
        }
        const uint16_t imp = chosenEntry->imp;
        const bool dropped = carry(computer, *chosen, tilePoint(dropX, dropY));
        state.released += dropped;
        ++chosenEntry->attempts;
        chosenEntry->since = now;
        chosenEntry->room = 0; // it is watched afresh wherever the next look finds it
        if (chosenEntry->attempts >= trappedAttempts) {
            chosenEntry->attempts = 0;
            chosenEntry->hold = now + trappedHoldTicks;
        }
        report(computer, use, "CREATURE_POLICY", "TRAPPED_IMP_RELEASED", false, 0,
            "policy=imp_relocation imp=%u dropped=%u room=%s from_x=%d from_y=%d x=%d y=%d ticks_inside=%u attempts=%u "
            "hold_ticks=%u released=%u", unsigned(imp), unsigned(dropped),
            chosenRoom->typeId == trapPrisonType ? "prison" : "combat_pit", fromX, fromY, dropX, dropY, inside,
            unsigned(chosenEntry->attempts), chosenEntry->hold > now ? unsigned(chosenEntry->hold - now) : 0u,
            state.released);
        return true;
    }
}

// See the header.
char aao::recon::manageWorkforce(MyComputerPlayer &computer, char actionsLeft, const Use &use) {
    if (!use.memory || (!use.miningRelief && !use.impRelocation)) return actionsLeft;
    const uint32_t now = computer.world->getGameTick();
    if (use.miningRelief) judgeMiningRelief(computer, use, now);
    if (!use.impRelocation || actionsLeft <= 0) return actionsLeft;
    if (releaseTrappedImp(computer, use, now)) return char(actionsLeft - 1); // a trapped Imp released
    return relocateImp(computer, use, now) ? char(actionsLeft - 1) : actionsLeft;
}

namespace {
    // -----------------------------------------------------------------------------------------------------------------
    // [creatures.welfare]. The engine lets a creature see to its needs itself (the needs routine 00477C20:
    // food when its hunger need has reached its fill, pay while it is owed, every few ticks and only while it is not
    // "busy"), and its anger grows while a need lasts (00478D00); an angry creature leaves. A creature the hand has
    // just dropped is busy for five seconds, and the drop gives it the job of the room, so a keeper that keeps lifting a
    // creature into training keeps it from its food and its pay. Nothing in the original keeper reads the needs.
    //   - The hold: a creature that is hungry or owed pay, or on its way to food or pay, is passed over by the training
    //     moves, the job moves and the research policy, as long as the remedy exists and for at most hold_limit_ticks.
    //   - The hand: a creature whose need has lasted need_ticks is carried into a Hatchery of the keeper that has food,
    //     or onto a Treasury of the keeper that holds gold. The engine's drop then starts the eating (state 92) or the
    //     taking of the pay (188, 189) there, by its own rules, with the keeper's own chickens and gold.
    //   - A creature that eats, sleeps or takes its pay (state kind 7) is never lifted, as in every native move; one that
    //     fights an enemy, answers the Call to Arms or belongs to an operation or the army neither.
    enum WelfareNeed : uint8_t { NeedNone, NeedHungry, NeedUnpaid, NeedLeaving };

    WelfareNeed needOf(const CCreature &creature) {
        const bool unpaid = model::payOwed(creature) != 0;
        const bool hungry = model::hungerFill(*model::definition(creature)) != 0 && model::hungerNeed(creature) != 0;
        if (unpaid && hungry)
            return model::angerBucket(creature, model::angerNoPay) > model::angerBucket(creature, model::angerHunger)
                ? NeedUnpaid : NeedHungry;
        return unpaid ? NeedUnpaid : hungry ? NeedHungry : NeedNone;
    }

    const char *needName(unsigned need) {
        return need == NeedHungry ? "hungry" : need == NeedUnpaid ? "unpaid" : need == NeedLeaving ? "leaving" : "none";
    }

    // The keeper's room for a need nearest to the point: a Hatchery with food; a Treasury that holds gold, else its
    // Heart when that holds gold (the rooms the pay state 187 takes, 00472390).
    CRoom *remedyRoom(MyComputerPlayer &computer, WelfareNeed need, int x, int y) {
        if (need != NeedHungry && need != NeedUnpaid) return nullptr;
        CRoom *nearest = nullptr, *heart = nullptr;
        uint32_t best = 0;
        unsigned walked = 0;
        for (CRoom *room = roomObject(computer.cplayer->roomList); room && walked < roomWalkLimit;
             room = roomObject(room->playerRoomListNodeY), ++walked) {
            if (model::roomDestroyed(*room)) continue;
            if (need == NeedHungry) {
                if (room->typeId != hatcheryType || !model::hatcheryHasFood(*room)) continue;
            } else {
                if (room->typeId == 5 && model::roomGold(*room) != 0) heart = room;
                if (room->typeId != treasuryType || model::roomGold(*room) == 0) continue;
            }
            const uint32_t centre = load32(&room->centrePos);
            const int dx = int(centre & 0xFFFF) - x, dy = int(centre >> 16) - y;
            const uint32_t distance = uint32_t(dx * dx + dy * dy);
            if (nearest && distance >= best) continue;
            nearest = room;
            best = distance;
        }
        return nearest ? nearest : heart;
    }

    // A tile of the room, the nearest to its centre.
    bool roomTileOf(MyComputerPlayer &computer, const CRoom &room, int &x, int &y) {
        const uint32_t centre = load32(&room.centrePos);
        const int cx = int(centre & 0xFFFF), cy = int(centre >> 16);
        const unsigned id = model::tag(room) & 0xFFF;
        bool found = false;
        int best = 0;
        for (int dy = -8; dy <= 8; ++dy)
            for (int dx = -8; dx <= 8; ++dx) {
                if (!inMap(computer, cx + dx, cy + dy) || (found && dx * dx + dy * dy >= best)) continue;
                if ((mapElementAt(computer.world, uint32_t(cx + dx), uint32_t(cy + dy))->_roomIdFFF & 0xFFF) != id) continue;
                found = true;
                best = dx * dx + dy * dy;
                x = cx + dx;
                y = cy + dy;
            }
        return found;
    }

    Development::Welfare::Creature *welfareEntry(Development::Welfare &welfare, uint16_t tag) {
        for (auto &entry : welfare.creatures)
            if (entry.tag == tag) return &entry;
        return nullptr;
    }

    bool onWayToNeed(const CCreature &creature) {
        const uint32_t group = model::stateGroup(model::state(creature));
        return group == model::eatStateGroup || group == model::payStateGroup;
    }

    bool heldForWelfare(MyComputerPlayer &computer, const CCreature &creature, const aao::recon::Use &use) {
        if (!use.welfareHold || !use.memory || model::isWorker(*model::definition(creature))) return false;
        const WelfareNeed need = needOf(creature);
        const bool walking = onWayToNeed(creature);
        if (need == NeedNone && !walking) return false;
        const dk2::Vec3i &at = model::position(creature);
        if (!walking && !remedyRoom(computer, need, at.x >> 12, at.y >> 12)) return false; // nothing to wait for
        Development::Welfare &welfare = use.memory->development(computer).welfare;
        const uint32_t now = computer.world->getGameTick();
        if (const auto *const entry = welfareEntry(welfare, model::tag(creature)))
            if (now >= entry->since && now - entry->since >= use.welfareHoldLimitTicks) return false;
        ++welfare.held;
        report(computer, use, "CREATURE_POLICY", "WELFARE_HELD", true, model::tag(creature),
            "policy=creatures.welfare creature=%u creature_type=%u level=%u need=%s on_way=%u mood=%u hunger=%u owed=%u "
            "state=%u", unsigned(model::tag(creature)), unsigned(creature.typeId), unsigned(model::level(creature)),
            needName(need), unsigned(walking), unsigned(model::mood(creature)), unsigned(model::hungerNeed(creature)),
            unsigned(model::payOwed(creature)), unsigned(model::stateId(creature)));
        return true;
    }

    // The hand may take the creature for its need now.
    bool welfareLiftable(MyComputerPlayer &computer, CCreature &creature, const aao::recon::Use &use) {
        if (combatEngaged(combatState(computer, creature, use)) || armyNeeds(computer, use, creature)) return false;
        if (heldByAntiThrash(computer, creature)) return false;
        if (model::stateKind(model::stateId(creature)) == stateKindNeverMoved) return false;
        if (computer.cplayer->hasThingInHand(int16_t(model::tag(creature)))) return false;
        if (model::stateId(creature) == model::stateDropped || creature.fun_48F350()) return false;
        return creature._belongsTo(int16_t(computer.cplayer->f0_tagId)) != 0;
    }

    bool carryToRemedy(MyComputerPlayer &computer, CCreature &creature, const CRoom &room, int &x, int &y) {
        if (!roomTileOf(computer, room, x, y)) return false;
        return carry(computer, creature, tilePoint(x, y));
    }

    // [creatures.welfare] keep_angry_with_remedy: the creature of message 18 instead of its disposal 004F9520.
    bool angryRemedy(MyComputerPlayer &computer, uint16_t tag, const aao::recon::Use &use) {
        CCreature *const creature = model::creature(tag);
        if (!creature || model::thingType(*creature) != model::thingIsCreature ||
            model::owner(*creature) != computer.cplayer->f0_tagId || model::isWorker(*model::definition(*creature)))
            return false;
        const unsigned grievance = model::greatestAnger(*creature);
        const WelfareNeed need = grievance == model::angerHunger && model::hungerNeed(*creature) != 0 ? NeedHungry
            : grievance == model::angerNoPay && model::payOwed(*creature) != 0 ? NeedUnpaid : NeedNone;
        const dk2::Vec3i &at = model::position(*creature);
        CRoom *const room = need == NeedNone ? nullptr : remedyRoom(computer, need, at.x >> 12, at.y >> 12);
        int x = 0, y = 0;
        const bool carried = room && model::handCount(*computer.cplayer) == 0 &&
            welfareLiftable(computer, *creature, use) && carryToRemedy(computer, *creature, *room, x, y);
        report(computer, use, "CREATURE_POLICY", carried ? "ANGRY_CREATURE_TO_REMEDY" : "ANGRY_CREATURE_DISPOSAL", false, 0,
            "policy=creatures.welfare creature=%u creature_type=%u level=%u grievance=%u need=%s remedy_room=%u x=%d y=%d "
            "hunger=%u owed=%u pay_attempts=%u", unsigned(tag), unsigned(creature->typeId), unsigned(model::level(*creature)),
            grievance, needName(need), room ? unsigned(room->typeId) : 0u, x, y, unsigned(model::hungerNeed(*creature)),
            unsigned(model::payOwed(*creature)), unsigned(model::payAttempts(*creature)));
        if (carried) {
            Development::Welfare &welfare = use.memory->development(computer).welfare;
            ++(need == NeedHungry ? welfare.carriedHungry : welfare.carriedUnpaid);
        }
        return carried;
    }
}

// See the header.
char aao::recon::tendCreatures(MyComputerPlayer &computer, char actionsLeft, const Use &use) {
    if (!use.welfare || !use.memory) return actionsLeft;
    Development::Welfare &welfare = use.memory->development(computer).welfare;
    const uint32_t now = computer.world->getGameTick();
    if (welfare.known && now >= welfare.tick && now - welfare.tick < use.welfareCheckTicks) return actionsLeft;
    welfare.known = true;
    welfare.tick = now;

    // 1. The needs of the keeper's creatures, into the memory.
    unsigned walked = 0, hungry = 0, unpaid = 0, unhappy = 0, angry = 0, creatures = 0;
    for (CCreature *creature = model::firstCreature(*computer.cplayer); creature && walked < armyCreatureWalk;
         creature = model::nextOwned(*creature), ++walked) {
        if (model::isWorker(*model::definition(*creature)) || model::health(*creature) <= 0) continue;
        if (model::stateFlags(*creature) & model::flagNeverPicked) continue;
        ++creatures;
        const uint16_t tag = model::tag(*creature);
        const bool leaving = (model::stateFlags(*creature) & model::flagLeaving) != 0;
        const WelfareNeed need = leaving ? NeedLeaving : needOf(*creature);
        const uint32_t mood = model::mood(*creature);
        unhappy += mood == 1;
        angry += mood >= 2;
        hungry += need == NeedHungry;
        unpaid += need == NeedUnpaid;
        Development::Welfare::Creature *entry = welfareEntry(welfare, tag);
        if (need == NeedNone) {
            if (entry) {
                ++welfare.satisfied;
                if (entry->carried)
                    report(computer, use, "CREATURE_POLICY", "WELFARE_SATISFIED", false, 0,
                        "policy=creatures.welfare creature=%u creature_type=%u need=%s need_ticks=%u after_carry_ticks=%u "
                        "mood=%u", unsigned(tag), unsigned(creature->typeId), needName(entry->need),
                        unsigned(now - entry->since), unsigned(now - entry->carried), unsigned(mood));
                *entry = {};
            }
            continue;
        }
        if (!entry) {
            Development::Welfare::Creature *spare = nullptr;
            for (auto &slot : welfare.creatures)
                if (!slot.tag && !spare) spare = &slot;
            if (!spare) continue; // more needy creatures than slots: the others are seen at a later look
            entry = spare;
            *entry = {};
            entry->tag = tag;
            entry->need = need;
            entry->since = now;
        } else if (entry->need != need || now < entry->since) {
            entry->need = need;
            entry->since = now;
            entry->carried = 0;
            entry->reported = false;
        }
        entry->seen = now;
        if (need == NeedLeaving && !entry->reported) { // once: why it goes
            entry->reported = true;
            ++welfare.left;
            report(computer, use, "CREATURE_POLICY", "CREATURE_LEAVING", false, 0,
                "policy=creatures.welfare creature=%u creature_type=%u level=%u mood=%u grievance=%u anger_hunger=%d "
                "anger_no_lair=%d anger_no_pay=%d hunger=%u owed=%u pay_attempts=%u left=%u", unsigned(tag),
                unsigned(creature->typeId), unsigned(model::level(*creature)), unsigned(mood),
                model::greatestAnger(*creature), model::angerBucket(*creature, model::angerHunger),
                model::angerBucket(*creature, model::angerNoLair), model::angerBucket(*creature, model::angerNoPay),
                unsigned(model::hungerNeed(*creature)), unsigned(model::payOwed(*creature)),
                unsigned(model::payAttempts(*creature)), welfare.left);
        }
    }
    for (auto &entry : welfare.creatures)
        if (entry.tag && entry.seen != now) entry = {}; // gone, unconscious or captured

    // 2. One creature whose need has lasted is carried to its remedy: the angriest first, then the longest need.
    if (actionsLeft <= 0 || model::handCount(*computer.cplayer) != 0 || (!use.welfareFeed && !use.welfarePay))
        return actionsLeft;
    CCreature *chosen = nullptr;
    Development::Welfare::Creature *chosenEntry = nullptr;
    CRoom *chosenRoom = nullptr;
    uint64_t best = 0;
    unsigned waiting = 0, noRemedy = 0;
    for (auto &entry : welfare.creatures) {
        if (!entry.tag || entry.need == NeedLeaving) continue;
        if (entry.need == NeedHungry ? !use.welfareFeed : !use.welfarePay) continue;
        if (now - entry.since < use.welfareNeedTicks) continue;
        if (entry.carried && now - entry.carried < 2 * use.welfareNeedTicks) continue; // the last carry has its time
        CCreature *const creature = model::creature(entry.tag);
        if (!creature) continue;
        ++waiting;
        // One that is on its way by itself is given twice the time.
        if (onWayToNeed(*creature) && now - entry.since < 2 * use.welfareNeedTicks) continue;
        const dk2::Vec3i &at = model::position(*creature);
        CRoom *const room = remedyRoom(computer, WelfareNeed(entry.need), at.x >> 12, at.y >> 12);
        if (!room) {
            ++noRemedy;
            continue;
        }
        if (roomOn(computer, at.x >> 12, at.y >> 12) == room) continue; // it stands there already
        if (!welfareLiftable(computer, *creature, use)) continue;
        const uint64_t rank = uint64_t(model::mood(*creature)) << 40 | uint64_t(now - entry.since);
        if (chosen && rank <= best) continue;
        chosen = creature;
        chosenEntry = &entry;
        chosenRoom = room;
        best = rank;
    }
    if (!chosen) {
        if (noRemedy)
            report(computer, use, "CREATURE_POLICY", "WELFARE_NO_REMEDY", true, 0,
                "policy=creatures.welfare creatures=%u hungry=%u unpaid=%u unhappy=%u angry=%u without_remedy=%u gold=%d",
                creatures, hungry, unpaid, unhappy, angry, noRemedy, int(computer.cplayer->money));
        return actionsLeft;
    }
    int x = 0, y = 0;
    const dk2::Vec3i &from = model::position(*chosen);
    const int fromX = from.x >> 12, fromY = from.y >> 12;
    const uint32_t stateBefore = model::stateId(*chosen);
    const bool dropped = carryToRemedy(computer, *chosen, *chosenRoom, x, y);
    chosenEntry->carried = now ? now : 1;
    if (dropped) ++(chosenEntry->need == NeedHungry ? welfare.carriedHungry : welfare.carriedUnpaid);
    report(computer, use, "CREATURE_POLICY", "WELFARE_CARRIED", false, 0,
        "policy=creatures.welfare creature=%u creature_type=%u level=%u need=%s need_ticks=%u mood=%u hunger=%u owed=%u "
        "pay_attempts=%u state=%u dropped=%u room=%u x=%d y=%d from_x=%d from_y=%d waiting=%u fed=%u paid=%u",
        unsigned(model::tag(*chosen)), unsigned(chosen->typeId), unsigned(model::level(*chosen)),
        needName(chosenEntry->need), unsigned(now - chosenEntry->since), unsigned(model::mood(*chosen)),
        unsigned(model::hungerNeed(*chosen)), unsigned(model::payOwed(*chosen)), unsigned(model::payAttempts(*chosen)),
        unsigned(stateBefore), unsigned(dropped), unsigned(chosenRoom->typeId), x, y, fromX, fromY, waiting,
        welfare.carriedHungry, welfare.carriedUnpaid);
    return char(actionsLeft - 1);
}

// Created and maintained by GeroyAnekdotov.
// Copyright (c) 2026 GeroyAnekdotov.
#pragma once

// AAO native AI reconstruction: functions of the original DK2 1.7 computer player (ComputerPlayer.cpp, pinned GOG
// DKII-DX.exe) reconstructed as C++ source.
//
// Room selection, planning and gold search:
//
//   room selection       004F93B0   roomSelection
//   room planning        004FC690   roomPlanning
//   room site selection  004FCE70   roomSiteSelection, with its site search 005012A0 (roomSiteSearch)
//   gold search          004FD590   goldSearch
//
// Construction:
//
//   room plot dig        004FD030   roomPlotDig      (task phase 2)
//   room tile build      004FD2B0   roomTileBuild    (task phase 3)
//
// Construction (both are callees of room planning 004FC690 and take effect only while roomPlanning is on, because the
// original planning always calls the original callees):
//
//   room expansion       004FBE00   roomExpansion
//   claim route tile     004FC3B0   claimRouteTile   (nearest own tile on the ring of a square around a tile)
//
// Construction, messages:
//
//   message handling     004FA400   messageHandling  (the keeper's retained messages; called by the tick)
//   gold untag           004FA7C0   goldUntag        (called by the message handler only, for message type 42; takes
//                                                     effect only while messageHandling is on)
//
// Economy:
//
//   gold route start     004FD660   goldRouteStart   (task phase 5; called by the tick)
//   gold seam dig        004FD750   goldSeamDig      (task phase 6; called by the tick)
//   gold deposit scan    00501C10   goldDepositScan  (called by room planning 004FC690 and gold search 004FD590 only;
//                                                     takes effect only while one of those is reconstructed)
//
// Economy, routes:
//
//   route dig            004FDC50   routeDig         (task phase 7; called by the tick)
//   enemy land test      004FDB90   enemyLandTest    (called by the route dig only; takes effect only while routeDig is
//                                                     on)
//
// Creature development (on the shared creature model, native_ai_model.h):
//
//   army readiness       004FAB10   armyReadiness    (called by the tick; with the native level grant 0048B120)
//   training moves       004FF5C0   trainingMoves    (called by the tick when the army is not ready)
//
// The readiness test has two more callers: the attack planner 004FAEF0, whose original calls the original 004FAB10 and
// whose reconstruction calls it under the native policy (plannerCallees), and the job test 00502EF0, whose
// reconstruction calls checkArmyReadiness with the same Use. The level grant inside the reconstructed readiness test
// is a behaviour control (Use::levelGrant, [advantages] level_grant): on by default, as the original always makes it.
//
// Creature development, jobs:
//
//   job moves            00503690   jobMoves         (called by the tick: drops the creature in the hand at a room of
//                                                     one of its jobs; lifts idle workers whose job room exists)
//   research job test    00502E90   researchJobTest  (job 3 of the job table 006ED490; reached only through the table)
//   training job test    00502EF0   trainingJobTest  (job 4 of the job table; the negation of the readiness test)
//   researcher room      004FA8D0   researcherRoom   (called by the tick and by the research job test: at the portal
//                                                     cap, drops the least valuable non-researcher on a portal)
//
// The job table is original data and is not changed. The reconstructed job moves read the test's member function
// pointer from the table as the original does; where the pointer names 00502E90 or 00502EF0 they call that test's
// dispatcher (which runs the original through Flame's declaration, the same entry, or the reconstruction), and any
// other pointer (004B4C20, 00484940: engine code) they call through the pointer. The original job moves always reach
// the original tests, so a job test's entry acts only while job_moves is reconstructed. The researcher room's entry
// acts at the tick and inside the reconstructed research job test; the original attack planner 004FAEF0 calls the
// original 004FA8D0, its reconstruction the one its entry chooses, under the native policy.
//
// Creature development, angry creatures, specials and prisoners:
//
//   angry creature disposal 004F9520 angryCreatureDisposal (called by the message handler for message 18 when flag
//                                                     0x20000 of +0x4B6 is set: drops the creature on a Temple slab,
//                                                     else at a Temple, Portal or Hero Portal)
//   specials             00500520   specials         (called by the tick: activates one special object of the keeper
//                                                     on its own land through action 0x58)
//   prisoner moves       005006D0   prisonerMoves    (called by the tick: moves one prisoner by the prisoner handling)
//
// The disposal's entry acts inside the reconstructed message handler only; the original handler calls the original
// 004F9520. The prisoner handling (+0x4B6 bits 28 and 29) is a profile field the loader writes and 005006D0 reads in
// place; its behaviour entry ([creatures] prisoner_action) writes the field, so it acts on both implementations.
//
// Creature development, the wounded:
//
//   wounded retreat      004FF260   woundedRetreat   (called by the tick: lifts wounded creatures of the keeper and drops
//                                                     them at a Lair, else at the Heart; needs a Dungeon Heart room)
//
// It reads two profile fields in place that are behaviour entries already: the retreat percentage +0x4C4 ([defence]
// retreat_health) and the skill level +0x4B2 bits 19 to 22 ([attack] minimum_creature_level). Both entries write the
// field, so they act on the original and on the reconstruction alike.
//
// The route dig's line walker 00502230 (and its wall-following side chooser 005027D0) stays native: the reconstructed
// route dig calls the original function. Its navigation query 00452970 is engine code, called at its image address.
//
// The message handler's reaction callee 004F9710 stays native: the reconstructed handler calls the original function.
// 004F9520 goes through disposeOfAngryCreature, 004F9B90 and 004FA000 through readPositionThreat and
// readRoomThreat. Its room selection calls (004F93B0) go through selectRoom.
//
// Each reconstruction is a translation of the original machine code, instruction by instruction: the same reads and
// writes of the keeper state, the same engine calls with the same arguments in the same order, the same random
// draws. Known defects of the original are kept (they are listed at the functions). Under the native policy nothing
// here is new behaviour.
//
// The original functions stay in the game executable untouched. A call site chooses one implementation per call
// through `Use` (AAO_Behavior_Normal.toml, [reconstruction]); the two are never run on the same state.
//
// Equivalence with the original bytes is checked by tests/native_ai_equivalence.cpp, which is why this file depends on
// the engine headers only, never on diagnostics or on the rest of AAO.

//
// Policy branches. A verified reconstruction may change its decision when the configuration asks for it: the gold
// economy (the route dig, the seam dig, the deposit scan, the gold search and the price branch of room planning), rooms
// the keeper cannot pay for (the price test of room planning and the tile build) and room priorities (the reactions to
// messages 41 and 42). Each branch is selected by a member of Use below whose default is the native policy; under the
// native policy every function is the translation described above and stays under the equivalence test. The enhanced
// branches are tested separately (the policy phases of tests/native_ai_equivalence.cpp). What a branch remembers lives
// in a Memory the caller supplies; this file keeps no state and writes no record of its own.
//
// The training moves 004FF5C0 have the policy branch combat_pit_first ([training] combat_pit_first). A fighter the
// original sends to the Training Room path goes to the Combat Pit while one is available, without the Pit's 75 % health
// test, unless the native rescue of the wounded calls it wounded; the Training Room takes it when the Pit refuses it.
// Under the native policy the function is the translation of the machine code.

//
// Controlled expansion and dungeon development: five policy branches, each off under the native policy.
//   - staged Portals: the expansion step wants an additional Portal only while the rooms of the stage are there, and the
//     room selection schedules the first missing room of the stage while a Portal waits for it (portalStageRoom);
//   - Heart-centred placement: the site search phase takes, of the sites the native search 005012A0 finds from the
//     keeper's rooms, the one nearest the Dungeon Heart (chooseHeartSite), and an expansion goes to the room of its type
//     nearest the Heart;
//   - Guard Room construction: a switch over the requests of messages 41 and 42 and a pending Guard Room token;
//   - local Treasuries: the expansion step builds a small Treasury on claimed ground beside a distant deposit, through
//     the native tile build (task phase 3) (chooseTreasuryPlot);
//   - creature expulsion: a step of the tick that drops a creature of a configured type on one of the keeper's Portals,
//     as the researcher room 004FA8D0 does (expelRuleApplies).
// The decision of each branch is a function without engine access, declared below, which the policy properties test.
//
// Two policy branches of the route dig 004FDC50, off under the native policy.
//   - the route planner ([expansion.route]): for the route of an expansion objective and for a gold route, the cursor's
//     next tile comes from a least-cost path to the target (planRoute) instead of the line walker 00502230. Everything
//     else of the pass stays: the dig action and its capacity rule, the bridge build, the enemy-land test, the arrival
//     query. A joining route of a room keeps the walker;
//   - door breaching ([expansion.door_breach]): the path of an objective route may cross a door of the hero player.
//     The route waits in front of it, as it waits natively for a tile to be dug, and the same pass drops fighters beside
//     the door with the hand (breachForce); when the door is gone the route goes on.
//
// The three jobs of the profile's creature skill level are told apart. The profile field stays the attack level: the
// attack planner 004FAEF0 reads it through 004FAB10 under the native policy (the original planner calls the original;
// its reconstruction, plannerCallees). Inside the reconstructed readers two policy values take its place, each the
// attack level under the native policy:
//   - the training level ([training] train_to_level): the final walk of the readiness test 004FAB10 as the tick and the
//     training job test 00502EF0 ask it (is training still wanted), the Combat Pit path choice of the training moves
//     004FF5C0 and the Combat Pit release of the wounded retreat 004FF260;
//   - the grant ceiling ([advantages] level_grant_to_level): the counting walk, the grant condition and the grant walk of
//     004FAB10.
// With a training level set, training goes on after the army is ready to attack, so a fighter that takes part in a combat
// operation is not sent to train (combatParticipant): the training moves pass it over, and the second part of the job
// moves 00503690 does not lift it for a job (a lifted creature is dropped at the room of its first job slot).
//
// Offence:
//
//   attack management    004FECE0   attackManagement (called by the tick while a bit of the attacked players +0x9B is
//                                                     set: casts the Call to Arms at the attack front and adds a
//                                                     "respond to attack" event task)
//   attack front         004FE9C0   attackFront      (called by 004FECE0 only: places the Call to Arms near the Heart
//                                                     of an attacked player; takes effect only while attackManagement
//                                                     is on)
//   Call to Arms removal 004FEFC0   callToArmsRemoval (called by the tick while the Call to Arms stands, and by 004FECE0:
//                                                     removes it through action 0x3F)
//
// The removal test's entry acts at the tick and inside the reconstructed attack management; the original 004FECE0 calls
// the original 004FE9C0 and 004FEFC0. The route test 004D0E60 and the route query 004D0E10 of the attack front are
// engine code (navigation), called through Flame's declarations.
//
// Offence, attack planning:
//
//   attack planning      004FAEF0   attackPlanning   (called by the tick in task phase 0: chooses the player to attack
//                                                     and the tunnel's two rooms, hands the route to task phase 7)
//   furthest room        004FADF0   furthestRoom     (of the AI functions only 004FAEF0 calls it: the keeper's room
//                                                     furthest from its Heart)
//   tile position        004FBD80   tilePosition     (likewise: the centre of a tile)
//   level threat         004FBDB0   levelThreat      (likewise: a creature type's threat at a level)
//   local strength       004FAC40   localStrength    (the threat of a player's creatures, and of its traps when asked,
//                                                     within a radius of a point; also called by 004F9B90 and 004FA000
//                                                     (below) and by 00503060 (below))
//
// The four helpers take effect only while attackPlanning is on; the original 004FAEF0 calls the original helpers. The
// planner's two callees with AAO policy branches, the readiness test 004FAB10 and the researcher room 004FA8D0, are
// called with the native policy whatever the tick's Use holds (plannerCallees): only their two [reconstruction] switches
// are passed on, so the training level and the grant ceiling, the level grant switch and the memory never reach them
// from the planner, as with the native planner, which calls the original 004FAB10. The engine's
// nearest room search 004C6010 has no C++ declaration in Flame and is called at its image address.
//
// Defence, threat readers:
//
//   position threat      004F9B90   positionThreat   (the message handler's reaction to messages 1, 6, 12 and 47: weighs
//                                                     the hostile against the allied strength around the message's tile
//                                                     and adds a "respond to attack" event task)
//   room threat          004FA000   roomThreat       (the handler's reaction to message 34, a room of the keeper under
//                                                     attack: the same around the room's centre)
//
// Both are reached only through the reconstructed message handler (the original 004FA400 calls the originals), so their
// entries take effect only while messageHandling is on. Both call the local strength 004FAC40 through its dispatcher:
// inside them the entry localStrength chooses its implementation. 004FAC40 carries no AAO policy branch, so there is
// nothing to neutralise here: the readers pass on only that switch.
//
// Defence, the battle step:
//
//   battle step          00503060   battleStep       (called by the tick while the keeper's fight flag is set: clears
//                                                     the flag and sets it again for a creature of the keeper in a
//                                                     fight state; casts the Call to Arms at a fighter whose target's
//                                                     owner is strong enough around it; tries one keeper spell, a
//                                                     healing one on a creature of the keeper or an attacking one on
//                                                     a creature of the target's owner)
//
// The tick's gate in front of it (the fight flag and, for the configured keeper, [tick] sparring_is_no_fight) is not
// part of the function and is unchanged. It calls the local strength 004FAC40 through its dispatcher, so inside it the
// entry localStrength chooses that implementation; it has no other AI callee and no callee with an AAO policy branch
// (nothing to neutralise). The navigation query 00452970 is called at its image address, as in the route dig.

#include <cstdint>
#include <type_traits>

#include "work_facts.h"

namespace dk2 {
    struct MyComputerPlayer; struct CRoom; struct MyPlayerMessage; struct CPlayer; struct MyCreatureDataObj; struct Vec3i;
    struct CCreature;
}

namespace aao::recon {
    // The widest window of an irregular local Treasury plot, in tiles.
    constexpr unsigned treasuryShapeSide = 17;

    // [rooms.captured]: what becomes of a room tile the keeper has just captured (capturedRoomVerdict).
    enum class CapturedVerdict : uint8_t {
        Sell,              // sold with the native sale
        KeptRecaptured,    // the tile was the keeper's own room tile before it was lost
        KeptUnsellable,    // a type the native sale refuses: not Buildable (Portal, Heart, hero gates and rooms, Crypt)
        KeptUnbuildable,   // a type the keeper cannot build under the map (availability 1 or 4)
        KeptBridge,        // a bridge: dispose_bridges judges it as the keeper's own
        KeptConfiguration, // sell_enemy or sell_neutral (for its previous owner) is off
        SaleRefused,       // the step's own outcome: the tile was still the keeper's room after its sale attempts
        KeptInfiniteGold,  // a Treasury that serves a gem seam (keep_gold_treasury); judged again later
    };
    // The previous owner of a captured tile, as the ownership memory classes it.
    enum class CapturedFrom : uint8_t { None = 0, Own = 1, Neutral = 2, Enemy = 3 };

    // The memory the enhanced policy branches read and write, supplied by the caller (the economy module,
    // economic_stability.cpp, which also records what happened). The reconstructions call it only from inside an
    // enhanced branch; with the native policy it is never touched (Use::memory may then be null).
    // The Temple's ring of its newest three offerings, declared here for the memory; see sacrificeOffer.
    struct SacrificeItem {
        uint32_t kind = 0;
        uint8_t id = 0;
    };
    struct SacrificeRing {
        SacrificeItem slots[3];
        int8_t newest = -1, next = 0;
        uint8_t count = 0;
    };
    struct Memory {
        // How a gold route (task phase 7 with the seam dig as its next phase) ended when it
        // did not reach its target.
        enum class RouteEnd : uint8_t {
            OpenLine,           // the line walker answered 0 with its wall-hug bit clear: the line is open; an arrival
            WalkGaveUp,         // the line walker answered 0 with the bit set: the wall walk came back to its start
            WaterWithoutBridge, // water and neither bridge is available
            LavaWithoutBridge,  // lava and the Stone Bridge is not available
            EnemyLand,          // enemy land during an attack (the tunnel is recorded natively)
            Stalled,            // an objective route whose cursor stopped moving
            TargetTaken,        // the Portal a route was going to is not a neutral Portal any more
            // Under the route planner
            NoRoute,            // the route planner finds no path from the cursor to the target
            DoorBreachFailed,   // the fighters did not damage the door or the device, after every escalation
            DoorBreachTimedOut, // limit_ticks passed before the door or the device fell
            // Guarded objectives and operations
            Guarded,            // hostile forces guard the path and the keeper is not ready for a guarded objective
            Retreated,          // the operation at a door or device was given up after losses
            // [expansion] yield_ticks: no failure. The route gave the task slot to room planning; the
            // objective is chosen again after that (Development::due).
            Yielded,
            // The way to a Portal or Mana Vault was open before, the goal was chosen again and is still not the keeper's, and
            // its land has come no nearer: a failure, with the growing wait and a turn for the attack planner.
            Unclaimed,
        };
        // The plot whose tile build stopped at a tile the keeper could not pay (free_room_tiles = false). The
        // fields the tile build 004FD2B0 reads: the build token +0x98, the rectangle +0x72, the cursor +0x76 and the
        // walk +0x8F..+0x93.
        struct Plot {
            bool held = false;
            uint8_t token = 0;
            uint16_t startX = 0, startY = 0, cursorX = 0, cursorY = 0;
            uint8_t stepX = 0, stepY = 0, rowFirst = 0, extentX = 0, extentY = 0;
        };
        enum class PlotEvent : uint8_t { Stopped, Resumed, Waiting };
        // What the policy did with a room request of message 41 or 42.
        enum class Request : uint8_t {
            NotPermitted,       // not in the allow list: marked handled, nothing scheduled, no untag
            WaitsForBasicRooms, // permitted, not a basic room, and a basic room the map allows is missing: left unhandled
            UntagSkipped,       // message 42 permitted, its room is not one whose request removes the gold marks
            GuardRoomDisabled,  // [rooms.construction] guard_room = false: marked handled, not scheduled
        };

        // Failed seams: is the gold site remembered as failed (and not yet expired).
        virtual bool goldSiteFailed(dk2::MyComputerPlayer &computer, unsigned x, unsigned y) = 0;
        // Failed routes: a gold route ended away from its target.
        virtual void goldRouteEnded(dk2::MyComputerPlayer &computer, RouteEnd end) = 0;
        // Failed seams: a gold route starts (task phase 5) to this site; `passedOver` says whether the reader rescanned
        // because the site it held first was remembered as failed. Reader: 'S' the gold search, 'P' room planning.
        virtual void goldTargetTaken(dk2::MyComputerPlayer &computer, unsigned x, unsigned y, bool passedOver,
                                     char reader) = 0;
        // Seam access: the seam dig did not mark a gold tile because no neighbour gives access to it.
        virtual void seamTileRejected(dk2::MyComputerPlayer &computer, unsigned x, unsigned y) = 0;
        // The stall rule: room planning could not pay for its room and left without a gold dig because dig tasks were
        // pending (a need for gold the untag step reads).
        virtual void roomPriceBlocked(dk2::MyComputerPlayer &computer) = 0;
        // The keeper's remembered plot (never null for a keeper with a memory), and a record of what happened.
        virtual Plot &plot(dk2::MyComputerPlayer &computer) = 0;
        virtual void plotEvent(dk2::MyComputerPlayer &computer, PlotEvent event, const Plot &plot, uint32_t price) = 0;
        // Room planning admitted a room by the initial share of its price that the full price would not admit.
        virtual void initialShareAdmitted(dk2::MyComputerPlayer &computer, uint32_t fullPrice, uint32_t initialPrice,
                                          unsigned tiles) = 0;
        // A room request the policy did not pass on as the original would.
        virtual void roomRequest(dk2::MyComputerPlayer &computer, unsigned message, unsigned token, Request what) = 0;

        // [training] combat_pit_first: where the training moves sent a fighter that the original sends to
        // the Training Room path, while a Combat Pit is available.
        enum class Training : uint8_t {
            CombatPit,         // the Combat Pit: it has a slab the slot search accepts
            RoomWounded,       // the Training Room path: the native rescue of the wounded (004FF260) calls it wounded
            RoomPitFull,       // the Training Room: the Combat Pit's slot search found no slab it accepts
        };
        // A fighter (tag) passed the pick-up tests; `dropped` says whether the hand moved it, which spends one action.
        virtual void trainingChoice(dk2::MyComputerPlayer &computer, uint16_t creature, Training where, bool dropped) = 0;
        // Diagnostics only (work_facts.h): the training moves are done with a fighter (its tag and type),
        // and this is the test that stopped it, or where it was sent. Every fighter of a review is named once. The code
        // tells what it has decided; it asks nothing for it, and no decision reads it back.
        virtual void trainingGate(dk2::MyComputerPlayer &computer, uint16_t creature, uint8_t type, work::Gate gate) = 0;
        // The hand is about to put an Imp to work at the tile, or (`body` not 0) beside the unconscious creature on it.
        // Diagnostics only: nothing reads it back.
        virtual void impSent(dk2::MyComputerPlayer &computer, uint16_t imp, uint16_t body, int x, int y) = 0;

        // [economy] connecting_earth_tiles: the seam dig marked these earth tiles to give an Imp access
        // to the gold tile (x, y), which the access check had refused, and then the gold tile.
        virtual void seamTileConnected(dk2::MyComputerPlayer &computer, unsigned x, unsigned y, unsigned earthTiles) = 0;

        // [expansion]: the objectives of the expansion step.
        // Reconnect ([rooms.upkeep] restore_access) is no objective of the step: the route that restores access to
        // a room of the keeper's that its creatures cannot reach. It uses the objective route's planner and memory, and
        // is outside every table of the step's objectives (objectiveKinds).
        // Land ([expansion] claim_land): land taken for itself while nothing else can be reached; outside the tables too.
        // Trap ([expansion.devices] clear_threats): a device of the heroes that fires at the keeper's land; outside them too.
        enum class Objective : uint8_t { Portal = 1, InfiniteGold, FiniteGold, ManaVault, NeutralCreature, MagicItem,
                                         Reconnect, Land, Trap };
        static constexpr unsigned objectiveKinds = 6;
        enum class Ineligible : uint8_t {
            OutOfRange,          // outside the build area or farther than the objective's distance from every own room
            BridgeNotResearched, // the straight line crosses water or lava whose bridge is not yet available
            BridgesProhibited,   // the straight line crosses water or lava whose bridge the map does not allow
            EnemyLand,           // the target's 3 x 3 square holds land of a hostile player (004FDB90)
            RetryPending,        // the objective failed and its retry time has not passed
            // Hostile forces guard the objective or its path and the keeper is below
            // [expansion.guarded_objectives] (a room, the number of combat creatures or their average level)
            GuardedNotReady,
            // Under the route planner
            NoRoute,             // no path from the route's start to the target
            // [economy.infinite_gold_cover]: every side a gem seam could be worked from lies under fire
            NoSafeSide,
            AlliedLand,          // the target lies on land of a keeper the keeper is allied with
            NotPayable,          // [hard_strategy.gold] payable_routes: the bridges of the way cost more than there is
            ObstacleHeld,        // [operations.retreat]: the device that is the goal, or one that fires at the item, was given
                                 // up for its losses less than retreat_hold_ticks ago
        };
        // The step runs at most once per `interval` ticks: true (and the check is stamped) when it is due.
        virtual bool expansionDue(dk2::MyComputerPlayer &computer, unsigned interval) = 0;
        // [expansion.priority] attack: what the check before the attack planner left. held: it started an
        // objective of a better rank, so no attack is planned before the next check; again: it started none, and the
        // step after the planner makes this check for all the objectives.
        struct AttackOrder {
            bool held = false, again = false;
            // The objectives ranked before the attack were judged while
            // the attack could start (the forced check of expansionBeforeAttack); cleared when it could not, and when an
            // attack route is handed over, so that each new attack is preceded by a check.
            bool assessed = false;
            // Diagnostics only (ATTACK_ROUTE_STARTED): the last check of the objectives ranked before the attack, its tick,
            // whether it was forced, and each objective's verdict (ObjectiveVerdict) and, when ineligible, the nearest
            // candidate's reason (Ineligible).
            bool checked = false, forced = false;
            uint32_t checkTick = 0;
            uint8_t verdict[objectiveKinds + 1] = {}, why[objectiveKinds + 1] = {};
            // [hard_strategy.offence] attack_turn_ticks: when the attack planner had its turn the last time.
            bool planned = false;
            uint32_t plannedTick = 0;
            // An objective's route has failed since the attack planner had its turn: a possible attack goes first once.
            bool owed = false;
        };
        // Diagnostics only: what the last check said of an objective kind.
        enum class ObjectiveVerdict : uint8_t {
            NotJudged,        // not judged: no check, or its rank is not before the attack's
            NotWanted,        // not wanted now (its stage, its count, the gold gate, no Library)
            RequirementsWait, // [expansion.requirements] keep it waiting
            NoCandidate,      // wanted, but no candidate in reach
            Ineligible,       // every candidate was ineligible (`why`: the nearest one's reason)
            Taken,            // a candidate was eligible
        };
        virtual AttackOrder &attackOrder(dk2::MyComputerPlayer &computer) = 0;
        // True while an objective at (x, y) failed less than `retryTicks` ago.
        virtual bool objectiveFailed(dk2::MyComputerPlayer &computer, Objective kind, unsigned x, unsigned y,
                                     unsigned retryTicks) = 0;
        // The ground has changed (claim_land). `opened` has a byte for each tile of the map (width x height): not 0 where the
        // tile, or for a tile in solid ground one beside it, could not be reached at the look before and can be reached now.
        // The failed deposits and objectives whose own target lies there are forgotten; every other failure keeps its wait.
        virtual void forgetFailuresAt(dk2::MyComputerPlayer &computer, const uint8_t *opened, unsigned width, unsigned height) = 0;
        virtual void objectiveIneligible(dk2::MyComputerPlayer &computer, Objective kind, unsigned x, unsigned y,
                                         Ineligible why) = 0;
        // The step started the route of an objective to (x, y); `distance` in tiles from the route's start.
        virtual void objectiveStarted(dk2::MyComputerPlayer &computer, Objective kind, unsigned x, unsigned y,
                                      unsigned distance) = 0;
        // True when the running route (task phase 7) is the route of the objective last started.
        virtual bool objectiveRoute(dk2::MyComputerPlayer &computer) = 0;
        // The kind of the objective last started (the route dig asks it for an objective route).
        virtual Objective objectiveKind(dk2::MyComputerPlayer &computer) = 0;
        // The running objective's target moved (a neutral creature that walked on): the same route goes to the new tile.
        virtual void objectiveMoved(dk2::MyComputerPlayer &computer, unsigned x, unsigned y) = 0;
        // True when the objective route's cursor has not moved for `stallTicks` ticks.
        virtual bool objectiveStalled(dk2::MyComputerPlayer &computer, unsigned stallTicks) = 0;
        // The objective route ended: OpenLine is an arrival, every other end a failure (remembered unless EnemyLand or
        // TargetTaken; after TargetTaken the next check of the step is due at once).
        virtual void objectiveRouteEnded(dk2::MyComputerPlayer &computer, RouteEnd end) = 0;
        // What the keeper holds, at each check: own Portals, own claimed vault tiles, gem seams it works and
        // its special objects. A rise is an acquisition.
        virtual void expansionHoldings(dk2::MyComputerPlayer &computer, unsigned portals, unsigned vaultTiles,
                                       unsigned gemFaces, unsigned specials) = 0;

        // Staged Portals. The expansion step reports the stage at each check: the Portals the keeper
        // owns, the room an additional Portal waits for (0: the stage is met or asks for nothing) and whether an
        // eligible neutral Portal is there. The memory keeps the last report.
        virtual void portalStage(dk2::MyComputerPlayer &computer, unsigned ownedPortals, unsigned waitsFor,
                                 bool portalThere) = 0;
        // The room last reported as waited for while an eligible Portal was there, or 0. The room selection asks it.
        virtual unsigned portalStageRoom(dk2::MyComputerPlayer &computer) = 0;
        // The room selection scheduled the stage's room.
        virtual void stageRoomScheduled(dk2::MyComputerPlayer &computer, unsigned room) = 0;

        // Guarded objectives: an objective, or the path to it, that hostile forces guard was
        // judged (kind 0: a gold route of the native search). `guards` hostile creatures within the walk and `devices`
        // hostile ranged devices that cover it; the keeper's `creatures` combat creatures with the sum of their levels;
        // `missingRoom` the room of the readiness groups that is missing (0: none); and whether the keeper is ready.
        // The devices by kind. A device is a hostile ranged trap (kind Trap: its shot does
        // damage), a Fear Trap (Fear: its shot does none, its threat drives creatures off), a hostile door whose data names
        // a trap (Door: the Magic Door), or an alarm (Alarm: a trap whose shot does no damage and that radiates no
        // threat). An alarm is known and reported, never a guard, a suspension or a reason for the largest party.
        enum class DeviceKind : uint8_t { Trap, Door, Fear, Alarm };
        struct DeviceTally {
            uint8_t traps = 0, doors = 0, fear = 0, alarms = 0;
            uint8_t plannedLines = 0; // devices whose line to a judged tile only the planned ground opens
            // Guards (counted in the guards, not here as devices): those whose walk crosses water or lava or that stand
            // in it (liquidGuards), and those that cannot walk to a judged tile but fire on one (firingGuards).
            uint8_t liquidGuards = 0, firingGuards = 0;
            // [attack.force]: the guards' strength at their health and the covering traps' threat.
            uint32_t strength = 0;
            bool first = false;       // the first device counted (not an alarm), for the record
            uint8_t firstKind = 0, firstType = 0;
            uint16_t firstX = 0, firstY = 0;
        };
        // The army test of a guarded objective, as it was made. `creatures` and `levelSum` are the whole
        // army's; `strongestLevelSum` the level sum of its `minimumCreatures` strongest fighters (the test, guardedArmyReady),
        // `neededLevelSum` = minimumCreatures x minimumAverageLevel; `failed` the first test that failed.
        enum class GuardedFailed : uint8_t { None, Rooms, Creatures, Levels, Strength };
        struct GuardedArmy {
            unsigned creatures = 0, levelSum = 0, minimumCreatures = 0, minimumAverageLevel = 0;
            unsigned neededLevelSum = 0, strongestLevelSum = 0, missingRoom = 0;
            GuardedFailed failed = GuardedFailed::None;
            bool attack = false; // judged for an attack route (the attacked keeper's own forces are left out)
        };
        // `tally` names the devices by kind (`devices` is their number apart from alarms).
        virtual void guardedObjective(dk2::MyComputerPlayer &computer, unsigned kind, unsigned x, unsigned y,
                                      unsigned guards, unsigned devices, const GuardedArmy &army, bool ready,
                                      const DeviceTally &tally) = 0;

        // Heart-centred placement: what the site search phase did. `distance` in whole tiles between the
        // site's centre and the Heart, `sites` the sites the search found, `starts` the rooms it searched from.
        enum class Placement : uint8_t {
            SiteNearHeart,    // a site was taken
            NoSite,           // no start gave a site: the room is given up as the native search gives it up
            ExpansionNearest, // an expansion went to the room of the type nearest the Heart
            // `sites` is then the length of the connecting passage in tiles, `starts` the plot's size.
            SiteExtended,     // [rooms.placement] extended_connection_tiles: a site of the extended search
            SiteBesideGold,   // [economy.local_treasury] near_heart_distance: a Treasury beside infinite gold
        };
        virtual void placement(dk2::MyComputerPlayer &computer, Placement what, unsigned token, unsigned x, unsigned y,
                               unsigned distance, unsigned sites, unsigned starts) = 0;

        // Local Treasuries.
        enum class Treasury : uint8_t {
            Started,      // the plot (x, y, width x height) is handed to the tile build
            WaitsForGold, // the keeper does not hold the price of the plot
            NoGround,     // no rectangle of claimed ground of min_tiles beside the deposit
        };
        // `tiles`: the tiles of the plot (fewer than width x height for an irregular plot).
        virtual void localTreasury(dk2::MyComputerPlayer &computer, Treasury what, unsigned x, unsigned y,
                                   unsigned width, unsigned height, unsigned tiles, unsigned depositX,
                                   unsigned depositY, bool infinite, unsigned price) = 0;
        // The irregular plot of a local Treasury. The tile build walks the plot's
        // bounding rectangle (x, y, width x height); bit wx of rows[wy] says that tile (x + wx, y + wy) is part of the
        // plot. A tile of the rectangle that is no part is passed over: nothing is built or dug there. Kept until the
        // tile build finishes the rectangle (a plot stopped for gold is resumed with it).
        struct TreasuryShape {
            bool active = false;
            uint16_t x = 0, y = 0;
            uint8_t width = 0, height = 0;
            uint32_t rows[treasuryShapeSide] = {};
        };
        virtual TreasuryShape &treasuryShape(dk2::MyComputerPlayer &computer) = 0;

        // Creature expulsion. The step runs at most once per `interval` ticks.
        virtual bool expelDue(dk2::MyComputerPlayer &computer, unsigned interval) = 0;
        // A creature (tag, type) was taken for the rule (`rooms` 0: the always list; else the rule's room mask);
        // `dropped` says whether the hand dropped it on the Portal. `keep` creatures of the type stay,
        // of `population` before it was taken.
        virtual void creatureExpelled(dk2::MyComputerPlayer &computer, uint16_t creature, unsigned type, uint32_t rooms,
                                      bool dropped, unsigned keep, unsigned population) = 0;
        // A creature a rule names could not be taken at this check. The check is not counted: the next
        // call of the step checks again, so the creature is taken at the first opportunity.
        enum class ExpelWait : uint8_t {
            Participant, // takes part in a combat operation (a battle that is no sparring, a Call to Arms, a breach)
            AntiThrash,  // the hand dropped it less than 300 ticks ago (the native pick-up rule)
            NotLiftable, // another native pick-up test refuses it now
        };
        virtual void expelWaits(dk2::MyComputerPlayer &computer, uint16_t creature, unsigned type, ExpelWait why) = 0;

        // The planned path of the running route and the breach of the door it waits at. The
        // route dig reads and writes it; it is never saved (after a load the route is planned again from the cursor).
        struct RoutePlan {
            static constexpr unsigned capacity = 1024;
            bool valid = false;
            uint16_t targetX = 0, targetY = 0;
            uint16_t length = 0;  // tiles of the path, the start and the target included
            uint16_t index = 0;   // the tile of the path the cursor stands on
            // The first tile of the path inside the reach of a hostile device when the path
            // was made (0: none). Until the cursor has passed it the route is not finished by the arrival query.
            uint16_t threatIndex = 0;
            bool heartRing = false; // the path opens the ring of the keeper's own Heart
            uint16_t x[capacity] = {}, y[capacity] = {};
        };
        struct DoorBreach {
            static constexpr unsigned fighterSlots = 16;
            bool active = false;
            uint16_t x = 0, y = 0;         // the door's tile
            uint32_t startTick = 0;        // when the route came to the door
            uint32_t progressTick = 0;     // the last drop, damage, escalation or Call to Arms
            int32_t health = 0;            // the door's health when last looked at
            uint8_t wanted = 0, dropped = 0, escalations = 0;
            bool callCast = false;
            uint16_t fighters[fighterSlots] = {}; // the creatures dropped for this door
            uint8_t fighterTypes[fighterSlots] = {}; // their types: the engine reuses the tag of a dead creature
            uint8_t fighterCount = 0;
            // The record is the operation record ([operations.retreat]), for a door and for a hostile device.
            uint8_t kind = 0;                        // 0: a door; 1: a device (x, y its tile); 2: the heroes that
                                                     // guard land whose way is open (x, y: one of them)
            uint8_t fighterState[fighterSlots] = {}; // per fighter: 0 takes part, 1 lost, 2 brought home
            uint8_t losses = 0, recovered = 0;
            bool redrop = false;                     // the next drop may take a fighter of the list again
            bool retreating = false;
            uint32_t retreatTick = 0;                // when the retreat began
            uint8_t cause = 0;                       // why (RetreatCause)
            // Hostile devices
            uint8_t deviceKind = 0, deviceType = 0;  // the device a removal (kind 1) is after (DeviceKind, its type)
            bool deviceDefended = false;             // a device defends the target: the party is the fighters at
                                                     // hand up to fighters_max, and no progress is a reason to retreat
            uint8_t devices = 0;                     // the devices (alarms apart) that defend the target
            uint8_t configured = 0, available = 0;   // the party the configuration asks for before the caps, and the
                                                     // fighters at hand (fighters_wanted is capped)
            uint32_t damageTick = 0;                 // the start, or the last damage to the target
            int16_t fearThreat = 0;                  // the threat of a Fear Trap the operation is after (0: none)
            bool militaryWait = false;               // the keeper's military needs its creatures since
            uint32_t militaryTick = 0;               // this tick
            // idle_redrop_ticks: the round in which the idle fighters are dropped again, its next fighter.
            bool roundRuns = false;
            uint8_t roundIndex = 0;
            uint32_t roundTick = 0;                  // the end of the last round
            // Diagnostics only: the route the operation is on and its target when it started, for the records (the
            // keeper's last objective stays set after its route ends, so it cannot name the route).
            uint8_t route = 0;                       // BreachRoute
            uint8_t routeObjective = 0;              // the Objective of an objective route
            uint16_t routeX = 0, routeY = 0;         // the route's target (MyComputerPlayer digRoomAtX, digRoomAtY)
            // Diagnostics only: why the operation could not start yet (DeviceAccess), the keeper's tile
            // nearest the device on the walk, what the route does next (0 holds for the claim of the cursor's tile, 1
            // digs, 2 bridges, 3 steps on from a claimed tile), and the tile the last fighter was dropped on.
            uint8_t access = 0, nextWork = 0;
            uint16_t ownX = 0, ownY = 0;
            uint16_t dropX = 0, dropY = 0;
            uint8_t resort = 0;                      // OperationResort: how a device nobody can be dropped under is fought
            bool damaged = false;                    // the target has lost health since the operation began
        };
        // A device whose approach waits for a claim that does not come (the device kills the Imps or frightens them off): the
        // fighters are dropped where they see it, else on the keeper's nearest ground and called to it.
        enum OperationResort : uint8_t { ResortNone, ResortSeen, ResortCalled };
        // The device an approach waits before: since when, the last look.
        struct ApproachWait {
            bool known = false;
            uint16_t x = 0, y = 0;
            uint32_t since = 0, seen = 0;
        };
        // The Calls to Arms spent on one device: kept over tries and over other devices looked at in between.
        struct DeviceCalls {
            uint16_t x = 0, y = 0;
            uint8_t calls = 0;
        };
        // The access of a device removal (DoorBreach::access, for the records). Closed: no ground of the
        // keeper walks to the device; OutOfSight ([expansion.devices] drop_in_sight): the keeper's ground walks to it, but
        // no tile of it lies where a dropped fighter and the device see each other.
        enum class DeviceAccess : uint8_t { Closed, OutOfSight };
        // The route of an operation (DoorBreach::route). None: an operation without a recorded route.
        enum class BreachRoute : uint8_t { None, Objective, Attack, Passage, Gold };
        enum class RetreatCause : uint8_t {
            Losses,     // retreat_after_losses fighters lost and the rest weaker than the defence
            NoSurvivor, // every fighter lost
            Failed,     // no damage after every escalation
            TimedOut,   // limit_ticks
            RouteEnded, // the route of the operation ended for another reason
            NoProgress, // a device defends the target, a fighter was lost and the target took
                        // no damage for engage_ticks; or retreat_after_losses fighters are lost and the target
                        // (a door or device) has taken no damage at all
        };
        struct RouteState {
            RoutePlan plan;
            DoorBreach breach;
            // The operation whose fighters are being brought home (evacuateFighters). It
            // outlives its route: the route is given up when the retreat begins.
            DoorBreach retreat;
            // The path of this route was made before and met a tile that had become impassable.
            bool replan = false;
            // The planner found no path for the route to (walkerX, walkerY), a gold route whose ends are not classified
            // ([economy] failed_gold_route_handling off): the line walker digs it, and the planner is not asked again.
            bool walker = false;
            uint16_t walkerX = 0, walkerY = 0;
            // The Call to Arms a breach cast (the object's tag, CPlayer +0x138) that is still to be removed, and when
            // its removal was last asked for.
            uint16_t callTag = 0;
            uint32_t callRemovalTick = 0;
            uint8_t callRemovals = 0;
            // The engine makes the banner after the cast (at `callTick`): until then the player's tag names the old one.
            bool callPending = false, callFromSave = false; // `callFromSave`: looked for after a load, perhaps there is none
            uint32_t callTick = 0;
            ApproachWait approach; // outlives the route: a route that gave its turn away comes back to the same device
            static constexpr unsigned calledSlots = 16;
            DeviceCalls called[calledSlots]; // the oldest makes room
            uint8_t nextCalled = 0;
            // [operations.retreat] retreat_hold_ticks: the doors and devices an operation was given up at for its losses, and
            // until when. A route that comes to one meanwhile gives up there, and a goal behind it is not chosen. Kept apart
            // from the memory of failed goals: new ground does not end it. Not saved with a game.
            struct HeldObstacle {
                uint16_t x = 0, y = 0;
                uint32_t until = 0;
            };
            static constexpr unsigned heldSlots = 8;
            HeldObstacle held[heldSlots]; // the oldest makes room
            uint8_t nextHeld = 0;
            // This call of the route dig serves a launched attack route with the planner: the path ends at the attacked
            // keeper's border, crosses no other hostile land and breaks no door or device.
            bool attack = false;
            uint16_t attackedTag = 0; // the attacked keeper's player tag
            // This call serves the passage to a site of the extended search (task phase 7, next 2): over no hero land,
            // past no door and no device.
            bool joining = false;
            // The passage crosses the heroes' land (passage_hero_land), past their doors and devices; and
            // the attack route is a resumed tunnel (plan_resumed_tunnels): its path goes on to the target.
            bool joiningHero = false;
            bool resumed = false;
        };
        // The state of the gameplay corrections that outlives one call. Never saved.
        struct Development {
            static constexpr unsigned blockedSlots = 32;
            // [expansion] yield_ticks: `lastTick` is the last tick room planning was asked or one of its tasks ran. While
            // `due` (since `turnTick`) no objective is chosen and no attack is planned, until room planning started a task
            // (`ran`) or had nothing to start for developmentTurnTicks; `idle` counts such turns in a row.
            bool known = false, due = false, ran = false;
            uint8_t idle = 0;
            uint32_t lastTick = 0, turnTick = 0;
            // The passage to the site of the extended search: its target, and that the running plot belongs to it.
            bool joining = false;
            uint16_t joinX = 0, joinY = 0;
            // [rooms.placement] plot_stall_ticks: the plot tile the construction waits at, and since when.
            bool watching = false;
            uint16_t watchX = 0, watchY = 0;
            uint16_t watchOpen = 0; // the work left on the plot: 2 a solid tile, 1 an open tile not the keeper's
            uint32_t watchTick = 0;
            // The plot tiles that could not be built: no plan uses them again before blockedTileTicks have passed.
            struct Blocked {
                bool used = false;
                uint16_t x = 0, y = 0;
                uint32_t tick = 0;
            };
            Blocked blocked[blockedSlots];
            // [expansion.guarded_objectives] keep_ready: the running objective was started by a keeper that was ready.
            bool startedReady = false;
            // [expansion.route] hostile_wall: the hostile wall a route digs, and the routes in a row that stalled at one.
            // That the Imps dig such a wall is read from the machine code, not seen in play: after hostileWallStalls
            // stalls without a wall that fell the planner takes hostile walls for impassable again.
            bool wallMarked = false;
            uint8_t wallStalls = 0;
            uint16_t wallX = 0, wallY = 0;
            // The obstacle without a fighter a route yielded the task slot at, and how long the operation had waited: its
            // limit_ticks go on when the route is back.
            uint16_t obstacleX = 0, obstacleY = 0;
            uint32_t obstacleTicks = 0;
            // The passage to the running site may open the Heart's own wall ring, or cross the heroes' land.
            bool joinHeartRing = false, joinHeroLand = false;
            // [expansion]: the tile the running objective's route began at, and how often it followed its creature. An
            // interrupted route (it gave its turn to room planning or a local Treasury): its objective, target, first tile
            // and tick; `asked`: judged again since.
            uint16_t routeFromX = 0, routeFromY = 0;
            unsigned follows = 0;
            struct Resume {
                bool active = false, asked = false;
                uint8_t kind = 0;
                uint16_t x = 0, y = 0, fromX = 0, fromY = 0;
                uint32_t tick = 0;
            } resume;
            // Diagnostics only (the Observer HUD's Strategy Inspector): what the last check of the ranks said of every
            // objective kind (ObjectiveVerdict; when ineligible, the nearest candidate's Ineligible), its tick, and the
            // rank it stopped before (0: it judged every rank; else the attack's rank, and the kinds from that rank on
            // stay NotJudged). No decision reads it.
            struct LastCheck {
                bool known = false;
                bool timed = false; // 	ick is the check's own (a check before the attack); else the reader dates it
                uint8_t below = 0;
                uint32_t tick = 0;
                uint8_t verdict[objectiveKinds + 1] = {}, why[objectiveKinds + 1] = {};
            } lastCheck;
            // [attack] resume_first_tunnel: the target of the last halted tunnel that was kept, and how often.
            struct TunnelTry {
                uint8_t number = 0, count = 0;
                uint16_t x = 0, y = 0;
            } tunnelTry;
            // [attack] use_open_route: the last tick the native attack front 004FE9C0 (or an attack route that arrived)
            // showed a way to the enemy that is open.
            bool frontKnown = false;
            uint32_t frontTick = 0, frontTryTick = 0;
            // [attack.army] contact_retry_ticks: the drop tile of the last attack by hand that ended without
            // contact, its walking steps from the front point, the attacked players' bits and when it ended. No attack by
            // hand starts again from a drop tile that is not nearer the front until contact_retry_ticks have passed.
            struct HandFront {
                bool futile = false;
                bool anyCall = false; // the offensive ended for want of a frontline: it holds for an attack with a call too
                uint16_t x = 0, y = 0, steps = 0, attacked = 0;
                uint32_t tick = 0;
            } handFront;
            // [defence] heart_defence_percent: defenders are being brought home for the Heart (defendHeart). `defenders`: the
            // fighters the hand carried home, which stay while it lasts. Not saved: after a load the next look judges anew.
            struct HomeDefence {
                static constexpr unsigned slots = 32;
                bool active = false, critical = false, lacking = false;
                uint8_t count = 0, quiet = 0;
                int16_t heartHealth = -1; // at the last look (-1: not known)
                uint16_t defenders[slots] = {};
                uint32_t since = 0, lookTick = 0, askTick = 0;
                uint32_t threat = 0, needed = 0, carried = 0;
                // The threat is critical and the defenders do not match it: since when (0: it is not), and the looks in a row that
                // found nobody else to carry home with every banner gone.
                uint32_t criticalTick = 0;
                uint8_t stranded = 0;
                // Fighters the hand did not take when asked, and when.
                static constexpr unsigned refusals = 4;
                uint16_t refusedTags[refusals] = {};
                uint32_t refusedTicks[refusals] = {};
                uint8_t refusedNext = 0;
                void refuse(uint16_t tag, uint32_t now) {
                    refusedTags[refusedNext] = tag;
                    refusedTicks[refusedNext] = now;
                    refusedNext = uint8_t((refusedNext + 1) % refusals);
                }
                bool refusedNow(uint16_t tag, uint32_t now, uint32_t hold) const {
                    for (unsigned i = 0; i < refusals; ++i)
                        if (refusedTags[i] == tag && now - refusedTicks[i] < hold) return true;
                    return false;
                }
            } homeDefence;
            // [attack.army]: the gatherings in a row that ended without an attack, for every rival (its player number), and until when
            // the wait after the last one lasts. A count of its own: a tunnel that was dug meanwhile says nothing about them. It
            // ends with an offensive that begins, or when the rival's land has come within reach.
            struct FailedMusters {
                uint8_t count[16] = {};
                uint32_t until = 0;
            } failedMusters;
            // [attack.army] drop_in_sight: an attack by hand waits for ground of the keeper from which its
            // fighters see an enemy; (x, y) is the tile the Imps claim towards the front next, set at `tick`. The Imp
            // relocation carries Imps there ([creatures.imp_relocation]).
            struct FrontClaim {
                bool wanted = false;
                uint16_t x = 0, y = 0;
                uint32_t tick = 0;
            } frontClaim;
            // [attack] resume_first_tunnel: an attack route arrived at `tick` and the keeper has no
            // frontline yet: its tunnel is dug, but the ground is not claimed and its bridges are not finished. No other
            // attack route is started while that work goes on; `bestSteps` is the shortest walk seen from the keeper's
            // ground to the front, and each shorter one starts the clock (progressTick) again.
            struct AttackWork {
                bool active = false;
                uint8_t number = 0;
                uint16_t bestSteps = 0xFFFF;
                uint32_t tick = 0, progressTick = 0;
            } attackWork;
            // [operations.retreat]: an offensive retreated at `tick`. No new offensive
            // starts until holdUntil; after it, against the players it retreated from (attacked, their bits), the army
            // goes again only when its strength reaches the defence that defeated it (defence), scaled by the enemy's
            // whole strength now against then (enemyThen).
            // [hard_strategy.offence] recovery_mode: ownThen is the fit army's strength at the retreat, lookTick the last
            // look at the hold (0: none yet).
            struct Recovery {
                bool active = false;
                uint16_t attacked = 0;
                uint32_t tick = 0, holdUntil = 0, defence = 0, enemyThen = 0;
                uint32_t ownThen = 0, lookTick = 0;
            } recovery;
            // [attack] primary_opponent: the one rival keeper the offensives concentrate on (its player
            // number), since when, the last progress against it (a route's new least, a stored tunnel or an arrival, an
            // army at it) and the last tick the keeper was not trying to attack (not ready, held, or an operation ran).
            // Released only when the rival is defeated or no longer hostile, or after primary_unreachable_ticks of trying
            // without progress; an unreachable one is passed over until avoidUntil while another rival stands.
            struct Primary {
                bool set = false;
                uint8_t number = 0;
                uint32_t since = 0, progressTick = 0, idleTick = 0;
                bool avoid = false;
                uint8_t avoidNumber = 0;
                uint32_t avoidUntil = 0;
            } primary;
            // [defence] home_radius_tiles: the army's fighters the attack response took for a threat at home, so that
            // the army does not carry them back to the front before redeploy_ticks.
            struct Defenders {
                static constexpr unsigned slots = 16;
                struct Entry {
                    uint16_t tag = 0;
                    uint32_t tick = 0;
                } entries[slots];
            } defenders;
            // [economy.local_treasury] before_objectives: when a running route last asked for a local Treasury.
            uint32_t treasuryTick = 0;
            // [training.research]: the required research still open at the last look, and the watch of its
            // progress (the engine's place in the research order, CPlayer +0x213).
            struct Research {
                bool known = false, wanted = false, stalled = false;
                uint32_t spells = 0, upgrades = 0, rooms = 0;
                int32_t point = 0;
                uint32_t tick = 0; // the last progress, or the first researcher kept
                bool watching = false;
            } research;
            // [defence.guard_room]: the last check of the support rooms, and the Guard Rooms that stood
            // then; when the strategic site search last found nothing (the common search then
            // serves the Guard Room without it for check_interval_ticks).
            struct GuardRoom {
                bool known = false;
                uint32_t tick = 0;
                unsigned rooms = 0;
                unsigned searches = 0; // diagnostics only: site searches for a Guard Room
                bool noSite = false;
                uint32_t noSiteTick = 0;
            } guardRoom;
            // [rooms.placement] neutral_room_claim_ticks: since when room planning has wanted to claim a
            // neutral room of a type instead of building one (bit: room type), and the types it has given the claim up for.
            struct NeutralClaim {
                uint32_t known = 0, givenUp = 0;
                uint32_t tick[32] = {};
            } neutralClaim;
            // [construction] storage_recovery. By room type (bit: the type): the rooms of the order whose starting
            // funds the keeper cannot store (`blocked`, since `since`), and those nothing permitted lifts the limit for
            // (`givenUp`, with the store it had then): such a room is passed over until the store changes or
            // storageRetryTicks have passed. The recovery under way: the room it serves (`room`; 0: none), the store
            // when it last grew, the build token the selection took in the room's place and the area that token is
            // planned with (`area`; 0: the configured one). `pending`: the token is in the next-room slot;
            // `running`: room planning took it, and the plan under way is the recovery's. `stalled`: a recovery ended
            // because the store did not grow (at `stalledTick`, with the store `stalledCapacity`); until the store
            // changes or storageRetryTicks have passed the Treasury is not tried for another room either.
            struct Storage {
                uint32_t blocked = 0, givenUp = 0;
                uint32_t since[32] = {}, givenUpTick[32] = {}, givenUpCapacity[32] = {};
                bool pending = false, running = false, stalled = false;
                uint8_t room = 0, token = 0, area = 0;
                uint32_t capacity = 0, grewTick = 0, stalledTick = 0, stalledCapacity = 0;
                uint32_t unavailable = 0; // the rooms given up while the keeper could not build a Treasury (a bit each)
                uint16_t needTiles = 0;   // the Treasury tiles the room of the recovery's expansion still lacks
            } storage;
            // [rooms.upkeep]: the keeper's rooms as it has seen them whole. A room is found again by its
            // type and its ground (the bounding boxes meet). `tiles` and the box are the largest it had; a room with fewer
            // tiles now has lost some (`lossTick`: when it was last seen to lose one). `selling`: tiles of it wait for the
            // sale of [rooms.captured]; what it has when the sale is over is what it is meant to have.
            struct Upkeep {
                static constexpr unsigned slots = 64;
                struct Room {
                    bool used = false, selling = false, seen = false;
                    uint8_t type = 0;
                    uint16_t x0 = 0, y0 = 0, x1 = 0, y1 = 0; // the box, both corners inside
                    uint16_t tiles = 0, last = 0; // the most it had; what it had at the last look
                    uint32_t lossTick = 0;
                    // The last completion started for it: with how many tiles, when, and how often without a gain.
                    uint16_t startTiles = 0;
                    uint8_t attempts = 0;
                    uint32_t startTick = 0;
                };
                Room rooms[slots];
                bool known = false;
                uint32_t tick = 0;
                unsigned restored = 0, expanded = 0; // of the match
                // required_rooms: by bit of Use::upkeepRequired, whether the room is missing since requiredSince (and
                // which room type it waits for, requiredType), and whether its wait is over (requiredGivenUp).
                uint32_t requiredMissing = 0, requiredGivenUp = 0;
                uint32_t requiredSince[32] = {};
                uint8_t requiredType[32] = {};
            } upkeep;
            // [economy.mining_relief]: the marks of infinite gold are held back since `sinceTick`.
            // `quietChecks`: the checks in a row without other work for the Imps.
            struct MiningRelief {
                bool known = false, suspended = false;
                uint32_t tick = 0, sinceTick = 0;
                unsigned quietChecks = 0, released = 0, suspensions = 0;
            } miningRelief;
            // [creatures.imp_relocation]: the last look, and the Imps carried in the match.
            struct ImpRelocation {
                bool known = false;
                uint32_t tick = 0;
                unsigned moved = 0;
            } impRelocation;
            // [creatures.imp_logistics]: the Imps carried lately, each with the tile it was carried for.
            struct ImpLogistics {
                static constexpr unsigned slots = 64;
                struct Sent {
                    uint16_t imp = 0, x = 0, y = 0; // imp 0: a free slot
                    uint32_t tick = 0;
                } sent[slots];
                unsigned moved = 0;
            } impLogistics;
            // [scheduler] park_rooms: the marked room that is built beside the task slot (`room.held`), since when, and
            // the tiles placed. The fields are those the tile build 004FD2B0 reads.
            struct ParkedRoom {
                Plot room;
                uint32_t sinceTick = 0, progressTick = 0; // progressTick: the last tile placed or the last step of the cursor
                unsigned placed = 0;
            } parkedRoom;
            // [rooms.narrow]: a room one tile wide (0: the Workshop, 1: the Torture Chamber). Its tiles in the order they are
            // built, the first `given` of them handed to the plot dig so far; per tile the side (a bit: north, east, south,
            // west) whose wall is to carry the furniture, 0 at a corner of the Heart's ring. `asked`: a creature found the
            // room full. The ticks: since when the wall is waited for, a tile is missing, the room is gone.
            struct NarrowRoom {
                static constexpr unsigned limit = 32;
                uint8_t type = 0; // 0: none
                uint8_t count = 0, given = 0;
                uint8_t x[limit] = {}, y[limit] = {}, wall[limit] = {};
                bool heart = false, asked = false;
                unsigned steps = 0;
                uint32_t startTick = 0, waitTick = 0, lossTick = 0, goneTick = 0;
            } narrow[2];
            struct NarrowSearch { // no line was found at this tick: the room is built as configured for a while
                bool none = false;
                uint32_t tick = 0;
            } narrowSearch[2];
            struct NarrowLook {
                bool known = false;
                uint32_t tick = 0;
            } narrowLook;
            // [scheduler] prepare_room: the ground dug and claimed for the next room (`room.held`; its fields are those of a
            // parked room), the passage to it, and the work left on it. `withdrawn`: its marks were taken back for more
            // important work, until that has had its Imps for a while (`calmTick`).
            struct PreparedRoom {
                static constexpr unsigned passageLimit = 64;
                Plot room;
                uint16_t passageX[passageLimit] = {}, passageY[passageLimit] = {};
                uint8_t passage = 0;
                bool withdrawn = false, ready = false;
                uint16_t left = 0; // 2 a solid tile, 1 an open one not the keeper's
                uint32_t sinceTick = 0, lookTick = 0, progressTick = 0, calmTick = 0, otherTick = 0;
            } prepared;
            struct Prepare { // the last try and the last look for its use; `planning`: the plot is being chosen now
                bool known = false, planning = false, used = false;
                uint32_t tick = 0, useTick = 0;
            } prepare;
            // The gold mined between two looks, for "payable soon".
            struct Income {
                bool known = false;
                uint32_t tick = 0, perThousandTicks = 0;
                int32_t mined = 0;
            } income;
            // What the last count of the waiting work found: free places the Imps on their way do not fill, spare Imps, and
            // since when a tile more important than the prepared ground has had nobody.
            struct Capacity {
                bool known = false, starved = false;
                unsigned places = 0, spare = 0;
                uint32_t tick = 0, starvedTick = 0;
            } capacity;
            // [attack.force]: since when the army has waited for the strength to attack these players without its share of
            // their strength (in percent) getting better; no gathering before `retryTick`.
            struct ForceWait {
                bool known = false;
                uint16_t attacked = 0;
                uint32_t since = 0, percent = 0, retryTick = 0;
            } forceWait;
            // [attack.force]: the army's stand against an enemy on its way to the Heart. While it is the army's (`tick`: the
            // last look), the attack response sends nobody there. After a lost one (until `failedUntil`) the next needs the
            // strength for the enemy.
            struct HomeStand {
                uint32_t tick = 0, failedUntil = 0;
                uint16_t x = 0, y = 0;
            } homeStand;
            // [creatures.imp_logistics] gold_from_walls: room planning found no gold for the next room.
            struct GoldShort {
                bool known = false;
                uint32_t tick = 0, needed = 0;
            } goldShort;
            // [creatures.imp_logistics] claim_objectives: the way to (x, y) is open; the tile to claim next, and since when
            // it has been the same.
            struct ObjectiveClaim {
                bool active = false;
                uint8_t kind = 0;
                uint16_t x = 0, y = 0, frontX = 0, frontY = 0;
                uint32_t tick = 0, progressTick = 0;
            };
            ObjectiveClaim claims[4];
            // Claims that made no progress: the target rests until `until`, longer each time.
            struct ClaimRest {
                uint16_t x = 0, y = 0;
                uint8_t times = 0;
                uint32_t until = 0;
            } claimRests[4];
            // [scheduler] loan_after_ticks: the tile the running route waits at and since when; the last loan.
            struct SlotWait {
                bool known = false, lent = false;
                uint16_t x = 0, y = 0;
                uint32_t sinceTick = 0, loanTick = 0;
                unsigned loans = 0, rooms = 0;
            } slotWait;
            // [creatures.imp_relocation], trapped Imps: the Imps seen inside a Combat Pit or a Prison of
            // the keeper at every look since `since`; `hold`: no further release of this Imp before that tick.
            struct TrappedImps {
                static constexpr unsigned slots = 16;
                struct Entry {
                    uint16_t imp = 0, room = 0;
                    uint32_t since = 0, seen = 0, hold = 0;
                    uint8_t attempts = 0;
                } entries[slots];
                bool known = false;
                uint32_t tick = 0;
                unsigned released = 0;
            } trappedImps;
            // [creatures.welfare]: the creatures the keeper watches for a need. `since`: the tick the need
            // was first seen; `carried`: the tick the hand last took the creature to the room of its need.
            struct Welfare {
                static constexpr unsigned slots = 96;
                struct Creature {
                    uint16_t tag = 0; // 0: a free slot
                    uint8_t type = 0; // the creature's type: the engine reuses the tag of a dead creature
                    uint8_t need = 0; // WelfareNeed
                    bool reported = false;
                    uint32_t since = 0, seen = 0, carried = 0;
                };
                Creature creatures[slots];
                bool known = false;
                uint32_t tick = 0;
                unsigned carriedHungry = 0, carriedUnpaid = 0, held = 0, satisfied = 0, left = 0; // of the match
                unsigned carriedHomeless = 0; // of the match: creatures without a bed carried to a Lair with room
            } welfare;
            // [rooms.upkeep] rebuild_destroyed, restore_access, rebuild_isolated. Kept by the room upkeep's look.
            // `isolated`: the keeper's rooms its creatures cannot walk to from the Heart (a Treasury: its Imps), by tag:
            // the tick each was first found so, the routes tried to it (`tries`, the last at `tryTick`, to tryX, tryY) and
            // when it was last built again elsewhere (`rebuiltTick`). `lost`: the rooms it lost completely: their place
            // (the rectangle and the tiles they had at most), the tick of the loss, the tiles of the type the keeper had
            // with them (`before`), and the rebuilds started for them (`starts`, the last at startTick with startTiles of
            // the type).
            struct Infrastructure {
                static constexpr unsigned isolatedSlots = 32, lostSlots = 16;
                struct Isolated {
                    uint16_t tag = 0; // 0: a free slot
                    uint8_t type = 0;
                    uint8_t tries = 0;
                    uint16_t tiles = 0, x = 0, y = 0, tryX = 0, tryY = 0;
                    uint32_t since = 0, tryTick = 0, rebuiltTick = 0;
                    bool seen = false;
                } isolated[isolatedSlots];
                struct Lost {
                    bool used = false, main = false; // main: the Treasury nearest the Heart when it was lost
                    uint8_t type = 0, starts = 0;
                    uint16_t x0 = 0, y0 = 0, x1 = 0, y1 = 0, tiles = 0;
                    uint32_t lossTick = 0, startTick = 0;
                    unsigned before = 0, startTiles = 0;
                } lost[lostSlots];
                unsigned rebuilt = 0, rebuiltElsewhere = 0, reconnects = 0, replaced = 0; // of the match
            } infrastructure;
            // [rooms.upkeep] dispose_bridges: the bridge tiles (x | y << 8) of the sale under way, sold from the last; the
            // tiles sold in this match (one bridged again is never sold again: something needs it); the targets of the last
            // objective routes, whose way may still need a bridge.
            struct Bridges {
                static constexpr unsigned saleSlots = 64, targetSlots = 8;
                uint16_t tiles[saleSlots] = {};
                unsigned count = 0, total = 0, attempts = 0, nextTarget = 0, sold = 0;
                uint32_t waitTick = 0, first = 0; // since when a creature stands in the way; the group judged first
                int goldBefore = 0;
                struct Target {
                    uint16_t x = 0, y = 0;
                } targets[targetSlots];
                uint32_t soldTiles[2048] = {};
            } bridges;
            // [creatures.elite]: the room pattern the keeper builds for an elite creature, one at a time. `id`: the elite's
            // type (32 to 44); (x, y): the north-west corner of the pattern's window; `original`: what each tile of the
            // window was before, by the pattern's rows of seven: a room type, eliteFloor (the keeper's open ground) or
            // eliteGround (to be dug or claimed first). `skipped`: tiles given up while the rooms are built back.
            // `outcome`: EliteOutcome, why the pattern is taken down. `attempts`, `retryTick`: by elite, the patterns
            // that brought none and when the last of them ended.
            struct Elite {
                static constexpr unsigned patterns = 13, cells = 49, firstId = 32;
                enum Phase : uint8_t { Idle, Preparing, Converting, Waiting, Restoring };
                uint8_t phase = Idle, id = 0, outcome = 0, refused = 0, repairs = 0, digs = 0;
                uint16_t x = 0, y = 0;
                uint8_t original[cells] = {}, skipped[cells] = {};
                bool known = false;
                uint32_t tick = 0, startTick = 0, phaseTick = 0, progressTick = 0;
                int goldBefore = 0;
                unsigned sold = 0, built = 0;
                uint16_t creature = 0; // the elite that came
                uint8_t attempts[patterns] = {};
                uint32_t retryTick[patterns] = {};
                unsigned started = 0, arrived = 0, wasted = 0; // of the match
            } elite;
            // [hard_strategy] (hard_strategy.inc). Not kept in a saved game: after loading, the standing rooms are what the
            // strategy goes on from.
            struct Hard {
                static constexpr unsigned slots = 4, side = 12, cells = side * side, passageLimit = 64, layoutLimit = 13; // one for every elite creature
                // A room under way: the window from (x, y), and by rows of `w` what each of its tiles is to be (a room type;
                // 0: no tile of the work). The passage leads to it from the dungeon.
                enum Kind : uint8_t { Free, NewRoom, Growth, Layout };
                struct Work {
                    uint8_t kind = Free, type = 0, elite = 0, order = 0xFF; // order: the place among the primary rooms
                    uint8_t w = 0, h = 0, passage = 0, refused = 0;
                    bool lastTile = false; // a pattern that lacks nothing but the tile that waits for its creature, since lastTick
                    bool repair = false;   // a pattern that stood and lost a tile: the wait for its creature goes on
                    uint16_t x = 0, y = 0, left = 0, placed = 0; // left: 2 a tile to dig, 1 a tile to claim
                    uint8_t want[cells] = {};
                    uint16_t passageX[passageLimit] = {}, passageY[passageLimit] = {};
                    uint32_t startTick = 0, progressTick = 0, lookTick = 0;
                    uint32_t lastTick = 0, claimTick = 0, groundTick = 0, builtTick = 0; // the first tile claimed, the ground whole, the first room tile
                } works[slots];
                // The room patterns of elite creatures the strategy built, for good. `came`: the creature is there, or its one
                // chance is spent; `missing`: at `tick` no ground was found for it, or it was given up. Its rooms serve on.
                struct EliteLayout {
                    uint8_t elite = 0, w = 0, h = 0; // elite 0: a free slot
                    bool built = false, came = false, missing = false;
                    uint16_t x = 0, y = 0;
                    uint32_t tick = 0;
                } layouts[layoutLimit];
                // By room type: the ground kept for its growth, the last search in vain, and since when it has been full.
                struct Ground {
                    uint8_t w = 0, h = 0; // 0: none
                    uint16_t x = 0, y = 0;
                    bool failed = false;
                    uint32_t failedTick = 0, fullTick = 0;
                } ground[32];
                // standingTick: since when every primary room stands (0: not); shortTick: since when the next tile has waited for
                // its gold (0: it does not); manaTick: since when Imps have waited for the mana of an exchange.
                bool planned = false, secondary = false, trainsFirst = false; // trainsFirst: reported
                uint32_t planTick = 0, standingTick = 0, shortTick = 0, manaTick[3] = {}, mineTick = 0; // manaTick: one for each asker (ManaAsker)
                // The gold for the way to the next income: the bridges of the cheapest known way to infinite gold not worked yet
                // (`way`, seen at `wayTick`), the wages of the last payday, the finite gold within reach, and what of it is held
                // back now.
                struct Reserve {
                    bool known = false, wayKnown = false, worked = false;
                    uint32_t tick = 0, way = 0, wayTick = 0, owed = 0, wages = 0, reachable = 0, held = 0;
                    uint32_t unpaidTick = 0, unpaidAsked = 0; // since when a way to infinite gold could not be paid
                } reserve;
                uint32_t bridgeTick = 0, bridgeAskTick = 0; // since when a bridge has been waited for, and when it was asked last
                unsigned built = 0, givenUp = 0, sold = 0; // of the match
            } hard;
            // [hard_strategy.hand] (hand_management.inc). Not kept in a saved game: the next look finds everything again.
            struct Hand {
                static constexpr unsigned slots = 160, jobs = 10;
                // A creature the hand has moved: for what and when; an Imp with gold: the ground it stood on at its mine.
                struct Sent {
                    uint16_t tag = 0, mineX = 0, mineY = 0;
                    uint8_t type = 0, job = 0;
                    bool judged = false;
                    uint32_t tick = 0;
                } sent[slots];
                // Since the last summary: the moves by job, how many had arrived and how many walked again a moment later; the
                // tiles saved, the moves the engine or a full room refused, and the errands that found no action left.
                unsigned made[jobs] = {}, arrived[jobs] = {}, walking[jobs] = {}, tiles = 0, refused = 0, waited = 0;
                uint32_t summaryTick = 0;
            } hand;
            // [expansion] claim_land: the tiles barred for good at the last look. [spells] create_gold: the gold mined at the
            // last mark, the income since the one before (gold in 1000 ticks), and the casts. Neither is kept in a saved game.
            // `least`: the fewest open tiles in reach that are not the keeper's, since leastTick; goldTick: when a deposit no way
            // leads to was tried again.
            // The Portals and Mana Vaults a route found its way open to: when, and how far the keeper's land was from them
            // then (squared tiles). Chosen again without the land having come nearer, the goal counts as failed. Not saved.
            struct Arrival {
                bool used = false;
                uint8_t kind = 0;
                uint16_t x = 0, y = 0;
                uint32_t tick = 0, gap = 0;
            };
            static constexpr unsigned arrivalSlots = 4;
            Arrival arrivals[arrivalSlots]; // the oldest makes room
            uint8_t nextArrival = 0;
            struct Land {
                bool known = false, goldTried = false;
                bool rooms = false; // the last look counted the rooms that can be taken as the land
                uint32_t barred = 0, reached = 0, least = 0, leastTick = 0, goldTick = 0;
            } land;
            struct CreateGold {
                bool marked = false, incomeKnown = false, asked = false;
                uint8_t waits = 0; // what the last look waited for, for the record of a change
                uint32_t markTick = 0, askTick = 0, income = 0;
                uint32_t madeTick = 0, made = 0; // the gold of the casts since madeTick, which the Imps may still have to carry
                int32_t markMined = 0;
                unsigned casts = 0;
            } createGold;
            // [creatures.welfare] critical_recovery: the creatures in critical condition, kept out of deliberate
            // deployments until they have recovered. `cause`: CriticalCause; `since`: the tick it was first found;
            // `better`: the first tick of its recovery (0: not recovering); it is available again once it has stayed
            // recovered for need_ticks, so that it is not lifted back and forth.
            struct Resting {
                static constexpr unsigned slots = 48;
                struct Creature {
                    uint16_t tag = 0; // 0: a free slot
                    uint8_t type = 0; // the creature's type
                    uint8_t cause = 0;
                    uint32_t since = 0, better = 0, seen = 0;
                } creatures[slots];
                unsigned rested = 0, recovered = 0; // of the match
            } resting;
            // [creatures.sacrifice]: the offering under way (`active`) in the Temple `temple` (its room tag): its kind
            // (1 creature, 3 keeper spell), id and creature tag, the tick it was made at, the recipe it brings on
            // (0xFF: none), whether it completes it, and the Temple's ring as it must stand after it.
            struct Sacrifice {
                bool active = false, completes = false;
                uint16_t temple = 0, tag = 0;
                uint8_t kind = 0, item = 0, recipe = 0xFF, reward = 0;
                uint32_t tick = 0;
                SacrificeRing ring;
                unsigned rewardBefore = 0;
                unsigned completed = 0, abandoned = 0, offered = 0; // of the match
                // exchange_only: the exchange under way. The recipe (0xFF: none) an exchange-only creature was offered
                // for, the Temple, its ring as the last offering for the recipe leaves it, and the tick of the last
                // offering of any exchange. While it stands, that Temple takes only the next step of this recipe.
                uint8_t exchangeRecipe = 0xFF;
                uint16_t exchangeTemple = 0;
                uint32_t exchangeTick = 0;
                SacrificeRing exchangeRing;
                unsigned exchanges = 0, lapsed = 0; // of the match: exchanges begun, and those that ended unfinished
                // [hard_strategy.exchanges] before_training: the exchange-only creature types (bits) of the exchanges that could be
                // completed at the look of awaitedTick. Not kept in a saved game: the next look finds them again.
                uint64_t awaited = 0;
                uint32_t awaitedSince = 0; // since when creatures have been kept waiting without an exchange (0: none waits)
                uint32_t awaitedTick = 0;
            } sacrifice;
            // [prisoners] kill_unwanted: the prisoner being slapped, its health at the last slap, and the slaps that did
            // nothing in a row.
            struct PrisonerCull {
                uint16_t tag = 0;
                uint8_t idle = 0;
                int32_t health = 0;
                uint32_t tick = 0, holdUntil = 0;
                unsigned slaps = 0, killed = 0;
            } cull;
            // [training] combat_pit_pairs: the melee fighters of the Pit that fight a ranged one, each since when, and when
            // the hand last moved it (0: never). `seen`: at the last look; `fights`: `since` holds.
            struct PitDuel {
                uint16_t tag = 0;
                bool fights = false, seen = false;
                uint32_t since = 0, moved = 0;
            };
            static constexpr unsigned pitDuelSlots = 16;
            PitDuel pitDuels[pitDuelSlots];
            // [creatures.expel], [creatures.sacrifice]: which rules are in force at the tick of the last look (`temple`:
            // those of the Temple) and the creature types its enabled recipes use; the last removal, and how many
            // creatures (no workers) the keeper had before it. `creature`, `type`: the creature that was sent through a Portal
            // (0: none, or it went to the Temple). It is the keeper's for some ticks more and is not counted meanwhile.
            struct Removal {
                bool looked = false, temple = false, removed = false;
                uint32_t lookTick = 0, tick = 0;
                uint64_t offered = 0;
                unsigned populationBefore = 0;
                uint16_t creature = 0;
                uint8_t type = 0;
            } removal;
        };
        virtual Development &development(dk2::MyComputerPlayer &computer) = 0;
        // The keeper's route state (never null for a keeper with a memory).
        virtual RouteState &routeState(dk2::MyComputerPlayer &computer) = 0;
        // The planner made the path of the running route: `tiles` steps of total cost `cost`, of which `digs` tiles are
        // to be dug, `bridges` to be bridged and `doors` hold a hero door. `again`: the earlier path met a tile that
        // had become impassable.
        // `plannedLines` devices reach a tile of the path only through tiles the path digs.
        // `newTiles` tiles of the path are not the keeper's own floor.
        virtual void routePlanned(dk2::MyComputerPlayer &computer, bool objective, unsigned tiles, unsigned cost,
                                  unsigned digs, unsigned bridges, unsigned doors, bool again,
                                  unsigned plannedLines, unsigned newTiles) = 0;
        // What a door breach did. `first` and `second` by the event (see the implementation's record).
        enum class Breach : uint8_t {
            Started,          // first: fighters wanted, second: the defence's threat
            WaitsForClaim,    // no tile of the keeper orthogonally beside the door yet
            WaitsForFighters, // no fighter passes the pick-up tests now
            WaitsForMilitary, // the native Call to Arms stands, or the keeper answers an attack
            FighterDropped,   // first: the creature's tag, second: 1 when the hand dropped it
            Damaged,          // first: the door's health
            Escalated,        // first: the escalation's number, second: fighters wanted
            CallToArms,       // first: 1 when the spell was cast
            CallRemoved,      // first: the Call to Arms object's tag, second: the handler's answer
            Destroyed,        // the door is gone: the route goes on
            NotEngaged,       // no damage after every escalation
            TimedOut,         // limit_ticks
            // [operations.retreat]
            FighterLost,      // first: the creature's tag, second: fighters lost so far
            RetreatStarted,   // first: the survivors' and reserve's threat, second: the defence's threat
            FighterRecovered, // first: the creature's tag, second: 1 when the hand dropped it at home
            Retreated,        // first: fighters brought home, second: fighters lost
            Approached,       // no fighter can walk to the device yet, the route goes on from (first, second)
        };
        virtual void doorBreach(dk2::MyComputerPlayer &computer, Breach what, const DoorBreach &breach, unsigned first,
                                unsigned second) = 0;
        // The objective route waits at a door: the stall clock of objectiveStalled starts again.
        virtual void objectiveRouteHeld(dk2::MyComputerPlayer &computer) = 0;
        // The failure the running route reports next is remembered for `ticks` instead of the
        // usual retry time (retreat_hold_ticks).
        virtual void holdTarget(dk2::MyComputerPlayer &computer, unsigned ticks) = 0;
        // The seam dig did not mark the gold tile (x, y): the hostile device at (deviceX, deviceY) covers it; the
        // device's kind (DeviceKind) and type.
        virtual void miningSuspended(dk2::MyComputerPlayer &computer, unsigned x, unsigned y, unsigned deviceX,
                                     unsigned deviceY, unsigned deviceKind, unsigned deviceType) = 0;
        // The tick ran the Imp creation although the keeper's fight flag stands,
        // because the `sparring` creatures of the keeper in a fight state all spar (sparringAlone).
        virtual void sparringNoFight(dk2::MyComputerPlayer &computer, unsigned sparring) = 0;

        // What the readiness test 004FAB10 found under the separated levels. `fighters`
        // non-workers, of them `belowTraining` below the training level and `belowGrant` below the grant ceiling before
        // the grants; `granted` grant calls made; `trainingWanted`: the answer was "not ready".
        virtual void developmentCheck(dk2::MyComputerPlayer &computer, unsigned attackLevel, unsigned trainingLevel,
                                      unsigned grantLevel, unsigned fighters, unsigned belowTraining,
                                      unsigned belowGrant, unsigned granted, bool trainingWanted) = 0;
        // Why a fighter was not sent to train although the training moves or the training job would have taken it.
        enum class Participant : uint8_t {
            None,
            DoorBreach, // sent to the door of the running breach (RouteState::breach)
            Battle,     // in a battle (CCreature +0x37A)
            CallToArms, // answers the keeper's standing Call to Arms (state flag 0x100000 or state group 0x19)
            // No participant; an expel rule names
            // the creature now ([creatures.expel]), so the keeper's hand neither trains it nor gives it a job.
            ExpelPending,
            // [attack.army]: fit for the keeper's army while it is gathered or fights.
            Army,
        };
        virtual void trainingHeld(dk2::MyComputerPlayer &computer, uint16_t creature, Participant why) = 0;

        // [defence] call_to_arms_removal_confirm_ticks: the native removal
        // 004FEFC0 cleared the keeper's flag 0x80 but its slap did not take (the banner was not ready for it). The watch
        // of the keeper's lost removals: when the first was lost, how often the removal was repeated, the tick of the
        // last repetition (one removal action per tick), and whether the orphan was reported.
        struct CallToArmsWatch {
            bool lost = false;
            bool orphanReported = false;
            uint16_t tag = 0;          // the banner the lost removals were about
            uint16_t repeats = 0;
            uint32_t firstLostTick = 0;
            uint32_t lastRepeatTick = 0;
            bool repeated = false;     // lastRepeatTick holds a repetition
        };
        virtual CallToArmsWatch &callToArmsWatch(dk2::MyComputerPlayer &computer) = 0;
        // What became of a removal the native function decided. `stateBefore` and `stateAfter` are the banner's state
        // (CObject +0x13A; 0xFFFFFFFF: no banner of the keeper under the tag), `slapped` its slap byte after.
        enum class CallRemoval : uint8_t {
            Taken,    // the slap took, or the call does not stand any more: everything is native from here
            Repeated, // lost: the flag 0x80 is set again and the cooldown restored, the native function judges again
            Orphaned, // lost after the window: the native outcome stands, the banner stays
        };
        virtual void callToArmsRemoval(dk2::MyComputerPlayer &computer, uint16_t tag, uint32_t stateBefore,
                                       uint32_t stateAfter, bool slapped, CallRemoval what, unsigned repeats) = 0;

        // [attack]: the attack route the planner 004FAEF0 handed to the route
        // dig: launched (a new tunnel, the planner's nibble set) or resumed (a recorded tunnel), the attacked player's
        // number, the target and the start. The route dig serves it while the keeper's route (task phase 7, next 4)
        // still has this target.
        struct AttackRoute {
            bool active = false;
            bool launched = false;
            bool noPath = false;  // the route planner found no path to the attacked keeper's border
            // Hostile forces other than the attacked keeper's guard the route and the keeper is not ready
            // for a guarded objective (the route was given up, RouteEnd::Guarded)
            bool guarded = false;
            uint32_t sampleTick = 0; // diagnostics only: the last GUARDED_READINESS_SAMPLE
            uint8_t number = 0;   // the attacked player's number
            uint16_t targetX = 0, targetY = 0, startX = 0, startY = 0;
            uint32_t startTick = 0;
            // The progress of a planned attack route. The cursor moves on only once its tile is open (dug, bridged or
            // walkable), so the fewest path tiles left (bestLeft) fall only by real work. Each new least resets the
            // native task clock; no new least for [expansion] stall_ticks ends the route (stalled).
            bool progressKnown = false, stalled = false;
            uint16_t bestLeft = 0;
            uint32_t progressTick = 0, progressReportTick = 0;
            // [attack] primary_opponent: the attacked player is no longer the primary opponent (defeated, released);
            // the route was ended (AttackEnd::Superseded).
            bool superseded = false;
        };
        virtual AttackRoute &attackRoute(dk2::MyComputerPlayer &computer) = 0;
        // How an attack route ended. TunnelStored is the native success of a launched route (the enemy-land test stored
        // the tunnel); Arrived the cursor at the target (a resumed tunnel's success; a launched route's arrival stores
        // no tunnel).
        enum class AttackEnd : uint8_t {
            TunnelStored, Arrived, TimedOut, NoRoute, WalkGaveUp, WaterWithoutBridge, LavaWithoutBridge,
            Ended,   // another end of the route task (the line walker's answer 0 on open ground)
            Guarded, // guards other than the attacked keeper's, and the keeper not ready for them
            Stalled, // no path tile gained for [expansion] stall_ticks
            Superseded, // [attack] primary_opponent: the attacked player is no longer the primary opponent
        };
        // The planner handed a route to the route dig; `budget` the attacked player's tunnels left after it.
        virtual void attackRouteStarted(dk2::MyComputerPlayer &computer, const AttackRoute &route, unsigned budget) = 0;
        // The attack route ended. `refunded`: one tunnel returned; `budget` the tunnels left after; `failures` the
        // attacked player's failed routes in a row, after this one; `pause` the attack pause (+0x4F3) set, 0 when none.
        virtual void attackRouteEnded(dk2::MyComputerPlayer &computer, const AttackRoute &route, AttackEnd end,
                                      bool refunded, unsigned budget, unsigned failures, unsigned pause) = 0;
        // The failed attack routes in a row against a player number (0 to 15), the back-off's count.
        virtual unsigned &attackFailures(dk2::MyComputerPlayer &computer, unsigned number) = 0;
        // The planner's readiness by the count of combat-ready creatures: `ready` creatures at the attack level
        // `level`; of the other non-workers `belowLevel` below it, `unavailable` unconscious or held, `expelPending`
        // named by an expel rule; `minimum` the profile's minimum_creatures; the verdict (ready > minimum).
        virtual void attackReadiness(dk2::MyComputerPlayer &computer, unsigned level, unsigned ready,
                                     unsigned belowLevel, unsigned unavailable, unsigned expelPending, unsigned minimum,
                                     bool verdict) = 0;

        // [economy.infinite_gold_cover]: the cover of infinite gold mining sites. A firing position is a tile a
        // hostile ranged creature was seen on (remembered memory_ticks after it was last seen there) or a hostile
        // device (a fixed firing position, scanned afresh at every scan). A site is a gem seam the expansion survey
        // found: worked by the keeper (chosen), or an eligible candidate with a safe side (protected, not chosen yet);
        // its working positions are the orthogonal neighbours of its gem tiles an Imp could stand on once opened. Kept
        // in the memory, never saved: after a load the survey and the scan fill it again.
        struct FiringPosition {
            uint16_t x = 0, y = 0;
            uint8_t reach = 0;      // tiles: the creature's reach plus range_margin_tiles, or the device's reach
            uint8_t type = 0;       // the creature's or the device's type
            bool device = false;
            uint8_t kind = 0;       // a device's DeviceKind
            bool removable = false; // a device the objective's own route removes first
            uint32_t seen = 0;      // the tick the creature was last seen on the tile
        };
        struct CoverSite {
            bool chosen = false;    // the keeper works the seam
            bool protect = false;   // chosen, or an eligible candidate with a safe side
            uint16_t x = 0, y = 0;  // a gem tile of the seam (the record's)
        };
        struct WorkPosition {
            uint16_t x = 0, y = 0;
            uint8_t site = 0;
        };
        struct InfiniteGoldCover {
            static constexpr unsigned positionCapacity = 64, siteCapacity = 16, workCapacity = 128, tileCapacity = 128;
            FiringPosition positions[positionCapacity];
            uint8_t positionCount = 0;
            CoverSite sites[siteCapacity];
            uint8_t siteCount = 0;
            WorkPosition work[workCapacity];
            uint8_t workCount = 0;
            // The cover tiles of the last scan (the route planner's and the mark release's), and the tiles reported
            // as kept cover, each with the working position it shields and the firing position.
            struct CoverTile {
                uint16_t x = 0, y = 0, workX = 0, workY = 0, fireX = 0, fireY = 0;
                uint8_t type = 0;
                // Only devices the keeper removes itself ask for this tile (FiringPosition::removable).
                bool removable = false;
            };
            CoverTile cover[tileCapacity];
            uint8_t coverCount = 0;
            CoverTile kept[tileCapacity];
            uint8_t keptCount = 0;
            bool scanned = false;
            uint32_t scannedTick = 0;
            // The seam dig's target and what its spiral did there.
            bool seamKnown = false;
            uint16_t seamX = 0, seamY = 0, seamMarks = 0, seamHeld = 0;
        };
        virtual InfiniteGoldCover &infiniteGoldCover(dk2::MyComputerPlayer &computer) = 0;
        enum class Cover : uint8_t {
            Kept,         // the tile (x, y) is not marked: it shields the working position from the firing position
            GemHeld,      // the gem tile is not marked: the working position lies under fire from the position
            MarkReleased, // the keeper's dig mark on the tile was removed (the working position, the position)
            Released,     // the tile reported as kept is no cover any more
            SeamFailed,   // the finite seam at (x, y) had only cover left; remembered as a failed seam
        };
        // `type` is the firing position's creature or device type (255: no position to name).
        virtual void coverEvent(dk2::MyComputerPlayer &computer, Cover what, unsigned x, unsigned y, unsigned workX,
                                unsigned workY, unsigned fireX, unsigned fireY, unsigned type) = 0;
        // The scan: the firing positions remembered now, those added and expired at it, the devices among them,
        // the protected sites and the cover tiles found.
        virtual void rangedPositions(dk2::MyComputerPlayer &computer, unsigned positions, unsigned added,
                                     unsigned expired, unsigned devices, unsigned sites, unsigned cover) = 0;

        // [rooms.captured]: the ownership memory of the map's room tiles and the tiles waiting for
        // their sale. Never saved: after a load the first scan only records what it sees (nothing is sold for it).
        // One 16-bit word per tile (CapturedTile): the room type the tile had at the last scan (0: no room), the
        // owner class (CapturedFrom), whether it was ever the keeper's own room tile, and whether it waits for a sale.
        struct CapturedRooms {
            static constexpr unsigned pendingCapacity = 256;
            uint16_t *tiles = nullptr; // width * height words, row by row; supplied by the memory
            uint16_t width = 0, height = 0;
            bool baseline = false;     // the first scan after a reset (or a new map size) has been made
            uint32_t scannedTick = 0;
            uint32_t keptTick = 0, keptLook = 0; // the last Treasury kept for a gem seam (0: none), and its last judgment
            struct Sale {
                uint16_t x = 0, y = 0;
                uint8_t type = 0, from = 0, attempts = 0;
            };
            Sale pending[pendingCapacity];
            uint16_t pendingCount = 0;
        };
        // The memory for a map of this size; a new size starts it again (no baseline).
        virtual CapturedRooms &capturedRooms(dk2::MyComputerPlayer &computer, unsigned width, unsigned height) = 0;
        // A captured room at a scan (its first captured tile, and the captured tiles of that room at this scan, all of
        // one verdict), or a tile given up after its sale attempts (verdict SaleRefused, tiles 1).
        virtual void capturedRoom(dk2::MyComputerPlayer &computer, unsigned type, unsigned x, unsigned y, unsigned tiles,
                                  CapturedFrom from, CapturedVerdict verdict) = 0;
        // Sales of one call of the step: the tiles sold (the first at x, y), the tiles whose sale did not take, the
        // change of the keeper's gold over the sales and the tiles still waiting.
        virtual void capturedRoomSold(dk2::MyComputerPlayer &computer, unsigned type, unsigned x, unsigned y,
                                      unsigned sold, unsigned refused, int goldChange, unsigned pending) = 0;

        // [attack.army]: the army of the attack the native attack management 004FECE0 is about to make or has made.
        // Never saved: after a load the keeper's standing Call to Arms goes on natively and the next attack starts a
        // new one.
        struct ArmyOperation {
            static constexpr unsigned sentSlots = 64;
            enum class Phase : uint8_t {
                Idle,
                Mustering, // the hand gathers the army at the front; the Call to Arms is not cast yet
                Fighting,  // the Call to Arms stands; reinforcements are brought
                Returning, // the call is gone: the survivors are brought home
            };
            struct Sent {
                uint16_t tag = 0;
                uint32_t tick = 0;
            };
            Phase phase = Phase::Idle;
            bool mustered = false; // nothing more to wait for: the call may be cast
            bool callGone = false, holdReported = false;
            uint16_t targetX = 0, targetY = 0; // the attack front's tile (004FE9C0)
            uint16_t dropX = 0, dropY = 0;     // the last tile fighters were dropped on (0, 0: none)
            uint32_t startTick = 0, phaseTick = 0, castTick = 0, callGoneTick = 0, nextTryTick = 0;
            Sent sent[sentSlots];
            unsigned ready = 0, deployed = 0, reinforced = 0, returned = 0;
            // without_call_to_arms: the army fights without a Call to Arms; when the call was last tried.
            bool byHand = false;
            bool clearing = false; // it clears the way of the running attack route of a third player's fighters
            uint32_t castTryTick = 0;
            // [attack.army] contact_limit_ticks: the last tick a fit fighter of the hand's army fought an
            // enemy at the front, and whether one ever did; the drop tile's walking steps from the front point at the
            // muster.
            uint32_t contactTick = 0;
            bool contact = false;
            uint16_t dropSteps = 0;
            // [attack.army] drop_in_sight: the army was gathered by hand (no Call to Arms ready at its
            // start): its muster drops the fighters where they see an enemy, as its attack by hand does.
            bool handMuster = false;

            // The frontline of the last survey: a tile of the keeper's ground
            // from which a fighter sees, and can reach, the attacked keeper's creature, door, trap or land (engageKind 1,
            // 2 or 3 at engageX, engageY); its walking steps from the front point, and the fewest of the operation.
            bool frontline = false;
            uint8_t engageKind = 0;
            uint16_t engageX = 0, engageY = 0, frontSteps = 0, bestFrontSteps = 0;
            uint32_t noFrontTick = 0; // since when the army fights without a frontline (0: it has one)
            // The engine refused the cast at the engagement point; the next try casts on the drop tile.
            bool castAtDrop = false;
            // The army's banner was removed to be cast again further forward; when.
            bool moving = false;
            uint32_t moveTick = 0;
            unsigned moves = 0;
            // [attack.army] hold_from_progress: the offensive's last gain (an enemy killed, a door or trap destroyed, a
            // frontline nearer the front, the banner moved forward). advance_superiority_percent: since when the army
            // at its banner has been that much stronger than the enemies there (0: it is not).
            uint32_t gainTick = 0, superiorTick = 0;
            // The ticks defenders were at home for the Heart since `holdRestedFrom`, the cast or the gain the hold is counted
            // from: the hold of the offensive rested meanwhile (holdStart).
            uint32_t holdRested = 0, holdRestedFrom = 0;
            // The ticks of the gathering during which a Call to Arms stood that is not the army's (the battle step's): its time
            // rested (musterTicks); and the army step's last look at it.
            uint32_t musterRested = 0, musterTick = 0;
            // banner_place_limit_ticks: where the army's banner stands and since when. recast_delay_ticks: not before.
            uint16_t placeX = 0, placeY = 0;
            uint32_t placeTick = 0, recastTick = 0;
            // A move by the place limit restarts no clock of the offensive: the next cast keeps castTick.
            bool keepCastTick = false;
            // The army's own call the army removed (a move or a retreat), still to be confirmed gone; when last asked.
            uint16_t callTag = 0;
            uint32_t callRemovalTick = 0;
            // The engine makes the banner some time after the cast (at `callCastTick`): a call taken back before that is
            // removed as soon as its banner stands.
            bool callPending = false;
            uint32_t callCastTick = 0;
            // The last tick the army judged its call before the native removal test, its verdict then (kept: the
            // native test did not run), and since when nothing is left to fight at the banner.
            uint32_t bannerTestTick = 0, bannerFreeTick = 0;
            bool bannerKept = false;
            // The banner is free and the frontline lies beyond it: it is about to be removed, and no
            // fighter is dropped forward meanwhile (it would walk back to the old banner).
            bool bannerLeaving = false;
            // The participants (the fighters the hand dropped, and those that came to the call within front_tiles of
            // the frontline) with their value when they joined (threat at their level); lost once each.
            struct Member {
                uint16_t tag = 0;
                uint8_t type = 0; // the creature's type (0: a door or trap): the engine reuses the tag of a dead one
                bool lost = false;
                uint32_t value = 0;
            };
            static constexpr unsigned memberSlots = 48, postSlots = 24;
            Member members[memberSlots];
            unsigned memberCount = 0;
            // The attacked keeper's creatures seen near the battle (their value when first seen), and its doors and
            // traps there (posts; destroyed once each).
            Member foes[memberSlots];
            unsigned foeCount = 0;
            Member posts[postSlots];
            unsigned postCount = 0;
            uint32_t battleTick = 0; // the last look for foes and posts
            // Losses on both sides (counts and values), and their values at the last reassessment.
            unsigned losses = 0, foeLosses = 0, postsDestroyed = 0, judgedLosses = 0, judgedPosts = 0, reassessments = 0;
            uint32_t lostValue = 0, foeLostValue = 0, judgedLostValue = 0, judgedFoeLostValue = 0;
            uint16_t judgedSteps = 0;
            // [attack.force]: the fighters chosen for the offensive (`sized`; `whole`: everybody who can go), their strength
            // when they were last chosen and the defence expected then; the last judgement, the last look that found the
            // army ahead, the last progress, and the looks in a row that found it hopeless; the losses and the frontline
            // that progress is measured from.
            struct Chosen {
                uint16_t tag = 0;
                uint8_t type = 0;
            };
            static constexpr unsigned groupSlots = 64;
            Chosen group[groupSlots];
            unsigned groupCount = 0, raises = 0, weakLooks = 0;
            bool sized = false, whole = false, extended = false;
            uint32_t groupValue = 0, expected = 0, expectedLocal = 0, judgeTick = 0, aheadTick = 0, progressTick = 0;
            bool home = false; // [attack.force]: the enemy can walk to the keeper's Heart; no share is asked and no clock runs
            bool danger = false; // and it is about to reach the Heart: everybody goes, nothing is waited for
            uint32_t waveTick = 0;
            unsigned wave = 0;   // at home the hand drops several fighters after one another: how many are still to go
            uint32_t seenLostValue = 0, seenFoeLostValue = 0;
            unsigned seenPosts = 0;
            uint16_t seenSteps = 0;
            // The army retreats (its survivors are lifted home, those in a fight too, for retreat_limit_ticks).
            bool retreating = false;
        };
        virtual ArmyOperation &armyOperation(dk2::MyComputerPlayer &computer) = 0;

        // [creatures.rescue]: the Imps dropped beside unconscious creatures. Never saved.
        struct Rescue {
            static constexpr unsigned slots = 32;
            struct Sent {
                uint16_t imp = 0, body = 0; // imp 0: a free slot
                uint8_t bodyType = 0;       // the creature's type: the engine reuses the tag of a dead one
                uint32_t tick = 0;
                bool open = false;          // the creature's fate is not reported yet
            };
            Sent sent[slots];
            unsigned dropped = 0, carried = 0, lost = 0; // of the match
        };
        virtual Rescue &rescueState(dk2::MyComputerPlayer &computer) = 0;

        // [defence] blocking_response_to_threat_fix: the creatures the attack response found it may not
        // lift, and how often each is still passed over. Never saved.
        struct BlockedResponders {
            struct Entry {
                uint16_t tag = 0;
                unsigned skips = 0; // 0: a free entry
            };
            Entry entries[32];
        };
        virtual BlockedResponders &blockedResponders(dk2::MyComputerPlayer &computer) = 0;

        // [prisoners] heal_tortured: the prisoners the keeper healed, by tag, with the tick and the
        // health at the cast; an entry ends after heal_repeat_ticks. Never saved.
        struct PrisonerHeals {
            struct Entry {
                uint16_t tag = 0; // 0: a free entry
                uint32_t tick = 0;
                int32_t health = 0;
            };
            Entry entries[16];
            unsigned casts = 0, held = 0, refused = 0; // of the match
        };
        virtual PrisonerHeals &prisonerHeals(dk2::MyComputerPlayer &computer) = 0;

        // A record of a policy branch whose fields the branch writes itself: the record's name, its
        // reason code and its fields as key=value text. `limited`: at most one per report interval and `key`.
        virtual void event(dk2::MyComputerPlayer &computer, const char *record, const char *reason, const char *fields,
                           bool limited, unsigned key) = 0;

    protected:
        ~Memory() = default;
    };

    // A set of DK2 room types, one bit per type (bit n = room type n). Every room: the native policy of a list.
    constexpr uint32_t allRooms = 0xFFFFFFFFu;

    // Which reconstructed functions replace their native counterparts. The default is the original implementation.
    struct Use {
        bool roomSelection = false;     // 004F93B0
        bool roomPlanning = false;      // 004FC690
        bool roomSiteSelection = false; // 004FCE70 and 005012A0
        bool goldSearch = false;        // 004FD590
        bool roomPlotDig = false;       // 004FD030
        bool roomTileBuild = false;     // 004FD2B0
        bool roomExpansion = false;     // 004FBE00, called by room planning only
        bool claimRouteTile = false;    // 004FC3B0, called by room planning only
        bool messageHandling = false;   // 004FA400
        bool goldUntag = false;         // 004FA7C0, called by the message handler only
        bool goldRouteStart = false;    // 004FD660
        bool goldSeamDig = false;       // 004FD750
        bool goldDepositScan = false;   // 00501C10, called by room planning and gold search only
        bool routeDig = false;          // 004FDC50
        bool enemyLandTest = false;     // 004FDB90, called by the route dig only
        // The line walker 00502230 never ends when a passage ends in a tile nobody can dig (a gem seam, rock): passageNeverEnds.
        // With the guard it is not called there and the passage counts as given up, for the original route dig too. Set for every
        // computer player of the game; false is the original, which the equivalence test compares.
        bool endlessWalkGuard = false;
        bool armyReadiness = false;     // 004FAB10, the tick's call
        bool trainingMoves = false;     // 004FF5C0
        bool jobMoves = false;          // 00503690, the tick's call
        bool researchJobTest = false;   // 00502E90, reached through the job table by the reconstructed job moves only
        bool trainingJobTest = false;   // 00502EF0, reached through the job table by the reconstructed job moves only
        bool researcherRoom = false;    // 004FA8D0, the tick's call and the reconstructed research job test's
        bool angryCreatureDisposal = false; // 004F9520, called by the reconstructed message handler only
        bool specialActivation = false; // 00500520, the tick's call
        bool prisonerMoves = false;     // 005006D0, the tick's call
        bool woundedRetreat = false;    // 004FF260, the tick's call
        bool attackManagement = false;  // 004FECE0, the tick's call
        bool attackFront = false;       // 004FE9C0, called by the reconstructed attack management only
        bool callToArmsRemoval = false; // 004FEFC0, the tick's call and the reconstructed attack management's
        bool attackPlanning = false;    // 004FAEF0, the tick's call
        bool furthestRoom = false;      // 004FADF0, reached by the reconstructed attack planning only
        bool tilePosition = false;      // 004FBD80, reached by the reconstructed attack planning only
        bool levelThreat = false;       // 004FBDB0, reached by the reconstructed attack planning only
        bool localStrength = false;     // 004FAC40, reached by the reconstructed attack planning, the two
                                        // reconstructed threat readers and the reconstructed battle step only
        bool positionThreat = false;    // 004F9B90, reached by the reconstructed message handling only
        bool roomThreat = false;        // 004FA000, likewise
        bool battleStep = false;        // 00503060, the tick's call
        bool attackResponse = false;    // 004FE0B0, the tick's call; false: Flame's C++ of it
        // Behaviour controls of reconstructed functions. The default is the native behaviour; a control acts only
        // inside its reconstructed function, because the original machine code has no such switch.
        bool levelGrant = true;         // 004FAB10 calls the level grant 0048B120 ([advantages] level_grant)

        // Policy branches of reconstructed functions (the gold economy, rooms the keeper cannot pay for, room
        // priorities). The defaults are the native policy. Each acts only inside its reconstructed function.
        // [economy] failed_gold_route_handling: the route dig 004FDC50 tells, for a gold route, an arrival over open
        // ground from a failure and gives a failed route up instead of digging the seam around the place where it
        // stopped.
        bool goldRouteFailure = false;
        // [economy] gold_seam_access_check: the seam dig 004FD750 marks only a gold tile one of whose
        // four neighbours gives access to it.
        bool goldSeamAccessCheck = false;
        // [economy] failed_deposit_retry_ticks: the deposit scan 00501C10 ranks a remembered failed site
        // behind every other seam, and the gold search 004FD590 and the price branch of room planning 004FC690 rescan
        // before they take a remembered failed site.
        bool failedGoldSites = false;
        // The stall rule: room planning tells the memory when it cannot pay for its room while dig tasks are pending.
        bool reportPriceBlock = false;
        // [construction] initial_tiles_percent: the price test of 004FC690 asks for this share of the room's
        // tiles (rounded up, at least one tile). 100 with the native policy, where the original expression is used.
        unsigned initialTilesPercent = 100;
        // [construction] free_room_tiles: true is the native tile build (a tile the keeper cannot pay is built
        // free by 004C5B40); false stops the tile build 004FD2B0 at such a tile, remembers the plot, and room planning
        // resumes it when the keeper holds the price of the next tile.
        bool freeRoomTiles = true;
        // [construction] storage_recovery: the reconstructed selection 004F93B0 compares the gold the price test of
        // 004FC690 will ask for a room (roomStartFunds) with the gold the keeper's Heart and Treasuries can hold
        // (goldStore, the limits of the deposit 004F4090). A room that asks for more can never be started: the
        // selection takes the Treasury in its place (a missing one of the room order, or the growth of the one that
        // stands, whatever expansionRequestRooms permits to the creatures), planned no larger than the store pays for and
        // enlarged no further than the room's funds need, and passes the room over when nothing lifts the limit. A room
        // the store can pay for is chosen as natively, however little gold the keeper holds now. False is the original
        // selection.
        bool storageRecovery = false;
        // [rooms.priority]: the reactions of the message handler 004FA400 to message 41 (a room is missing) and
        // 42 (a room is too small) pass a request on only for a room of the allow list, and a request for a room that is
        // not basic waits while a basic room the map allows is missing. [economy] capacity_request_gold_untag: the rooms
        // whose message 42 removes the gold dig marks (004FA7C0). allRooms / 0 / allRooms are the native policy.
        uint32_t creatureRequestRooms = allRooms;
        uint32_t expansionRequestRooms = allRooms;
        uint32_t basicRooms = 0;
        uint32_t capacityUntagRooms = allRooms;
        // [training] combat_pit_first: the training moves 004FF5C0 send a fighter of the Training Room
        // path to an available Combat Pit first, and to the Training Room when the Pit's native tests refuse it.
        bool combatPitFirst = false;
        // [training] combat_pit_pairs: the hand puts the melee and the ranged fighters into different parts of the Combat
        // Pit, whether or not a partner is there (pitPlacement), and moves a melee fighter that spars with a ranged one over
        // to the other melee fighters (movePitFighter). The engine chooses the opponents.
        bool pitPairing = false;

        // [economy]: the scattered finite gold. The defaults are the native policy.
        // gold_mark_batch_tiles: the gold gate (the tick's two gold triggers and the two dig-list waits of room
        // planning) opens while fewer than this many finite gold tiles (terrain 6) carry the keeper's dig mark, and the
        // deposit scan ranks a seam with such a mark behind every other one. 0: the native gate, an empty dig list.
        unsigned goldMarkBatchTiles = 0;
        // deposit_size_weight: the deposit scan divides a seam's squared distance by 1 + weight / 100 x (gold tiles in
        // its mining area - 1, at most 9). 0: the native rank, distance only.
        unsigned depositSizeWeight = 0;
        // mining_area_radius: the seam dig's square spiral reaches this many tiles around the target (native 3, 7 x 7).
        unsigned miningRadius = 3;
        // seam_tiles_per_action: tiles the seam dig looks at per unit of the budget (native 1).
        unsigned seamTilesPerAction = 1;
        // connecting_earth_tiles: with the access check, a gold tile it refuses is connected by marking up to this many
        // earth tiles of a straight orthogonal line to ground an Imp reaches. 0: none (native).
        unsigned connectingEarthTiles = 0;
        // route_dig_ahead: the route dig marks this many tiles of its line, the cursor tile included (native 1).
        unsigned routeDigAhead = 1;

        // [expansion]. `expansion` is set only with room planning and the route dig
        // reconstructed (the step owns the Portal path of 004FC690 and classifies the ends of its routes in 004FDC50).
        bool expansion = false;
        uint8_t objectives[6] = {}; // Memory::Objective values in the configured order
        uint8_t objectiveCount = 0;
        // [expansion.priority]: the rank of each objective, by Memory::Objective (1 is the highest; objectives of one
        // rank are equals and the nearest candidate of them is taken). 0: the objective's position in the list.
        uint8_t objectiveRank[7] = {};
        unsigned neutralCreatureMaxDistance = 60, magicItemMaxDistance = 50; // tiles from the nearest own room
        unsigned expansionCheckTicks = 300;
        unsigned portalMaxDistance = 60;       // tiles from the nearest own room
        unsigned infiniteGoldMaxDistance = 50;
        unsigned infiniteGoldDeposits = 0;     // gem seams to work at once; 0: every eligible one
        unsigned manaVaultMaxDistance = 50;
        unsigned expansionRetryTicks = 2400;
        unsigned expansionStallTicks = 1200;
        // claim_land: with no objective to pursue and no way to a rival, reachable land is taken; what failed is judged
        // again once the ground has changed (land_and_gold.inc).
        bool claimLand = false;
        // yield_ticks: when objectives and their routes kept room planning from the task slot this long, it gets one
        // turn (0: never). Not while fighters of an operation are out.
        unsigned expansionYieldTicks = 0;
        // yield_after_wall: not while a hostile wall is being dug (at most twice yield_ticks).
        bool yieldAfterWall = false;
        // [expansion] gold_route_yields: a planned route to gold gives the task slot up for a development turn as an
        // objective route does (yield_ticks). It is no failure of the deposit; the gold search starts the route again.
        // Without it nothing but the native task timeout bounds a gold route that crawls.
        bool goldRouteYields = false;

        // [expansion] staged_portals with [expansion.portal_requirements.owned_N]: stage N - 1 holds the
        // rooms an additional Portal waits for while the keeper owns N Portals (the last stage: three or more).
        struct PortalStage {
            uint8_t all[15] = {}, any2[15] = {}, any3[15] = {}; // room types in the configured order
            uint8_t allCount = 0, any2Count = 0, any3Count = 0;
        };
        bool stagedPortals = false;
        PortalStage portalStages[3];
        // [expansion.guarded_objectives]: an objective that hostile creatures can walk to within guardWalkTiles, or
        // whose path they can walk to or a hostile ranged device covers, is taken only while the rooms of guardedRooms
        // are there (the groups of a Portal stage) and the keeper has guardedMinCreatures combat creatures of average
        // level guardedMinAverageLevel.
        bool guardedObjectives = false;
        unsigned guardedMinCreatures = 6, guardedMinAverageLevel = 4, guardWalkTiles = 12;
        PortalStage guardedRooms;
        // keep_ready: an objective started by a ready keeper goes on while the keeper's fighters number the
        // minimum, the unconscious ones it still owns counted, and its best ones have the average level
        // (keptArmyReady). guardedRetryTicks: how long an objective is passed over after its route ended because the keeper
        // was not ready (0: expansionRetryTicks).
        bool guardedKeepReady = false;
        unsigned guardedRetryTicks = 0;
        // keep_fighters_percent: with keep_ready, the running route also goes on while the keeper still has
        // this share of the minimum number of fighters, whatever their level (0: keptArmyReady alone).
        unsigned guardedKeepPercent = 0;
        // [expansion.requirements]: what an objective waits for before it is judged at all, guarded or
        // not, by Memory::Objective (the common entries are merged in; index 0, a gold route, asks for nothing). The
        // army is the one of the guarded objectives. takeGuarded false: a guarded candidate is passed over.
        // guardedMinCreatures and guardedMinAverageLevel replace the two values above when guardedOwn is set.
        struct Requirement {
            PortalStage rooms;
            unsigned minCreatures = 0, minAverageLevel = 0, afterTicks = 0;
            bool takeGuarded = true;
            bool guardedOwnCreatures = false, guardedOwnLevel = false;
            unsigned guardedMinCreatures = 0, guardedMinAverageLevel = 0;
        };
        Requirement requirements[7];
        // [expansion.priority] attack: the attack planner's rank among the objectives (0: it goes first,
        // as natively).
        unsigned attackRank = 0;
        // [operations.retreat]: the organized retreat of an operation (a door breach, a device removal). false: an
        // operation ends by its own timers and its fighters stay where they are.
        bool retreat = false;
        unsigned retreatAfterLosses = 1, retreatLimitTicks = 480, retreatHoldTicks = 2880;
        // [tick] sparring_is_no_fight: while the keeper's
        // fight flag stands for the sparring of its own creatures alone, the tick runs the Imp creation and not the
        // fight branch 00503060 (sparringAlone); and in that branch a fighter that only spars calls for no Call to Arms
        // and no attacking spell (battleStep). false: the original test of the flag and the original step.
        bool sparringIsNoFight = false;
        // [expansion.devices]: hostile ranged traps. devicesAvoid: a tile inside a reach costs
        // routeCosts.threatened more. devicesSuspendMining: the seam dig marks no gold tile inside a reach.
        // devicesRemoval: a route whose next tile lies inside the reach of a device of the hero player drops fighters
        // for it, within deviceDropSteps walking steps of the device when the keeper has ground there.
        bool devicesAvoid = false, devicesSuspendMining = false, devicesRemoval = false;
        unsigned deviceDropSteps = 3;
        // bridge_to_device: a device the keeper's ground reaches only through water counts as closed, so the route goes
        // on and builds the bridge, instead of waiting for a claim that never comes.
        bool deviceBridge = false;
        // clear_threats: a destroyable device of the heroes that reaches the keeper's land, or the open ground beside it, is an
        // objective of its own (Objective::Trap). Never a Boulder Trap or an alarm.
        bool clearThreats = false;
        // [expansion.devices] approach_patience_ticks, last_resort_calls: how long a claim under a trap is waited for before
        // the fighters are dropped where they see it, and how many calls one trap gets as the last resort.
        // [expansion.priority] trap: the rank of such a goal among the goals (0: its fixed place before every ranked goal).
        unsigned approachPatienceTicks = 240, lastResortCalls = 3, trapRank = 0;
        // [expansion.guarded_objectives] guard_steps: the steps on foot within which heroes guard land or a magic item.
        unsigned guardSteps = 8;
        // [defence] heart_defence_percent (0: off): the defenders at home are enough when their strength reaches this share
        // of the hostile fighters that can walk to the Heart. heart_threat_percent, heart_health_percent (0: never): such a
        // threat is critical from this share of the keeper's whole strength, or below this health of the Heart.
        unsigned heartDefencePercent = 0, heartThreatPercent = 0, heartHealthPercent = 0;
        // [creatures.sacrifice] minimum_health_percent (0: none): no creature below this health is offered.
        unsigned sacrificeMinHealthPercent = 0;
        // [attack.army] no_frontline_ticks: how long an offensive without a frontline and without a fight goes on.
        unsigned armyNoFrontlineTicks = 240;
        // drop_in_sight: fighters are dropped only on a tile of the keeper from which they and the device see each
        // other (creatureSightTiles, the device's reach, the native line of sight); without one no fighter is
        // committed and the route goes on: it digs and bridges, or holds its cursor for the claim.
        bool deviceDropInSight = false;
        // [expansion.devices]:
        // attacking_doors: a door of a hostile player whose data names a trap is a device, with the 5 x 5 square
        // of the door's arm as its reach.
        // device_defence: an operation whose target is a device, or lies in a device's reach, takes the fighters at
        // hand up to fighters_max, and from retreat_after_losses on it retreats when the target took no damage for
        // engage_ticks.
        // working_positions: the working positions of an infinite gold objective are seeds of its guards, and its
        // route removes the hero devices that cover them before it arrives.
        // planned_ground: the line tests of a planned path treat its tiles still to be dug as open.
        bool attackingDoors = false, deviceDefence = false, workingPositions = false, plannedGround = false;
        // [economy.infinite_gold_cover]: the cover of infinite gold mining sites. coverRangeMargin is added to a
        // creature's native reach; a firing position is remembered coverMemoryTicks after a creature was last seen on
        // it.
        bool infiniteGoldCover = false;
        unsigned coverRangeMargin = 1, coverMemoryTicks = 1800;
        // [rooms.placement] heart_centred (acts with the site selection and room planning reconstructed).
        bool heartCentred = false;
        // With heartCentred. validate_plots: a site, the plot of an expansion included, is taken only when
        // every tile of it can become a room tile (plotTileUsable); a tile of a running plot that never can is passed over.
        // plot_stall_ticks: a tile the tile build waits at this long counts as such a tile (0: never).
        // extended_connection_tiles: without a site beside the keeper's rooms the whole map is searched for one that a
        // passage of at most this many tiles joins to the dungeon (0: no such search).
        bool validatePlots = false;
        unsigned plotStallTicks = 0;
        unsigned extendedConnectionTiles = 0;
        // When the extended search finds nothing, the passage may open the Heart's own wall ring
        // (open_heart_ring), then also cross the heroes' land where no hostile fighter is near (passage_hero_land).
        bool openHeartRing = false, passageHeroLand = false;
        // [rooms.construction] guard_room: false stops new Guard Rooms (native: true).
        bool guardRoomConstruction = true;
        // [economy.local_treasury] (acts with the tile build reconstructed; the expansion step's check starts it).
        bool localTreasury = false;
        unsigned localTreasuryMinDistance = 25; // walking tiles from the deposit to the nearest Treasury
        unsigned localTreasuryMaxTiles = 9, localTreasuryMinTiles = 4;
        unsigned localTreasuryMinDepositTiles = 4; // gold tiles of a finite deposit within the mining area
        // near_heart_distance: a new Treasury is built beside infinite gold that lies within this many tiles
        // of the Heart and has none (0: off; with heartCentred). remark_infinite_gold: the expansion's survey marks the
        // gem tiles beside the keeper's own ground that carry no dig mark.
        unsigned nearGoldDistance = 0;
        bool remarkInfiniteGold = false;
        // before_objectives: a local Treasury goes before every objective, and a running objective's route
        // gives it the task slot. gold_marks_by_demand: the seam dig marks finite gold only while the gold the keeper has,
        // its Imps carry and its marks hold does not cover the search threshold and the next room.
        bool treasuryFirst = false, goldMarksByDemand = false;
        // [creatures.expel]: creature types (CCreature +0x36F) expelled always, and types expelled while every room of
        // their mask exists. No rule: the step does nothing.
        uint8_t expelAlways[32] = {}; // room for every creature name of the configuration (27)
        uint8_t expelAlwaysCount = 0;
        struct ExpelRule {
            uint8_t creature = 0;
            uint32_t rooms = 0;
        };
        ExpelRule expelIfRooms[32];
        uint8_t expelIfRoomsCount = 0;
        // Population limits by creature type: the most creatures of the type (0: no limit;
        // [creatures.expel.maximum]), and how many stay when the type's room rule applies ([creatures.expel.keep]).
        uint8_t expelMaximum[64] = {}, expelKeep[64] = {};
        bool expelLimits = false; // a maximum is set
        bool expels() const {
            return expelAlwaysCount || expelIfRoomsCount || expelLimits ||
                (sacrifice && (templeAlwaysCount || templeLimits || templeExchange));
        }
        unsigned expelCheckTicks = 100;
        // replenish_ticks: the longest wait after a removal for the army to replenish (0: none).
        unsigned replenishTicks = 0;
        // [creatures.sacrifice]: while the keeper has a Temple its creatures can reach, these name the unwanted creatures
        // in place of the rules above: the types that always leave and the most of a type that stay (0: no limit). The
        // recipes the keeper may complete, by the creature each rewards (bit: creature type), and the highest level a
        // creature is offered at.
        bool sacrifice = false, templeLimits = false;
        uint8_t templeAlways[32] = {}, templeAlwaysCount = 0;
        uint8_t templeMaximum[64] = {};
        // exchange_only (bit: creature type): never unwanted; offered only as a step of a recipe that can be completed
        // now, and templeMaximum is then the number of the type kept out of every exchange.
        uint64_t templeExchange = 0;
        uint64_t sacrificeRecipes = 0;
        unsigned sacrificeMaxLevel = 10;

        // [expansion.route] planner: the route dig 004FDC50 takes the cursor's next tile of an
        // objective route and of a gold route from the least-cost path (planRoute) instead of the line walker 00502230.
        // The entry costs of a tile by its ground; own floor is the unit (1).
        bool routePlanner = false;
        struct RouteCosts {
            unsigned openGround = 2, earth = 6, gold = 5, waterBridge = 8, lavaBridge = 14, hostileFloor = 6,
                hostileDoor = 24;
            unsigned bend = 3;           // a turn onto a tile that is dug or bridged
            unsigned besideOwnFloor = 4; // a dug tile one of whose sides (across the direction) is the keeper's floor
            unsigned threatened = 0;     // a tile inside the reach of a hostile device (routeThreatened)
            // A solid tile of land the route may cross that Imps can dig, reinforced or not (0: blocked).
            unsigned hostileWall = 0;
            // A tile that is not the keeper's within guardReach tiles of a hostile fighter (0: nothing).
            unsigned guarded = 0, guardReach = 4;
            // The length of the route: added to every tile, the keeper's own floor too (0: nothing).
            unsigned tileLength = 0;
            // How many tiles longer an existing passage may be that replaces a wall breach (0: nothing).
            unsigned passageDetour = 0;
            // A tile of the keeper's own closed Heart ring (routeHeartRing), besides the cost of digging it: what a new
            // passage through the ring has to save. 60 is the way over ten tiles of the keeper's floor under the
            // shipped tile_length, so the ring is opened where the way round is clearly longer and stays closed else.
            unsigned heartRing = 60;
        };
        RouteCosts routeCosts;
        // [rooms.placement] open_heart_ring for the planned routes (gold, objectives, attacks, passages to a site): a
        // route may open the ring at that cost, on any side, one tile wide. Without it the ring is closed to them, a
        // gold route that has no other way apart.
        bool heartRingRoutes = false;
        // [expansion.door_breach]: acts only with the route planner. The path of an objective route may cross hero
        // floor and a hero door; the route waits at the door while fighters are dropped beside it.
        bool doorBreach = false;
        unsigned breachFightersUndefended = 1, breachFightersDefended = 2, breachFightersMax = 8;
        unsigned breachSuperiorityPercent = 125; // the force's threat against the defence's
        unsigned breachDefenceSteps = 12;        // the walk behind the door that counts its defenders
        unsigned breachMinimumHealthPercent = 50;
        unsigned breachEngageTicks = 480;        // without damage to the door: one escalation
        unsigned breachEscalations = 3;
        unsigned breachLimitTicks = 2880;
        bool breachCallToArms = false;           // call_to_arms = "after_escalation"
        // full_party: the operation asks for the configured fighters whatever is at hand, and goes on asking
        // while fewer were sent. military_wait_ticks: after this long an operation no longer waits for the end of an
        // attack or a Call to Arms and takes the fighters those leave (0: it waits for the end).
        bool breachFullParty = false;
        unsigned breachMilitaryWaitTicks = 0;
        // military_wait_when_short: the operation waits for the military only while the keeper's army, a Call to Arms
        // or an answer to an attack really runs and the party cannot be completed from the fighters at hand.
        // idle_redrop_ticks: without damage for so long the fighters that fight nobody are dropped again (0: never).
        bool breachWaitWhenShort = false;
        unsigned breachIdleRedropTicks = 0;

        // The levels of creature development. 0 is the native policy: the profile's skill level (+0x4B2 bits 19 to 22,
        // the attack level) is read in place, as the machine code reads it.
        // [training] train_to_level: the level the keeper's fighters are trained to (the readiness test's final walk,
        // the training moves' Combat Pit path choice and the wounded retreat's Combat Pit release). With it set, a
        // fighter that takes part in a combat operation is not sent to train.
        unsigned trainToLevel = 0;
        // [advantages] level_grant_to_level: the ceiling of the level grant of the readiness test.
        unsigned levelGrantToLevel = 0;

        // [defence] call_to_arms_removal_confirm_ticks: a removal the
        // native 004FEFC0 decided whose slap the banner ignored is repeated (the flag 0x80 set again, the cooldown
        // restored) for this many ticks from the first lost removal. 0: the native policy (never repeated).
        unsigned callToArmsConfirmTicks = 0;
        // [attack]:
        // count_combat_ready: the attack planner 004FAEF0 takes the army as ready when more than its
        // minimum_creatures (+0x4D7) creatures are combat-ready (non-workers at the attack level, not unconscious, not
        // held, not named by an expel rule), in place of the answer of its readiness test 004FAB10 (which then is not
        // called, so it grants no level).
        bool attackReadinessCount = false;
        // route_planner: a launched attack route is dug along the route planner's path up to the attacked keeper's
        // border (where the native enemy-land test stores the tunnel). A resumed tunnel keeps the line walker.
        bool attackRoutePlanner = false;
        // route_hero_land: the planned attack route crosses the heroes' land as an objective's route does
        // (its doors are breached), and ends at the attacked keeper's border only.
        bool attackHeroLand = false;
        // failed_route_refund: an attack route that ends without storing its tunnel (or a resumed tunnel that does not
        // arrive) returns one tunnel of the attacked keeper's budget, clears the planner's nibble and sets the attack
        // pause, which grows with the failed routes in a row against that keeper (attackPauseFactor).
        bool attackRefund = false;
        // use_open_route: a launched route that arrives over open ground is no failure (no pause), and no new route is
        // launched while the native attack front finds a way to the enemy (with [attack.army]).
        // plan_resumed_tunnels: a resumed tunnel is dug along the route planner's path too. resume_first_tunnel: a stored
        // tunnel is resumed before another is launched. An attack route is judged at its path, doors and devices by the
        // guarded objectives like any route, the attacked keeper's own forces apart.
        bool attackOpenRoute = false, attackPlanResumed = false, attackResumeFirst = false;
        // primary_opponent (Concentration of force): the planner 004FAEF0 attacks, resumes tunnels of and answers as an
        // attacker only the primary opponent (Development::Primary) while it stands; the attacked bits (+0x9B) keep only
        // its bit, so the attack front 004FE9C0 and the army go nowhere else. The primary is the player of the first
        // route the planner hands over; it is released when defeated or no longer hostile, or after
        // primaryUnreachableTicks of trying to attack without progress against it.
        bool primaryOpponent = false;
        unsigned primaryUnreachableTicks = 3600;
        // [defence] home_radius_tiles, with primary_opponent: while an offensive against the primary runs (its route,
        // or the army gathered or fighting), the attack response 004FE0B0 answers no threat farther than this many tiles
        // from the Dungeon Heart, and at home takes the army's fighters only when no other creature can answer.
        unsigned homeRadiusTiles = 20;

        // [rooms.captured]: rooms captured during the match from a hostile keeper or the heroes
        // (sell_enemy) and from the neutral player (sell_neutral) are sold; capturedCheckTicks spaces the scans of the
        // map's room tiles. Both off: the step does nothing (the native policy).
        bool sellCapturedEnemy = false, sellCapturedNeutral = false;
        // keep_gold_treasury: a captured Treasury with a gem tile within this many tiles of one of its
        // connected tiles is kept (0: off). The distance is the one a deposit's own Treasury may have
        // ([economy.local_treasury] min_distance).
        unsigned capturedTreasuryGemTiles = 0;
        unsigned capturedCheckTicks = 30;

        // [attack.army]: the keeper's hand gathers the fighters of an attack at the front
        // before the native Call to Arms is cast, brings reinforcements while it stands and takes the survivors home
        // after it; the native removal of the call by its timer waits while the army is engaged (at most
        // armyCallHoldTicks after the cast). The native functions still choose the target, cast and remove the call.
        bool army = false;
        unsigned armyMinimumLevel = 0;      // 0: the attack level of the profile
        unsigned armyMinimumHealthPercent = 50;
        unsigned armyMinimumFighters = 0;   // 0: more than the profile's minimum_creatures (+0x4D7)
        unsigned armyReserveFighters = 0;   // fit fighters that stay home, the weakest
        unsigned armyMusterPercent = 70, armyMusterLimitTicks = 240;
        bool armyReinforce = true;
        unsigned armyRedeployTicks = 300;   // a fighter sent is not sent again for this long
        unsigned armyFrontTiles = 12;       // walking tiles behind the drop tile a fighter walks by itself
        unsigned armyCallHoldTicks = 2400;
        bool armyReturn = true;
        unsigned armyReturnLimitTicks = 600;
        // without_call_to_arms: while the spell cannot be cast the hand gathers the army, and drops it at the front
        // again when it has nobody to fight, armyHandRedeployTicks after the last drop.
        bool armyWithoutCall = false;
        unsigned armyHandRedeployTicks = 120;
        // An attack by hand in which no fit fighter fought an enemy at the front for armyContactLimitTicks ends (0:
        // never for that); after it no attack by hand starts from a drop tile that is not nearer the front for
        // armyContactRetryTicks (0: the native pause alone).
        unsigned armyContactLimitTicks = 0, armyContactRetryTicks = 0;
        // drop_in_sight: an army gathered and fighting by hand is dropped only on a tile of the keeper from which its
        // fighters see a hostile creature; without one it waits, and the Imp relocation carries Imps to claim the
        // ground towards the front (Development::FrontClaim).
        bool armyDropInSight = false;
        // drop_in_sight is the frontline rule of both paths, the Call to Arms included: the army is gathered, dropped
        // and reinforced only on a frontline tile, from which its fighters see and can reach the attacked keeper's
        // creatures, doors, traps or land; without one nothing is mustered, dropped or cast. armyCastAtFront: the
        // army's own call is cast at the engagement point and moved forward (it needs the reconstructed attack
        // management 004FECE0, whose cast point a policy branch sets); without it, under the frontline rule, the army
        // never casts its own call and goes by hand. armyRetreat ([operations.retreat] retreat with the army): the
        // reassessment of a running offensive, its organised retreat, the hold and the recovery.
        bool armyCastAtFront = false, armyRetreat = false;
        // [attack.army] advance_superiority_percent (0: never): the army's banner moves on to the frontline ahead of it
        // although enemies still stand at it, once the keeper's fighters within remove_call_to_arms_range of the banner
        // have that many percent of the strength of the hostile creatures there. Not at a door or trap the army still
        // attacks, not beside the enemy Heart, not in a stand at home. Needs the frontline rule (drop_in_sight).
        // hold_from_progress: call_to_arms_hold_ticks counts from the offensive's last gain, not from the cast, so an
        // offensive that advances is not ended by the clock and one that stands still ends as before.
        unsigned armyAdvancePercent = 0;
        bool armyHoldFromProgress = false;
        // banner_move_wait_ticks: how long a reason to move the banner must last before it moves (0: the 30 ticks of
        // armyRetryTicks).
        // banner_place_limit_ticks (0: none): a banner that has stood at one place so long moves on to the frontline
        // ahead of it, whatever stands at it; without a frontline ahead it stays. recast_delay_ticks (0: at once): the
        // time between the removal of a moved banner and its cast at the new place; the army goes by hand meanwhile.
        // offensive_limit_ticks (0: none): an offensive ends so long after its fight began, whatever it gained.
        unsigned armyBannerMoveWait = 0, armyBannerPlaceLimit = 0, armyRecastDelay = 0, armyOffensiveLimit = 0;
        // [attack.army] call_removal_after, _enemy, _range, _own: the removal conditions of the army's own call in an
        // offensive (the army fights, not in a stand at home, and its call stands), in place of the profile's values
        // ([defence] remove_call_to_arms_after, _enemy, _range, _own). Every other call of the keeper (the defence's,
        // a stand at home) keeps the profile's values. Each is the value plus 1; 0: the profile's value.
        unsigned armyCallAfter = 0, armyCallEnemy = 0, armyCallRange = 0, armyCallOwn = 0;
        // [attack.force]: an offensive starts with forceStart percent of the strength that stands around the place to attack
        // and forceMinimum percent of the defence it expects: that strength and forceDistant percent of what the enemy has
        // elsewhere. The strongest fighters go until they have forceSend percent of the expected defence. After
        // forceWaitLimit ticks without a better share forceMinimum percent of it is enough, never less. An enemy that
        // can walk to the keeper's Heart is no offensive: the group for it goes at once, whatever the strengths. The attack begins when forceGather percent of the group's strength
        // stand at the front. Every forceReassess ticks the fight is judged again. forceContinue: an offensive that is ahead
        // and made progress in the last forceProgress ticks does not end by the clock of the call. forceBannerAll: a part of
        // the army goes by hand, the Call to Arms is cast for the whole army only. guardedByStrength: a guarded objective
        // also asks for forceStart percent of its guards; guardedStrengthOnly: that test replaces the number and the level.
        bool force = false;
        unsigned forceStart = 150, forceSend = 200, forceMinimum = 100, forceDistant = 50, forceGather = 80, forceWaitLimit = 2400,
            forceReassess = 30, forceProgress = 240;
        bool forceContinue = false, forceBannerAll = false, guardedByStrength = false, guardedStrengthOnly = false;
        // [defence] response_to_threat_fix and blocking_response_to_threat_fix: the two corrections Flame's attack response
        // carries, as switches of the reconstructed one (attackResponse). False, the native policy: the original's
        // owner test, which moves no fighter, and its choice, which never gets past a creature that cannot be lifted.
        bool responseOnOwnLand = false;
        bool responseSkipsBlocked = false;
        // [functions] make_happy: false keeps the reconstructed message handling from the creature care 004F9710, as if
        // the profile's two care flags (+0x4B6 bits 15 and 16) were off: the message is marked as read.
        bool makeHappy = true;

        // [defence] evacuate_wounded_in_combat: false keeps the wounded retreat 004FF260 from a creature that fights an
        // enemy, answers the Call to Arms or belongs to an operation or to the army.
        bool evacuateWounded = true;
        // With an explicit [defence] evacuate_wounded_in_combat (true or
        // false; "native" keeps the original), the wounded retreat 004FF260 passes over a creature the hand cannot take
        // (unconscious, captive, or not taken by the pick-up) and spends no action for it. The original spends one.
        bool woundedPassUntakeable = false;
        // [training] combat_pit_evacuate_below_percent, combat_pit_heal. The share of its full health
        // below which a fighter of the Combat Pit is carried out (0: the original half), before anything else the
        // wounded retreat does and whatever the keeper's fight flag says; false: the battle step casts no Heal at a
        // creature that only spars.
        unsigned pitEvacuateBelowPercent = 0;
        bool pitHeal = true;
        bool healImps = true; // [spells] heal_imps: the battle step's Heal may choose an Imp
        // [spells] create_gold: the spell is cast beside a Treasury (castCreateGold) and no more at the Heart's inside; the
        // mana a cast leaves. When it is cast: hard.createGold, whose defaults are the rule of every profile.
        bool createGold = false;
        unsigned createGoldReserve = 0;

        // [creatures.rescue]: the hand drops an Imp beside an unconscious creature of the keeper; the Imp's own job search
        // (00469240, the tiles within two of where it was dropped) then takes the creature to its Lair. rescueDistance:
        // how far from the creature, in walking tiles, the keeper's nearest ground may be.
        bool rescue = false, rescueDuringCombat = true;
        unsigned rescueImpsPerCreature = 1, rescueRetryTicks = 120, rescueKeepImps = 2, rescueDistance = 6;

        // [prisoners]. Both act only with the
        // reconstructed prisoner moves 005006D0 and the prisoner handling 0 (the Torture Chamber).
        //   - prisonerPriorities (conversion_priorities): when 005006D0 has chosen a hostile prisoner for the Torture
        //     Chamber, the hostile prisoner of the same prison with the highest prisonerRank that the keeper may lift goes
        //     instead; a prisoner of a do_not_convert type is never taken there. It is dropped on the tile of a free
        //     torture device; without one, or without such a prisoner, nobody is lifted and the action is kept. The draws
        //     that choose the prison, the prisoner and the chamber, and every other path, stay the original's.
        //   - prisonerHealing (heal_tortured): before the moves, the keeper's Heal (spell 10) is cast at the prisoner in
        //     its Torture Chamber of the highest category, then the lowest health share, whose health share is below
        //     healBelowPercent and that is to be converted (every category but do_not_convert); only while the engine
        //     accepts the cast (004BAFA0, 004BE390, 004BBA40) and the mana after it keeps healManaReserve. A
        //     prisoner is healed again after healRepeatTicks at the earliest. A cast spends one action.
        bool prisonerPriorities = false, prisonerHealing = false;
        // [prisoners] kill_unwanted: with a Graveyard, a prisoner that is not to be converted (do_not_convert) is slapped
        // to death in the Prison, so that its body can go to the Graveyard.
        bool killUnwanted = false;
        unsigned healBelowPercent = 0, healManaReserve = 0, healRepeatTicks = 0;
        // [training.research]. While research the configuration requires
        // is open (a spell, a spell upgrade or a room that can be researched), a creature of researchCreatures (bit: type
        // id) at researchLevel or above is not sent to train (the training moves 004FF5C0, the job moves 00503690), and
        // the job moves take it out of its training, or out of idleness, into the Library. Below the level it trains by
        // the ordinary rules. No Library, nothing open, or no step of the research order done for researchStallTicks
        // while researchers are kept: training goes on as without the policy.
        bool research = false;
        uint64_t researchCreatures = 0;
        unsigned researchLevel = 3, researchStallTicks = 4800;
        uint32_t researchSpells = 0, researchUpgrades = 0, researchRooms = 0; // bit n: keeper spell or room type n

        // [defence.hero_combat]. A fight with the heroes alone is answered (the respond-to-attack
        // task of 004F9B90, the Call to Arms of the battle step 00503060) only where the keeper has something at stake
        // (heroFightJustified): one of its rooms, a gem seam it can work, the running route, its operation or its army.
        // A rival keeper's attack and an attack on a room (004FA000) are always answered.
        bool heroCombat = false;
        unsigned heroAssetTiles = 6, heroRouteTiles = 4;

        // [defence.guard_room]. The Guard Room is a room of the common controls. guardInOrder ([rooms.priority] order
        // names guard_room): the reconstructed selection 004F93B0 chooses it at its place in the order while fewer
        // than guardMaximum stand (a policy branch; natively it never does).
        // guardRooms ([defence.guard_room] strategic_placement): the site selection takes, for a Guard Room token, the
        // site at the approach of the rival keepers it values most (guardSiteValue) before the common search, and a Guard
        // Room farther than guardHeartDistance tiles from the Heart gets a Lair and a Hatchery beside it, through the
        // native plot dig and tile build.
        bool guardInOrder = false;
        bool guardRooms = false;
        // [rooms.priority] order is set: a room lost to an enemy (message 35) does not put the next room of the order
        // in front of the room the keeper is saving for (selectRoomAfterLoss). Natively the selection passes over the
        // room of the build slot whether or not that room is being built.
        bool orderKeepsPlanned = false;
        // A request list of the policy ([rooms.priority] allowed_creature_requests or allowed_expansion_requests) is set.
        // A creature's request for the room built last is taken like any other: natively it is lost, because the build slot
        // still names that room (requestRoom).
        bool requestsKeepLast = false;
        unsigned guardMaximum = 1, guardHeartDistance = 20, guardLairTiles = 9, guardHatcheryTiles = 9;
        unsigned guardSupportDistance = 8, guardSiteDistance = 6, guardConnectionTiles = 8;
        unsigned guardSharedValue = 40, guardDepthCost = 3, guardNarrowValue = 5, guardCrossingValue = 15;
        unsigned guardCheckTicks = 480;

        // [rooms.placement].
        //   - fullSizeSites (full_size_sites): the heart-centred site selection takes a site of the native search only
        //     when its plot has the configured area. The native search plans a square of the area's whole root and adds
        //     the missing row only for a profile with a room gap, so an area that is no square (12, 15, 20) comes out
        //     smaller. Without such a site the extended search places the true rectangle (plotSides); only when that
        //     finds none either is the smaller native site taken (FULL_SIZE_SITE_NOT_FOUND).
        //   - neutralClaimTicks (neutral_room_claim_ticks; 0: the native rule, no limit): how long room planning 004FC690
        //     may want to claim a neutral room of the type it is to build before it builds the room itself.
        //   - farConnectionTiles (far_connection_tiles; 0: none): the passage the extended search may plan when the
        //     ordinary one (extended_connection_tiles) finds no site of the full size: distant ground of the keeper,
        //     ground that can be dug and sites that need a long corridor (a smaller room only as
        //     the last resort, after this search).
        //   - clearDevices (clear_own_devices): the tile build sells a door or a trap of the keeper that stands on a tile
        //     of the plot and keeps the engine from building there (the native sale actions 0x33 and 0x35, with their
        //     refund), one per pass.
        bool fullSizeSites = false, clearDevices = false;
        unsigned neutralClaimTicks = 0, farConnectionTiles = 0;
        // [rooms.upkeep]: a step beside the Guard Room step. A room of the keeper that has lost tiles
        // (restoreRooms) or is smaller or narrower than its configured size (expandRooms) is completed through the native
        // plot dig and tile build with the expansion token. roomTargetArea: the configured area by room type (0: the
        // profile's own, +0x97); upkeepRooms: the types that have an area.
        bool restoreRooms = false, expandRooms = false;
        bool disposeBridges = false; // [rooms.upkeep] dispose_bridges
        // [creatures.elite]: a step of the room upkeep. An elite creature comes out of a Portal of the keeper while the
        // keeper's rooms stand in its pattern (004DCF50, 004DD130). The step chooses the pattern of the best rank
        // (elitePriority by type id - 32; 0: never) and the ground on which it changes least, digs what is missing through
        // the native plot dig, turns the tiles over one by one with the keeper's own sale and building (each paid), keeps
        // the last tile back until the creature can come, and builds the rooms back afterwards.
        bool elite = false, eliteDuringAttack = false;
        uint8_t elitePriority[13] = {};
        uint32_t eliteRooms = 0;
        unsigned eliteMinimumOrdinary = 1, eliteMinimumCreatures = 0, eliteAfterTicks = 0, eliteGoldReserve = 0;
        unsigned eliteMaximumCost = 0, eliteMaximumDig = 49, eliteReusedPercent = 0, eliteFreeBeds = 1;
        unsigned elitePortalWaitTicks = 0, eliteWaitLimitTicks = 2400, elitePrepareLimitTicks = 1200, eliteAttempts = 2;
        unsigned eliteRetryTicks = 2400, eliteCheckTicks = 240;
        unsigned upkeepCheckTicks = 240, upkeepQuietTicks = 600, upkeepSafeTiles = 8;
        // [rooms.upkeep] rebuild_destroyed, restore_access, rebuild_isolated, rebuild_elsewhere_after_ticks: a room
        // lost completely is built again at its place (its whole price), elsewhere after rebuildElsewhereTicks; a room
        // creatures cannot reach gets a route from the keeper's reachable ground (an objective route of the kind
        // Reconnect); a room of a type of rebuildIsolated that stays cut off is built again in the connected dungeon.
        bool rebuildDestroyed = false, restoreAccess = false;
        uint32_t rebuildIsolated = 0;
        unsigned rebuildElsewhereTicks = 1200;
        // [rooms.upkeep] required_rooms, prefer_combat_pit, required_rooms_wait_ticks: the rooms (a mask of room types;
        // bit behavior::trainingOrPit for a Training Room or a Combat Pit) whose absence holds back the growth of
        // undersized rooms (expandRooms), for at most upkeepRequiredWaitTicks each. Repairs never wait.
        uint32_t upkeepRequired = 0;
        bool upkeepPreferPit = false;
        unsigned upkeepRequiredWaitTicks = 2400;
        uint8_t roomTargetArea[32] = {};
        uint32_t upkeepRooms = 0;
        // [economy.mining_relief]: while the keeper holds reliefReserveGold, other work waits for its Imps and
        // no Treasury with room is within reliefHaulTiles of a marked gem, the gem marks are released and not made again
        // (the seam dig 004FD750, the connection of a gold tile, remark_infinite_gold), until the gold falls below
        // reliefResumeGold, a near Treasury has room or the Imps have had no other work for a while.
        bool miningRelief = false;
        unsigned reliefHaulTiles = 24, reliefReserveGold = 20000, reliefResumeGold = 10000, reliefCheckTicks = 120;
        // [creatures.imp_relocation]: the hand carries an Imp to where the keeper's task works (the plot, the route, the
        // dig marks) while fewer than relocationImpsAtWork Imps are within relocationWorkTiles of it.
        bool impRelocation = false;
        unsigned relocationCheckTicks = 240, relocationWorkTiles = 12, relocationImpsAtWork = 3;
        // [creatures.imp_logistics]: in place of the relocation's one look per relocationCheckTicks, Imps are carried to
        // every tile the keeper's work waits at while the tile has a free place, at most logisticsMoves a tick and never
        // with the last unit of the budget. Only Imps on a walk of logisticsMinimumWalk tiles or more to that very tile,
        // idle ones, and reinforcing ones beyond logisticsReinforcing are taken, each once per logisticsPerImpTicks.
        bool impLogistics = false;
        unsigned logisticsPerImpTicks = 60, logisticsMinimumWalk = 6, logisticsReinforcing = 1, logisticsMoves = 2;
        // claimObjectives: the claim of a Portal or a Mana Vault whose way is open is work until the keeper owns it, before
        // the route and every room. realCapacity: an idle Imp near a tile takes one of its places by itself, and an Imp
        // leaves a wall only for a tile the hand can put it beside (two tiles, the engine's own search) where the work
        // still lasts logisticsMinimumWork ticks. goldFromWalls: while the next room waits for its gold, marked gold takes
        // Imps from the walls too.
        bool claimObjectives = false, realCapacity = false, goldFromWalls = false;
        unsigned logisticsMinimumWork = 0;
        // [training] return_health_percent, redrop_ticks: the training moves take a fighter with that share of its health
        // (0: never) again so many ticks after a drop, in place of the native 300 (004FF731).
        unsigned trainingReturnHealth = 0, trainingRedropTicks = 60;
        // [scheduler]. scheduler: a turn of the task slot that gave no order and changed nothing costs no unit and ends
        // the slot's turns of the tick. parkRooms: a marked room leaves the slot and is built beside it, at most
        // parkedTilesPerTick tiles a tick; no other room is begun meanwhile. loanAfterTicks (not 0): a route that has
        // waited so long at one tile lends the slot for the choice and the marking of a room, within one tick, while at
        // least loanMinimumImps Imps are idle or reinforce walls.
        bool scheduler = false, parkRooms = false;
        unsigned parkedTilesPerTick = 2, loanAfterTicks = 0, loanMinimumImps = 2;
        // prepareRoom: while a room is parked, the passage and the plot of the next room of the order are dug and claimed,
        // for no gold, by Imps nothing else has a place for: at least prepareMinimumImps idle or reinforcing ones, a
        // passage of at most preparePassageTiles, and only when the room can be paid within prepareWithinTicks.
        bool prepareRoom = false;
        unsigned prepareMinimumImps = 3, preparePassageTiles = 12, prepareWithinTicks = 600;
        // [rooms.narrow]: the Workshop and the Torture Chamber are built as a line one tile wide along a wall that carries
        // furniture: narrowFirst tiles, then narrowStep more whenever the creatures the room attracts have taken its places
        // but narrowSpare, up to narrowLength tiles; along the wall round the Dungeon Heart (narrowRing, the Workshop alone)
        // on round the Heart up to narrowMaximum. The first tiles wait narrowWallWait ticks at most for a wall that is still
        // to be reinforced.
        bool narrowWorkshop = false, narrowTorture = false, narrowRing = false;
        unsigned narrowFirst = 3, narrowStep = 2, narrowLength = 9, narrowMaximum = 32, narrowSpare = 1, narrowWallWait = 1200;
        bool narrowRooms() const { return narrowWorkshop || narrowTorture; }
        // [hard_strategy] (hard_strategy.inc): the competitive strategy of AAO Hard, apart from the rules above. Its rooms
        // are developed by stages beside the task slot, in place of the room planning; every other keeper never enters it.
        struct HardRules {
            // rooms: primary (their order; each begins with its [rooms.size]), then the growth to the targets, then growth by
            // need; every other room waits for secondaryFighters of secondaryLevel, or for secondaryWaitTicks.
            bool rooms = false, eliteLayouts = false, treasuryOnGold = false, growByNeed = false;
            uint8_t primary[15] = {}, primaryCount = 0;
            unsigned parallelRooms = 2, tilesPerTick = 2, lairSpareBeds = 3, lairMaximum = 64;
            unsigned pitMaximum = 100; // combat_pit_maximum_tiles
            unsigned libraryTiles = 25, combatPitTiles = 49, templeTiles = 25;
            // The order in which the rooms come to their targets (targetCount 0: Temple, Library, Combat Pit); the patterns of
            // the elite creatures come after so many of them.
            uint8_t targets[3] = {}, targetCount = 0;
            unsigned layoutsAfter = 1;
            // The Portal weighs a creature type by the places its room offers less those of the type the keeper has: with
            // growByNeed the room of a wanted type grows while fewer than recruitPlaces are left.
            unsigned recruitPlaces = 8, secondaryFighters = 8, secondaryLevel = 3, secondaryWaitTicks = 4800;
            // The wanted types whose room grows for them, in this order (recruitCount 0: all five of the source), the tiles of
            // Combat Pit a fighter and the creatures a tile of Hatchery is counted with; rooms (bits by type) the keeper never
            // builds as one of no stage; how long a tile that costs more than there is keeps the cheaper ones waiting.
            uint8_t recruits[5] = {}, recruitCount = 0;
            unsigned pitTilesPerFighter = 3, creaturesPerHatcheryTile = 2, shortGoldTicks = 600;
            uint32_t excludedRooms = 0;
            // The mana a Knight's exchange has to see is not spent on Imps beyond keepManaImps; Wizards after the research.
            // (all of it, or wizardSpells when the list is not empty).
            bool keepMana = false, wizardsLater = false;
            uint32_t wizardSpells = 0;
            unsigned keepManaImps = 8;
            // keepManaFor: the creature types whose exchanges the mana is kept for (0: Knights); keepManaSpells: the spells a
            // battle away from home goes without meanwhile.
            uint64_t keepManaFor = 0;
            uint32_t keepManaSpells = 0;
            unsigned keepManaTicks = 3600; // for so long at a time, then as long not
            unsigned healReserve = 0, attackReserve = 0; // the mana a healing, an attacking spell of a battle away from home leaves
            unsigned callReserve = 0; // the mana the army's own Call to Arms leaves (0: its cost again)
            // exchangesFirst: a creature whose exchange can be completed is kept from training and jobs and taken as soon as the
            // engine lets the hand have it, one exchange after the other. trainAfterSpells: with these spells known the Combat
            // Pit comes before further research (0: never).
            // exchangeReserve: how many of a type are kept waiting for it at a time, and for how long at most; interval: the
            // least time between two exchanges.
            bool exchangesFirst = false;
            unsigned exchangeReserve = 64, exchangeReserveTicks = 480, exchangeInterval = 0;
            uint32_t trainAfterSpells = 0;
            unsigned researchersKept = 0; // so many go on researching all the same, the strongest
            // hand (hand_management.inc): the hand saves the creatures their walks. handPriority: which kind goes first (1 before
            // 9; 0: that kind never): wounded, home, care, training, research, gold (the Imps between a mine and a Treasury).
            // The shortest way worth it, the moves a tick, and the pause of a creature between two of them.
            bool hand = false;
            uint8_t handPriority[6] = {1, 2, 3, 4, 5, 6};
            unsigned handMoves = 2, handWalk = 3, handImpWalk = 4, handAgainTicks = 40, handImpAgainTicks = 8;
            unsigned handReservePercent = 50; // of the tick's actions, left to the steps behind it
            // The numbers of the rooms' work, each with the value it had as a constant.
            unsigned stallTicks = 900, retryTicks = 600, layoutRetryTicks = 2400, loadPerImp = 4, secondLairTiles = 9;
            unsigned treasuryFullPercent = 85, treasuryStep = 6, hatcheryStep = 3, combatPitStep = 7, libraryStep = 5, templeStep = 5;
            unsigned recruitStep = 0;      // 0: a size for each room (hardRecruits)
            unsigned payableWaitTicks = 0; // payable_routes: 0 waits for ever
            unsigned urgentPercent = 0;    // guarded infinite gold for a keeper without other gold; 0: the usual rule
            unsigned pauseTicks = 0;       // after a drop, for every step but the hand's own errands; 0: the native 300
            // Numbers of the strategy. layoutReusePercent 0: a third of the pattern.
            unsigned fullTicks = 240, layoutReusePercent = 0, bridgePatienceTicks = 240, mineReach = 12, mineBatch = 8, mineTicks = 30,
                handErrandAgainTicks = 300, handHaulTicks = 120;
            bool libraryLayoutFirst = true;
            // [hard_strategy.offence] and [hard_strategy.scheduler]; 0 and false: the rules without them.
            unsigned recoveryLimitTicks = 0, attackTurnTicks = 0, homeFighters = 1, homePercent = 0, homeHoldTicks = 0, reservedActions = 0;
            // recovery_mode (0 fixed, 1 dynamic, 2 hybrid), recovery_minimum_ticks (hybrid: no look before),
            // recovery_reassess_ticks (between two looks), recovery_strength_percent (the fit army against the defence that
            // defeated it), recovery_gain_percent (how much better the army must stand against the rival than at the retreat).
            unsigned recoveryMode = 0, recoveryMinimumTicks = 0, recoveryReassessTicks = 300, recoveryStrengthPercent = 100,
                recoveryGainPercent = 10;
            bool handGoesOn = false, everyTick = false, duringOperations = false;
            // create_gold: below goldThreshold (0: the profile's gold_search_threshold) and, unless proactive, while the gold
            // mined (measured over incomeTicks) will not make it up within expectedTicks; never above maximumIncome in 1000
            // ticks (0: any); from minimumMana on, at most every intervalTicks. before...: it does not wait for the mana of
            // an exchange, of an Imp the keeper is short of, or for the end of a fight; below firstBelow gold for none of them.
            struct CreateGold {
                unsigned goldThreshold = 0, minimumMana = 0, intervalTicks = 30, incomeTicks = 600, expectedTicks = 600, maximumIncome = 0,
                         firstBelow = 0;
                bool proactive = false, beforeExchanges = false, beforeImps = false, beforeBattle = false;
            } createGold;
            bool claimFirst = false, spreadOut = false; // the Imps of [creatures.imp_logistics]
            // [hard_strategy.imps] route_imps, portal_route_imps: so many Imps are kept at the tiles of the route in the
            // task slot (of a route to a neutral Portal: the second number, when it is set). While fewer work there, the
            // hand also takes Imps that dig or claim other ground (rooms, marks), never one of the army's ground or of an
            // objective's claim; with route_takes_miners also one that mines and carries nothing. 0: the route gets idle
            // Imps and spare wall builders only, as every other tile does.
            unsigned routeImps = 0, portalRouteImps = 0;
            bool routeTakesMiners = false;
            // The gold for the way to the next gold; no route that cannot be paid; a room tile sold for a bridge; the army
            // against doors and traps alone (devicesLevel, 0: as against creatures) and against a measured danger.
            bool reserve = false, payableRoutes = false, sellForBridges = false;
            unsigned reachablePercent = 50, paydayPercent = 100, devicesLevel = 0, dangerPercent = 0;
            uint32_t sellRooms = 0;
            unsigned goldReachTiles = 24; // new tiles of a passage to finite gold that counts as within reach
            // A guarded objective by the army's strength against its defenders: the share asked to start, by its kind (Portal,
            // infinite gold, any other), and to go on; strengthOnly: in place of the number and the level.
            bool guardedByStrength = false, guardedStrengthOnly = false;
            unsigned guardedPercent[3] = {150, 150, 150}, guardedKeepPercent = 100;
            // The share for an objective of the kind (Memory::Objective); running: its operation goes on.
            unsigned guardedShare(unsigned kind, bool running) const {
                return running ? guardedKeepPercent : guardedPercent[kind == 1 ? 0 : kind == 2 ? 1 : 2];
            }
            bool any() const {
                return rooms || keepMana || healReserve || attackReserve || wizardsLater || exchangesFirst || trainAfterSpells || hand || claimFirst || spreadOut || reserve || payableRoutes ||
                    sellForBridges || devicesLevel || dangerPercent || guardedByStrength;
            }
        } hard;
        // [construction] start_tiles (not 0): a room is begun with the gold for so many tiles, in place of
        // initialTilesPercent. [economy] route_width: a planned route also marks the earth beside its path.
        unsigned startTiles = 0, routeWidth = 1;
        // [creatures.welfare]: a creature that is hungry, unpaid or on its way to food, pay or its Lair is not
        // moved by the training moves, the job moves or the research policy (welfareHold), for at most
        // welfareHoldLimitTicks; one whose need has lasted welfareNeedTicks is carried to a Hatchery with food
        // (welfareFeed) or a Treasury that holds gold (welfarePay). welfareKeepAngry: the disposal of an angry creature
        // 004F9520 takes a creature whose greatest grievance is hunger or pay to that room instead of the Temple or the
        // Portal. Combat and emergency moves are never held. Nothing is created: the food and the gold are the keeper's.
        bool welfare = false, welfareHold = false, welfareFeed = false, welfarePay = false, welfareKeepAngry = false;
        unsigned welfareCheckTicks = 60, welfareNeedTicks = 300, welfareHoldLimitTicks = 2400;
        // critical_recovery: a creature in critical condition (angry, leaving, or angry for hunger or pay;
        // Development::Resting) is passed over by the army and by the attack response until it has recovered, and the
        // welfare step carries it to its food or pay at once, the army notwithstanding.
        bool welfareCritical = false;

        // The conversion category of a creature type (index: the type id, CCreature +0x36F) when the prisoner belongs to
        // the hero player ([prisoners.heroes]) or to a keeper ([prisoners.keepers]); 0 is Unlisted.
        uint8_t heroCategory[64] = {}, keeperCategory[64] = {};

        // The memory of the enhanced branches; null with the native policy.
        Memory *memory = nullptr;
    };

    // The conversion categories of [prisoners.heroes] and [prisoners.keepers]. A type no list names is Unlisted: it is
    // tortured after every listed convertible type, and a DoNotConvert type never.
    enum class PrisonerCategory : uint8_t { Unlisted, DoNotConvert, Minimal, Low, Medium, High, VeryHigh };
    // The order of the categories, higher first: DoNotConvert 0, Unlisted 1, Minimal 3 .. VeryHigh 7.
    constexpr unsigned prisonerCategoryOrder(PrisonerCategory category) {
        return category == PrisonerCategory::Unlisted ? 1u
            : category == PrisonerCategory::DoNotConvert ? 0u : unsigned(category) + 1u;
    }
    // The torture order, larger first: the category, then the level.
    constexpr unsigned prisonerRank(PrisonerCategory category, unsigned level) {
        return prisonerCategoryOrder(category) * 64u + (level < 63u ? level : 63u);
    }
    static_assert(prisonerRank(PrisonerCategory::VeryHigh, 1) > prisonerRank(PrisonerCategory::High, 63) &&
                  prisonerRank(PrisonerCategory::Minimal, 1) > prisonerRank(PrisonerCategory::Unlisted, 63) &&
                  prisonerRank(PrisonerCategory::Unlisted, 1) > prisonerRank(PrisonerCategory::DoNotConvert, 63),
                  "the category comes before the level");
    // The name of a category for the records.
    inline const char *prisonerCategoryName(PrisonerCategory category) {
        switch (category) {
            case PrisonerCategory::Unlisted: return "unlisted";
            case PrisonerCategory::DoNotConvert: return "do_not_convert";
            case PrisonerCategory::Minimal: return "minimal";
            case PrisonerCategory::Low: return "low";
            case PrisonerCategory::Medium: return "medium";
            case PrisonerCategory::High: return "high";
            case PrisonerCategory::VeryHigh: return "very_high";
        }
        return "unknown";
    }

    // The distance between the pinned image base 00400000 and where the image actually is. It is 0 in the game
    // (the executable has no relocations and always loads at its base). Only the equivalence test, which runs the
    // original bytes from a relocated copy, sets it.
    extern uintptr_t imageDelta;

    // Would the line walker 00502230 run for ever from the keeper's cursor to its target (it changes nothing), and how often it
    // was not called for that reason (Use::endlessWalkGuard; for the record of the caller).
    bool passageNeverEnds(dk2::MyComputerPlayer &computer);
    extern unsigned endlessWalksStopped;

    // [creatures.elite]. The matcher 004DD130 in C++: does a pattern of the elite type stand in the keeper's rooms. The
    // anchor is a room of the pattern's anchor type with exactly its tiles; from that room's first tile the search climbs
    // north, else west, inside the room, and the window begins where it stops. Reads only.
    bool elitePatternStands(dk2::MyComputerPlayer &computer, unsigned id);
    // May a new room of the type be planned on the tile (the plot check of the site searches; none on or beside the window
    // of a running pattern).
    bool plotTileOpen(dk2::MyComputerPlayer &computer, const Use &use, unsigned room, int x, int y);
    // The elite type of a creature (32 to 44), 0 for every other: an elite has the type id of its ordinary kind
    // (CCreature +0x36F, set by 004B7900 from the definition's byte +0x5B3) and is known by its definition only.
    unsigned eliteType(const dk2::CCreature &creature);

    // Call sites: exactly one implementation runs per call.
    int selectRoom(dk2::MyComputerPlayer &computer, const Use &use);
    void planRoom(dk2::MyComputerPlayer &computer, const Use &use);
    // A loaded game: the keeper's first tick with the saved native state and an empty memory. What the memory needs to
    // go on with the task the slot holds is read from the saved state (the attack route, the primary opponent, the
    // objective of a route). Nothing under the native policy.
    void restoreFromSave(dk2::MyComputerPlayer &computer, const Use &use);
    // With every loaded game, whatever its memory file holds: a Call to Arms an operation had cast is taken away, also one
    // whose banner appears only after the load.
    void takeBackSavedCall(dk2::MyComputerPlayer &computer, const Use &use);
    char selectRoomSite(dk2::MyComputerPlayer &computer, char actionsLeft, const Use &use);
    void searchGold(dk2::MyComputerPlayer &computer, const Use &use);
    char digRoomPlot(dk2::MyComputerPlayer &computer, char actionsLeft, const Use &use);
    char buildRoomTiles(dk2::MyComputerPlayer &computer, char actionsLeft, const Use &use);
    int expandRoom(dk2::MyComputerPlayer &computer, dk2::CRoom *room, const Use &use);
    int findClaimRouteTile(dk2::MyComputerPlayer &computer, int position, int size, uint16_t *tile, const Use &use);
    dk2::MyPlayerMessage *handleMessages(dk2::MyComputerPlayer &computer, const Use &use);
    int untagGold(dk2::MyComputerPlayer &computer, const Use &use);
    char startGoldRoute(dk2::MyComputerPlayer &computer, char actionsLeft, const Use &use);
    char digGoldSeam(dk2::MyComputerPlayer &computer, char actionsLeft, const Use &use);
    void scanGoldDeposits(dk2::MyComputerPlayer &computer, const Use &use);
    char digRoute(dk2::MyComputerPlayer &computer, char actionsLeft, const Use &use);
    int testEnemyLand(dk2::MyComputerPlayer &computer, int position, const Use &use);
    int checkArmyReadiness(dk2::MyComputerPlayer &computer, const Use &use);
    char moveToTraining(dk2::MyComputerPlayer &computer, char actionsLeft, const Use &use);
    int moveToJobs(dk2::MyComputerPlayer &computer, int actionsLeft, const Use &use);
    int testResearchJob(dk2::MyComputerPlayer &computer, const Use &use);
    int testTrainingJob(dk2::MyComputerPlayer &computer, const Use &use);
    void makeRoomForResearcher(dk2::MyComputerPlayer &computer, const Use &use);
    int disposeOfAngryCreature(dk2::MyComputerPlayer &computer, uint16_t tag, const Use &use);
    void activateSpecials(dk2::MyComputerPlayer &computer, const Use &use);
    // With [prisoners] heal_tortured the Heal of a tortured prisoner (healPrisoners) comes first.
    char movePrisoners(dk2::MyComputerPlayer &computer, char actionsLeft, const Use &use);
    char retreatWounded(dk2::MyComputerPlayer &computer, char actionsLeft, const Use &use);
    char respondToAttack(dk2::MyComputerPlayer &computer, char actionsLeft, const Use &use);
    // Attack management.
    char manageAttack(dk2::MyComputerPlayer &computer, char actionsLeft, const Use &use);
    // [attack.army]: the army step of the tick, right after the Call to Arms removal test; no native
    // counterpart. One creature of the keeper is carried per call for one unit of the budget: a fighter to the front
    // while the army is gathered or fights, a survivor home after it. The budget is unchanged without an operation.
    char commandArmy(dk2::MyComputerPlayer &computer, char actionsLeft, const Use &use);
    // [creatures.rescue]: the rescue step of the tick, after the retreat of an operation; no native
    // counterpart. At most one Imp is dropped per call, for one unit of the budget.
    char rescueFallen(dk2::MyComputerPlayer &computer, char actionsLeft, const Use &use);
    // [economy.mining_relief], [creatures.imp_relocation]: the workforce step of the tick, after the
    // rescue step; no native counterpart. It judges the mining relief, releases gem marks while it holds (a few per call,
    // no budget, as the cover scan releases its marks) and carries at most one Imp to the keeper's work for one unit of
    // the budget. The budget is unchanged with both policies off.
    char manageWorkforce(dk2::MyComputerPlayer &computer, char actionsLeft, const Use &use);
    // [scheduler]: the task slot of the tick. Without the policy slotMark and slotWaited do nothing, no room is parked and
    // no loan is due.
    // slotMark: what a turn of the slot can change; slotWaited: the turn since the mark gave no order and changed
    // nothing (never true while an operation at a door or a device runs).
    struct SlotMark {
        bool known = false;
        uint32_t flags = 0, cursor = 0, target = 0;
        int32_t money = 0, mana = 0;
        uint16_t freeTasks = 0;
        uint8_t token = 0;
        uint32_t operation = 0; // the operation at a door or a device, if one runs
    };
    SlotMark slotMark(dk2::MyComputerPlayer &computer, const Use &use);
    bool slotWaited(dk2::MyComputerPlayer &computer, const Use &use, const SlotMark &mark);
    // The slot holds a marked room (task phase 3): it is written down and the slot goes on as after a finished plot.
    bool parkRoom(dk2::MyComputerPlayer &computer, const Use &use);
    // The end of the tick, with the units that are left: the parked room is built on; the Imps are sent where the work
    // waits ([creatures.imp_logistics]).
    char buildBesideSlot(dk2::MyComputerPlayer &computer, char actionsLeft, const Use &use);
    char sendSpareImps(dk2::MyComputerPlayer &computer, char actionsLeft, const Use &use);
    // The running route waits and a room could be begun beside it. beginLoan puts the route aside and frees the slot;
    // endLoan keeps the room that was marked meanwhile as the parked one (else forgets the try) and puts the route back
    // on its tile. Both within one tick.
    struct SlotLoan {
        uint8_t plan[0x24]{};
        uint32_t flags = 0;
        int32_t counter = 0;
        uint32_t goldNeeded = 0;
        uint8_t token = 0, nextRoom = 0;
        Memory::Development development;    // as it was: a loan in vain leaves nothing behind
        uint8_t asked = 0;                  // diagnostics only: the room that was judged, and why none was marked
        const char *why = "NO_ROOM_MARKED";
    };
    // The task phases 0 to 2 as the tick runs them: room planning, the site search, the plot dig.
    struct LoanPhases {
        virtual void plan(dk2::MyComputerPlayer &computer) = 0;
        virtual void site(dk2::MyComputerPlayer &computer) = 0;
        virtual void mark(dk2::MyComputerPlayer &computer) = 0;

    protected:
        ~LoanPhases() = default;
    };
    bool loanDue(dk2::MyComputerPlayer &computer, const Use &use);
    void beginLoan(dk2::MyComputerPlayer &computer, const Use &use, SlotLoan &loan);
    bool endLoan(dk2::MyComputerPlayer &computer, const Use &use, const SlotLoan &loan);
    // A whole loan: the room the order names next is chosen, its site found and its plot marked. True: it is parked.
    bool lendSlot(dk2::MyComputerPlayer &computer, const Use &use, LoanPhases &phases);
    // [scheduler] prepare_room, after the Imps were sent: the prepared ground is looked at, or the next room's is chosen and
    // marked. True: ground was marked, for one unit of the budget.
    bool prepareRoom(dk2::MyComputerPlayer &computer, const Use &use, LoanPhases &phases);
    // [creatures.welfare]: the welfare step of the tick, after the workforce step; no native
    // counterpart. It watches the needs of the keeper's creatures and carries at most one to a Hatchery or a Treasury per
    // call, for one unit of the budget. The budget is unchanged with the policy off.
    char tendCreatures(dk2::MyComputerPlayer &computer, char actionsLeft, const Use &use);
    // [hard_strategy.hand]: the moves that save the keeper's creatures their walks, after the welfare step; no native
    // counterpart. One unit of the budget a move; `reserve` units are left to the steps behind it.
    char manageHand(dk2::MyComputerPlayer &computer, char actionsLeft, char reserve, const Use &use);
    // [spells] create_gold: one cast of Create Gold beside a Treasury with room, for one unit of the budget; no native
    // counterpart (the original's own cast 004FD619 misses).
    char castCreateGold(dk2::MyComputerPlayer &computer, char actionsLeft, const Use &use);
    int findAttackFront(dk2::MyComputerPlayer &computer, const Use &use);
    // Diagnostics only: what the last call of findAttackFront saw at the last attacked player it tried, for
    // ARMY_WAITS cause=NO_FRONT. The reconstruction of 004FE9C0 writes it beside its own work, from values it
    // computes anyway (no extra read, draw or call); no decision reads it. With the original machine code
    // (reconstruction.attack_front off) the step is NotRun.
    enum class FrontStep : uint8_t {
        NotRun,           // the original machine code ran
        NoAttackedPlayer, // no player bit set (+0x4D2 == 0)
        NoPlayer,         // the bit's list element is the null pointer (the bit is cleared)
        NoHeart,          // the player has no Dungeon Heart
        NoWalker,         // the keeper has no creature to walk the route
        NoWalk,           // the route test 004D0E60 found no way from the walker to the point
        NoCallRoute,      // with the keeper's Call to Arms standing: no route from it to the point
        TooFewNear,       // with the keeper's Call to Arms standing: too few fighters near it
        Found,
    };
    struct FrontProbe {
        FrontStep step = FrontStep::NotRun;
        uint8_t bit = 0;              // the last attacked player's bit (its list element is bit - 1)
        uint8_t tried = 0;            // attacked players tried
        uint16_t walker = 0;          // the creature the route test was asked for
        int32_t pointX = 0, pointY = 0; // the point 2 tiles diagonally off the Heart's centre tile, in tiles
    };
    const FrontProbe &lastFront();
    int testCallToArmsRemoval(dk2::MyComputerPlayer &computer, const Use &use);
    // Attack planning.
    int planAttack(dk2::MyComputerPlayer &computer, const Use &use);
    dk2::CRoom *findFurthestRoom(dk2::MyComputerPlayer &computer, const Use &use);
    void positionOfTile(dk2::Vec3i &out, uint32_t x, uint32_t y, const Use &use);
    // [rooms.narrow]: the tiles a room of the build token is begun with (its price test and its first plot); 0: as configured.
    unsigned narrowArea(dk2::MyComputerPlayer &computer, const Use &use, unsigned token);
    // The wall places of a line of `count` tiles by the engine's rule (00454230): `wallAt(tile, side)` says whether the
    // neighbour of the tile on a side (north, east, south, west) is a wall that carries furniture. Every second tile of a
    // straight run gets one; the first tile that fits decides which.
    template <class Wall> unsigned narrowPlaces(const uint8_t *x, const uint8_t *y, unsigned count, Wall &&wallAt) {
        int row[2] = {-1, -1};
        unsigned places = 0;
        for (unsigned i = 1; i + 1 < count; ++i) {
            const bool along = y[i - 1] == y[i] && y[i + 1] == y[i], up = x[i - 1] == x[i] && x[i + 1] == x[i];
            if (!along && !up) continue;
            const unsigned value = (along ? x[i] : y[i]) & 1u;
            for (unsigned side = along ? 0u : 1u; side < 4; side += 2) {
                if (!wallAt(i, side) || !wallAt(i - 1, side) || !wallAt(i + 1, side)) continue;
                int &phase = row[along ? 0 : 1];
                if (phase < 0) phase = int(value);
                if (unsigned(phase) != value) continue;
                ++places;
                break;
            }
        }
        return places;
    }
    int32_t threatOfLevel(const dk2::MyCreatureDataObj &definition, uint32_t level, const Use &use);
    int32_t measureLocalStrength(dk2::CPlayer *player, int32_t x, int32_t y, int32_t z, int32_t radius, int32_t traps,
                                 const Use &use);
    // The Use the planner hands its callees: the defaults (the native policy) with only the switches armyReadiness and
    // researcherRoom of `use`. The level grant switch and its ceiling are passed on as well, so that [advantages]
    // level_grant = false holds for the planner's readiness test too; their defaults are the native policy.
    Use plannerCallees(const Use &use);
    // The Use of the planner's researcher room 004FA8D0: plannerCallees with the combat holds, so
    // that a fighter of an operation or of the army is not dismissed. The holds are off under the native policy.
    Use plannerResearcher(const Use &use);
    // Threat readers.
    int readPositionThreat(dk2::MyComputerPlayer &computer, dk2::MyPlayerMessage *message, const Use &use);
    int readRoomThreat(dk2::MyComputerPlayer &computer, dk2::MyPlayerMessage *message, const Use &use);
    // The battle step. The budget is the dword the tick pushes; the answer is that dword or one less.
    int stepBattle(dk2::MyComputerPlayer &computer, int actionsLeft, const Use &use);

    // Policy branches of the reconstructed tick 00500C20 (Flame's reconstruction), task phase 0.
    // The gold gate of the tick's two gold triggers apart from the money test: natively the keeper's dig list is empty
    // (gold_mark_batch_tiles: fewer finite gold tiles marked than the batch); under the expansion step only when the
    // objective list holds finite_gold.
    bool goldGateOpen(dk2::MyComputerPlayer &computer, const Use &use);
    // The expansion step, before room planning. Runs with the task slot free and the check due; starts the route
    // of the first wanted and eligible objective of the list and returns true, or returns false (room planning and the
    // native gold trigger then run as natively). Always false under the native policy.
    bool pursueObjective(dk2::MyComputerPlayer &computer, const Use &use);
    // [expansion.priority] attack: the objectives of a better rank than the attack planner's, before
    // the planner runs. Nothing: the attack is planned (always so under the native policy); Held: no attack is planned
    // now; Started: the route of such an objective started, and the task slot is taken.
    enum class BeforeAttack : uint8_t { Nothing, Held, Started };
    BeforeAttack expansionBeforeAttack(dk2::MyComputerPlayer &computer, const Use &use);
    // Could the attack planner 004FAEF0 hand over a new attack route
    // now: its gates, its counted readiness ([attack] count_combat_ready), its waits for rooms, research and an attacker.
    // Reads the game state only. False without the counted readiness. A planner that starts a route was preceded by yes.
    bool attackMayLaunch(dk2::MyComputerPlayer &computer, const Use &use);
    // The survey the upkeep of rooms and the carrying of Imps are held back by ([rooms.upkeep] safe_distance_tiles): the tiles
    // a hostile fighter can walk to within `reach` steps or fires on. tileThreatened answers for a tile of the last survey.
    void surveyThreatenedTiles(dk2::MyComputerPlayer &computer, unsigned reach);
    bool tileThreatened(int x, int y);
    // Does the hold after a retreat keep the keeper from a new offensive now ([operations.retreat]; with
    // [hard_strategy.offence] recovery_mode the hold is looked at again here and may end early). The planner's and the
    // army's own question.
    bool offensiveHeld(dk2::MyComputerPlayer &computer, const Use &use);

    // The objective the step takes. `wanted[i]` and `found[i]` describe objectives[i]; the first wanted
    // objective with an eligible candidate is taken. finite_gold is wanted while the native gold gate is open, and it
    // has no candidate here: the native gold search after room planning serves it, so a wanted finite_gold ends the walk
    // (the objectives behind it wait). Returns the index taken, or -1.
    int chooseObjective(const uint8_t *objectives, unsigned count, const bool *wanted, const bool *found);
    // The same choice with ranks. `ranks[i]` is the rank of objectives[i] (0: its position in
    // the list plus one) and `distance[i]` the squared distance of its candidate. The objectives are taken rank by rank,
    // the lowest number first; of the wanted objectives of one rank that have a candidate (finite_gold: whenever it is
    // wanted) the one with the smallest distance is taken, the first in the list of equals. A rank without such an
    // objective is passed over. Returns the index taken, finite_gold's included (the caller leaves it to the native gold
    // search), or -1.
    int rankObjective(const uint8_t *objectives, const uint8_t *ranks, unsigned count, const bool *wanted,
                      const bool *found, const uint32_t *distance);

    // The decisions of policy branches, without engine access (the policy properties test them).
    //
    // Staged Portals: the room an additional Portal waits for, or 0. `owned` and `available` are room masks (bit n = room
    // type n): the rooms the keeper has, and the rooms it may build now (availability 3 of 004BAB20). Every available
    // room of `all` must be owned (the first missing one is returned); then one available room of `any2`, then of `any3`
    // (the first available room of the list is returned when none of the list is owned). A room that is not available
    // asks for nothing, and an empty list asks for nothing.
    unsigned portalStageRoom(const Use::PortalStage &stage, uint32_t owned, uint32_t available);
    // The stage of a keeper that owns `portals` Portals, or null when it owns none (the first Portal waits for nothing).
    const Use::PortalStage *portalStageFor(const Use &use, unsigned portals);

    // Heart-centred placement: the index of the site to take among `count` sites, each with its squared tile distance
    // from the Heart: the smallest distance, the first of equals; -1 without a site.
    // Is an army of `count` combat creatures with these `levels` ready
    // for a guarded objective: at least minimumCreatures of them, and the minimumCreatures strongest have an average level
    // of at least minimumAverageLevel (minimumCreatures 0: every creature counted, at least one). A creature that joins
    // never makes a ready army unready. `levels` is sorted by the call (the highest first); `strongestSum` receives the
    // level sum of the creatures the test averaged.
    bool guardedArmyReady(uint8_t *levels, unsigned count, unsigned minimumCreatures, unsigned minimumAverageLevel,
                          unsigned &strongestSum);
    int chooseHeartSite(const uint32_t *distances, unsigned count);
    // keep_ready: is the army of a running operation still enough: at least minimumCreatures fighters,
    // and the minimumCreatures best of them have the average level. `levels` is sorted by the call. A fighter that joined
    // since never makes an army unready; one that is gone does, when too few are left.
    bool keptArmyReady(uint8_t *levels, unsigned count, unsigned minimumCreatures, unsigned minimumAverageLevel);
    // full_party: the fighters an operation asks for: `sized` (breachForce or deviceForce, which counts the
    // ones at hand), at least the configured figure for a defended or an undefended target, at most fightersMax.
    unsigned partyWanted(unsigned sized, bool defended, const Use &use);
    // The extended site search: the window of `side` x `side` or side x (side + 1) tiles the native search
    // plans for an area: the square of its integer root, one row or column more when that is smaller.
    void plotSides(unsigned area, unsigned &side, unsigned &longSide);
    // [construction] storage_recovery.
    // roomStartFunds: the gold the price test of 004FC690 asks before a room of `area` tiles starts: the price of all
    // its tiles, or of the initial share (ceil(area x percent / 100), at least one tile) below 100 percent.
    // heartStoreTiles: the Heart holds gold on the outer ring of its 5 x 5 tiles (004DA1B0), each tile up to the level
    // variable at Obj6F2550 +0x58; a Treasury on every tile, each up to +0x54 (004F4090).
    // goldStoreOf: the gold a keeper with a standing Heart (or none) and that many Treasury tiles can hold.
    // storableArea: the largest area from `area` down to `minimum` whose starting funds are within `capacity`; 0: none.
    constexpr unsigned heartStoreTiles = 16;
    uint32_t roomStartFunds(uint32_t tilePrice, uint32_t area, unsigned percent, unsigned startTiles = 0);
    uint32_t goldStoreOf(bool heart, uint32_t treasuryTiles, uint32_t heartTileGold, uint32_t treasuryTileGold);
    unsigned storableArea(uint32_t tilePrice, unsigned area, unsigned percent, uint32_t capacity, unsigned minimum,
                          unsigned startTiles = 0);
    // The gold the keeper's standing Heart and Treasuries can hold now; 0 when the level's limits are not known.
    uint32_t goldStore(dk2::MyComputerPlayer &computer);
    // [hard_strategy.exchanges] keep_mana: the tick makes no Imp now. False while the policy is off.
    bool impsWaitForMana(dk2::MyComputerPlayer &computer, const Use &use);
    // keep_mana_spells and [hard_strategy.mana]: the spells (bits by their number) the battle step goes without now. None with
    // an enemy fought near the Dungeon Heart.
    uint32_t battleSpellsHeld(dk2::MyComputerPlayer &computer, const Use &use);

    // Diagnostics only (work_facts.h). Both read the keeper's state and nothing else: no random draw, no order, no
    // record, no memory written; no decision calls them.
    // creatureHasNeed: food, pay or a bed, as the welfare step tells a need (needOf).
    bool creatureHasNeed(const dk2::CCreature &creature);
    // The cursor's tile of the slot and whether its bridge cannot be paid; with `supply` also the further tiles of the
    // marked plot that could be placed now, and the room types of the order (and the Combat Pit) that are missing and
    // whose starting funds the keeper holds beside the rest of the plot under way.
    struct WorkSupply {
        bool tileKnown = false, solid = false, liquid = false, own = false, bridgeUnpaid = false, parkedRoom = false;
        unsigned plotTiles = 0, rooms = 0;
    };
    WorkSupply workSupply(dk2::MyComputerPlayer &computer, const Use &use, bool supply);
    // The area the recovery plans the build token with (a Treasury no larger than the store pays for); 0: the
    // configured area. For the room area the native readers see.
    unsigned storageFittedArea(dk2::MyComputerPlayer &computer, const Use &use, unsigned token);
    // The expansion of the Treasury the storage recovery asked for is planned no larger than the deadlock needs. The
    // native expansion 004FBE00 plans one strip of tiles beyond every side of the room that has space. Of those strips
    // storageTrimmedPlan keeps the combination that adds the fewest tiles and still adds `needTiles` (the first such in
    // the order north, south, west, east and their combinations); when none adds that many, or the room does not lie
    // inside the plan, the plan stays whole. A rectangle is x, y, width, height in tiles; `roomTiles` is the room's size.
    struct PlanBox {
        int x = 0, y = 0, width = 0, height = 0;
        bool operator==(const PlanBox &) const = default;
    };
    PlanBox storageTrimmedPlan(PlanBox room, PlanBox plan, unsigned roomTiles, unsigned needTiles);
    // Applies it to the plan room planning has just made for `room` (task phase 2), when that plan is the recovery's.
    void trimStorageExpansion(dk2::MyComputerPlayer &computer, const Use &use, dk2::CRoom *room);

    // Local Treasury: the plot on a square window of ground. `usable[y * side + x]` says whether a Treasury tile may be
    // placed on the window tile (x, y); (anchorX, anchorY) is the window tile beside the deposit. The plot is the
    // rectangle of usable tiles with the largest area up to maxTiles; of equal areas the one whose nearest tile is
    // nearest the anchor (squared distance), then the first in row order. False when no rectangle has minTiles.
    struct TreasuryPlot {
        uint8_t x = 0, y = 0, width = 0, height = 0;
    };
    // The irregular plot, for ground on which no rectangle has as many tiles (a bent
    // corridor, a strip longer than the rectangle's window). The usable tiles joined edge to edge to the usable tile
    // nearest the anchor (squared distance, then row order), taken breadth first (east, west, south, north) until
    // maxTiles are taken. `shape[y * side + x]` is set for the tiles taken; the answer is their number.
    unsigned chooseTreasuryShape(const uint8_t *usable, unsigned side, unsigned anchorX, unsigned anchorY,
                                 unsigned maxTiles, uint8_t *shape);
    // Is the tile of the bounding rectangle part of the shape.
    bool treasuryShapeHolds(const Memory::TreasuryShape &shape, unsigned x, unsigned y);
    bool chooseTreasuryPlot(const uint8_t *usable, unsigned side, unsigned anchorX, unsigned anchorY, unsigned maxTiles,
                            unsigned minTiles, TreasuryPlot &plot);

    // Creature expulsion: does a rule name the creature type. `owned` is the mask of the rooms the keeper has. The
    // always list answers true with `rooms` 0; a conditional rule answers true with its mask when the mask is not empty
    // and every room of it is owned.
    bool expelRuleApplies(const Use &use, unsigned creatureType, uint32_t owned, uint32_t &rooms);
    // How many creatures of the type stay (populationUnlimited: all). The lowest limit that applies: none
    // for the always list, expelKeep for a room rule that applies (`rooms` its mask), expelMaximum whatever the rooms
    // (`rooms` 0 when it is the lower one). The creatures above the limit are expelled, the lowest levels first.
    constexpr unsigned populationUnlimited = 0xFFFFFFFFu;
    unsigned populationLimit(const Use &use, unsigned creatureType, uint32_t owned, uint32_t &rooms);
    // The same under [creatures.sacrifice]: 0 for its always list, else its maximum.
    unsigned templeLimit(const Use &use, unsigned creatureType);
    // [creatures.sacrifice] exchange_only: how many creatures of the type are kept out of every exchange
    // (populationUnlimited: the type is not exchange-only; 0: every one may be exchanged).
    unsigned exchangeLimit(const Use &use, unsigned creatureType);

    // The ground of a tile as the route planner sees it.
    // A ground byte may carry this bit beside its RouteGround: the tile lies inside the reach
    // of a hostile device, and a step onto it costs RouteCosts::threatened more.
    constexpr uint8_t routeThreatened = 0x80;
    // Set beside the ground: within guard_reach_tiles of a hostile fighter (RouteCosts::guarded).
    constexpr uint8_t routeGuarded = 0x40;
    // Set beside the ground: a solid tile that touches the keeper's own Heart (RouteCosts::heartRing).
    constexpr uint8_t routeHeartRing = 0x20;
    enum class RouteGround : uint8_t {
        Blocked,      // rock, gems, the map border, the ring of the Heart while closed to the route, a hostile keeper's
                      // land, hero walls, a liquid without its bridge
        OwnFloor,     // the keeper's own ground a creature walks
        OpenGround,   // other ground a creature walks
        Earth,        // a tile the keeper may mark to dig
        Gold,         // finite gold
        Water,        // water a bridge can be built on
        Lava,         // lava a Stone Bridge can be built on
        HostileFloor, // the hero player's floor
        HostileDoor,  // the hero player's floor with a door of a hostile player
        HostileWall,  // a solid tile of hostile land that Imps can dig (RouteCosts::hostileWall)
    };
    // The least-cost four-connected path over a window of `width` x `height` ground bytes (RouteGround), from tile
    // `from` to tile `to` (indices y * width + x). A step onto a tile costs its ground's entry cost; a turn onto a tile
    // that is dug or bridged (Earth, Gold, Water, Lava) costs `bend` more; a step onto a dug tile (Earth, Gold) one of
    // whose two neighbours across the step's direction is OwnFloor costs `besideOwnFloor` more. A Blocked tile is never
    // entered; the start's own ground is not asked. Writes the tiles of the path, the start and the target included,
    // and its cost. Returns the number of tiles, or 0 when there is no path or it is longer than `capacity`. The window
    // is at most 256 x 256 tiles. Of equal paths the same one is chosen for the same input.
    unsigned planRoute(const uint8_t *ground, unsigned width, unsigned height, unsigned from, unsigned to,
                       const Use::RouteCosts &costs, uint16_t *path, unsigned capacity, uint32_t &cost);
    // Replaces the wall breaches of a path of planRoute by existing passages nearby (passageDetour).
    // Returns the new length and corrects the cost.
    unsigned preferPassages(const uint8_t *ground, unsigned width, unsigned height, const Use::RouteCosts &costs,
                            uint16_t *path, unsigned length, unsigned capacity, uint32_t &cost, unsigned &breachesAvoided);
    // The cost of a given path by the same rule (0xFFFFFFFF when it is no path: a step that is not to an orthogonal
    // neighbour, or onto a Blocked tile).
    uint32_t routePathCost(const uint8_t *ground, unsigned width, unsigned height, const uint16_t *path, unsigned length,
                           const Use::RouteCosts &costs);
    // [defence.guard_room]: the value of a tile of the keeper's floor as the place a Guard Room covers.
    // `approaches` ways of rival keepers to the Heart pass within its reach; `depth` tiles of the keeper's own land lie
    // between the place the first of them enters it and the tile; `width` is the open width of the passage at the tile;
    // `crossing`: the way crosses water, lava or a bridge right before it.
    int guardSiteValue(const Use &use, unsigned approaches, unsigned depth, unsigned width, bool crossing);
    constexpr unsigned guardWideOpen = 8; // a passage this wide is no chokepoint
    // [training.research]: has the research stood still too long. `point` is the engine's place in the
    // research order; a change starts the clock again. `stalled` is kept until the next change.
    bool researchStalled(Memory::Development::Research &state, int32_t point, uint32_t now, unsigned limit);
    // The fighters a door asks for: `threats` are the threats of the creatures that can be dropped, strongest first.
    // An undefended door (no defender) takes fightersUndefended; a defended one fightersDefended and then as many more
    // as bring the sum of their threats to superiorityPercent of the defence's threat, at most fightersMax.
    // The rule sizes the force and never refuses: with fewer creatures than
    // the door asks for, or a force that stays below the superiority, every creature there is taken up to fightersMax.
    // Returns 0 only when no creature can be dropped.
    unsigned breachForce(const uint32_t *threats, unsigned available, unsigned defenders, uint32_t defenceThreat,
                         const Use &use, uint32_t &forceThreat);
    // Does an operation retreat. `losses` fighters lost so far, `survivors` fighters still
    // taking part, `forceThreat` their threat plus that of the fighters that could still be dropped, `defenceThreat`
    // the defence counted now. Losses below `afterLosses` never retreat; with them, no survivor or a force below the
    // defence does.
    bool retreatDue(unsigned losses, unsigned afterLosses, unsigned survivors, uint32_t forceThreat,
                    uint32_t defenceThreat);
    // Does a device with `range` tiles of reach cover a tile dx, dy tiles away (the engine's
    // acquisition test 004A9617: the squared distance strictly below the squared range).
    bool deviceCovers(int dx, int dy, unsigned range);
    // The party against a target a device defends: every fighter at hand up to fightersMax
    // (no superiority can be established against a device). `configured` receives the configuration's own figure before
    // the caps (fightersDefended or fightersUndefended, or fightersMax for a device).
    unsigned deviceForce(const uint32_t *threats, unsigned available, unsigned defenders, uint32_t defenceThreat,
                         bool deviceDefended, const Use &use, uint32_t &forceThreat, unsigned &configured);
    // The native line of sight (004512F0 with 004511A0) between two tile centres, over `blocks(x, y)`: the tiles the line
    // enters are tested, the start never and the end not (the judged tile: a creature stands there); where the line
    // passes exactly through a corner, either side tile blocking stops it, else the diagonal tile is entered.
    // The walk is lineOfSightOver (in the source, where the mutation tests reach it); the template hands it the test.
    bool lineOfSightOver(int ax, int ay, int bx, int by, bool (*blocks)(void *, int, int), void *context);
    template <class Blocks> bool lineOfSight(int ax, int ay, int bx, int by, Blocks &&blocks) {
        using Test = std::remove_reference_t<Blocks>;
        return lineOfSightOver(ax, ay, bx, by,
            [](void *context, int x, int y) -> bool { return (*static_cast<Test *>(context))(x, y); },
            const_cast<void *>(static_cast<const void *>(&blocks)));
    }
    // The scan of the cover of infinite gold mining sites, a step of the tick with no native counterpart (beside the
    // untag step): at most once per coverScanTicks it remembers the hostile ranged creatures near the sites, scans the
    // devices, finds the cover tiles and releases the keeper's dig marks on kept cover and on gem tiles under fire (the
    // native untag action 0x29 for the tile). Nothing without [economy.infinite_gold_cover].
    constexpr unsigned coverScanTicks = 30;
    void scanInfiniteGoldCover(dk2::MyComputerPlayer &computer, const Use &use);
    // The attack pause after a failed
    // attack route, the native pause (waitBeforeAttackingAgain x 4, the value the native resume writes) times the failed
    // routes in a row against that keeper, at most attackBackoffLimit times. The enemy is never given up: a stored
    // tunnel or an arrival resets the count.
    constexpr unsigned attackBackoffLimit = 4;
    unsigned attackRetryPause(unsigned waitBeforeAttackingAgain, unsigned failures);
    // How long an objective whose route failed is left alone: retryTicks, doubled with each further failure of the same target
    // in a row, at most objectiveBackoffLimit times that. Objectives that fail in turn would otherwise come round for ever.
    constexpr unsigned objectiveBackoffLimit = 4;
    unsigned objectiveRetryHold(unsigned retryTicks, unsigned failures);
    // The tunnels left after a refund: one more, never above the profile's BreachAtXPoints (+0x4B6 bits 11 to 14).
    unsigned attackRefundBudget(unsigned left, unsigned profile);

    // The expulsion step of the tick: returns the budget that is left. Unchanged under the native policy.
    char expelCreatures(dk2::MyComputerPlayer &computer, char actionsLeft, const Use &use);
    // [creatures.sacrifice]. The Temple's ring of its newest three offerings (CRoom +0x49: three
    // slots of 6 bytes, a dword kind (1 creature, 2 object, 3 keeper spell), the id byte and the level byte; +0x5B the
    // newest slot (signed), +0x5C the next, +0x5D the count) and the world's recipes (CWorld +0x2E70, records of 34
    // bytes: three items of 6 bytes, the item count at +0x12, the reward's kind at +0x16 and data at +0x1A; the count
    // byte +0x731B), as the record 004F1600 and the match 004F1660 read them; the offering handlers (00472930, 005133A0)
    // take the recipes in their order and pay the first that matches.
    struct SacrificeRecipe {
        SacrificeItem items[3];
        uint32_t count = 0, rewardKind = 0, rewardData = 0;
    };
    // 004F1600: the item goes into the next slot, which becomes the newest; the next slot steps back by one (mod 3); the
    // count grows to at most 3.
    void sacrificeOffer(SacrificeRing &ring, SacrificeItem item);
    // 004F1660: the recipe's item count is at most the ring's count, and the i-th newest offering is the recipe's item
    // count-1-i in kind and id (the level is never compared).
    bool sacrificeMatches(const SacrificeRing &ring, const SacrificeRecipe &recipe);
    // The first recipe of the table the ring completes (-1: none), as 00472930 and 005133A0 take them.
    int sacrificeMatch(const SacrificeRing &ring, const SacrificeRecipe *recipes, unsigned count);
    // What an offering would do. score 0: it is not made (it would complete a recipe that is not `useful`, or it is a
    // spell that completes none). `completes`: it completes `recipe`. From `ready`: the rest of `recipe` is at hand.
    // Else 1 + 10 for each of the newest offerings that are the first ones of `recipe`; 1: it only sends a creature away.
    // `creatures`: how many creatures of each type can be offered now (the item included), `spells`: the castable ones.
    struct OfferingVerdict {
        static constexpr unsigned ready = 500, completes = 1000;
        int recipe = -1;
        unsigned score = 0;
    };
    OfferingVerdict judgeOffering(const SacrificeRing &ring, SacrificeItem item, const SacrificeRecipe *recipes,
                                  unsigned count, const bool *useful, const uint8_t *creatures, uint32_t spells);
    // [rooms.captured]: the disposal of captured rooms, a step of the tick with no native counterpart,
    // after the expulsion. At most once per capturedCheckTicks it scans the map's room tiles into the ownership memory
    // (reading only; with no budget too); a room tile that became the keeper's since the last scan, of the same type,
    // is a capture, judged by capturedRoomVerdict. Then the tiles to sell are sold with the native sale (action 0x30,
    // 004C5DB0), one unit of the budget per tile, at most capturedSalesPerCall tiles per call; each tile is checked
    // before and after its sale. Returns the budget unchanged under the native policy.
    constexpr unsigned capturedSalesPerCall = 4;
    constexpr unsigned capturedSaleAttempts = 3; // sales of one tile that did not take before it is given up
    char sellCapturedRooms(dk2::MyComputerPlayer &computer, char actionsLeft, const Use &use);
    // The verdict on a tile the keeper has captured: its previous owner class (Neutral or Enemy), whether it was the
    // keeper's own room tile before, its room type, whether the type's room definition is Buildable (+0x43D bit 0x80)
    // and the keeper's availability of the type (004BAB20). Pure: reads nothing else. A Treasury it lets go is still
    // looked at by the scan (KeptInfiniteGold).
    CapturedVerdict capturedRoomVerdict(const Use &use, CapturedFrom from, bool everOwn, unsigned type, bool buildable,
                                        unsigned availability);
    // The ownership word of a tile in CapturedRooms::tiles.
    struct CapturedTile {
        static constexpr uint16_t typeMask = 0x1F, classShift = 5, classMask = 0x60, everOwn = 0x80, pending = 0x100;
        // A captured Treasury tile kept for a gem seam: its previous owner's class stays, and it is judged again.
        static constexpr uint16_t kept = 0x200;
        // The keeper sold the captured room tile that stood here. Kept while no room stands on the tile, so that the
        // room upkeep does not take the sold room for a lost one and build it again (noteLostRoom).
        static constexpr uint16_t sold = 0x400;
        static uint16_t make(unsigned type, CapturedFrom from, bool ever, bool waits) {
            return uint16_t((type & typeMask) | (unsigned(from) << classShift) | (ever ? everOwn : 0) |
                            (waits ? pending : 0));
        }
        static unsigned type(uint16_t word) { return word & typeMask; }
        static CapturedFrom from(uint16_t word) { return CapturedFrom((word & classMask) >> classShift); }
    };
    // [operations.retreat]: the organized retreat of an operation that was given up. A step of
    // the tick with no native counterpart, after the native rescue of the wounded: while a retreat runs, one fighter of
    // the operation that is still exposed (it fights an enemy, stands on ground that is not the keeper's, or within
    // defence_steps of the operation's tile) is taken with the hand and dropped at a Lair, else at the Heart, for one
    // unit of the budget. A fighter that is unconscious, captured or gone is a loss and is left to the engine. The
    // retreat ends when no fighter is exposed or retreat_limit_ticks after it began. Returns the budget unchanged
    // without a retreat.
    char evacuateFighters(dk2::MyComputerPlayer &computer, char actionsLeft, const Use &use);
    // [training] combat_pit_evacuate_below_percent: the Combat Pit's own evacuation, the tick's first
    // use of the hand. Returns the budget unchanged with the entry "native" or when no fighter was taken.
    char evacuatePit(dk2::MyComputerPlayer &computer, char actionsLeft, const Use &use);

    // [training] combat_pit_pairs: moves a melee fighter that spars with a ranged one to the melee fighters of the same
    // Pit. No native counterpart; one action per fighter.
    char movePitFighter(dk2::MyComputerPlayer &computer, char actionsLeft, const Use &use);
    // [tick] sparring_is_no_fight: asked by the tick while the keeper's fight
    // flag is set, at its one reader (00500E8E). True: the flag stands for sparring alone, so the tick runs the Imp
    // creation instead of the fight branch 00503060. Reads only; the flag is not written. Always false with the entry
    // off.
    bool sparringAlone(dk2::MyComputerPlayer &computer, const Use &use);
    // Asked by the tick right before its task timeout resets the task (MCPF_TimesOut and
    // the time counter past the limit). When the running task is the attack route, it ends as failed: one tunnel is
    // returned, the planner's nibble cleared and the attack pause set (the tick then resets the task as natively).
    // Nothing without [attack] failed_route_refund.
    void attackRouteTimedOut(dk2::MyComputerPlayer &computer, const Use &use);

    // The reconstructions.
    // `use` carries the policy branch of the Guard Room in the order (Use::guardInOrder).
    int roomSelection(dk2::MyComputerPlayer &computer, const Use &use);
    void roomPlanning(dk2::MyComputerPlayer &computer, const Use &use);
    int roomSiteSearch(dk2::MyComputerPlayer &computer, int position, int area, char side);
    char roomSiteSelection(dk2::MyComputerPlayer &computer, char actionsLeft);
    void goldSearch(dk2::MyComputerPlayer &computer, const Use &use);
    // `use` with validatePlots passes over a plot tile whose dig action the engine refuses.
    char roomPlotDig(dk2::MyComputerPlayer &computer, char actionsLeft, const Use *use = nullptr);
    // The Use carries the policy of free room tiles.
    char roomTileBuild(dk2::MyComputerPlayer &computer, char actionsLeft, const Use &use);
    // `spanned`: a room whose two corner tiles span no rectangle is planned by its real extent (see the function).
    int roomExpansion(dk2::MyComputerPlayer &computer, dk2::CRoom *room, bool spanned = false);
    int claimRouteTile(dk2::MyComputerPlayer &computer, int position, int size, uint16_t *tile);
    dk2::MyPlayerMessage *messageHandling(dk2::MyComputerPlayer &computer, const Use &use);
    int goldUntag(dk2::MyComputerPlayer &computer);
    // Under the route planner the route starts at the nearest room the walk from the Heart reaches.
    char goldRouteStart(dk2::MyComputerPlayer &computer, char actionsLeft, const Use &use);
    // The Use carries the policies of the seam access check and of failed sites.
    char goldSeamDig(dk2::MyComputerPlayer &computer, char actionsLeft, const Use &use);
    void goldDepositScan(dk2::MyComputerPlayer &computer, const Use &use);
    char routeDig(dk2::MyComputerPlayer &computer, char actionsLeft, const Use &use);
    int enemyLandTest(dk2::MyComputerPlayer &computer, int position);
    // use.levelGrant false skips the call of the level grant 0048B120 and changes nothing else (not an original path).
    // The Use carries the training level and the grant ceiling.
    int armyReadiness(dk2::MyComputerPlayer &computer, const Use &use);
    // The Use carries the policy of the Combat Pit preference.
    char trainingMoves(dk2::MyComputerPlayer &computer, char actionsLeft, const Use &use);
    int jobMoves(dk2::MyComputerPlayer &computer, int actionsLeft, const Use &use);
    int researchJobTest(dk2::MyComputerPlayer &computer, const Use &use);
    int trainingJobTest(dk2::MyComputerPlayer &computer, const Use &use);
    // 004FA8D0 returns no value its callers use (each of its three callers discards eax). The Use carries
    // the hold of a fighter of a combat operation (the participant rule; never under the native policy).
    void researcherRoom(dk2::MyComputerPlayer &computer, const Use &use);
    int angryCreatureDisposal(dk2::MyComputerPlayer &computer, uint16_t tag);
    // 00500520 returns no value its caller uses (the tick discards eax).
    void specials(dk2::MyComputerPlayer &computer, const Use *use = nullptr);
    // The Use carries [prisoners] conversion_priorities (never under the native policy).
    char prisonerMoves(dk2::MyComputerPlayer &computer, char actionsLeft, const Use &use);
    // [prisoners] heal_tortured: no native counterpart; see Use::prisonerHealing. Returns the budget,
    // less one after a cast.
    char healPrisoners(dk2::MyComputerPlayer &computer, char actionsLeft, const Use &use);
    // [prisoners] kill_unwanted: one slap at a do_not_convert prisoner of the Prison while a Graveyard stands.
    char killUnwantedPrisoner(dk2::MyComputerPlayer &computer, char actionsLeft, const Use &use);
    // The conversion category of a creature for the keeper's policy (its owner the hero player or a keeper).
    PrisonerCategory prisonerCategory(const Use &use, const dk2::CCreature &creature);
    // One category for a type, whoever owned the creature: the entry of the list of the type's own kind (`heroTypes`: the
    // hero types, which [prisoners.heroes] is for; every other type is [prisoners.keepers]'), else its entry in the other
    // list. Both tables hold it afterwards. Only a type neither list names stays unlisted.
    void unitePrisonerCategories(uint8_t *heroCategory, uint8_t *keeperCategory, unsigned count, uint64_t heroTypes);
    // The Use carries the training level of the Combat Pit release.
    char woundedRetreat(dk2::MyComputerPlayer &computer, char actionsLeft, const Use &use);
    // The Use carries the entries of the two callees of 004FECE0.
    char attackManagement(dk2::MyComputerPlayer &computer, char actionsLeft, const Use &use);
    int attackFront(dk2::MyComputerPlayer &computer);
    // 004FEFC0 returns the action handler's answer after a removal, else the byte +0x4ED; its callers discard it.
    int callToArmsRemoval(dk2::MyComputerPlayer &computer);
    // The Use carries the entries of the four helpers; the readiness test and the researcher room receive
    // plannerCallees(use).
    int attackPlanning(dk2::MyComputerPlayer &computer, const Use &use);
    dk2::CRoom *furthestRoom(dk2::MyComputerPlayer &computer);
    void tilePosition(dk2::Vec3i &out, uint32_t x, uint32_t y);
    // 004FBDB0 reads the low byte of its level argument.
    int32_t levelThreat(const dk2::MyCreatureDataObj &definition, uint32_t level);
    // 004FAC40: the z of the point is an argument the function does not read.
    int32_t localStrength(dk2::CPlayer *player, int32_t x, int32_t y, int32_t z, int32_t radius, int32_t traps);
    // The Use carries the entry of 004FAC40. Both answer 0 without a free event task slot, else 1.
    int positionThreat(dk2::MyComputerPlayer &computer, dk2::MyPlayerMessage *message, const Use &use);
    int roomThreat(dk2::MyComputerPlayer &computer, dk2::MyPlayerMessage *message, const Use &use);
    // The Use carries the entry of 004FAC40.
    int battleStep(dk2::MyComputerPlayer &computer, int actionsLeft, const Use &use);
    // Answers 0 always.
    char attackResponse(dk2::MyComputerPlayer &computer, char actionsLeft, const Use &use);
}

// Created and maintained by GeroyAnekdotov.
// Copyright (c) 2026 GeroyAnekdotov.
#pragma once

#include <cstdint>

#include "economic_stability.h"
#include "native_ai_reconstruction.h"

namespace dk2 { struct CRoom; struct CWorld; struct MyComputerPlayer; }

// AAO (Native Foundation): the public interface between the engine integration (Flame) and AAO.
//
// The keeper AAO plays IS the original DK2 1.7 computer player: the reconstructed tick 00500C20 in
// Flame/src/dk2/MyComputerPlayer.cpp runs the original sequence and calls the original sub-handlers in the EXE. AAO
// adds no decision of its own. What it adds is control over values the original implementation already has
// (behavior_config.h, AAO_Behavior_Normal.toml):
//   - loaded keeper profile fields, written once when the keeper first ticks in a match;
//   - the room area argument per room type, set only around the two native readers (RoomAreaScope);
//   - constants and calls of the reconstructed tick (TickPolicy).
// With every entry "native" the tick is the original tick. Nothing here reads Observer Mode or diagnostics.
//
// Native AI reconstruction: room selection, room planning, room site selection and gold search exist twice, as the
// original machine code and as an equivalent C++ reconstruction (native_ai_reconstruction.h). The tick calls each of
// them through planRoom, selectRoomSite and searchGold below, which run exactly one of the two.
namespace aao {
    // DK2_AAO_ROOM_MODE (the launcher variable):
    //   Off     the original computer player; AAO_Behavior_Normal.toml is not applied.
    //   Shadow  the original computer player; the configuration is read and reported, never applied.
    //   Active  the configuration is applied to the designated keeper (DK2_AAO_ROOM_KEEPER, 3 to 9, default 4; 3 is
    //           the local slot, a computer keeper only in the AI vs AI mode) and to the keepers chosen in the lobby.
    // Without the variable (regular play) the Skirmish lobby alone decides: the mode is Active in a match with at least
    // one AAO keeper and Off in every other one. OFF and SHADOW take the choice away.
    enum class RoomMode { Off, Shadow, Active };
    RoomMode configuredRoomMode();
    const char *roomModeName();
    unsigned configuredRoomKeeper(); // DK2_AAO_ROOM_KEEPER, 4 without it
    // Every keeper AAO plays has its own memory, plan and action budget, and its own profile (aao_profiles.h), which
    // names its configuration.
    bool aaoOffered();            // the lobby offers the AAO profiles
    unsigned designatedKeeper();  // the launcher's keeper in the Active mode, else 0
    // The profile (index of the profile table) the launcher's keeper is played with: the one DK2_AAO_PROFILE names
    // (AAO_Normal, AAO_Easy, AAO_Hard, AAO_MyKeeper), else the default one. launcherProfileName() is its name, or "unknown" when the variable
    // names no profile (the default one is then played and an error is reported).
    unsigned launcherProfile();
    const char *launcherProfileName();
    uint32_t aaoKeepers();        // the logical keepers AAO plays this match, bit n for keeper n
    // "3+5", or "none": aaoKeepers() for a record.
    struct KeeperList { char text[24]; };
    KeeperList keeperList(uint32_t numbers);
    KeeperList aaoKeeperList();
    // The profile AAO plays this keeper with, as the diagnostics name it; null for any other keeper.
    const char *keeperProfileName(unsigned logicalPlayer);
    // The same profile's label as the lobby shows it ("AAO - Normal"); null for any other keeper. For presentation.
    const wchar_t *keeperProfileLabel(unsigned logicalPlayer);
    // The stored decision state of the keeper with this logical number, as plain values (strategy_view.h). A read
    // accessor for presentation: it calls no decision function and changes nothing. False without such a player.
    bool strategyView(unsigned logicalPlayer, strategy::View &view);
    // After the level or the save is loaded, before the match records begin: which keepers AAO plays.
    void designateKeepers(bool loadedFromSave);
    // A keeper of an AAO profile, from the map load to the next one: also before the first tick and after the match has
    // ended, when the match log is opened and closed. Diagnostics label its records controller_family=aao and name its
    // profile; every other computer keeper is the stock AI.
    bool keeperDesignated(unsigned logicalPlayer);
    // True for a keeper AAO plays this match (Active mode, a designated keeper, a supported match).
    bool keeperControlledByAao(unsigned logicalPlayer);

    // Read-only native room capacity for diagnostics (native_room_capacity.cpp).
    struct RoomCapacityMetrics {
        unsigned capacity = 0;
        unsigned used = 0;
        unsigned auxiliary = 0;
        unsigned competing = 0;
    };
    RoomCapacityMetrics readRoomCapacity(const dk2::CWorld &world, const dk2::CRoom &room);

    // Match lifecycle: the configuration is read again and every per-keeper record is reset.
    void beginKeeperMatch();
    void endKeeperMatch();
    void loadKeeperMatch();

    // The constants and calls of the reconstructed tick. The defaults are the original literals, and the tick of every
    // keeper AAO does not play uses exactly these.
    struct TickPolicy {
        int taskTimeoutTicks = 1680;           // 00500C20: MCPF_TimesOut task reset
        unsigned trainingReviewChance = 50;    // draw of 100 at ComputerPlayer.cpp:5751
        unsigned defensiveReviewChance = 10;   // draw of 100 at ComputerPlayer.cpp:5759
        bool roomPlanning = true;              // 004FC690
        bool goldSearch = true;                // 004FD590 (task phases 0 and 4)
        bool impCreation = true;               // the Imp creation block of the tick
        bool readinessAndTraining = true;      // 004FAB10 and 004FF5C0
        bool specials = true;                  // 00500520
        bool prisoners = true;                 // 005006D0
        bool research = true;                  // 004FA8D0 and 00503690
        bool offensivePlanning = true;         // 004FAEF0
        bool defensivePlacement = true;        // 005000A0
        bool sightOfEvil = true;               // 005003A0
        bool slap = true;                      // 00502F00
        // Which of the reconstructed functions run as their C++ reconstruction; the default is the original machine
        // code.
        recon::Use reconstruction;
        // The [economy] entries: the settings of the gold economy policy branches, which the reconstructions receive
        // through `reconstruction` (Use) and the tick's untag step reads here. The default is the native policy.
        economy::Settings economy;
    };

    // Called once at the start of every native computer-player tick. Records the keeper's loaded profile the first
    // time it ticks in a match, applies the configured profile fields to the configured keeper at that moment, and
    // returns the tick policy for this keeper (the stock policy for every other keeper).
    const TickPolicy &nativeKeeperTick(dk2::MyComputerPlayer &computer);

    // The tick's calls of the first reconstructed functions: room planning 004FC690 (which starts with the room
    // selection 004F93B0), the room site selection 004FCE70 and the gold search 004FD590. Each runs the implementation
    // the policy names and nothing else; for the configured keeper the first call and every tenfold count are recorded
    // (NATIVE_AI_FUNCTION), which reads nothing the functions use.
    void planRoom(dk2::MyComputerPlayer &computer, const TickPolicy &policy);
    uint8_t selectRoomSite(dk2::MyComputerPlayer &computer, uint8_t actionsLeft, const TickPolicy &policy);
    void searchGold(dk2::MyComputerPlayer &computer, const TickPolicy &policy);
    // The dig-list test of the tick's gold gate (natively: the dig list is empty; [economy] gold_mark_batch_tiles and
    // [expansion] objectives change it) and the expansion step before room planning (false for every keeper without
    // [expansion] objectives). Both are policy branches of task phase 0.
    bool goldGateOpen(dk2::MyComputerPlayer &computer, const TickPolicy &policy);
    bool pursueObjective(dk2::MyComputerPlayer &computer, const TickPolicy &policy);
    // [expansion.priority] attack: the objectives that go before the attack planner. 0: the planner
    // runs (always for the stock policy); 1: no attack is planned now; 2: an objective's route started.
    int expansionBeforeAttack(dk2::MyComputerPlayer &computer, const TickPolicy &policy);
    // Task phases 2 and 3, 004FD030 and 004FD2B0.
    uint8_t digRoomPlot(dk2::MyComputerPlayer &computer, uint8_t actionsLeft, const TickPolicy &policy);
    uint8_t buildRoomTiles(dk2::MyComputerPlayer &computer, uint8_t actionsLeft, const TickPolicy &policy);
    // The message handler 004FA400 (its answer, always null, is not used by the tick).
    void handleMessages(dk2::MyComputerPlayer &computer, const TickPolicy &policy);
    // Task phases 5 and 6, 004FD660 and 004FD750.
    uint8_t startGoldRoute(dk2::MyComputerPlayer &computer, uint8_t actionsLeft, const TickPolicy &policy);
    uint8_t digGoldSeam(dk2::MyComputerPlayer &computer, uint8_t actionsLeft, const TickPolicy &policy);
    // Task phase 7, 004FDC50 (with its enemy-land test 004FDB90).
    uint8_t digRoute(dk2::MyComputerPlayer &computer, uint8_t actionsLeft, const TickPolicy &policy);
    // The army readiness test 004FAB10 (with the level grant switch of [advantages]) and the training moves 004FF5C0.
    int checkArmyReadiness(dk2::MyComputerPlayer &computer, const TickPolicy &policy);
    uint8_t moveToTraining(dk2::MyComputerPlayer &computer, uint8_t actionsLeft, const TickPolicy &policy);
    // The researcher room 004FA8D0 and the job moves 00503690 of the tick's research block
    // (the job moves reach the two job tests 00502E90 and 00502EF0 through the original job table).
    void makeRoomForResearcher(dk2::MyComputerPlayer &computer, const TickPolicy &policy);
    uint8_t moveToJobs(dk2::MyComputerPlayer &computer, uint8_t actionsLeft, const TickPolicy &policy);
    // The specials step 00500520 and the prisoner moves 005006D0 (the disposal of an angry
    // creature 004F9520 is reached through the message handler).
    void activateSpecials(dk2::MyComputerPlayer &computer, const TickPolicy &policy);
    uint8_t movePrisoners(dk2::MyComputerPlayer &computer, uint8_t actionsLeft, const TickPolicy &policy);
    // [creatures.expel]: the creature expulsion, a step of the tick after the prisoner moves. It takes a
    // creature a rule names with the hand and drops it on a Portal of the keeper (the mechanism of 004FA8D0); without a
    // rule it returns the budget unchanged.
    uint8_t expelCreatures(dk2::MyComputerPlayer &computer, uint8_t actionsLeft, const TickPolicy &policy);
    // [rooms.captured]: the disposal of captured rooms, a step of the tick after the expulsion. It scans
    // the map's room tiles at its interval and sells the rooms the keeper captured during the match with the native sale
    // (action 0x30), one action of the budget per tile; with both switches off it returns the budget unchanged.
    uint8_t sellCapturedRooms(dk2::MyComputerPlayer &computer, uint8_t actionsLeft, const TickPolicy &policy);
    // The retreat of an operation, after the native rescue of the wounded.
    uint8_t evacuateFighters(dk2::MyComputerPlayer &computer, uint8_t actionsLeft, const TickPolicy &policy);
    // [training] combat_pit_evacuate_below_percent: the Combat Pit's own evacuation, before every
    // other step of the tick that uses the hand. Off, it returns the budget at once.
    uint8_t evacuatePit(dk2::MyComputerPlayer &computer, uint8_t actionsLeft, const TickPolicy &policy);
    // [attack] failed_route_refund: called by the tick right before its task timeout resets
    // the task. When the task is the attack route the planner handed over, the route ends as failed (its tunnel is
    // returned, the planner's nibble cleared, the attack pause set). Does nothing for the stock policy.
    void taskTimedOut(dk2::MyComputerPlayer &computer, const TickPolicy &policy);
    // [tick] sparring_is_no_fight: the tick's question at its test of the
    // keeper's fight flag: does the flag stand for Combat Pit sparring alone. Then the Imp creation runs in place of
    // the fight branch 00503060. Always false for the stock policy.
    bool sparringAlone(dk2::MyComputerPlayer &computer, const TickPolicy &policy);
    // [hard_strategy.exchanges] keep_mana: the mana is kept for a Knight's exchange, so the tick makes no Imp now.
    bool impsWaitForMana(dk2::MyComputerPlayer &computer, const TickPolicy &policy);
    // The attack response 004FE0B0, served for every "respond to attack" event task.
    uint8_t respondToAttack(dk2::MyComputerPlayer &computer, uint8_t actionsLeft, const TickPolicy &policy);
    // The retreat of the wounded 004FF260.
    uint8_t retreatWounded(dk2::MyComputerPlayer &computer, uint8_t actionsLeft, const TickPolicy &policy);
    // The attack management 004FECE0 and the Call to Arms removal test 004FEFC0 of the tick.
    uint8_t manageAttack(dk2::MyComputerPlayer &computer, uint8_t actionsLeft, const TickPolicy &policy);
    void testCallToArmsRemoval(dk2::MyComputerPlayer &computer, const TickPolicy &policy);
    // [attack.army]: the army step, after the two: the hand carries a fighter to the front or a survivor
    // home. Returns the budget unchanged for the stock policy.
    uint8_t commandArmy(dk2::MyComputerPlayer &computer, uint8_t actionsLeft, const TickPolicy &policy);
    // [creatures.rescue]: the rescue step: the hand drops an Imp beside an unconscious creature of the
    // keeper. Returns the budget unchanged for the stock policy.
    uint8_t rescueFallen(dk2::MyComputerPlayer &computer, uint8_t actionsLeft, const TickPolicy &policy);
    // [economy.mining_relief], [creatures.imp_relocation]: the workforce step: gem marks far from a
    // Treasury with room are released while other work waits, and the hand carries an Imp to that work. Returns the
    // budget unchanged for the stock policy.
    uint8_t manageWorkforce(dk2::MyComputerPlayer &computer, uint8_t actionsLeft, const TickPolicy &policy);
    // [scheduler]: one turn of the task slot. waited(): the turn gave no order and changed nothing; the budget is then as
    // it was, but for one unit when the waiting route lent the slot and a room was marked. Never true for the stock policy.
    class SlotTurn {
    public:
        SlotTurn(dk2::MyComputerPlayer &computer, uint8_t actionsLeft, const TickPolicy &policy);
        bool waited(dk2::MyComputerPlayer &computer, uint8_t &actionsLeft, const TickPolicy &policy) const;

    private:
        recon::SlotMark mark_;
        uint8_t actionsLeft_;
    };
    // [scheduler]: the marked room leaves the slot (task phase 3); the parked room is built on, and the Imps are sent
    // where the work waits, with the units the slot left. False and the budget unchanged for the stock policy.
    bool parkRoom(dk2::MyComputerPlayer &computer, const TickPolicy &policy);
    class TickBudget;
    // [hard_strategy.scheduler]: the share of the tick's actions that is kept for the work beside the slot (reserved_actions),
    // and that work itself in a tick that ends before it (every_tick). For the stock policy it keeps nothing and does nothing.
    class BesideSlot {
    public:
        BesideSlot(dk2::MyComputerPlayer &computer, uint8_t &actionsLeft, TickBudget &budget, const TickPolicy &policy);
        ~BesideSlot(); // the tick ended early
        // The tick has come to it: the kept share is added again. True: there is something to do.
        bool begins();

    private:
        dk2::MyComputerPlayer &computer_;
        uint8_t &actionsLeft_;
        TickBudget &budget_;
        const TickPolicy &policy_;
        uint8_t kept_ = 0;
        bool every_ = false, done_ = false;
    };
    uint8_t buildBesideSlot(dk2::MyComputerPlayer &computer, uint8_t actionsLeft, const TickPolicy &policy);
    uint8_t sendSpareImps(dk2::MyComputerPlayer &computer, uint8_t actionsLeft, const TickPolicy &policy);
    // [creatures.welfare]: the welfare step: the hand carries a hungry creature into a Hatchery and an
    // unpaid one onto a Treasury. Returns the budget unchanged for the stock policy.
    uint8_t tendCreatures(dk2::MyComputerPlayer &computer, uint8_t actionsLeft, const TickPolicy &policy);
    // The attack planning 004FAEF0 of the tick (task phase 0).
    int planAttack(dk2::MyComputerPlayer &computer, const TickPolicy &policy);
    // The battle step 00503060 of the tick (behind the tick's test of the fight flag).
    uint8_t stepBattle(dk2::MyComputerPlayer &computer, uint8_t actionsLeft, const TickPolicy &policy);
    // The second expiry of the tick's untag step, made right after the native untag timer:
    // dig marks that made no progress for [economy] gold_stall_release_ticks while the keeper needs gold are given up
    // through the native untag 004FA7C0. With the stock policy (every other keeper, the entry "native") it returns at
    // once. The other gold economy rules are made inside the reconstructed route dig, seam dig, deposit scan, gold
    // search and room planning (policy branches of native_ai_reconstruction.cpp).
    void untagStalledGold(dk2::MyComputerPlayer &computer, const TickPolicy &policy);

    // The per-room-type area. The native code reads the room area argument (+0x4BF) for a decision in exactly two
    // places: 004FC98A in 004FC690 (room cost against the keeper's gold) and 004FCE82/004FCE99 in 004FCE70 (the area
    // and side passed to the site search 005012A0). The scope sets the configured area of the room concerned for the
    // duration of that one call and restores the loaded value afterwards, so saves, the AI state checksum 005039F0 and
    // every other reader see the loaded profile.
    class RoomAreaScope {
    public:
        enum class Site {
            Planning, // around 004FC690; resolves the room the call is about to plan (see native_keeper.cpp)
            Search,   // around 004FCE70; the room is the current build token
        };
        RoomAreaScope(dk2::MyComputerPlayer &computer, Site site);
        ~RoomAreaScope();
        RoomAreaScope(const RoomAreaScope &) = delete;
        RoomAreaScope &operator=(const RoomAreaScope &) = delete;

    private:
        dk2::MyComputerPlayer *computer_ = nullptr; // null: nothing was changed
        uint8_t loaded_ = 0;
    };
}

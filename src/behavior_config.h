// Created and maintained by GeroyAnekdotov.
// Copyright (c) 2026 GeroyAnekdotov.
#pragma once

// AAO behaviour configuration (Native Foundation): the one table of controllable parameters of the native DK2 1.7
// computer player as AAO runs it, and the reader of AAO_Behavior_Normal.toml.
//
// Every entry is a value the original implementation already has: a loaded keeper profile field, a constant of the
// reconstructed tick 00500C20, or a call the tick makes. "native" (or an absent key) keeps what the engine itself
// loaded or does, so an empty file is the original computer player. The file is read at every match start, so a change
// needs no recompilation. This header has no engine dependency: the game and the test driver share it.
//
// [reconstruction] selects which implementation of a native function runs, its original machine code or its C++
// reconstruction (native_ai_reconstruction.h). The two are equivalent by construction and by test, so these entries
// select code, not behaviour; "native" (or an absent key) is the original machine code. The two construction phases are
// room_plot_dig (004FD030) and room_tile_build (004FD2B0).
//
// Behaviour controls inside reconstructed code include [attack] minimum_creature_level (the profile's creature skill
// level, a four-bit field) and [advantages] level_grant (the call of the engine's level grant 0048B120 in the army
// readiness test 004FAB10, which acts only while that function runs as its reconstruction), with the reconstruction
// entries army_readiness (004FAB10) and training_moves (004FF5C0).
//
// The reconstruction entries job_moves (00503690), research_job_test (00502E90), training_job_test (00502EF0) and
// researcher_room (004FA8D0) have no behaviour entry: the four functions read no keeper profile field.
//
// [profile] prisoner_action is the profile's prisoner handling, a two-bit field read by the prisoner moves 005006D0;
// the reconstruction entries angry_creature_disposal (004F9520), special_activation (00500520) and prisoner_moves
// (005006D0) go with it.
//
// The reconstruction entry wounded_retreat (004FF260) has no behaviour entry of its own: the two profile fields it
// reads, the retreat percentage +0x4C4 and the skill level +0x4B2 bits 19 to 22, are entries already ([defence]
// retreat_health, [attack] minimum_creature_level); their records name its readers.
//
// The reconstruction entries attack_management (004FECE0), attack_front (004FE9C0) and call_to_arms_removal (004FEFC0)
// have no behaviour entry: the profile fields the three functions read (+0x4E9 to +0x4EE, the use bits of +0x4B6) are
// recorded as candidate parameters.
//
// The reconstruction entries attack_planning (004FAEF0), furthest_room (004FADF0), tile_position (004FBD80),
// level_threat (004FBDB0) and local_strength (004FAC40) have no behaviour entry: the profile fields the planner reads
// (+0x4B2 bits 23 to 25, +0x4B6 bits 3 to 6 and 30, +0x4D8, +0x4EE) are recorded as candidate parameters.
//
// The reconstruction entries position_threat (004F9B90), room_threat (004FA000) and battle_step (00503060) have no
// behaviour entry: the profile fields they read are recorded as candidate parameters.
//
// [economy] holds corrections of confirmed defects of the native gold economy (economic_stability.h). They are AAO
// additions executed by native mechanisms, not values the original has, so their kinds are separate: "native" (or an
// absent key) is the original behaviour, in which the correction does nothing.
//
// Policy branches inside reconstructed functions (native_ai_reconstruction.h, Use) include [economy]
// gold_seam_access_check and capacity_request_gold_untag (the [economy] corrections select policy branches of the gold
// economy, not wrapper corrections), [construction] initial_tiles_percent and free_room_tiles, and [rooms.priority]
// order, basic_rooms, allowed_creature_requests and allowed_expansion_requests. A room list is written as a TOML array
// of room names on one line, for example ["treasury", "lair"].
//
// [training] combat_pit_first is the policy branch of the training moves 004FF5C0: fighters of the Training Room path
// go to an available Combat Pit first. Its native value is false; a policy switch's stock is its native value.
//
// The entries of controlled expansion and dungeon development are each native ("native" or absent) unless the file says
// otherwise:
//   [expansion] staged_portals and [expansion.portal_requirements.owned_1|2|3] (the rooms an additional Portal waits
//     for, by the number of Portals the keeper owns);
//   [economy.local_treasury] (a small Treasury beside a distant deposit);
//   [rooms.placement] heart_centred (the site search and the expansion target prefer the Dungeon Heart);
//   [rooms.construction] guard_room (false: the keeper builds no new Guard Room);
//   [creatures.expel] and [creatures.expel.if_rooms_exist] (creature types dropped on a Portal, where they leave).
// A creature list is a one-line array of creature names (creatureNames).
//
// [training] train_to_level and [advantages] level_grant_to_level: inside the reconstructed readers of the profile's
// creature skill level they take its place for creature development and for the level grant, and [attack]
// minimum_creature_level stays the attack level the native planner reads. "native" for either is the attack level, the
// original behaviour.
//
// The later blocks of the table hold the native offence controls, [attack.army], [expansion.requirements], the
// population limits [creatures.expel.maximum] and [creatures.expel.keep], [creatures.rescue], further switches, and the
// corrections of the strategic expansion and the room placement. A rejected file is reported precisely: every error
// names its line, the entry, the value and the reason.
//
// The parameter reference for people is config/AAO_Behavior_Normal.toml and docs/AAO_BEHAVIOR_CONFIGURATION.md.

#include <array>
#include <cstdint>
#include <cstdio>
#include <string>
#include <string_view>
#include <vector>

namespace aao::behavior {
    // What a parameter is in the native implementation.
    enum class Kind : uint8_t {
        Profile,  // a loaded keeper profile field (MyComputerPlayer +0x4AF..), written once when the keeper first ticks
        RoomArea, // the room area argument (+0x4BF) for one room type, set only around the two native readers
        Tick,     // a constant of the reconstructed tick 00500C20
        Switch,   // a call the reconstructed tick (or a reconstructed function) makes; false skips the call
        // The implementation of a native function: true runs its C++ reconstruction, false (and native) its original
        // machine code in the EXE.
        Reconstruction,
        // [economy]: an AAO correction of a native defect. Correction is a switch (true acts, false
        // and native do not); CorrectionTicks is its tick parameter (native: the correction is off).
        Correction,
        CorrectionTicks,
        // A value of a policy branch of a reconstructed function. PolicyValue is a whole number,
        // PolicySwitch true or false; the stock value is the native policy, which "native" (or an absent key) keeps
        // (1 for free_room_tiles, 0 for combat_pit_first). A PolicyValue whose stock is 0 below its
        // minimum is off under the native policy (gold_mark_batch_tiles).
        PolicyValue,
        PolicySwitch,
        // A set of room types (a one-line array of room names), stored as a bit mask (bit n = room type n). The
        // descriptor's maximum is the mask of the rooms the entry may name; the stock value -1 is every room, 0 none.
        RoomList,
        // An ordered list of room types: the keeper profile's room order (+0x4C6, 15 bytes), written once when the
        // keeper first ticks. The listed rooms go first, then the loaded order's other entries.
        RoomOrder,
        // The ordered list of expansion objectives (a one-line array of objective names,
        // objectiveNames), stored like a room order. Not set: no expansion step (the native paths).
        ObjectiveList,
        // A whole number of a policy branch, or "all" (stored as 0, the stock value).
        PolicyCount,
        // An ordered list of room types that may be empty (stored like a room order; nothing is
        // written to the profile). Not set and empty mean the same: the list names no room.
        RoomSequence,
        // An ordered list of creature types by name (creatureNames) that may be empty, stored like a
        // room order with the creature type ids.
        CreatureList,
        // One of a few named values (choiceNames), stored as its index; the stock value is index 0.
        PolicyChoice,
        // A set of keeper spells (a one-line array of spell names, spellNames), stored as a bit mask like
        // a room list (bit n = keeper spell n); it may be empty, which is the stock value.
        SpellList,
        // A loaded keeper profile flag, true or false, written once like a Profile field.
        ProfileSwitch,
    };

    // DK2 room types by name (index = type) for room lists. The names are those of [rooms.size].
    inline constexpr const char *roomNames[] = {nullptr, "treasury", "lair", "portal", "hatchery", "heart", "library",
        "training_room", "wooden_bridge", "guard_room", "workshop", "prison", "torture_chamber", "temple", "graveyard",
        "casino", "combat_pit", nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr,
        nullptr, nullptr, nullptr, "training_room_or_combat_pit"};
    // [rooms.upkeep] required_rooms may name a training room of either kind: the name of index 30 stands for the
    // Training Room (7) or the Combat Pit (16). It is no room type of the game (they end at 26), and no other entry may
    // name it.
    constexpr unsigned trainingOrPit = 30;
    // The rooms the native selection 004F93B0 can choose (the twelve ordinary rooms) and, for the request lists, also
    // the Guard Room, which the keeper builds natively only on a creature's request. The room
    // order may name the Guard Room too; the reconstructed selection then chooses it (orderableRooms).
    constexpr int selectableRooms = (1 << 1) | (1 << 2) | (1 << 4) | (1 << 6) | (1 << 7) | (1 << 10) | (1 << 11) |
        (1 << 12) | (1 << 13) | (1 << 14) | (1 << 15) | (1 << 16);
    constexpr int requestableRooms = selectableRooms | (1 << 9);
    constexpr int orderableRooms = requestableRooms;
    constexpr int expansionRequiredRooms = selectableRooms | (1 << trainingOrPit);
    constexpr unsigned roomOrderLength = 15;
    // The rooms with a target of their own in [hard_strategy.rooms]: Library, Temple, Combat Pit.
    constexpr int hardTargetRooms = (1 << 6) | (1 << 13) | (1 << 16);

    // The expansion objectives by name; the index is recon::Memory::Objective.
    inline constexpr const char *objectiveNames[] = {nullptr, "portal", "infinite_gold", "finite_gold", "mana_vault",
        "neutral_creature", "magic_item"};
    constexpr int objectiveMask = (1 << 1) | (1 << 2) | (1 << 3) | (1 << 4) | (1 << 5) | (1 << 6);

    // The keeper spells by name; the index is the spell's id in Data/editor/KeeperSpells.kwd (the type of
    // MyKeeperSpellDataObj, the argument of 004BAFA0).
    inline constexpr const char *spellNames[] = {nullptr, "sight_of_evil", "possession", "call_to_arms", "create_imp",
        "summon_horny", "thunderbolt", "turncoat", "tremor", "inferno", "heal", "chicken", nullptr, "create_gold"};
    constexpr int spellMask = 0x2FFE;

    // The creature types [creatures.expel] may name, with their type ids (CCreature +0x36F; the creature
    // id of the record in Data/editor/Creatures.kwd of the pinned game, byte 3915 of each 5449-byte record, read from the
    // file: 46 records, the id equal to the record's position).
    // Every keeper creature of DK2 1.7 is named, the elite variants 32 to 44 included
    // ("Unique Firefly" .. "Unique Dark Angel" in the file; separate types, so "goblin" never names an elite Goblin) and
    // the Maiden Of The Nest (45, added by the 1.7 patch; Flame's CCreature_types list ends at 44 and does not hold it).
    // Not offered: the Imp (1; the worker is not a creature the Portal attracts), Horny (27), the heroes (2, 13 to 21,
    // 25, 26, 28 to 31) and Jack (46; by its name the figure of the Jack In The Box trap, an inference: no keeper's
    // creature pool of the stock maps that were read lists it).
    struct CreatureName {
        const char *name;
        uint8_t type;
    };
    inline constexpr CreatureName creatureNames[] = {{"bile_demon", 3}, {"mistress", 4}, {"warlock", 5}, {"dark_elf", 6},
        {"goblin", 7}, {"vampire", 8}, {"skeleton", 9}, {"troll", 10}, {"salamander", 11}, {"firefly", 12},
        {"black_knight", 22}, {"dark_angel", 23}, {"rogue", 24},
        {"elite_firefly", 32}, {"elite_goblin", 33}, {"elite_warlock", 34}, {"elite_troll", 35}, {"elite_dark_elf", 36},
        {"elite_skeleton", 37}, {"elite_mistress", 38}, {"elite_salamander", 39}, {"elite_rogue", 40},
        {"elite_bile_demon", 41}, {"elite_vampire", 42}, {"elite_black_knight", 43}, {"elite_dark_angel", 44},
        {"maiden_of_the_nest", 45}};
    // The most entries a list of a setting holds: a room order has fifteen, a creature list at most every name.
    constexpr unsigned listLength = 32;
    constexpr int creatureNameCount = int(std::size(creatureNames));
    static_assert(std::size(creatureNames) <= listLength && roomOrderLength <= listLength, "a list fits a setting");

    // The values of [expansion.door_breach] call_to_arms, by index.
    inline constexpr const char *callToArmsNames[] = {"never", "after_escalation"};
    // The values of [hard_strategy.create_gold] policy, by index.
    inline constexpr const char *createGoldNames[] = {"emergency", "proactive"};
    // The values of [hard_strategy.offence] recovery_mode, by index.
    inline constexpr const char *recoveryNames[] = {"fixed", "dynamic", "hybrid"};

    // A PolicyChoice names its values from one of these tables, by the `room` byte of its descriptor.
    struct ChoiceNames {
        const char *const *names;
        unsigned count;
    };
    constexpr ChoiceNames choiceNames(unsigned table) {
        return table == 1 ? ChoiceNames{createGoldNames, unsigned(std::size(createGoldNames))}
            : table == 2 ? ChoiceNames{recoveryNames, unsigned(std::size(recoveryNames))}
                         : ChoiceNames{callToArmsNames, unsigned(std::size(callToArmsNames))};
    }

    // The heroes a prisoner list ([prisoners.heroes], [prisoners.keepers]) may name besides
    // creatureNames, with their Creatures.kwd ids of the pinned game. Not offered: the unique heroes (2, 21, 26, 29, 31),
    // the Imp (1), Horny (27) and Jack (46). A converted hero is its keeper's creature, so either list may name any of
    // them.
    inline constexpr CreatureName heroNames[] = {{"knight", 13}, {"dwarf", 14}, {"giant", 15}, {"wizard", 16},
        {"elven_archer", 17}, {"thief", 18}, {"monk", 19}, {"fairy", 20}, {"guard", 25}, {"stone_knight", 28},
        {"royal_guard", 30}};

    // The creatures [training.research] creatures may name, the types whose Creatures.kwd of the pinned game holds the
    // research job (job type 3) among their job preferences: the creatures and heroes a keeper can own that work in a
    // Library. The research policy is one for all of them; sending a creature to the Library also asks its definition
    // for the job (sendResearcher).
    // Not offered: the unique hero Prince Balder (31), as in heroNames.
    inline constexpr CreatureName researcherNames[] = {{"warlock", 5}, {"vampire", 8}, {"dark_angel", 23},
        {"elite_warlock", 34}, {"elite_vampire", 42}, {"elite_dark_angel", 44}, {"maiden_of_the_nest", 45},
        {"wizard", 16}, {"fairy", 20}};

    // More than 255 entries, so a word.
    // The creatures [hard_strategy.rooms] recruits may name: those whose room the strategy enlarges for the Portal.
    inline constexpr CreatureName recruitNames[] = {{"black_knight", 22}, {"warlock", 5}, {"mistress", 4},
        {"bile_demon", 3}, {"dark_angel", 23}};
    constexpr int recruitNameCount = int(std::size(recruitNames));

    enum Id : uint16_t {
        // [profile]
        GoldSearchThreshold, ActionsPerTick, MaxImps, TilesPerImp, RoomAreaDefault, TrapAndDoorUsage,
        ImprisonPercentage, PrisonerAction,
        // [attack]
        AttackMinimumCreatures, AttackThreatSuperiority, AttackWaitBeforeAgain, AttackMinimumCreatureLevel,
        // [defence]
        DefenceThreatSuperiority, DefenceRetreatHealth, CallToArmsValue, RemoveCallToArmsAfter,
        // [rooms.size]
        AreaTreasury, AreaLair, AreaHatchery, AreaLibrary, AreaTrainingRoom, AreaWorkshop, AreaPrison,
        AreaTortureChamber, AreaTemple, AreaGraveyard, AreaCasino, AreaCombatPit,
        // [tick]
        TaskTimeoutTicks, TrainingReviewChance, DefensiveReviewChance,
        // [functions]
        FnRoomPlanning, FnGoldSearch, FnImpCreation, FnReadinessAndTraining, FnSpecials, FnPrisoners, FnResearch,
        FnOffensivePlanning, FnDefensivePlacement, FnSightOfEvil,
        // [advantages]
        AdvLevelGrant,
        // [reconstruction]
        ReRoomSelection, ReRoomPlanning, ReRoomSiteSelection, ReGoldSearch, ReRoomPlotDig, ReRoomTileBuild,
        ReRoomExpansion, ReClaimRouteTile, ReMessageHandling, ReGoldUntag, ReGoldRouteStart, ReGoldSeamDig,
        ReGoldDepositScan, ReRouteDig, ReEnemyLandTest, ReArmyReadiness, ReTrainingMoves,
        ReJobMoves, ReResearchJobTest, ReTrainingJobTest, ReResearcherRoom,
        ReAngryCreatureDisposal, ReSpecialActivation, RePrisonerMoves,
        ReWoundedRetreat,
        ReAttackManagement, ReAttackFront, ReCallToArmsRemoval,
        ReAttackPlanning, ReFurthestRoom, ReTilePosition, ReLevelThreat, ReLocalStrength,
        RePositionThreat, ReRoomThreat,
        ReBattleStep,
        // [economy]
        EcoFailedGoldRoute, EcoGoldStallReleaseTicks, EcoFailedDepositRetryTicks,
        EcoGoldSeamAccessCheck, EcoCapacityRequestGoldUntag,
        // [construction]
        ConInitialTilesPercent, ConFreeRoomTiles,
        // [rooms.priority]
        PriOrder, PriBasicRooms, PriAllowedCreatureRequests, PriAllowedExpansionRequests,
        // [training]
        TrnCombatPitFirst, TrnPitPairs,
        // [economy]: the scattered finite gold
        EcoGoldMarkBatchTiles, EcoDepositSizeWeight, EcoMiningAreaRadius, EcoSeamTilesPerAction,
        EcoConnectingEarthTiles, EcoRouteDigAhead,
        // [expansion]
        ExpObjectives, ExpCheckIntervalTicks, ExpPortalMaxDistance, ExpInfiniteGoldMaxDistance, ExpInfiniteGoldDeposits,
        ExpManaVaultMaxDistance, ExpRetryTicks, ExpStallTicks,
        // [expansion] staged_portals and [expansion.portal_requirements.owned_1], owned_2, owned_3;
        // [expansion.guarded_objectives] (guarded targets, for every objective)
        ExpGuardedObjectives, ExpGuardedMinCreatures, ExpGuardedMinAverageLevel, ExpGuardWalkTiles,
        ExpStagedPortals,
        ExpStage1All, ExpStage1Any2, ExpStage1Any3, ExpStage2All, ExpStage2Any2, ExpStage2Any3,
        ExpStage3All, ExpStage3Any2, ExpStage3Any3,
        // [economy.local_treasury]
        LtEnabled, LtMinDistance, LtMaxTiles, LtMinTiles, LtMinDepositTiles,
        // [rooms.placement], [rooms.construction]
        PlcHeartCentred, ConGuardRoom,
        // [creatures.expel]
        ExpelAlways, ExpelCheckIntervalTicks,
        // [creatures.expel.if_rooms_exist], in the order of creatureNames
        ExpelBileDemon, ExpelMistress, ExpelWarlock, ExpelDarkElf, ExpelGoblin, ExpelVampire, ExpelSkeleton, ExpelTroll,
        ExpelSalamander, ExpelFirefly, ExpelBlackKnight, ExpelDarkAngel, ExpelRogue,
        // [expansion.route]
        RtPlanner, RtOpenGround, RtEarth, RtGold, RtWaterBridge, RtLavaBridge, RtHostileFloor, RtHostileDoor, RtBend,
        RtBesideOwnFloor,
        // [expansion.door_breach]
        DbEnabled, DbFightersUndefended, DbFightersDefended, DbFightersMax, DbSuperiorityPercent, DbDefenceSteps,
        DbMinimumHealthPercent, DbEngageTicks, DbEscalations, DbLimitTicks, DbCallToArms,
        // [training] train_to_level, [advantages] level_grant_to_level
        TrnTrainToLevel, AdvLevelGrantToLevel,
        // [creatures.expel.if_rooms_exist] for the elite variants and the Maiden Of The Nest
        ExpelEliteFirefly, ExpelEliteGoblin, ExpelEliteWarlock, ExpelEliteTroll, ExpelEliteDarkElf,
        ExpelEliteSkeleton, ExpelEliteMistress, ExpelEliteSalamander, ExpelEliteRogue,
        ExpelEliteBileDemon, ExpelEliteVampire, ExpelEliteBlackKnight, ExpelEliteDarkAngel,
        ExpelMaidenOfTheNest,
        // [expansion] distances of the neutral creature and magic item objectives, [expansion.priority], the room groups
        // of [expansion.guarded_objectives]
        ExpNeutralCreatureMaxDistance, ExpMagicItemMaxDistance,
        PrPortal, PrInfiniteGold, PrFiniteGold, PrManaVault, PrNeutralCreature, PrMagicItem,
        ExpGuardedRoomsAll, ExpGuardedRoomsAny2, ExpGuardedRoomsAny3,
        // [operations.retreat]
        RetEnabled, RetAfterLosses, RetLimitTicks, RetHoldTicks,
        // [expansion.devices]
        DevAvoid, DevThreatenedTile, DevSuspendMining, DevRemoval, DevDropSteps,
        // [tick] sparring_is_no_fight
        TickSparringIsNoFight,
        // [defence] call_to_arms_removal_confirm_ticks
        DefCallToArmsConfirmTicks,
        // [attack] count_combat_ready, route_planner, failed_route_refund
        AtkCountCombatReady, AtkRoutePlanner, AtkFailedRouteRefund,
        // [expansion.devices] attacking_doors, device_defence, working_positions,
        // planned_ground
        DevAttackingDoors, DevDeviceDefence, DevWorkingPositions, DevPlannedGround,
        // [economy.infinite_gold_cover]
        CoverEnabled, CoverRangeMarginTiles, CoverMemoryTicks,
        // [rooms.captured]
        CapSellEnemy, CapSellNeutral, CapCheckIntervalTicks,
        // Native offence controls and further entries, in the order of the table below
        RemoveCallToArmsEnemy, RemoveCallToArmsRange, RemoveCallToArmsOwn, AttackBreachPoints, AttackTargetRoom,
        AttackStartRoom, AttackAfterAllRooms, AttackAfterResearch, AttackOnlyAttackers, ArmyEnabled, ArmyMinimumLevel,
        ArmyMinimumHealthPercent, ArmyMinimumFighters, ArmyReserveFighters, ArmyMusterPercent, ArmyMusterLimitTicks,
        ArmyReinforce, ArmyRedeployTicks, ArmyFrontTiles, ArmyCallHoldTicks, ArmyReturn, ArmyReturnLimitTicks,
        DefEvacuateWounded, PrAttack, ReqRoomsAll, ReqRoomsAny2, ReqRoomsAny3, ReqMinCreatures, ReqMinAverageLevel,
        ReqPortalMinCreatures, ReqPortalMinAverageLevel, ReqPortalAfterTicks, ReqPortalTakeGuarded,
        ReqPortalGuardedMinCreatures, ReqPortalGuardedMinAverageLevel, ReqInfiniteGoldRoomsAll,
        ReqInfiniteGoldRoomsAny2, ReqInfiniteGoldRoomsAny3, ReqInfiniteGoldMinCreatures,
        ReqInfiniteGoldMinAverageLevel, ReqInfiniteGoldAfterTicks, ReqInfiniteGoldTakeGuarded,
        ReqInfiniteGoldGuardedMinCreatures, ReqInfiniteGoldGuardedMinAverageLevel, ReqManaVaultRoomsAll,
        ReqManaVaultRoomsAny2, ReqManaVaultRoomsAny3, ReqManaVaultMinCreatures, ReqManaVaultMinAverageLevel,
        ReqManaVaultAfterTicks, ReqManaVaultTakeGuarded, ReqManaVaultGuardedMinCreatures,
        ReqManaVaultGuardedMinAverageLevel, ReqNeutralCreatureRoomsAll, ReqNeutralCreatureRoomsAny2,
        ReqNeutralCreatureRoomsAny3, ReqNeutralCreatureMinCreatures, ReqNeutralCreatureMinAverageLevel,
        ReqNeutralCreatureAfterTicks, ReqNeutralCreatureTakeGuarded, ReqNeutralCreatureGuardedMinCreatures,
        ReqNeutralCreatureGuardedMinAverageLevel, ReqMagicItemRoomsAll, ReqMagicItemRoomsAny2, ReqMagicItemRoomsAny3,
        ReqMagicItemMinCreatures, ReqMagicItemMinAverageLevel, ReqMagicItemAfterTicks, ReqMagicItemTakeGuarded,
        ReqMagicItemGuardedMinCreatures, ReqMagicItemGuardedMinAverageLevel, MaxBileDemon, MaxMistress, MaxWarlock,
        MaxDarkElf, MaxGoblin, MaxVampire, MaxSkeleton, MaxTroll, MaxSalamander, MaxFirefly, MaxBlackKnight,
        MaxDarkAngel, MaxRogue, MaxEliteFirefly, MaxEliteGoblin, MaxEliteWarlock, MaxEliteTroll, MaxEliteDarkElf,
        MaxEliteSkeleton, MaxEliteMistress, MaxEliteSalamander, MaxEliteRogue, MaxEliteBileDemon, MaxEliteVampire,
        MaxEliteBlackKnight, MaxEliteDarkAngel, MaxMaidenOfTheNest, KeepBileDemon, KeepMistress, KeepWarlock,
        KeepDarkElf, KeepGoblin, KeepVampire, KeepSkeleton, KeepTroll, KeepSalamander, KeepFirefly, KeepBlackKnight,
        KeepDarkAngel, KeepRogue, KeepEliteFirefly, KeepEliteGoblin, KeepEliteWarlock, KeepEliteTroll,
        KeepEliteDarkElf, KeepEliteSkeleton, KeepEliteMistress, KeepEliteSalamander, KeepEliteRogue,
        KeepEliteBileDemon, KeepEliteVampire, KeepEliteBlackKnight, KeepEliteDarkAngel, KeepMaidenOfTheNest,
        CapKeepGoldTreasury, RescueEnabled, RescueDuringCombat, RescueImpsPerCreature, RescueRetryTicks,
        RescueKeepImps, RescueMaxDistance, DefResponseFix, DefBlockingResponseFix, FnSlap, FnMakeHappy, ReAttackResponse,
        DefRecallUnreinforced,
        // Routes through destructible hostile walls, the attack
        // route across hero land, the development turn, the validated plots, the extended site search, the Treasury
        // beside near infinite gold and its marks, the kept readiness, and the complete breach party.
        RtHostileWall, AtkRouteHeroLand, ExpYieldTicks,
        PlcValidatePlots, PlcPlotStallTicks, PlcExtendedConnectionTiles,
        LtNearHeartDistance, EcoRemarkInfiniteGold,
        GpKeepReady, GpRetryTicks,
        DbFullParty, DbMilitaryWaitTicks,
        // The army without a Call to Arms, open attack routes, the
        // planned and the first stored tunnel, the attack's own readiness; the cost of guarded ground; fighters that stand
        // idle, the military wait, the kept readiness and water before a device; passages through the Heart's own walls
        // and over the heroes' land; the turn after a wall; the local Treasury first; gold marks by demand.
        ArmyWithoutCall, ArmyHandRedeployTicks, AtkUseOpenRoute, AtkPlanResumedTunnels, AtkResumeFirstTunnel,
        RtGuardedTile, RtGuardReachTiles, DbIdleRedropTicks, DbMilitaryWaitWhenShort,
        GpKeepFightersPercent, DevBridgeToDevice, PlcOpenHeartRing, PlcPassageHeroLand, ExpYieldAfterWall, ExpGoldRouteYields,
        LtBeforeObjectives, EcoGoldMarksByDemand,
        RtTileLength, // the length of a route
        // [prisoners], the conversion categories of
        // [prisoners.heroes] and [prisoners.keepers]
        PrisConversionPriorities, PrisKillUnwanted, PrisHealTortured, PrisHealBelowHealthPercent,
        PrisHealManaReserve, PrisHealRepeatTicks,
        PrisHeroVeryHigh, PrisHeroHigh, PrisHeroMedium, PrisHeroLow, PrisHeroMinimal, PrisHeroDoNotConvert,
        PrisKeeperVeryHigh, PrisKeeperHigh, PrisKeeperMedium, PrisKeeperLow, PrisKeeperMinimal, PrisKeeperDoNotConvert,
        // Passages, research before training, justified combat with heroes
        RtPassageDetour,
        ResEnabled, ResCreatures, ResTrainToLevel, ResRequiredSpells, ResRequiredUpgradedSpells, ResRequiredRooms,
        ResStallTicks,
        HcEnabled, HcAssetTiles, HcRouteTiles,
        // [defence.guard_room]: the Guard Room's own placement; its order and size are the common room controls
        // ([rooms.priority] order, [rooms.size] guard_room).
        GrStrategicPlacement, GrMaximum, GrHeartDistance, GrSupportLairTiles, GrSupportHatcheryTiles,
        GrSupportDistance, GrSiteDistance, GrConnectionTiles, GrSharedApproachValue, GrDepthCost, GrNarrowValue,
        GrCrossingValue, GrCheckIntervalTicks,
        // Full-size sites, room upkeep, mining relief, Imp relocation, creature welfare
        PlcFullSizeSites, PlcFarConnectionTiles, PlcNeutralRoomClaimTicks, PlcClearOwnDevices,
        UpRestoreDamaged, UpExpandUndersized, UpCheckIntervalTicks, UpQuietTicks, UpSafeDistanceTiles,
        UpRequiredRooms, UpPreferCombatPit, UpRequiredWaitTicks,
        MrEnabled, MrHaulDistanceTiles, MrReserveGold, MrResumeGold, MrCheckIntervalTicks,
        IrEnabled, IrCheckIntervalTicks, IrWorkDistanceTiles, IrImpsAtWork,
        IlEnabled, IlPerImpTicks, IlMinimumWalkTiles, IlMinimumReinforcing, IlMovesPerTick,
        IlClaimObjectives, IlRealCapacity, IlMinimumWorkTicks, IlGoldFromWalls,
        // The scheduler: waits that cost nothing, a marked room beside the task slot, the slot lent by a waiting route
        ScEnabled, ScParkRooms, ScTilesPerTick, ScLoanAfterTicks, ScLoanMinimumImps,
        // The ground of the next room, prepared while one is built; the two experiments beside it
        ScPrepareRoom, ScPrepareMinimumImps, ScPreparePassageTiles, ScPrepareWithinTicks,
        ConStartTiles, EcoRouteWidth,
        // The army's force measured against the defence; rooms one tile wide along a reinforced wall
        AfEnabled, AfStartPercent, AfSendPercent, AfMinimumPercent, AfDistantPercent, AfGatherPercent, AfWaitLimitTicks, AfReassessTicks,
        AfProgressTicks, AfContinueWhenAhead, AfBannerForAllOnly, AfGuardedByStrength, AfGuardedStrengthOnly,
        NrWorkshop, NrTortureChamber, NrHeartRing, NrFirstTiles, NrStepTiles, NrLengthTiles, NrMaximumTiles,
        NrSparePlaces, NrWallWaitTicks,
        // The return of a dropped fighter to its training by its health
        TrReturnHealthPercent, TrRedropTicks,
        WfEnabled, WfHoldNeedy, WfCarryHungry, WfCarryUnpaid, WfKeepAngryWithRemedy, WfCheckIntervalTicks, WfNeedTicks,
        WfHoldLimitTicks,
        // The Guard Room in [rooms.size]
        AreaGuardRoom,
        // The contact of an attack by hand. Attack routes are judged by the guarded objectives.
        ArmyContactLimitTicks, ArmyContactRetryTicks,
        // The banner follows the frontline; the hold counts from the last gain
        ArmyAdvancePercent, ArmyHoldFromProgress, ArmyBannerMoveWait, ArmyBannerPlaceLimit, ArmyRecastDelay, ArmyOffensiveLimit,
        // The removal conditions of the army's own call in an offensive, apart from the defence's
        ArmyCallRemovalAfter, ArmyCallRemovalEnemy, ArmyCallRemovalRange, ArmyCallRemovalOwn,
        // Fighters only where they and the target see each other
        DevDropInSight, ArmyDropInSight,
        // The Combat Pit's own evacuation threshold and its Heal
        TrnPitEvacuateBelowPercent, TrnPitHeal,
        // One primary opponent (Concentration of force), the defence of home during its offensive, the
        // recovery of creatures in critical condition
        AtkPrimaryOpponent, AtkPrimaryUnreachableTicks, DefHomeRadiusTiles, WfCriticalRecovery,
        // Infrastructure recovery (rooms lost completely, rooms creatures cannot reach)
        UpRebuildDestroyed, UpRestoreAccess, UpDisposeBridges, UpRebuildIsolated, UpRebuildElsewhereTicks,
        // Temple sacrifices: the removal rules that replace those of [creatures.expel] while the keeper has a Temple.
        // The recipes by the creature each rewards: the creature rewards of the 1.7 data but the Black Knight and the
        // Monk, whose recipes need a Guard (a hero, which no rule names), and the Imp. The population limits
        // [creatures.sacrifice.maximum] in the order of creatureNames.
        SacEnabled, SacAlways, SacExchangeOnly, SacMaximumLevel,
        SacBileDemon, SacWarlock, SacMistress, SacTroll, SacGoblin, SacSalamander, SacDarkElf, SacVampire, SacRogue,
        SacSkeleton, SacKnight, SacDwarf, SacGiant, SacWizard, SacElvenArcher, SacThief, SacFairy, SacGuard,
        SacMaxBileDemon, SacMaxMistress, SacMaxWarlock, SacMaxDarkElf, SacMaxGoblin, SacMaxVampire,
        SacMaxSkeleton, SacMaxTroll, SacMaxSalamander, SacMaxFirefly, SacMaxBlackKnight, SacMaxDarkAngel,
        SacMaxRogue, SacMaxEliteFirefly, SacMaxEliteGoblin, SacMaxEliteWarlock, SacMaxEliteTroll,
        SacMaxEliteDarkElf, SacMaxEliteSkeleton, SacMaxEliteMistress, SacMaxEliteSalamander, SacMaxEliteRogue,
        SacMaxEliteBileDemon, SacMaxEliteVampire, SacMaxEliteBlackKnight, SacMaxEliteDarkAngel,
        SacMaxMaidenOfTheNest,
        // The army replenishes between two removals
        ExpelReplenishTicks,
        // The keeper's Heal on its Imps
        SplHealImps,
        // A room whose starting funds the keeper cannot store: the Treasury first
        ConStorageRecovery,
        // [creatures.elite], [creatures.elite.priority]: the recruitment of elite creatures by room patterns. The
        // priorities stand in the order of the elite type ids (32 to 44).
        ElEnabled,
        ElPriFirefly, ElPriGoblin, ElPriWarlock, ElPriTroll, ElPriDarkElf, ElPriSkeleton, ElPriMistress,
        ElPriSalamander, ElPriRogue, ElPriBileDemon, ElPriVampire, ElPriBlackKnight, ElPriDarkAngel,
        ElMinimumOrdinary, ElMinimumCreatures, ElAfterTicks, ElRequiredRooms, ElGoldReserve, ElMaximumCost,
        ElMaximumDigTiles, ElReusedTilesPercent, ElFreeBeds, ElPortalWaitTicks, ElWaitLimitTicks, ElPrepareLimitTicks,
        ElAttempts, ElRetryTicks, ElDuringAttack, ElCheckIntervalTicks,
        // [hard_strategy]: the competitive strategy of AAO Hard, a part of its own (hard_strategy.inc)
        HsEnabled,
        HsRooms, HsPrimaryRooms, HsParallelRooms, HsTilesPerTick, HsEliteLayouts, HsTreasuryOnGold, HsLairSpareBeds,
        HsLairMaximumTiles, HsLibraryTiles, HsCombatPitTiles, HsTempleTiles, HsTargetOrder, HsLayoutsAfter, HsGrowByNeed,
        HsRecruitPlaces, HsRecruits, HsPitTilesPerFighter, HsCreaturesPerHatcheryTile, HsSecondaryFighters, HsSecondaryLevel,
        HsSecondaryWaitTicks, HsExcludedRooms, HsShortGoldTicks,
        HsKeepMana, HsKeepManaImps, HsKeepManaFor, HsKeepManaSpells, HsKeepManaTicks, HsWizardsAfterResearch, HsWizardSpells,
        HsExchangesBeforeTraining, HsReservedCreatures, HsReserveLimitTicks, HsExchangeIntervalTicks,
        HsHand, HsHandMoves, HsHandWalk, HsHandImpWalk, HsHandAgainTicks, HsHandImpAgainTicks, HsHandReservePercent,
        HsHandWounded, HsHandHome, HsHandCare, HsHandTraining, HsHandResearch, HsHandGold, HsResearchersKept,
        HsTrainAfterSpells,
        HsClaimFirst, HsSpreadOut, HsRouteImps, HsPortalRouteImps, HsRouteMiners,
        HsReserve, HsReachablePercent, HsPaydayPercent, HsPayableRoutes, HsSellForBridges, HsSellRooms, HsDevicesLevel,
        HsDangerPercent, HsGoldReachTiles,
        HsGuardedByStrength, HsGuardedPortalPercent, HsGuardedGoldPercent, HsGuardedOtherPercent, HsGuardedKeepPercent,
        HsGuardedStrengthOnly,
        HsHealReserve, HsAttackReserve, HsCallReserve,
        HsCgThreshold, HsCgMinimumMana, HsCgIntervalTicks, HsCgPolicy, HsCgBeforeExchanges, HsCgBeforeImps, HsCgBeforeBattle,
        HsCgIncomeTicks, HsCgExpectedTicks, HsCgMaximumIncome, HsCgFirstBelow,
        // Every profile: land as an objective, and Create Gold where it works.
        HsRmStall, HsRmRetry, HsRmLayoutRetry, HsRmLoad, HsRmLairTiles, HsRmStoreFull, HsRmTreasuryStep,
        HsRmHatcheryStep, HsRmPitStep, HsRmLibraryStep, HsRmTempleStep, HsRmRecruitStep, HsGoldPayWait,
        HsUrgentPercent, HsHandPause, HsOffRecovery, HsOffHandGoesOn, HsOffAttackTurn, HsOffHomeFighters,
        HsOffHomePercent, HsOffHomeHold, HsSchEvery, HsSchReserved, HsSchOperations,
        HsRmFull, HsRmLayoutReuse, HsRmLayoutFirst, HsGoldBridgePatience, HsGoldMineReach, HsGoldMineBatch,
        HsGoldMineTicks, HsHandErrandAgain, HsHandHaul,
        ExpClaimLand, SplCreateGold, SplCreateGoldReserve,
        DevClearThreats,
        DefHeartDefencePercent, DefHeartThreatPercent, DefHeartHealthPercent, SacMinimumHealthPercent, PrTrap,
        ArmyNoFrontlineTicks, DevApproachPatienceTicks, DevLastResortCalls, GuardedGuardSteps,
        HsOffRecoveryMode, HsOffRecoveryMinimum, HsOffRecoveryReassess, HsOffRecoveryStrength, HsOffRecoveryGain,
        HsCombatPitMaximum,
        Count
    };

    struct Descriptor {
        Id id;
        const char *section;
        const char *key;
        Kind kind;
        int minimum;
        int maximum;
        // The stock value: the Master Keeper preset for a profile field (decoded from the EXE tables,
        // docs/DK2_NATIVE_AI_PROFILES.md; -1 when not tabulated), the literal of the tick for Tick, 1 for a switch,
        // 0 (the original machine code) for a reconstruction entry, 0 (the correction is off) for a correction.
        int stock;
        // The DK2 room type of a RoomArea entry; the creature type of a [creatures.expel.if_rooms_exist] entry; else 0.
        uint8_t room;
    };

    // The room area range. 9 is the smallest stock preset (the presets use 9, 12, 16 and 25 tiles).
    //
    // The limit is the native room plan. The site search 005012A0 (aao::recon::roomSiteSearch) keeps the planned tile
    // count in the signed bytes squaresCurrent and squaresTarget (+0x95, +0x94) and compares it with the area as a signed number: a
    // square of side floor(sqrt(area)), plus one row or column when the square is smaller than the area and the keeper's
    // openness test is on (+0x4B2 & 0x3C), so at most side * (side + 1) tiles. Side 10 holds 110; side 11 (an area of 121
    // or more) passes 127, and the count and its comparison wrap. A later expansion of the room does not read the area:
    // the native room expansion 004FBE00 plans the room's rectangle with one strip on each side in the signed bytes of
    // its sides (+0x92, +0x93; 12 x 13 for a 10 x 11 room), and the completion of [rooms.upkeep] a plot of at most 16 x 16.
    //  - areaMaximum, 120: the largest area whose plan stays inside those bytes. The loader refuses more; this check stays.
    //  - areaSafeMaximum, 100 (10 x 10): the largest verified size, the one the configuration manager offers. The
    //    equivalence test covers the native site search, site selection and room planning up to 120 and the AAO plot,
    //    full-size site and completion ([rooms.upkeep]) up to 100. Areas of 101 to 120 are a manual edit of the TOML file,
    //    at the user's own risk: their plan is at most 10 x 11 = 110 tiles, the price is that of the whole area.
    // The other readers need nothing more: the price (moneyCost x area, 32 bits), the AAO plot search (plotSides,
    // map-sized sums), the completion of a room (a side of at most 16 tiles on a window of 40; its tile count is read
    // only by the keeper's state sum 005039F0 (at 00503B91), never by the plot dig or the tile build, which walk the
    // sides +0x92 and +0x93). The pinned EXE reads +0x4BF at 004FC98A (price), 004FCE82 and 004FCE99 (site selection),
    // 005039F5 (state sum) and 00504839 (a debug text) only.
    constexpr int areaMinimum = 9, areaMaximum = 120, areaSafeMaximum = 100;

    inline constexpr std::array<Descriptor, Count> descriptors{{
        {GoldSearchThreshold, "profile", "gold_search_threshold", Kind::Profile, 0, 65535, 9000, 0},
        {ActionsPerTick, "profile", "actions_per_tick", Kind::Profile, 1, 16, 1, 0},
        {MaxImps, "profile", "max_imps", Kind::Profile, 0, 255, 20, 0},
        {TilesPerImp, "profile", "tiles_per_imp", Kind::Profile, 1, 255, 15, 0},
        {RoomAreaDefault, "profile", "room_area_default", Kind::Profile, areaMinimum, areaMaximum, 25, 0},
        {TrapAndDoorUsage, "profile", "trap_and_door_usage", Kind::Profile, 0, 100, 99, 0},
        {ImprisonPercentage, "profile", "imprison_percentage", Kind::Profile, 0, 100, 5, 0},
        // +0x4B6 bits 28 and 29 (prisonerActionField below): what the prisoner moves 005006D0
        // do with a hostile prisoner. 0 Torture Chamber, 1 nothing, 2 Combat Pit, 3 Temple (00500787..005007A5).
        {PrisonerAction, "profile", "prisoner_action", Kind::Profile, 0, 3, 0, 0},
        {AttackMinimumCreatures, "attack", "minimum_creatures", Kind::Profile, 0, 255, 15, 0},
        {AttackThreatSuperiority, "attack", "threat_superiority", Kind::Profile, 0, 65535, 20, 0},
        {AttackWaitBeforeAgain, "attack", "wait_before_attacking_again", Kind::Profile, 0, 255, -1, 0},
        // +0x4B2 bits 19 to 22 (skillLevelField below). Levels go to 10; the engine's profile
        // loader 004F8750 clamps the field to the byte 006F2976.
        {AttackMinimumCreatureLevel, "attack", "minimum_creature_level", Kind::Profile, 0, 10, 8, 0},
        {DefenceThreatSuperiority, "defence", "threat_superiority", Kind::Profile, 0, 65535, 125, 0},
        {DefenceRetreatHealth, "defence", "retreat_health", Kind::Profile, 0, 100, 10, 0},
        {CallToArmsValue, "defence", "call_to_arms_value", Kind::Profile, 0, 65535, 2000, 0},
        {RemoveCallToArmsAfter, "defence", "remove_call_to_arms_after", Kind::Profile, 0, 65535, 240, 0},
        {AreaTreasury, "rooms.size", "treasury", Kind::RoomArea, areaMinimum, areaMaximum, 25, 1},
        {AreaLair, "rooms.size", "lair", Kind::RoomArea, areaMinimum, areaMaximum, 25, 2},
        {AreaHatchery, "rooms.size", "hatchery", Kind::RoomArea, areaMinimum, areaMaximum, 25, 4},
        {AreaLibrary, "rooms.size", "library", Kind::RoomArea, areaMinimum, areaMaximum, 25, 6},
        {AreaTrainingRoom, "rooms.size", "training_room", Kind::RoomArea, areaMinimum, areaMaximum, 25, 7},
        {AreaWorkshop, "rooms.size", "workshop", Kind::RoomArea, areaMinimum, areaMaximum, 25, 10},
        {AreaPrison, "rooms.size", "prison", Kind::RoomArea, areaMinimum, areaMaximum, 25, 11},
        {AreaTortureChamber, "rooms.size", "torture_chamber", Kind::RoomArea, areaMinimum, areaMaximum, 25, 12},
        {AreaTemple, "rooms.size", "temple", Kind::RoomArea, areaMinimum, areaMaximum, 25, 13},
        {AreaGraveyard, "rooms.size", "graveyard", Kind::RoomArea, areaMinimum, areaMaximum, 25, 14},
        {AreaCasino, "rooms.size", "casino", Kind::RoomArea, areaMinimum, areaMaximum, 25, 15},
        {AreaCombatPit, "rooms.size", "combat_pit", Kind::RoomArea, areaMinimum, areaMaximum, 25, 16},
        {TaskTimeoutTicks, "tick", "task_timeout_ticks", Kind::Tick, 100, 100000, 1680, 0},
        {TrainingReviewChance, "tick", "training_review_chance_percent", Kind::Tick, 0, 100, 50, 0},
        {DefensiveReviewChance, "tick", "defensive_review_chance_percent", Kind::Tick, 0, 100, 10, 0},
        {FnRoomPlanning, "functions", "room_planning", Kind::Switch, 0, 1, 1, 0},
        {FnGoldSearch, "functions", "gold_search", Kind::Switch, 0, 1, 1, 0},
        {FnImpCreation, "functions", "imp_creation", Kind::Switch, 0, 1, 1, 0},
        {FnReadinessAndTraining, "functions", "readiness_and_training", Kind::Switch, 0, 1, 1, 0},
        {FnSpecials, "functions", "specials", Kind::Switch, 0, 1, 1, 0},
        {FnPrisoners, "functions", "prisoners", Kind::Switch, 0, 1, 1, 0},
        {FnResearch, "functions", "research", Kind::Switch, 0, 1, 1, 0},
        {FnOffensivePlanning, "functions", "offensive_planning", Kind::Switch, 0, 1, 1, 0},
        {FnDefensivePlacement, "functions", "defensive_placement", Kind::Switch, 0, 1, 1, 0},
        {FnSightOfEvil, "functions", "sight_of_evil", Kind::Switch, 0, 1, 1, 0},
        // The call of the level grant 0048B120 inside the army readiness test 004FAB10; it acts
        // only while army_readiness is reconstructed (the original machine code always makes the call).
        {AdvLevelGrant, "advantages", "level_grant", Kind::Switch, 0, 1, 1, 0},
        {ReRoomSelection, "reconstruction", "room_selection", Kind::Reconstruction, 0, 1, 0, 0},
        {ReRoomPlanning, "reconstruction", "room_planning", Kind::Reconstruction, 0, 1, 0, 0},
        {ReRoomSiteSelection, "reconstruction", "room_site_selection", Kind::Reconstruction, 0, 1, 0, 0},
        {ReGoldSearch, "reconstruction", "gold_search", Kind::Reconstruction, 0, 1, 0, 0},
        {ReRoomPlotDig, "reconstruction", "room_plot_dig", Kind::Reconstruction, 0, 1, 0, 0},
        {ReRoomTileBuild, "reconstruction", "room_tile_build", Kind::Reconstruction, 0, 1, 0, 0},
        // Callees of room planning; they take effect only with room_planning reconstructed.
        {ReRoomExpansion, "reconstruction", "room_expansion", Kind::Reconstruction, 0, 1, 0, 0},
        {ReClaimRouteTile, "reconstruction", "claim_route_tile", Kind::Reconstruction, 0, 1, 0, 0},
        // The message handler, called by the tick, and its gold untag, which takes effect only
        // with message_handling reconstructed.
        {ReMessageHandling, "reconstruction", "message_handling", Kind::Reconstruction, 0, 1, 0, 0},
        {ReGoldUntag, "reconstruction", "gold_untag", Kind::Reconstruction, 0, 1, 0, 0},
        // Task phases 5 and 6, called by the tick, and the deposit scan, which takes effect only
        // with room_planning or gold_search reconstructed (the original callers call the original scan).
        {ReGoldRouteStart, "reconstruction", "gold_route_start", Kind::Reconstruction, 0, 1, 0, 0},
        {ReGoldSeamDig, "reconstruction", "gold_seam_dig", Kind::Reconstruction, 0, 1, 0, 0},
        {ReGoldDepositScan, "reconstruction", "gold_deposit_scan", Kind::Reconstruction, 0, 1, 0, 0},
        // Task phase 7, called by the tick, and its enemy-land test, which takes effect only
        // with route_dig reconstructed (the original route dig calls the original test).
        {ReRouteDig, "reconstruction", "route_dig", Kind::Reconstruction, 0, 1, 0, 0},
        {ReEnemyLandTest, "reconstruction", "enemy_land_test", Kind::Reconstruction, 0, 1, 0, 0},
        // The army readiness test and the training moves, both called by the tick.
        {ReArmyReadiness, "reconstruction", "army_readiness", Kind::Reconstruction, 0, 1, 0, 0},
        {ReTrainingMoves, "reconstruction", "training_moves", Kind::Reconstruction, 0, 1, 0, 0},
        // The job moves and the researcher room, called by the tick; the two job tests of the
        // job table, which take effect only with job_moves reconstructed (the original job moves call the originals);
        // the researcher room also runs inside the reconstructed research job test.
        {ReJobMoves, "reconstruction", "job_moves", Kind::Reconstruction, 0, 1, 0, 0},
        {ReResearchJobTest, "reconstruction", "research_job_test", Kind::Reconstruction, 0, 1, 0, 0},
        {ReTrainingJobTest, "reconstruction", "training_job_test", Kind::Reconstruction, 0, 1, 0, 0},
        {ReResearcherRoom, "reconstruction", "researcher_room", Kind::Reconstruction, 0, 1, 0, 0},
        // The disposal of an angry creature, which takes effect only with message_handling
        // reconstructed (the original message handler calls the original), and the tick's specials and prisoner moves.
        {ReAngryCreatureDisposal, "reconstruction", "angry_creature_disposal", Kind::Reconstruction, 0, 1, 0, 0},
        {ReSpecialActivation, "reconstruction", "special_activation", Kind::Reconstruction, 0, 1, 0, 0},
        {RePrisonerMoves, "reconstruction", "prisoner_moves", Kind::Reconstruction, 0, 1, 0, 0},
        // The tick's retreat of the wounded.
        {ReWoundedRetreat, "reconstruction", "wounded_retreat", Kind::Reconstruction, 0, 1, 0, 0},
        // The tick's attack management and Call to Arms removal test, and the attack front,
        // which takes effect only with attack_management reconstructed (the original 004FECE0 calls the original).
        {ReAttackManagement, "reconstruction", "attack_management", Kind::Reconstruction, 0, 1, 0, 0},
        {ReAttackFront, "reconstruction", "attack_front", Kind::Reconstruction, 0, 1, 0, 0},
        {ReCallToArmsRemoval, "reconstruction", "call_to_arms_removal", Kind::Reconstruction, 0, 1, 0, 0},
        // The tick's attack planning and its four helpers, which take effect only with
        // attack_planning reconstructed (the original 004FAEF0 calls the originals).
        {ReAttackPlanning, "reconstruction", "attack_planning", Kind::Reconstruction, 0, 1, 0, 0},
        {ReFurthestRoom, "reconstruction", "furthest_room", Kind::Reconstruction, 0, 1, 0, 0},
        {ReTilePosition, "reconstruction", "tile_position", Kind::Reconstruction, 0, 1, 0, 0},
        {ReLevelThreat, "reconstruction", "level_threat", Kind::Reconstruction, 0, 1, 0, 0},
        {ReLocalStrength, "reconstruction", "local_strength", Kind::Reconstruction, 0, 1, 0, 0},
        // The message handler's two threat readers, which take effect only with
        // message_handling reconstructed (the original 004FA400 calls the originals).
        {RePositionThreat, "reconstruction", "position_threat", Kind::Reconstruction, 0, 1, 0, 0},
        {ReRoomThreat, "reconstruction", "room_threat", Kind::Reconstruction, 0, 1, 0, 0},
        // The tick's battle step 00503060.
        {ReBattleStep, "reconstruction", "battle_step", Kind::Reconstruction, 0, 1, 0, 0},
        // Corrections of the native gold economy (economic_stability.h). A gold route that ends away from
        // its target skips the seam dig; dig marks without progress for the given ticks are untagged (004FA7C0) once the
        // keeper needs gold; a deposit that failed is passed over for the given ticks (deposit index +0x9A).
        {EcoFailedGoldRoute, "economy", "failed_gold_route_handling", Kind::Correction, 0, 1, 0, 0},
        {EcoGoldStallReleaseTicks, "economy", "gold_stall_release_ticks", Kind::CorrectionTicks, 120, 100000, 0, 0},
        {EcoFailedDepositRetryTicks, "economy", "failed_deposit_retry_ticks", Kind::CorrectionTicks, 240, 1000000, 0, 0},
        // The three entries above select policy branches inside reconstructed functions: the failed route (route dig
        // 004FDC50), the stall rule (the tick's untag step) and the failed seams (deposit scan 00501C10, gold search
        // 004FD590, price branch of 004FC690). Seam access: the seam dig 004FD750 marks only gold with an approachable
        // neighbour. The message 42 untag: the rooms whose expansion request still removes the gold dig marks
        // (004FA7C0); native: every room.
        {EcoGoldSeamAccessCheck, "economy", "gold_seam_access_check", Kind::Correction, 0, 1, 0, 0},
        {EcoCapacityRequestGoldUntag, "economy", "capacity_request_gold_untag", Kind::RoomList, 0, requestableRooms, -1, 0},
        // The price test of 004FC690 asks for this share of the room's tiles (native 100: the whole room), and a
        // tile the keeper cannot pay is built free by 004C5B40 (native true) or stops the tile build 004FD2B0 (false).
        {ConInitialTilesPercent, "construction", "initial_tiles_percent", Kind::PolicyValue, 1, 100, 100, 0},
        {ConFreeRoomTiles, "construction", "free_room_tiles", Kind::PolicySwitch, 0, 1, 1, 0},
        // The profile's room order (native: as loaded); the basic rooms a permitted request for another room
        // waits for (native: none); the rooms whose creature request (message 41) and expansion request (message 42)
        // the message handler 004FA400 passes on (native: every room).
        {PriOrder, "rooms.priority", "order", Kind::RoomOrder, 0, orderableRooms, -1, 0},
        {PriBasicRooms, "rooms.priority", "basic_rooms", Kind::RoomList, 0, selectableRooms, 0, 0},
        {PriAllowedCreatureRequests, "rooms.priority", "allowed_creature_requests", Kind::RoomList, 0, requestableRooms, -1, 0},
        {PriAllowedExpansionRequests, "rooms.priority", "allowed_expansion_requests", Kind::RoomList, 0, requestableRooms, -1, 0},
        // The training moves 004FF5C0 send a fighter of the Training Room path to an available Combat Pit
        // first, and to the Training Room when the Pit's native health test or its slot search refuses it (native: the
        // original paths, false).
        {TrnCombatPitFirst, "training", "combat_pit_first", Kind::PolicySwitch, 0, 1, 0, 0},
        // Melee fighters are put into the Combat Pit in pairs of their own, ranged fighters away from them.
        {TrnPitPairs, "training", "combat_pit_pairs", Kind::PolicySwitch, 0, 1, 0, 0},
        // Scattered finite gold. Policy branches of the tick's gold gate
        // and of room planning's dig-list waits (the batch of marked finite gold tiles; native: an empty dig list), the
        // deposit scan 00501C10 (size weight; native 0), the seam dig 004FD750 (mining area radius, native 3; tiles per
        // unit of the budget, native 1; connecting earth, native 0) and the route dig 004FDC50 (tiles marked along the
        // line, native 1).
        {EcoGoldMarkBatchTiles, "economy", "gold_mark_batch_tiles", Kind::PolicyValue, 1, 100, 0, 0},
        {EcoDepositSizeWeight, "economy", "deposit_size_weight", Kind::PolicyValue, 0, 400, 0, 0},
        {EcoMiningAreaRadius, "economy", "mining_area_radius", Kind::PolicyValue, 3, 8, 3, 0},
        {EcoSeamTilesPerAction, "economy", "seam_tiles_per_action", Kind::PolicyValue, 1, 16, 1, 0},
        {EcoConnectingEarthTiles, "economy", "connecting_earth_tiles", Kind::PolicyValue, 0, 8, 0, 0},
        {EcoRouteDigAhead, "economy", "route_dig_ahead", Kind::PolicyValue, 1, 8, 1, 0},
        // The expansion step of task phase 0. Without objectives there is no step and the
        // native Portal path and gold trigger run; the other entries act only with objectives, and their stock values
        // are AAO's own (the step has no native counterpart).
        {ExpObjectives, "expansion", "objectives", Kind::ObjectiveList, 0, objectiveMask, 0, 0},
        {ExpCheckIntervalTicks, "expansion", "check_interval_ticks", Kind::PolicyValue, 30, 100000, 300, 0},
        {ExpPortalMaxDistance, "expansion", "portal_max_distance", Kind::PolicyValue, 1, 255, 60, 0},
        {ExpInfiniteGoldMaxDistance, "expansion", "infinite_gold_max_distance", Kind::PolicyValue, 1, 255, 50, 0},
        {ExpInfiniteGoldDeposits, "expansion", "infinite_gold_deposits", Kind::PolicyCount, 1, 64, 0, 0},
        {ExpManaVaultMaxDistance, "expansion", "mana_vault_max_distance", Kind::PolicyValue, 1, 255, 50, 0},
        {ExpRetryTicks, "expansion", "retry_ticks", Kind::PolicyValue, 60, 1000000, 2400, 0},
        {ExpStallTicks, "expansion", "stall_ticks", Kind::PolicyValue, 60, 1000000, 1200, 0},
        // Staged Portal expansion.
        // With staged_portals an additional Portal is an objective only while the rooms of the stage (by the number of
        // Portals the keeper owns: 1, 2, 3 or more) are there: every available room of required_rooms, and one
        // available room of required_rooms2 and of required_rooms3. A room that is not available to build asks for
        // nothing. Native (false): no room requirement.
        // The guarded objective policy.
        // An objective, or the path to it, that hostile creatures can walk to within guard_walk_tiles or a hostile
        // ranged device covers is taken only while the rooms of the three groups are there (the groups of a Portal
        // stage) and the keeper has minimum_creatures combat creatures of average level minimum_average_level. Native
        // (false): no such test.
        {ExpGuardedObjectives, "expansion.guarded_objectives", "enabled", Kind::PolicySwitch, 0, 1, 0, 0},
        {ExpGuardedMinCreatures, "expansion.guarded_objectives", "minimum_creatures", Kind::PolicyValue, 1, 100, 6, 0},
        {ExpGuardedMinAverageLevel, "expansion.guarded_objectives", "minimum_average_level", Kind::PolicyValue, 1, 10, 4, 0},
        {ExpGuardWalkTiles, "expansion.guarded_objectives", "guard_walk_tiles", Kind::PolicyValue, 1, 32, 12, 0},
        {ExpStagedPortals, "expansion", "staged_portals", Kind::PolicySwitch, 0, 1, 0, 0},
        {ExpStage1All, "expansion.portal_requirements.owned_1", "required_rooms", Kind::RoomSequence, 0, selectableRooms, 0, 0},
        {ExpStage1Any2, "expansion.portal_requirements.owned_1", "required_rooms2", Kind::RoomSequence, 0, selectableRooms, 0, 0},
        {ExpStage1Any3, "expansion.portal_requirements.owned_1", "required_rooms3", Kind::RoomSequence, 0, selectableRooms, 0, 0},
        {ExpStage2All, "expansion.portal_requirements.owned_2", "required_rooms", Kind::RoomSequence, 0, selectableRooms, 0, 0},
        {ExpStage2Any2, "expansion.portal_requirements.owned_2", "required_rooms2", Kind::RoomSequence, 0, selectableRooms, 0, 0},
        {ExpStage2Any3, "expansion.portal_requirements.owned_2", "required_rooms3", Kind::RoomSequence, 0, selectableRooms, 0, 0},
        {ExpStage3All, "expansion.portal_requirements.owned_3", "required_rooms", Kind::RoomSequence, 0, selectableRooms, 0, 0},
        {ExpStage3Any2, "expansion.portal_requirements.owned_3", "required_rooms2", Kind::RoomSequence, 0, selectableRooms, 0, 0},
        {ExpStage3Any3, "expansion.portal_requirements.owned_3", "required_rooms3", Kind::RoomSequence, 0, selectableRooms, 0, 0},
        // A local Treasury on the keeper's claimed ground beside a gold or gem deposit it works, when no
        // Treasury is within min_distance walking tiles of the deposit. At most max_tiles tiles, at least min_tiles;
        // a finite deposit needs min_deposit_tiles gold tiles. Native (false): none. The values act only when enabled.
        {LtEnabled, "economy.local_treasury", "enabled", Kind::PolicySwitch, 0, 1, 0, 0},
        {LtMinDistance, "economy.local_treasury", "min_distance", Kind::PolicyValue, 5, 120, 25, 0},
        {LtMaxTiles, "economy.local_treasury", "max_tiles", Kind::PolicyValue, 1, 25, 9, 0},
        {LtMinTiles, "economy.local_treasury", "min_tiles", Kind::PolicyValue, 1, 25, 4, 0},
        {LtMinDepositTiles, "economy.local_treasury", "min_deposit_tiles", Kind::PolicyValue, 1, 100, 4, 0},
        // The site search 004FCE70 takes, of the sites the native search 005012A0 finds from the keeper's rooms,
        // the one nearest the Dungeon Heart, and an expansion goes to the room of its type nearest the Heart. Native
        // (false): the original start room, direction order and random restarts.
        {PlcHeartCentred, "rooms.placement", "heart_centred", Kind::PolicySwitch, 0, 1, 0, 0},
        // False stops the keeper from building a new Guard Room (the requests of messages 41 and 42 for it are
        // marked handled; a pending Guard Room token lapses). Native (true): the original behaviour.
        {ConGuardRoom, "rooms.construction", "guard_room", Kind::PolicySwitch, 0, 1, 1, 0},
        // Creature types the keeper drops on one of its Portals, where they leave: `always`, and per type the
        // rooms that must all exist first ([creatures.expel.if_rooms_exist]; an empty list is no rule). One creature
        // per check, never during a fight. Native: nobody is expelled.
        {ExpelAlways, "creatures.expel", "always", Kind::CreatureList, 0, creatureNameCount, 0, 0},
        {ExpelCheckIntervalTicks, "creatures.expel", "check_interval_ticks", Kind::PolicyValue, 10, 100000, 30, 0},
        {ExpelBileDemon, "creatures.expel.if_rooms_exist", "bile_demon", Kind::RoomList, 0, requestableRooms, 0, 3},
        {ExpelMistress, "creatures.expel.if_rooms_exist", "mistress", Kind::RoomList, 0, requestableRooms, 0, 4},
        {ExpelWarlock, "creatures.expel.if_rooms_exist", "warlock", Kind::RoomList, 0, requestableRooms, 0, 5},
        {ExpelDarkElf, "creatures.expel.if_rooms_exist", "dark_elf", Kind::RoomList, 0, requestableRooms, 0, 6},
        {ExpelGoblin, "creatures.expel.if_rooms_exist", "goblin", Kind::RoomList, 0, requestableRooms, 0, 7},
        {ExpelVampire, "creatures.expel.if_rooms_exist", "vampire", Kind::RoomList, 0, requestableRooms, 0, 8},
        {ExpelSkeleton, "creatures.expel.if_rooms_exist", "skeleton", Kind::RoomList, 0, requestableRooms, 0, 9},
        {ExpelTroll, "creatures.expel.if_rooms_exist", "troll", Kind::RoomList, 0, requestableRooms, 0, 10},
        {ExpelSalamander, "creatures.expel.if_rooms_exist", "salamander", Kind::RoomList, 0, requestableRooms, 0, 11},
        {ExpelFirefly, "creatures.expel.if_rooms_exist", "firefly", Kind::RoomList, 0, requestableRooms, 0, 12},
        {ExpelBlackKnight, "creatures.expel.if_rooms_exist", "black_knight", Kind::RoomList, 0, requestableRooms, 0, 22},
        {ExpelDarkAngel, "creatures.expel.if_rooms_exist", "dark_angel", Kind::RoomList, 0, requestableRooms, 0, 23},
        {ExpelRogue, "creatures.expel.if_rooms_exist", "rogue", Kind::RoomList, 0, requestableRooms, 0, 24},
        // The route planner. With planner the route dig 004FDC50
        // takes the cursor's next tile, for the route of an expansion objective and for a gold route, from the
        // least-cost path to the target instead of the line walker 00502230. The other entries are the entry costs of a
        // tile by its ground, in units of the keeper's own floor (1); they act only with planner. Native (false): the
        // line walker.
        {RtPlanner, "expansion.route", "planner", Kind::PolicySwitch, 0, 1, 0, 0},
        {RtOpenGround, "expansion.route", "open_ground", Kind::PolicyValue, 1, 100, 2, 0},
        {RtEarth, "expansion.route", "earth", Kind::PolicyValue, 1, 100, 6, 0},
        {RtGold, "expansion.route", "gold", Kind::PolicyValue, 1, 100, 5, 0},
        {RtWaterBridge, "expansion.route", "water_bridge", Kind::PolicyValue, 1, 200, 8, 0},
        {RtLavaBridge, "expansion.route", "lava_bridge", Kind::PolicyValue, 1, 200, 14, 0},
        {RtHostileFloor, "expansion.route", "hostile_floor", Kind::PolicyValue, 1, 200, 6, 0},
        {RtHostileDoor, "expansion.route", "hostile_door", Kind::PolicyValue, 1, 1000, 24, 0},
        {RtBend, "expansion.route", "bend", Kind::PolicyValue, 0, 100, 3, 0},
        {RtBesideOwnFloor, "expansion.route", "beside_own_floor", Kind::PolicyValue, 0, 100, 4, 0},
        // Door breaching: with enabled (and the planner) the path of an objective route may cross the hero player's
        // floor and a hero door; the route waits at the door and drops fighters beside it. The values act only when
        // enabled. Native (false): hero land is never entered and stays ineligible.
        {DbEnabled, "expansion.door_breach", "enabled", Kind::PolicySwitch, 0, 1, 0, 0},
        {DbFightersUndefended, "expansion.door_breach", "fighters_undefended", Kind::PolicyValue, 1, 8, 1, 0},
        {DbFightersDefended, "expansion.door_breach", "fighters_defended", Kind::PolicyValue, 1, 8, 2, 0},
        {DbFightersMax, "expansion.door_breach", "fighters_max", Kind::PolicyValue, 1, 16, 8, 0},
        {DbSuperiorityPercent, "expansion.door_breach", "superiority_percent", Kind::PolicyValue, 50, 1000, 125, 0},
        {DbDefenceSteps, "expansion.door_breach", "defence_steps", Kind::PolicyValue, 1, 40, 12, 0},
        {DbMinimumHealthPercent, "expansion.door_breach", "minimum_health_percent", Kind::PolicyValue, 0, 100, 50, 0},
        {DbEngageTicks, "expansion.door_breach", "engage_ticks", Kind::PolicyValue, 60, 100000, 480, 0},
        {DbEscalations, "expansion.door_breach", "escalations", Kind::PolicyValue, 0, 10, 3, 0},
        {DbLimitTicks, "expansion.door_breach", "limit_ticks", Kind::PolicyValue, 120, 1000000, 2880, 0},
        {DbCallToArms, "expansion.door_breach", "call_to_arms", Kind::PolicyChoice, 0, 1, 0, 0},
        // The creature skill level of the profile (+0x4B2 bits
        // 19 to 22) stays the attack level; these two take its place inside the reconstructed readers. train_to_level:
        // the final walk of the readiness test 004FAB10 (is training still wanted), the Combat Pit path choice of the
        // training moves 004FF5C0 and the Combat Pit release of the wounded retreat 004FF260. level_grant_to_level: the
        // counting walk, the grant condition and the grant walk of 004FAB10. Native (stock 0, below the minimum): the
        // attack level, the original behaviour.
        {TrnTrainToLevel, "training", "train_to_level", Kind::PolicyValue, 1, 10, 0, 0},
        {AdvLevelGrantToLevel, "advantages", "level_grant_to_level", Kind::PolicyValue, 1, 10, 0, 0},
        {ExpelEliteFirefly, "creatures.expel.if_rooms_exist", "elite_firefly", Kind::RoomList, 0, requestableRooms, 0, 32},
        {ExpelEliteGoblin, "creatures.expel.if_rooms_exist", "elite_goblin", Kind::RoomList, 0, requestableRooms, 0, 33},
        {ExpelEliteWarlock, "creatures.expel.if_rooms_exist", "elite_warlock", Kind::RoomList, 0, requestableRooms, 0, 34},
        {ExpelEliteTroll, "creatures.expel.if_rooms_exist", "elite_troll", Kind::RoomList, 0, requestableRooms, 0, 35},
        {ExpelEliteDarkElf, "creatures.expel.if_rooms_exist", "elite_dark_elf", Kind::RoomList, 0, requestableRooms, 0, 36},
        {ExpelEliteSkeleton, "creatures.expel.if_rooms_exist", "elite_skeleton", Kind::RoomList, 0, requestableRooms, 0, 37},
        {ExpelEliteMistress, "creatures.expel.if_rooms_exist", "elite_mistress", Kind::RoomList, 0, requestableRooms, 0, 38},
        {ExpelEliteSalamander, "creatures.expel.if_rooms_exist", "elite_salamander", Kind::RoomList, 0, requestableRooms, 0, 39},
        {ExpelEliteRogue, "creatures.expel.if_rooms_exist", "elite_rogue", Kind::RoomList, 0, requestableRooms, 0, 40},
        {ExpelEliteBileDemon, "creatures.expel.if_rooms_exist", "elite_bile_demon", Kind::RoomList, 0, requestableRooms, 0, 41},
        {ExpelEliteVampire, "creatures.expel.if_rooms_exist", "elite_vampire", Kind::RoomList, 0, requestableRooms, 0, 42},
        {ExpelEliteBlackKnight, "creatures.expel.if_rooms_exist", "elite_black_knight", Kind::RoomList, 0, requestableRooms, 0, 43},
        {ExpelEliteDarkAngel, "creatures.expel.if_rooms_exist", "elite_dark_angel", Kind::RoomList, 0, requestableRooms, 0, 44},
        {ExpelMaidenOfTheNest, "creatures.expel.if_rooms_exist", "maiden_of_the_nest", Kind::RoomList, 0, requestableRooms, 0, 45},
        // The neutral creature and magic item objectives' distances (tiles from the keeper's nearest
        // room, like portal_max_distance), acting only with the objective listed.
        {ExpNeutralCreatureMaxDistance, "expansion", "neutral_creature_max_distance", Kind::PolicyValue, 1, 255, 60, 0},
        {ExpMagicItemMaxDistance, "expansion", "magic_item_max_distance", Kind::PolicyValue, 1, 255, 50, 0},
        // [expansion.priority]: the rank of an objective, 1 the highest. Objectives of one rank are equals: the nearest
        // candidate of them is taken. Native (stock 0, below the minimum): the objective's position in
        // [expansion] objectives.
        {PrPortal, "expansion.priority", "portal", Kind::PolicyValue, 1, 7, 0, 0},
        {PrInfiniteGold, "expansion.priority", "infinite_gold", Kind::PolicyValue, 1, 7, 0, 0},
        {PrFiniteGold, "expansion.priority", "finite_gold", Kind::PolicyValue, 1, 7, 0, 0},
        {PrManaVault, "expansion.priority", "mana_vault", Kind::PolicyValue, 1, 7, 0, 0},
        {PrNeutralCreature, "expansion.priority", "neutral_creature", Kind::PolicyValue, 1, 7, 0, 0},
        {PrMagicItem, "expansion.priority", "magic_item", Kind::PolicyValue, 1, 7, 0, 0},
        // The room groups of [expansion.guarded_objectives], as those of a Portal stage: every available room of
        // required_rooms, one available room of required_rooms2 and of required_rooms3. Native: no room is asked for.
        {ExpGuardedRoomsAll, "expansion.guarded_objectives", "required_rooms", Kind::RoomSequence, 0, selectableRooms, 0, 0},
        {ExpGuardedRoomsAny2, "expansion.guarded_objectives", "required_rooms2", Kind::RoomSequence, 0, selectableRooms, 0, 0},
        {ExpGuardedRoomsAny3, "expansion.guarded_objectives", "required_rooms3", Kind::RoomSequence, 0, selectableRooms, 0, 0},
        // The organized retreat of an operation (a door breach, a device
        // removal). From retreat_after_losses lost fighters on, the operation is given up when no fighter is left or
        // the fighters there and at hand are weaker than the defence; an operation that fails by its own timers is
        // given up the same way. The fighters still exposed are brought home by the hand for at most
        // retreat_limit_ticks, and the target is not tried again for retreat_hold_ticks. Native (false): an operation
        // ends by its own timers and its fighters stay where they are.
        {RetEnabled, "operations.retreat", "retreat", Kind::PolicySwitch, 0, 1, 0, 0},
        {RetAfterLosses, "operations.retreat", "retreat_after_losses", Kind::PolicyValue, 1, 16, 1, 0},
        {RetLimitTicks, "operations.retreat", "retreat_limit_ticks", Kind::PolicyValue, 60, 100000, 480, 0},
        {RetHoldTicks, "operations.retreat", "retreat_hold_ticks", Kind::PolicyValue, 60, 1000000, 2880, 0},
        // Hostile ranged traps. avoid: a step of a planned route onto a tile
        // inside a reach costs threatened_tile more, and the device's own tile is closed unless the device is one that
        // is removed. suspend_mining: the seam dig marks no gold tile inside a reach. removal: a route whose next tile
        // lies inside the reach of a device of the hero player stops and drops fighters for it, on the keeper's tile
        // nearest the device, at most the reach plus drop_steps walking steps away. Native (false): none of these.
        {DevAvoid, "expansion.devices", "avoid", Kind::PolicySwitch, 0, 1, 0, 0},
        {DevThreatenedTile, "expansion.devices", "threatened_tile", Kind::PolicyValue, 0, 200, 10, 0},
        {DevSuspendMining, "expansion.devices", "suspend_mining", Kind::PolicySwitch, 0, 1, 0, 0},
        {DevRemoval, "expansion.devices", "removal", Kind::PolicySwitch, 0, 1, 0, 0},
        {DevDropSteps, "expansion.devices", "drop_steps", Kind::PolicyValue, 0, 8, 3, 0},
        // The tick's test of the keeper's fight flag
        // (00500E8E), which chooses between the fight branch 00503060 and the Imp creation. true: while the flag
        // stands for the sparring of the keeper's own creatures alone (no creature of the keeper fights an enemy, by
        // the shared combat classification), the Imp creation runs. Native (false): the flag alone decides, so a
        // keeper with a Combat Pit in use creates no Imps.
        {TickSparringIsNoFight, "tick", "sparring_is_no_fight", Kind::PolicySwitch, 0, 1, 0, 0},
        // How long a Call to Arms removal that the native 004FEFC0 decided
        // but whose slap the banner ignored is repeated, from the first lost removal (ticks). Native (0, below the
        // range): never repeated.
        {DefCallToArmsConfirmTicks, "defence", "call_to_arms_removal_confirm_ticks", Kind::PolicyValue, 1, 2000, 0, 0},
        // count_combat_ready: the attack planner 004FAEF0 takes the army as ready when more than minimum_creatures
        // creatures are combat-ready, in place of its readiness test 004FAB10. route_planner: a launched attack route follows the
        // route planner to the attacked keeper's border. failed_route_refund: a failed attack route returns its tunnel,
        // clears the planner's nibble and waits the attack pause. Native (false): the original planner and route dig.
        {AtkCountCombatReady, "attack", "count_combat_ready", Kind::PolicySwitch, 0, 1, 0, 0},
        {AtkRoutePlanner, "attack", "route_planner", Kind::PolicySwitch, 0, 1, 0, 0},
        {AtkFailedRouteRefund, "attack", "failed_route_refund", Kind::PolicySwitch, 0, 1, 0, 0},
        // Hostile devices (a Fear Trap is a device, an alarm is none). attacking_doors: a hostile door whose data names a
        // trap (the Magic Door) is a device with the 5 x 5 square of the door's own arm as its reach. device_defence: an operation whose target a device reaches takes
        // the fighters at hand up to fighters_max, chooses fighters a Fear Trap would not drive off, and retreats
        // (NO_PROGRESS) when the target took no damage for engage_ticks after retreat_after_losses losses.
        // working_positions: the working positions of an infinite gold objective are judged by the guarded rule,
        // and the route removes the hero devices that cover them before it arrives. planned_ground: the line tests
        // of a planned path treat its tiles still to be dug as open. Native (false): none of these.
        {DevAttackingDoors, "expansion.devices", "attacking_doors", Kind::PolicySwitch, 0, 1, 0, 0},
        {DevDeviceDefence, "expansion.devices", "device_defence", Kind::PolicySwitch, 0, 1, 0, 0},
        {DevWorkingPositions, "expansion.devices", "working_positions", Kind::PolicySwitch, 0, 1, 0, 0},
        {DevPlannedGround, "expansion.devices", "planned_ground", Kind::PolicySwitch, 0, 1, 0, 0},
        // The cover of infinite gold mining sites (eligible seams not chosen yet included). enabled: the seam dig keeps
        // cover and holds gems worked from a side under fire, the access tile is a safe side, routes keep cover, marks on cover are released,
        // the Treasury of a gem seam avoids fire, a finite seam that is only cover is remembered as failed.
        // range_margin_tiles: added to a creature's native ranged reach (tiles). memory_ticks: how long a creature's firing
        // position is remembered after it was last seen there. Native (false): no cover rule.
        {CoverEnabled, "economy.infinite_gold_cover", "enabled", Kind::PolicySwitch, 0, 1, 0, 0},
        {CoverRangeMarginTiles, "economy.infinite_gold_cover", "range_margin_tiles", Kind::PolicyValue, 0, 3, 1, 0},
        {CoverMemoryTicks, "economy.infinite_gold_cover", "memory_ticks", Kind::PolicyValue, 0, 20000, 1800, 0},
        // Captured infrastructure disposal: rooms the keeper captures during the match are sold tile by tile with the
        // native sale (action 0x30, 004C5DB0, half the room's price a tile). sell_enemy: rooms taken from a hostile keeper or the heroes. sell_neutral: rooms taken
        // from the neutral player. Never sold: rooms the keeper owned before (recaptured), rooms it owned when the match
        // began or was loaded, types it cannot build under the map (availability 1 or 4), types the native sale
        // refuses (Portal, Dungeon Heart, hero gates and rooms, Crypt) and bridges (no bridge disposal: its
        // conditions cannot be met with the existing mechanisms). check_interval_ticks: the ticks between two scans of
        // the map's room tiles. Native (false): the keeper sells nothing, as the original computer player.
        {CapSellEnemy, "rooms.captured", "sell_enemy", Kind::PolicySwitch, 0, 1, 0, 0},
        {CapSellNeutral, "rooms.captured", "sell_neutral", Kind::PolicySwitch, 0, 1, 0, 0},
        {CapCheckIntervalTicks, "rooms.captured", "check_interval_ticks", Kind::PolicyValue, 10, 10000, 30, 0},
        // Native offence controls, loaded profile fields. The three conditions of the Call to Arms removal 004FEFC0
        // beside its timer (+0x4EB, +0x4EC, +0x4ED);
        // the attack planner's tunnels per enemy (+0x4B6 bits 11 to 14), the room it attacks (bits 5 and 6) and the room its
        // tunnel starts from (bits 3 and 4), and its three gates (+0x4B2 bits 23, 24 and 25).
        {RemoveCallToArmsEnemy, "defence", "remove_call_to_arms_enemy", Kind::Profile, 0, 255, 1, 0},
        {RemoveCallToArmsRange, "defence", "remove_call_to_arms_range", Kind::Profile, 0, 255, 5, 0},
        {RemoveCallToArmsOwn, "defence", "remove_call_to_arms_own", Kind::Profile, 0, 255, 10, 0},
        {AttackBreachPoints, "attack", "breach_points", Kind::Profile, 1, 8, 2, 0},
        {AttackTargetRoom, "attack", "target_room", Kind::Profile, 0, 3, 0, 0},
        {AttackStartRoom, "attack", "start_room", Kind::Profile, 0, 3, 0, 0},
        {AttackAfterAllRooms, "attack", "after_all_rooms", Kind::ProfileSwitch, 0, 1, 0, 0},
        {AttackAfterResearch, "attack", "after_research", Kind::ProfileSwitch, 0, 1, 0, 0},
        {AttackOnlyAttackers, "attack", "only_attackers", Kind::ProfileSwitch, 0, 1, 0, 0},
        // [attack.army]: the keeper's hand gathers the fighters of an attack,
        // brings reinforcements and takes the survivors home; the Call to Arms keeps the army together at the front. A policy
        // branch of the attack management 004FECE0 and of the Call to Arms removal's dispatcher. Native (false): the Call to
        // Arms alone gathers the army. minimum_level native: the attack level. minimum_fighters native: more than
        // [attack] minimum_creatures.
        {ArmyEnabled, "attack.army", "enabled", Kind::PolicySwitch, 0, 1, 0, 0},
        {ArmyMinimumLevel, "attack.army", "minimum_level", Kind::PolicyValue, 1, 10, 0, 0},
        {ArmyMinimumHealthPercent, "attack.army", "minimum_health_percent", Kind::PolicyValue, 0, 100, 50, 0},
        {ArmyMinimumFighters, "attack.army", "minimum_fighters", Kind::PolicyValue, 1, 100, 0, 0},
        {ArmyReserveFighters, "attack.army", "reserve_fighters", Kind::PolicyValue, 0, 100, 0, 0},
        {ArmyMusterPercent, "attack.army", "muster_percent", Kind::PolicyValue, 1, 100, 70, 0},
        {ArmyMusterLimitTicks, "attack.army", "muster_limit_ticks", Kind::PolicyValue, 0, 10000, 240, 0},
        {ArmyReinforce, "attack.army", "reinforce", Kind::PolicySwitch, 0, 1, 1, 0},
        {ArmyRedeployTicks, "attack.army", "redeploy_ticks", Kind::PolicyValue, 60, 100000, 300, 0},
        {ArmyFrontTiles, "attack.army", "front_tiles", Kind::PolicyValue, 3, 64, 12, 0},
        {ArmyCallHoldTicks, "attack.army", "call_to_arms_hold_ticks", Kind::PolicyValue, 0, 100000, 2400, 0},
        {ArmyReturn, "attack.army", "return_after_combat", Kind::PolicySwitch, 0, 1, 1, 0},
        {ArmyReturnLimitTicks, "attack.army", "return_limit_ticks", Kind::PolicyValue, 60, 100000, 600, 0},
        // [defence] evacuate_wounded_in_combat: false keeps the wounded retreat 004FF260 from lifting a conscious creature out
        // of a fight with an enemy or out of the keeper's army. Native (true): the original function.
        {DefEvacuateWounded, "defence", "evacuate_wounded_in_combat", Kind::PolicySwitch, 0, 1, 1, 0},
        // [expansion.priority] attack: the attack planner's place among the objectives' ranks. An attack is not planned while
        // an objective of a better rank can be pursued. Native: the attack planner goes first, as in the original tick.
        {PrAttack, "expansion.priority", "attack", Kind::PolicyValue, 1, 7, 0, 0},
        // [expansion.requirements]: what an objective waits for, guarded or not: the room groups of a Portal stage, the army
        // (the creatures the guarded objectives count) and its average level. An entry of [expansion.requirements.<objective>] replaces the
        // common one; available_after_ticks is the objective's earliest game tick, take_guarded false passes a guarded candidate
        // over, guarded_* replace [expansion.guarded_objectives]. The keeper's first Portal waits for nothing. The rooms of
        // further Portals are [expansion.portal_requirements]. Native: no requirement.
        {ReqRoomsAll, "expansion.requirements", "required_rooms", Kind::RoomSequence, 0, selectableRooms, 0, 0},
        {ReqRoomsAny2, "expansion.requirements", "required_rooms2", Kind::RoomSequence, 0, selectableRooms, 0, 0},
        {ReqRoomsAny3, "expansion.requirements", "required_rooms3", Kind::RoomSequence, 0, selectableRooms, 0, 0},
        {ReqMinCreatures, "expansion.requirements", "minimum_creatures", Kind::PolicyValue, 0, 100, 0, 0},
        {ReqMinAverageLevel, "expansion.requirements", "minimum_average_level", Kind::PolicyValue, 0, 10, 0, 0},
        {ReqPortalMinCreatures, "expansion.requirements.portal", "minimum_creatures", Kind::PolicyValue, 0, 100, 0, 0},
        {ReqPortalMinAverageLevel, "expansion.requirements.portal", "minimum_average_level", Kind::PolicyValue, 0, 10, 0, 0},
        {ReqPortalAfterTicks, "expansion.requirements.portal", "available_after_ticks", Kind::PolicyValue, 0, 10000000, 0, 0},
        {ReqPortalTakeGuarded, "expansion.requirements.portal", "take_guarded", Kind::PolicySwitch, 0, 1, 1, 0},
        {ReqPortalGuardedMinCreatures, "expansion.requirements.portal", "guarded_minimum_creatures", Kind::PolicyValue, 0, 100, 0, 0},
        {ReqPortalGuardedMinAverageLevel, "expansion.requirements.portal", "guarded_minimum_average_level", Kind::PolicyValue, 0, 10, 0, 0},
        {ReqInfiniteGoldRoomsAll, "expansion.requirements.infinite_gold", "required_rooms", Kind::RoomSequence, 0, selectableRooms, 0, 0},
        {ReqInfiniteGoldRoomsAny2, "expansion.requirements.infinite_gold", "required_rooms2", Kind::RoomSequence, 0, selectableRooms, 0, 0},
        {ReqInfiniteGoldRoomsAny3, "expansion.requirements.infinite_gold", "required_rooms3", Kind::RoomSequence, 0, selectableRooms, 0, 0},
        {ReqInfiniteGoldMinCreatures, "expansion.requirements.infinite_gold", "minimum_creatures", Kind::PolicyValue, 0, 100, 0, 0},
        {ReqInfiniteGoldMinAverageLevel, "expansion.requirements.infinite_gold", "minimum_average_level", Kind::PolicyValue, 0, 10, 0, 0},
        {ReqInfiniteGoldAfterTicks, "expansion.requirements.infinite_gold", "available_after_ticks", Kind::PolicyValue, 0, 10000000, 0, 0},
        {ReqInfiniteGoldTakeGuarded, "expansion.requirements.infinite_gold", "take_guarded", Kind::PolicySwitch, 0, 1, 1, 0},
        {ReqInfiniteGoldGuardedMinCreatures, "expansion.requirements.infinite_gold", "guarded_minimum_creatures", Kind::PolicyValue, 0, 100, 0, 0},
        {ReqInfiniteGoldGuardedMinAverageLevel, "expansion.requirements.infinite_gold", "guarded_minimum_average_level", Kind::PolicyValue, 0, 10, 0, 0},
        {ReqManaVaultRoomsAll, "expansion.requirements.mana_vault", "required_rooms", Kind::RoomSequence, 0, selectableRooms, 0, 0},
        {ReqManaVaultRoomsAny2, "expansion.requirements.mana_vault", "required_rooms2", Kind::RoomSequence, 0, selectableRooms, 0, 0},
        {ReqManaVaultRoomsAny3, "expansion.requirements.mana_vault", "required_rooms3", Kind::RoomSequence, 0, selectableRooms, 0, 0},
        {ReqManaVaultMinCreatures, "expansion.requirements.mana_vault", "minimum_creatures", Kind::PolicyValue, 0, 100, 0, 0},
        {ReqManaVaultMinAverageLevel, "expansion.requirements.mana_vault", "minimum_average_level", Kind::PolicyValue, 0, 10, 0, 0},
        {ReqManaVaultAfterTicks, "expansion.requirements.mana_vault", "available_after_ticks", Kind::PolicyValue, 0, 10000000, 0, 0},
        {ReqManaVaultTakeGuarded, "expansion.requirements.mana_vault", "take_guarded", Kind::PolicySwitch, 0, 1, 1, 0},
        {ReqManaVaultGuardedMinCreatures, "expansion.requirements.mana_vault", "guarded_minimum_creatures", Kind::PolicyValue, 0, 100, 0, 0},
        {ReqManaVaultGuardedMinAverageLevel, "expansion.requirements.mana_vault", "guarded_minimum_average_level", Kind::PolicyValue, 0, 10, 0, 0},
        {ReqNeutralCreatureRoomsAll, "expansion.requirements.neutral_creature", "required_rooms", Kind::RoomSequence, 0, selectableRooms, 0, 0},
        {ReqNeutralCreatureRoomsAny2, "expansion.requirements.neutral_creature", "required_rooms2", Kind::RoomSequence, 0, selectableRooms, 0, 0},
        {ReqNeutralCreatureRoomsAny3, "expansion.requirements.neutral_creature", "required_rooms3", Kind::RoomSequence, 0, selectableRooms, 0, 0},
        {ReqNeutralCreatureMinCreatures, "expansion.requirements.neutral_creature", "minimum_creatures", Kind::PolicyValue, 0, 100, 0, 0},
        {ReqNeutralCreatureMinAverageLevel, "expansion.requirements.neutral_creature", "minimum_average_level", Kind::PolicyValue, 0, 10, 0, 0},
        {ReqNeutralCreatureAfterTicks, "expansion.requirements.neutral_creature", "available_after_ticks", Kind::PolicyValue, 0, 10000000, 0, 0},
        {ReqNeutralCreatureTakeGuarded, "expansion.requirements.neutral_creature", "take_guarded", Kind::PolicySwitch, 0, 1, 1, 0},
        {ReqNeutralCreatureGuardedMinCreatures, "expansion.requirements.neutral_creature", "guarded_minimum_creatures", Kind::PolicyValue, 0, 100, 0, 0},
        {ReqNeutralCreatureGuardedMinAverageLevel, "expansion.requirements.neutral_creature", "guarded_minimum_average_level", Kind::PolicyValue, 0, 10, 0, 0},
        {ReqMagicItemRoomsAll, "expansion.requirements.magic_item", "required_rooms", Kind::RoomSequence, 0, selectableRooms, 0, 0},
        {ReqMagicItemRoomsAny2, "expansion.requirements.magic_item", "required_rooms2", Kind::RoomSequence, 0, selectableRooms, 0, 0},
        {ReqMagicItemRoomsAny3, "expansion.requirements.magic_item", "required_rooms3", Kind::RoomSequence, 0, selectableRooms, 0, 0},
        {ReqMagicItemMinCreatures, "expansion.requirements.magic_item", "minimum_creatures", Kind::PolicyValue, 0, 100, 0, 0},
        {ReqMagicItemMinAverageLevel, "expansion.requirements.magic_item", "minimum_average_level", Kind::PolicyValue, 0, 10, 0, 0},
        {ReqMagicItemAfterTicks, "expansion.requirements.magic_item", "available_after_ticks", Kind::PolicyValue, 0, 10000000, 0, 0},
        {ReqMagicItemTakeGuarded, "expansion.requirements.magic_item", "take_guarded", Kind::PolicySwitch, 0, 1, 1, 0},
        {ReqMagicItemGuardedMinCreatures, "expansion.requirements.magic_item", "guarded_minimum_creatures", Kind::PolicyValue, 0, 100, 0, 0},
        {ReqMagicItemGuardedMinAverageLevel, "expansion.requirements.magic_item", "guarded_minimum_average_level", Kind::PolicyValue, 0, 10, 0, 0},
        // [creatures.expel.maximum]: the most creatures of a type the keeper has, whatever its rooms. [creatures.expel.keep]:
        // how many of a type stay when its rule of [creatures.expel.if_rooms_exist] applies (native: none).
        // Only the creatures above the lower of the limits that apply are expelled, the lowest level first.
        {MaxBileDemon, "creatures.expel.maximum", "bile_demon", Kind::PolicyValue, 1, 200, 0, 3},
        {MaxMistress, "creatures.expel.maximum", "mistress", Kind::PolicyValue, 1, 200, 0, 4},
        {MaxWarlock, "creatures.expel.maximum", "warlock", Kind::PolicyValue, 1, 200, 0, 5},
        {MaxDarkElf, "creatures.expel.maximum", "dark_elf", Kind::PolicyValue, 1, 200, 0, 6},
        {MaxGoblin, "creatures.expel.maximum", "goblin", Kind::PolicyValue, 1, 200, 0, 7},
        {MaxVampire, "creatures.expel.maximum", "vampire", Kind::PolicyValue, 1, 200, 0, 8},
        {MaxSkeleton, "creatures.expel.maximum", "skeleton", Kind::PolicyValue, 1, 200, 0, 9},
        {MaxTroll, "creatures.expel.maximum", "troll", Kind::PolicyValue, 1, 200, 0, 10},
        {MaxSalamander, "creatures.expel.maximum", "salamander", Kind::PolicyValue, 1, 200, 0, 11},
        {MaxFirefly, "creatures.expel.maximum", "firefly", Kind::PolicyValue, 1, 200, 0, 12},
        {MaxBlackKnight, "creatures.expel.maximum", "black_knight", Kind::PolicyValue, 1, 200, 0, 22},
        {MaxDarkAngel, "creatures.expel.maximum", "dark_angel", Kind::PolicyValue, 1, 200, 0, 23},
        {MaxRogue, "creatures.expel.maximum", "rogue", Kind::PolicyValue, 1, 200, 0, 24},
        {MaxEliteFirefly, "creatures.expel.maximum", "elite_firefly", Kind::PolicyValue, 1, 200, 0, 32},
        {MaxEliteGoblin, "creatures.expel.maximum", "elite_goblin", Kind::PolicyValue, 1, 200, 0, 33},
        {MaxEliteWarlock, "creatures.expel.maximum", "elite_warlock", Kind::PolicyValue, 1, 200, 0, 34},
        {MaxEliteTroll, "creatures.expel.maximum", "elite_troll", Kind::PolicyValue, 1, 200, 0, 35},
        {MaxEliteDarkElf, "creatures.expel.maximum", "elite_dark_elf", Kind::PolicyValue, 1, 200, 0, 36},
        {MaxEliteSkeleton, "creatures.expel.maximum", "elite_skeleton", Kind::PolicyValue, 1, 200, 0, 37},
        {MaxEliteMistress, "creatures.expel.maximum", "elite_mistress", Kind::PolicyValue, 1, 200, 0, 38},
        {MaxEliteSalamander, "creatures.expel.maximum", "elite_salamander", Kind::PolicyValue, 1, 200, 0, 39},
        {MaxEliteRogue, "creatures.expel.maximum", "elite_rogue", Kind::PolicyValue, 1, 200, 0, 40},
        {MaxEliteBileDemon, "creatures.expel.maximum", "elite_bile_demon", Kind::PolicyValue, 1, 200, 0, 41},
        {MaxEliteVampire, "creatures.expel.maximum", "elite_vampire", Kind::PolicyValue, 1, 200, 0, 42},
        {MaxEliteBlackKnight, "creatures.expel.maximum", "elite_black_knight", Kind::PolicyValue, 1, 200, 0, 43},
        {MaxEliteDarkAngel, "creatures.expel.maximum", "elite_dark_angel", Kind::PolicyValue, 1, 200, 0, 44},
        {MaxMaidenOfTheNest, "creatures.expel.maximum", "maiden_of_the_nest", Kind::PolicyValue, 1, 200, 0, 45},
        {KeepBileDemon, "creatures.expel.keep", "bile_demon", Kind::PolicyValue, 1, 200, 0, 3},
        {KeepMistress, "creatures.expel.keep", "mistress", Kind::PolicyValue, 1, 200, 0, 4},
        {KeepWarlock, "creatures.expel.keep", "warlock", Kind::PolicyValue, 1, 200, 0, 5},
        {KeepDarkElf, "creatures.expel.keep", "dark_elf", Kind::PolicyValue, 1, 200, 0, 6},
        {KeepGoblin, "creatures.expel.keep", "goblin", Kind::PolicyValue, 1, 200, 0, 7},
        {KeepVampire, "creatures.expel.keep", "vampire", Kind::PolicyValue, 1, 200, 0, 8},
        {KeepSkeleton, "creatures.expel.keep", "skeleton", Kind::PolicyValue, 1, 200, 0, 9},
        {KeepTroll, "creatures.expel.keep", "troll", Kind::PolicyValue, 1, 200, 0, 10},
        {KeepSalamander, "creatures.expel.keep", "salamander", Kind::PolicyValue, 1, 200, 0, 11},
        {KeepFirefly, "creatures.expel.keep", "firefly", Kind::PolicyValue, 1, 200, 0, 12},
        {KeepBlackKnight, "creatures.expel.keep", "black_knight", Kind::PolicyValue, 1, 200, 0, 22},
        {KeepDarkAngel, "creatures.expel.keep", "dark_angel", Kind::PolicyValue, 1, 200, 0, 23},
        {KeepRogue, "creatures.expel.keep", "rogue", Kind::PolicyValue, 1, 200, 0, 24},
        {KeepEliteFirefly, "creatures.expel.keep", "elite_firefly", Kind::PolicyValue, 1, 200, 0, 32},
        {KeepEliteGoblin, "creatures.expel.keep", "elite_goblin", Kind::PolicyValue, 1, 200, 0, 33},
        {KeepEliteWarlock, "creatures.expel.keep", "elite_warlock", Kind::PolicyValue, 1, 200, 0, 34},
        {KeepEliteTroll, "creatures.expel.keep", "elite_troll", Kind::PolicyValue, 1, 200, 0, 35},
        {KeepEliteDarkElf, "creatures.expel.keep", "elite_dark_elf", Kind::PolicyValue, 1, 200, 0, 36},
        {KeepEliteSkeleton, "creatures.expel.keep", "elite_skeleton", Kind::PolicyValue, 1, 200, 0, 37},
        {KeepEliteMistress, "creatures.expel.keep", "elite_mistress", Kind::PolicyValue, 1, 200, 0, 38},
        {KeepEliteSalamander, "creatures.expel.keep", "elite_salamander", Kind::PolicyValue, 1, 200, 0, 39},
        {KeepEliteRogue, "creatures.expel.keep", "elite_rogue", Kind::PolicyValue, 1, 200, 0, 40},
        {KeepEliteBileDemon, "creatures.expel.keep", "elite_bile_demon", Kind::PolicyValue, 1, 200, 0, 41},
        {KeepEliteVampire, "creatures.expel.keep", "elite_vampire", Kind::PolicyValue, 1, 200, 0, 42},
        {KeepEliteBlackKnight, "creatures.expel.keep", "elite_black_knight", Kind::PolicyValue, 1, 200, 0, 43},
        {KeepEliteDarkAngel, "creatures.expel.keep", "elite_dark_angel", Kind::PolicyValue, 1, 200, 0, 44},
        {KeepMaidenOfTheNest, "creatures.expel.keep", "maiden_of_the_nest", Kind::PolicyValue, 1, 200, 0, 45},
        // [rooms.captured] keep_gold_treasury: a captured Treasury within [economy.local_treasury] min_distance walking tiles of
        // an infinite gold deposit is kept. Acts only with sell_enemy or sell_neutral.
        {CapKeepGoldTreasury, "rooms.captured", "keep_gold_treasury", Kind::PolicySwitch, 0, 1, 1, 0},
        // [creatures.rescue]: Imps dropped with the hand beside the keeper's unconscious creatures, so that the engine's own
        // rescue job takes them to their Lair. Native (false): Imps only reach them on foot.
        {RescueEnabled, "creatures.rescue", "enabled", Kind::PolicySwitch, 0, 1, 0, 0},
        {RescueDuringCombat, "creatures.rescue", "during_combat", Kind::PolicySwitch, 0, 1, 1, 0},
        {RescueImpsPerCreature, "creatures.rescue", "imps_per_creature", Kind::PolicyValue, 1, 8, 1, 0},
        {RescueRetryTicks, "creatures.rescue", "retry_ticks", Kind::PolicyValue, 30, 10000, 120, 0},
        {RescueKeepImps, "creatures.rescue", "keep_imps", Kind::PolicyValue, 0, 100, 2, 0},
        {RescueMaxDistance, "creatures.rescue", "max_distance_tiles", Kind::PolicyValue, 0, 100, 6, 0},
        // Flame's two corrections of the attack response 004FE0B0 ("native": as Flame sets them, both on); the tick's
        // slap step 00502F00 and the message handler's reaction 004F9710, switches of their calls; the attack response
        // itself, whose "native" runs the original machine code.
        {DefResponseFix, "defence", "response_to_threat_fix", Kind::PolicySwitch, 0, 1, 1, 0},
        {DefBlockingResponseFix, "defence", "blocking_response_to_threat_fix", Kind::PolicySwitch, 0, 1, 1, 0},
        {FnSlap, "functions", "slap", Kind::Switch, 0, 1, 1, 0},
        {FnMakeHappy, "functions", "make_happy", Kind::Switch, 0, 1, 1, 0},
        {ReAttackResponse, "reconstruction", "attack_response", Kind::Reconstruction, 0, 1, 0, 0},
        // The recall of the attack response: +0x4B2 bit 30 (the threat readers 004F9B90 and 004FA000 write a recall when the
        // event is far from the keeper's land and the enemy there the stronger; 004FE0B0 carries it out).
        {DefRecallUnreinforced, "defence", "recall_when_outnumbered", Kind::ProfileSwitch, 0, 1, 1, 0},
        // Each is off under its stock value (0, false).
        {RtHostileWall, "expansion.route", "hostile_wall", Kind::PolicyValue, 1, 1000, 0, 0},
        {AtkRouteHeroLand, "attack", "route_hero_land", Kind::PolicySwitch, 0, 1, 0, 0},
        {ExpYieldTicks, "expansion", "yield_ticks", Kind::PolicyValue, 120, 100000, 0, 0},
        {PlcValidatePlots, "rooms.placement", "validate_plots", Kind::PolicySwitch, 0, 1, 0, 0},
        {PlcPlotStallTicks, "rooms.placement", "plot_stall_ticks", Kind::PolicyValue, 120, 100000, 0, 0},
        {PlcExtendedConnectionTiles, "rooms.placement", "extended_connection_tiles", Kind::PolicyValue, 1, 60, 0, 0},
        {LtNearHeartDistance, "economy.local_treasury", "near_heart_distance", Kind::PolicyValue, 1, 100, 0, 0},
        {EcoRemarkInfiniteGold, "economy", "remark_infinite_gold", Kind::PolicySwitch, 0, 1, 0, 0},
        {GpKeepReady, "expansion.guarded_objectives", "keep_ready", Kind::PolicySwitch, 0, 1, 0, 0},
        {GpRetryTicks, "expansion.guarded_objectives", "retry_ticks", Kind::PolicyValue, 60, 100000, 0, 0},
        {DbFullParty, "expansion.door_breach", "full_party", Kind::PolicySwitch, 0, 1, 0, 0},
        {DbMilitaryWaitTicks, "expansion.door_breach", "military_wait_ticks", Kind::PolicyValue, 60, 100000, 0, 0},
        // Each is off under its stock value (0, false); hand_redeploy_ticks and guard_reach_tiles only
        // qualify without_call_to_arms and guarded_tile.
        {ArmyWithoutCall, "attack.army", "without_call_to_arms", Kind::PolicySwitch, 0, 1, 0, 0},
        {ArmyHandRedeployTicks, "attack.army", "hand_redeploy_ticks", Kind::PolicyValue, 30, 10000, 120, 0},
        {AtkUseOpenRoute, "attack", "use_open_route", Kind::PolicySwitch, 0, 1, 0, 0},
        {AtkPlanResumedTunnels, "attack", "plan_resumed_tunnels", Kind::PolicySwitch, 0, 1, 0, 0},
        {AtkResumeFirstTunnel, "attack", "resume_first_tunnel", Kind::PolicySwitch, 0, 1, 0, 0},
        {RtGuardedTile, "expansion.route", "guarded_tile", Kind::PolicyValue, 1, 200, 0, 0},
        {RtGuardReachTiles, "expansion.route", "guard_reach_tiles", Kind::PolicyValue, 1, 16, 4, 0},
        {DbIdleRedropTicks, "expansion.door_breach", "idle_redrop_ticks", Kind::PolicyValue, 30, 10000, 0, 0},
        {DbMilitaryWaitWhenShort, "expansion.door_breach", "military_wait_when_short", Kind::PolicySwitch, 0, 1, 0, 0},
        {GpKeepFightersPercent, "expansion.guarded_objectives", "keep_fighters_percent", Kind::PolicyValue, 1, 100, 0, 0},
        {DevBridgeToDevice, "expansion.devices", "bridge_to_device", Kind::PolicySwitch, 0, 1, 0, 0},
        {PlcOpenHeartRing, "rooms.placement", "open_heart_ring", Kind::PolicySwitch, 0, 1, 0, 0},
        {PlcPassageHeroLand, "rooms.placement", "passage_hero_land", Kind::PolicySwitch, 0, 1, 0, 0},
        {ExpYieldAfterWall, "expansion", "yield_after_wall", Kind::PolicySwitch, 0, 1, 0, 0},
        // Off under the stock value: only an objective route gives the task slot up for a development turn.
        {ExpGoldRouteYields, "expansion", "gold_route_yields", Kind::PolicySwitch, 0, 1, 0, 0},
        {LtBeforeObjectives, "economy.local_treasury", "before_objectives", Kind::PolicySwitch, 0, 1, 0, 0},
        {EcoGoldMarksByDemand, "economy", "gold_marks_by_demand", Kind::PolicySwitch, 0, 1, 0, 0},
        {RtTileLength, "expansion.route", "tile_length", Kind::PolicyValue, 1, 100, 0, 0}, // the length of a route
        // A prisoner list (room byte 1) may also name heroNames.
        {PrisConversionPriorities, "prisoners", "conversion_priorities", Kind::PolicySwitch, 0, 1, 0, 0},
        // A do_not_convert prisoner is killed in the Prison for the Graveyard (never without a Graveyard).
        {PrisKillUnwanted, "prisoners", "kill_unwanted", Kind::PolicySwitch, 0, 1, 0, 0},
        {PrisHealTortured, "prisoners", "heal_tortured", Kind::PolicySwitch, 0, 1, 0, 0},
        {PrisHealBelowHealthPercent, "prisoners", "heal_below_health_percent", Kind::PolicyValue, 1, 99, 0, 0},
        {PrisHealManaReserve, "prisoners", "heal_mana_reserve", Kind::PolicyValue, 0, 1000000, 0, 0},
        {PrisHealRepeatTicks, "prisoners", "heal_repeat_ticks", Kind::PolicyValue, 1, 100000, 0, 0},
        {PrisHeroVeryHigh, "prisoners.heroes", "very_high", Kind::CreatureList, 0, creatureNameCount, 0, 1},
        {PrisHeroHigh, "prisoners.heroes", "high", Kind::CreatureList, 0, creatureNameCount, 0, 1},
        {PrisHeroMedium, "prisoners.heroes", "medium", Kind::CreatureList, 0, creatureNameCount, 0, 1},
        {PrisHeroLow, "prisoners.heroes", "low", Kind::CreatureList, 0, creatureNameCount, 0, 1},
        {PrisHeroMinimal, "prisoners.heroes", "minimal", Kind::CreatureList, 0, creatureNameCount, 0, 1},
        {PrisHeroDoNotConvert, "prisoners.heroes", "do_not_convert", Kind::CreatureList, 0, creatureNameCount, 0, 1},
        {PrisKeeperVeryHigh, "prisoners.keepers", "very_high", Kind::CreatureList, 0, creatureNameCount, 0, 1},
        {PrisKeeperHigh, "prisoners.keepers", "high", Kind::CreatureList, 0, creatureNameCount, 0, 1},
        {PrisKeeperMedium, "prisoners.keepers", "medium", Kind::CreatureList, 0, creatureNameCount, 0, 1},
        {PrisKeeperLow, "prisoners.keepers", "low", Kind::CreatureList, 0, creatureNameCount, 0, 1},
        {PrisKeeperMinimal, "prisoners.keepers", "minimal", Kind::CreatureList, 0, creatureNameCount, 0, 1},
        {PrisKeeperDoNotConvert, "prisoners.keepers", "do_not_convert", Kind::CreatureList, 0, creatureNameCount, 0, 1},
        // A wall of the plan is left for a passage at most this many tiles longer.
        {RtPassageDetour, "expansion.route", "passage_detour_tiles", Kind::PolicyValue, 1, 64, 0, 0},
        // Required research before further training (the training moves 004FF5C0 and the job moves 00503690).
        {ResEnabled, "training.research", "enabled", Kind::PolicySwitch, 0, 1, 0, 0},
        // Room byte 2, the names of researcherNames.
        {ResCreatures, "training.research", "creatures", Kind::CreatureList, 0, creatureNameCount, 0, 2},
        {ResTrainToLevel, "training.research", "train_to_level", Kind::PolicyValue, 1, 10, 3, 0},
        {ResRequiredSpells, "training.research", "required_spells", Kind::SpellList, 0, spellMask, 0, 0},
        {ResRequiredUpgradedSpells, "training.research", "required_upgraded_spells", Kind::SpellList, 0, spellMask, 0, 0},
        {ResRequiredRooms, "training.research", "required_rooms", Kind::RoomList, 0, requestableRooms, 0, 0},
        {ResStallTicks, "training.research", "stall_ticks", Kind::PolicyValue, 240, 100000, 4800, 0},
        // Fights with heroes alone only for something at stake (the threat reader 004F9B90, the battle step 00503060).
        {HcEnabled, "defence.hero_combat", "enabled", Kind::PolicySwitch, 0, 1, 0, 0},
        {HcAssetTiles, "defence.hero_combat", "asset_tiles", Kind::PolicyValue, 1, 16, 6, 0},
        {HcRouteTiles, "defence.hero_combat", "route_tiles", Kind::PolicyValue, 1, 16, 4, 0},
        // The Guard Room's strategic site (a policy branch of the site selection) and the Lair and Hatchery beside a
        // distant one (a step beside the expansion step). The room itself is a room of the
        // common controls.
        {GrStrategicPlacement, "defence.guard_room", "strategic_placement", Kind::PolicySwitch, 0, 1, 0, 0},
        {GrMaximum, "defence.guard_room", "maximum", Kind::PolicyValue, 1, 8, 1, 0},
        {GrHeartDistance, "defence.guard_room", "heart_distance", Kind::PolicyValue, 1, 255, 20, 0},
        {GrSupportLairTiles, "defence.guard_room", "support_lair_tiles", Kind::PolicyValue, 0, 25, 9, 0},
        {GrSupportHatcheryTiles, "defence.guard_room", "support_hatchery_tiles", Kind::PolicyValue, 0, 25, 9, 0},
        {GrSupportDistance, "defence.guard_room", "support_distance", Kind::PolicyValue, 3, 32, 8, 0},
        {GrSiteDistance, "defence.guard_room", "site_distance", Kind::PolicyValue, 2, 20, 6, 0},
        {GrConnectionTiles, "defence.guard_room", "connection_tiles", Kind::PolicyValue, 1, 24, 8, 0},
        {GrSharedApproachValue, "defence.guard_room", "shared_approach_value", Kind::PolicyValue, 0, 1000, 40, 0},
        {GrDepthCost, "defence.guard_room", "depth_cost", Kind::PolicyValue, 0, 100, 3, 0},
        {GrNarrowValue, "defence.guard_room", "narrow_value", Kind::PolicyValue, 0, 100, 5, 0},
        {GrCrossingValue, "defence.guard_room", "crossing_value", Kind::PolicyValue, 0, 1000, 15, 0},
        {GrCheckIntervalTicks, "defence.guard_room", "check_interval_ticks", Kind::PolicyValue, 30, 100000, 480, 0},
        // The full plot before a smaller one, the far search (stock 0: none), the limit of the wait for a
        // neutral room (stock 0: none), the sale of the keeper's own door or trap on a plot tile.
        {PlcFullSizeSites, "rooms.placement", "full_size_sites", Kind::PolicySwitch, 0, 1, 0, 0},
        {PlcFarConnectionTiles, "rooms.placement", "far_connection_tiles", Kind::PolicyValue, 16, 255, 0, 0},
        {PlcNeutralRoomClaimTicks, "rooms.placement", "neutral_room_claim_ticks", Kind::PolicyValue, 240, 100000, 0, 0},
        {PlcClearOwnDevices, "rooms.placement", "clear_own_devices", Kind::PolicySwitch, 0, 1, 0, 0},
        // Rooms that lost tiles or are smaller than configured (a step beside the Guard Room step).
        {UpRestoreDamaged, "rooms.upkeep", "restore_damaged", Kind::PolicySwitch, 0, 1, 0, 0},
        {UpExpandUndersized, "rooms.upkeep", "expand_undersized", Kind::PolicySwitch, 0, 1, 0, 0},
        {UpCheckIntervalTicks, "rooms.upkeep", "check_interval_ticks", Kind::PolicyValue, 30, 100000, 240, 0},
        {UpQuietTicks, "rooms.upkeep", "quiet_ticks", Kind::PolicyValue, 0, 100000, 600, 0},
        {UpSafeDistanceTiles, "rooms.upkeep", "safe_distance_tiles", Kind::PolicyValue, 1, 32, 8, 0},
        // The rooms the keeper builds before it grows an undersized room (expand_undersized). A listed room holds the
        // growth while it is missing, the keeper may build it (availability 3) and its room order holds it, for at most
        // required_rooms_wait_ticks from the check that first found it missing. training_room_or_combat_pit asks for
        // either; with prefer_combat_pit, for the Combat Pit while the keeper may build one. Repairs, creatures' requests
        // and unfinished plots never wait. Native (empty): no room is asked for.
        {UpRequiredRooms, "rooms.upkeep", "required_rooms", Kind::RoomList, 0, expansionRequiredRooms, 0, 0},
        {UpPreferCombatPit, "rooms.upkeep", "prefer_combat_pit", Kind::PolicySwitch, 0, 1, 0, 0},
        {UpRequiredWaitTicks, "rooms.upkeep", "required_rooms_wait_ticks", Kind::PolicyValue, 60, 1000000, 2400, 0},
        // Gems far from a Treasury with room give their Imps to other work.
        {MrEnabled, "economy.mining_relief", "enabled", Kind::PolicySwitch, 0, 1, 0, 0},
        {MrHaulDistanceTiles, "economy.mining_relief", "haul_distance_tiles", Kind::PolicyValue, 4, 255, 24, 0},
        {MrReserveGold, "economy.mining_relief", "reserve_gold", Kind::PolicyValue, 0, 1000000, 20000, 0},
        {MrResumeGold, "economy.mining_relief", "resume_gold", Kind::PolicyValue, 0, 1000000, 10000, 0},
        {MrCheckIntervalTicks, "economy.mining_relief", "check_interval_ticks", Kind::PolicyValue, 30, 100000, 120, 0},
        // The hand carries an Imp to the work that waits.
        {IrEnabled, "creatures.imp_relocation", "enabled", Kind::PolicySwitch, 0, 1, 0, 0},
        {IrCheckIntervalTicks, "creatures.imp_relocation", "check_interval_ticks", Kind::PolicyValue, 30, 100000, 240, 0},
        {IrWorkDistanceTiles, "creatures.imp_relocation", "work_distance_tiles", Kind::PolicyValue, 3, 64, 12, 0},
        {IrImpsAtWork, "creatures.imp_relocation", "imps_at_work", Kind::PolicyValue, 1, 32, 3, 0},
        // The Imps are carried to every waiting tile that has room for one, as often as the budget allows.
        {IlEnabled, "creatures.imp_logistics", "enabled", Kind::PolicySwitch, 0, 1, 0, 0},
        {IlPerImpTicks, "creatures.imp_logistics", "per_imp_ticks", Kind::PolicyValue, 15, 100000, 60, 0},
        {IlMinimumWalkTiles, "creatures.imp_logistics", "minimum_walk_tiles", Kind::PolicyValue, 3, 64, 6, 0},
        {IlMinimumReinforcing, "creatures.imp_logistics", "minimum_reinforcing", Kind::PolicyValue, 0, 64, 1, 0},
        {IlMovesPerTick, "creatures.imp_logistics", "moves_per_tick", Kind::PolicyValue, 1, 8, 2, 0},
        {IlClaimObjectives, "creatures.imp_logistics", "claim_objectives", Kind::PolicySwitch, 0, 1, 0, 0},
        {IlRealCapacity, "creatures.imp_logistics", "real_capacity", Kind::PolicySwitch, 0, 1, 0, 0},
        {IlMinimumWorkTicks, "creatures.imp_logistics", "minimum_work_ticks", Kind::PolicyValue, 0, 2000, 0, 0},
        {IlGoldFromWalls, "creatures.imp_logistics", "gold_from_walls", Kind::PolicySwitch, 0, 1, 0, 0},
        // Work that waits gives its turn to other work.
        {ScEnabled, "scheduler", "enabled", Kind::PolicySwitch, 0, 1, 0, 0},
        {ScParkRooms, "scheduler", "park_rooms", Kind::PolicySwitch, 0, 1, 0, 0},
        {ScTilesPerTick, "scheduler", "tiles_per_tick", Kind::PolicyValue, 1, 16, 2, 0},
        {ScLoanAfterTicks, "scheduler", "loan_after_ticks", Kind::PolicyValue, 0, 100000, 0, 0},
        {ScLoanMinimumImps, "scheduler", "loan_minimum_imps", Kind::PolicyValue, 0, 64, 2, 0},
        {ScPrepareRoom, "scheduler", "prepare_room", Kind::PolicySwitch, 0, 1, 0, 0},
        {ScPrepareMinimumImps, "scheduler", "prepare_minimum_imps", Kind::PolicyValue, 0, 64, 3, 0},
        {ScPreparePassageTiles, "scheduler", "prepare_passage_tiles", Kind::PolicyValue, 0, 64, 12, 0},
        {ScPrepareWithinTicks, "scheduler", "prepare_within_ticks", Kind::PolicyValue, 0, 100000, 600, 0},
        {ConStartTiles, "construction", "start_tiles", Kind::PolicyValue, 0, 100, 0, 0},
        {EcoRouteWidth, "economy", "route_width", Kind::PolicyValue, 1, 3, 1, 0},
        // [attack.force]: the army's offensives by the strength of the defence, in percent of it. A branch of the army step.
        // The two last switches judge guarded objectives by their guards.
        {AfEnabled, "attack.force", "enabled", Kind::PolicySwitch, 0, 1, 0, 0},
        {AfStartPercent, "attack.force", "start_percent", Kind::PolicyValue, 50, 1000, 150, 0},
        {AfSendPercent, "attack.force", "send_percent", Kind::PolicyValue, 50, 1000, 200, 0},
        {AfMinimumPercent, "attack.force", "minimum_percent", Kind::PolicyValue, 25, 1000, 100, 0},
        {AfDistantPercent, "attack.force", "distant_percent", Kind::PolicyValue, 0, 100, 50, 0},
        {AfGatherPercent, "attack.force", "gather_percent", Kind::PolicyValue, 1, 100, 80, 0},
        {AfWaitLimitTicks, "attack.force", "wait_limit_ticks", Kind::PolicyValue, 0, 1000000, 2400, 0},
        {AfReassessTicks, "attack.force", "reassess_ticks", Kind::PolicyValue, 5, 10000, 30, 0},
        {AfProgressTicks, "attack.force", "progress_ticks", Kind::PolicyValue, 30, 10000, 240, 0},
        {AfContinueWhenAhead, "attack.force", "continue_when_ahead", Kind::PolicySwitch, 0, 1, 1, 0},
        {AfBannerForAllOnly, "attack.force", "banner_for_all_only", Kind::PolicySwitch, 0, 1, 1, 0},
        {AfGuardedByStrength, "attack.force", "guarded_by_strength", Kind::PolicySwitch, 0, 1, 1, 0},
        {AfGuardedStrengthOnly, "attack.force", "guarded_strength_only", Kind::PolicySwitch, 0, 1, 0, 0},
        // [rooms.narrow]: the Workshop and the Torture Chamber as a line one tile wide along a reinforced wall. A branch of
        // the site selection and a step of the room upkeep's turn.
        {NrWorkshop, "rooms.narrow", "workshop", Kind::PolicySwitch, 0, 1, 0, 0},
        {NrTortureChamber, "rooms.narrow", "torture_chamber", Kind::PolicySwitch, 0, 1, 0, 0},
        {NrHeartRing, "rooms.narrow", "heart_ring", Kind::PolicySwitch, 0, 1, 1, 0},
        {NrFirstTiles, "rooms.narrow", "first_tiles", Kind::PolicyValue, 3, 9, 3, 0},
        {NrStepTiles, "rooms.narrow", "step_tiles", Kind::PolicyValue, 1, 6, 2, 0},
        {NrLengthTiles, "rooms.narrow", "length_tiles", Kind::PolicyValue, 3, 15, 9, 0},
        {NrMaximumTiles, "rooms.narrow", "maximum_tiles", Kind::PolicyValue, 3, 32, 32, 0},
        {NrSparePlaces, "rooms.narrow", "spare_places", Kind::PolicyValue, 0, 8, 1, 0},
        {NrWallWaitTicks, "rooms.narrow", "wall_wait_ticks", Kind::PolicyValue, 0, 100000, 1200, 0},
        {TrReturnHealthPercent, "training", "return_health_percent", Kind::PolicyValue, 0, 100, 0, 0},
        {TrRedropTicks, "training", "redrop_ticks", Kind::PolicyValue, 0, 300, 60, 0},
        // Hunger and pay: the hold of the creature moves, the hand to the Hatchery and the Treasury.
        {WfEnabled, "creatures.welfare", "enabled", Kind::PolicySwitch, 0, 1, 0, 0},
        {WfHoldNeedy, "creatures.welfare", "hold_needy", Kind::PolicySwitch, 0, 1, 0, 0},
        {WfCarryHungry, "creatures.welfare", "carry_hungry", Kind::PolicySwitch, 0, 1, 0, 0},
        {WfCarryUnpaid, "creatures.welfare", "carry_unpaid", Kind::PolicySwitch, 0, 1, 0, 0},
        {WfKeepAngryWithRemedy, "creatures.welfare", "keep_angry_with_remedy", Kind::PolicySwitch, 0, 1, 0, 0},
        {WfCheckIntervalTicks, "creatures.welfare", "check_interval_ticks", Kind::PolicyValue, 15, 100000, 60, 0},
        {WfNeedTicks, "creatures.welfare", "need_ticks", Kind::PolicyValue, 30, 100000, 300, 0},
        {WfHoldLimitTicks, "creatures.welfare", "hold_limit_ticks", Kind::PolicyValue, 60, 100000, 2400, 0},
        // The Guard Room's area, like the other rooms of [rooms.size].
        {AreaGuardRoom, "rooms.size", "guard_room", Kind::RoomArea, areaMinimum, areaMaximum, 25, 9},
        // Each is off under its stock value (0).
        {ArmyContactLimitTicks, "attack.army", "contact_limit_ticks", Kind::PolicyValue, 120, 100000, 0, 0},
        {ArmyContactRetryTicks, "attack.army", "contact_retry_ticks", Kind::PolicyValue, 60, 100000, 0, 0},
        // Off under the stock value (0): the banner moves only when nothing is left to fight at it, and the hold
        // counts from the cast.
        {ArmyAdvancePercent, "attack.army", "advance_superiority_percent", Kind::PolicyValue, 100, 1000, 0, 0},
        {ArmyHoldFromProgress, "attack.army", "hold_from_progress", Kind::PolicySwitch, 0, 1, 0, 0},
        // The stock values are the behaviour before these entries: a move after 30 ticks, no limit of a place, a cast at
        // once after a move, no limit of the whole offensive.
        {ArmyBannerMoveWait, "attack.army", "banner_move_wait_ticks", Kind::PolicyValue, 1, 10000, 30, 0},
        {ArmyBannerPlaceLimit, "attack.army", "banner_place_limit_ticks", Kind::PolicyValue, 30, 100000, 0, 0},
        {ArmyRecastDelay, "attack.army", "recast_delay_ticks", Kind::PolicyValue, 1, 10000, 0, 0},
        {ArmyOffensiveLimit, "attack.army", "offensive_limit_ticks", Kind::PolicyValue, 60, 1000000, 0, 0},
        // The stock value (-1, below every value) is "not set": the profile's value of [defence] remove_call_to_arms_*
        // holds for the army's own call too, as before these entries. The ranges are those of the [defence] entries.
        {ArmyCallRemovalAfter, "attack.army", "call_removal_after", Kind::PolicyValue, 0, 65535, -1, 0},
        {ArmyCallRemovalEnemy, "attack.army", "call_removal_enemy", Kind::PolicyValue, 0, 255, -1, 0},
        {ArmyCallRemovalRange, "attack.army", "call_removal_range", Kind::PolicyValue, 0, 255, -1, 0},
        {ArmyCallRemovalOwn, "attack.army", "call_removal_own", Kind::PolicyValue, 0, 255, -1, 0},
        // Each is off under its stock value (0): the drop tiles are then not tested for sight.
        {DevDropInSight, "expansion.devices", "drop_in_sight", Kind::PolicySwitch, 0, 1, 0, 0},
        {ArmyDropInSight, "attack.army", "drop_in_sight", Kind::PolicySwitch, 0, 1, 0, 0},
        // The health share below which a sparring fighter is carried out of the Combat Pit (stock 0: the
        // original half of the full health, 004FF2F4), and whether the battle step's Heal is cast at a sparring fighter
        // (stock 1: the original).
        {TrnPitEvacuateBelowPercent, "training", "combat_pit_evacuate_below_percent", Kind::PolicyValue, 1, 90, 0, 0},
        {TrnPitHeal, "training", "combat_pit_heal", Kind::PolicySwitch, 0, 1, 1, 0},
        // primary_opponent: policy branches of the attack planner 004FAEF0 (only the primary is attacked or has its
        // tunnels resumed), of the attack management (the attacked bits +0x9B keep only its bit) and of the route dig
        // (a route towards a player that is no longer the primary ends). primary_unreachable_ticks: trying to attack for
        // this long without progress against the primary releases it. home_radius_tiles: with primary_opponent, the
        // attack response 004FE0B0 answers no threat farther than this from the Heart while the offensive runs.
        // critical_recovery: a creature that is angry (mood 2 or more) or leaving, or angry for hunger or pay, is kept
        // out of the army and the attack response until it has recovered, and is carried to its food or pay at once.
        {AtkPrimaryOpponent, "attack", "primary_opponent", Kind::PolicySwitch, 0, 1, 0, 0},
        {AtkPrimaryUnreachableTicks, "attack", "primary_unreachable_ticks", Kind::PolicyValue, 600, 100000, 3600, 0},
        {DefHomeRadiusTiles, "defence", "home_radius_tiles", Kind::PolicyValue, 4, 128, 20, 0},
        {WfCriticalRecovery, "creatures.welfare", "critical_recovery", Kind::PolicySwitch, 0, 1, 0, 0},
        // [rooms.upkeep]: rebuild_destroyed builds a room the keeper lost completely again, at its place while
        // that ground is the keeper's, reachable, quiet and usable, else elsewhere after rebuild_elsewhere_after_ticks,
        // until the type has the tiles it had; restore_access gives a room creatures cannot reach a route from the
        // reachable dungeon; rebuild_isolated names the rooms built again in the connected dungeon when that fails.
        {UpRebuildDestroyed, "rooms.upkeep", "rebuild_destroyed", Kind::PolicySwitch, 0, 1, 0, 0},
        {UpRestoreAccess, "rooms.upkeep", "restore_access", Kind::PolicySwitch, 0, 1, 0, 0},
        // The keeper's bridges that serve nothing any more are sold (BRIDGE_DISPOSED).
        {UpDisposeBridges, "rooms.upkeep", "dispose_bridges", Kind::PolicySwitch, 0, 1, 0, 0},
        {UpRebuildIsolated, "rooms.upkeep", "rebuild_isolated", Kind::RoomList, 0, requestableRooms, 0, 0},
        {UpRebuildElsewhereTicks, "rooms.upkeep", "rebuild_elsewhere_after_ticks", Kind::PolicyValue, 0, 100000, 1200, 0},
        // Temple sacrifices. With `enabled`, [creatures.sacrifice] is the second set of removal rules: while the keeper has a
        // Temple its creatures can reach, `always` and [creatures.sacrifice.maximum] name the unwanted creatures in place of
        // every rule of [creatures.expel]. A type that an enabled recipe uses is offered in the Temple, one creature at a
        // time and at most maximum_level; any other type leaves through a Portal. A recipe entry's `room` is the creature it
        // rewards (Creatures.kwd id).
        // `exchange_only`: types that are never unwanted. A creature of such a type is offered only as a step of an enabled
        // recipe that can be completed now (the other creatures at hand, the spells castable and within the mana), and
        // never leaves through a Portal; its [creatures.sacrifice.maximum] is then the number of the type that is kept out
        // of every exchange.
        {SacEnabled, "creatures.sacrifice", "enabled", Kind::PolicySwitch, 0, 1, 0, 0},
        {SacAlways, "creatures.sacrifice", "always", Kind::CreatureList, 0, creatureNameCount, 0, 0},
        {SacExchangeOnly, "creatures.sacrifice", "exchange_only", Kind::CreatureList, 0, creatureNameCount, 0, 0},
        {SacMaximumLevel, "creatures.sacrifice", "maximum_level", Kind::PolicyValue, 1, 10, 10, 0},
        {SacBileDemon, "creatures.sacrifice.recipes", "bile_demon", Kind::PolicySwitch, 0, 1, 0, 3},
        {SacWarlock, "creatures.sacrifice.recipes", "warlock", Kind::PolicySwitch, 0, 1, 0, 5},
        {SacMistress, "creatures.sacrifice.recipes", "mistress", Kind::PolicySwitch, 0, 1, 0, 4},
        {SacTroll, "creatures.sacrifice.recipes", "troll", Kind::PolicySwitch, 0, 1, 0, 10},
        {SacGoblin, "creatures.sacrifice.recipes", "goblin", Kind::PolicySwitch, 0, 1, 0, 7},
        {SacSalamander, "creatures.sacrifice.recipes", "salamander", Kind::PolicySwitch, 0, 1, 0, 11},
        {SacDarkElf, "creatures.sacrifice.recipes", "dark_elf", Kind::PolicySwitch, 0, 1, 0, 6},
        {SacVampire, "creatures.sacrifice.recipes", "vampire", Kind::PolicySwitch, 0, 1, 0, 8},
        {SacRogue, "creatures.sacrifice.recipes", "rogue", Kind::PolicySwitch, 0, 1, 0, 24},
        {SacSkeleton, "creatures.sacrifice.recipes", "skeleton", Kind::PolicySwitch, 0, 1, 0, 9},
        {SacKnight, "creatures.sacrifice.recipes", "knight", Kind::PolicySwitch, 0, 1, 0, 13},
        {SacDwarf, "creatures.sacrifice.recipes", "dwarf", Kind::PolicySwitch, 0, 1, 0, 14},
        {SacGiant, "creatures.sacrifice.recipes", "giant", Kind::PolicySwitch, 0, 1, 0, 15},
        {SacWizard, "creatures.sacrifice.recipes", "wizard", Kind::PolicySwitch, 0, 1, 0, 16},
        {SacElvenArcher, "creatures.sacrifice.recipes", "elven_archer", Kind::PolicySwitch, 0, 1, 0, 17},
        {SacThief, "creatures.sacrifice.recipes", "thief", Kind::PolicySwitch, 0, 1, 0, 18},
        {SacFairy, "creatures.sacrifice.recipes", "fairy", Kind::PolicySwitch, 0, 1, 0, 20},
        {SacGuard, "creatures.sacrifice.recipes", "guard", Kind::PolicySwitch, 0, 1, 0, 25},
        {SacMaxBileDemon, "creatures.sacrifice.maximum", "bile_demon", Kind::PolicyValue, 1, 200, 0, 3},
        {SacMaxMistress, "creatures.sacrifice.maximum", "mistress", Kind::PolicyValue, 1, 200, 0, 4},
        {SacMaxWarlock, "creatures.sacrifice.maximum", "warlock", Kind::PolicyValue, 1, 200, 0, 5},
        {SacMaxDarkElf, "creatures.sacrifice.maximum", "dark_elf", Kind::PolicyValue, 1, 200, 0, 6},
        {SacMaxGoblin, "creatures.sacrifice.maximum", "goblin", Kind::PolicyValue, 1, 200, 0, 7},
        {SacMaxVampire, "creatures.sacrifice.maximum", "vampire", Kind::PolicyValue, 1, 200, 0, 8},
        {SacMaxSkeleton, "creatures.sacrifice.maximum", "skeleton", Kind::PolicyValue, 1, 200, 0, 9},
        {SacMaxTroll, "creatures.sacrifice.maximum", "troll", Kind::PolicyValue, 1, 200, 0, 10},
        {SacMaxSalamander, "creatures.sacrifice.maximum", "salamander", Kind::PolicyValue, 1, 200, 0, 11},
        {SacMaxFirefly, "creatures.sacrifice.maximum", "firefly", Kind::PolicyValue, 1, 200, 0, 12},
        {SacMaxBlackKnight, "creatures.sacrifice.maximum", "black_knight", Kind::PolicyValue, 1, 200, 0, 22},
        {SacMaxDarkAngel, "creatures.sacrifice.maximum", "dark_angel", Kind::PolicyValue, 1, 200, 0, 23},
        {SacMaxRogue, "creatures.sacrifice.maximum", "rogue", Kind::PolicyValue, 1, 200, 0, 24},
        {SacMaxEliteFirefly, "creatures.sacrifice.maximum", "elite_firefly", Kind::PolicyValue, 1, 200, 0, 32},
        {SacMaxEliteGoblin, "creatures.sacrifice.maximum", "elite_goblin", Kind::PolicyValue, 1, 200, 0, 33},
        {SacMaxEliteWarlock, "creatures.sacrifice.maximum", "elite_warlock", Kind::PolicyValue, 1, 200, 0, 34},
        {SacMaxEliteTroll, "creatures.sacrifice.maximum", "elite_troll", Kind::PolicyValue, 1, 200, 0, 35},
        {SacMaxEliteDarkElf, "creatures.sacrifice.maximum", "elite_dark_elf", Kind::PolicyValue, 1, 200, 0, 36},
        {SacMaxEliteSkeleton, "creatures.sacrifice.maximum", "elite_skeleton", Kind::PolicyValue, 1, 200, 0, 37},
        {SacMaxEliteMistress, "creatures.sacrifice.maximum", "elite_mistress", Kind::PolicyValue, 1, 200, 0, 38},
        {SacMaxEliteSalamander, "creatures.sacrifice.maximum", "elite_salamander", Kind::PolicyValue, 1, 200, 0, 39},
        {SacMaxEliteRogue, "creatures.sacrifice.maximum", "elite_rogue", Kind::PolicyValue, 1, 200, 0, 40},
        {SacMaxEliteBileDemon, "creatures.sacrifice.maximum", "elite_bile_demon", Kind::PolicyValue, 1, 200, 0, 41},
        {SacMaxEliteVampire, "creatures.sacrifice.maximum", "elite_vampire", Kind::PolicyValue, 1, 200, 0, 42},
        {SacMaxEliteBlackKnight, "creatures.sacrifice.maximum", "elite_black_knight", Kind::PolicyValue, 1, 200, 0, 43},
        {SacMaxEliteDarkAngel, "creatures.sacrifice.maximum", "elite_dark_angel", Kind::PolicyValue, 1, 200, 0, 44},
        {SacMaxMaidenOfTheNest, "creatures.sacrifice.maximum", "maiden_of_the_nest", Kind::PolicyValue, 1, 200, 0, 45},
        // The wait after a removal, by either set of rules: the next creature leaves once as many creatures (workers left
        // out) are there again as before the last one left, or after this long. 0, the stock value: no wait.
        {ExpelReplenishTicks, "creatures.expel", "replenish_ticks", Kind::PolicyValue, 0, 100000, 0, 0},
        // The battle step 00503060 passes over a worker when it chooses whom to heal (stock 1: the original).
        {SplHealImps, "spells", "heal_imps", Kind::PolicySwitch, 0, 1, 1, 0},
        // The room selection 004F93B0 compares the gold the price test of 004FC690 will ask for a room with the gold the
        // keeper can store (its Heart and Treasuries). A room that asks for more is never started natively: the keeper
        // mines for it for ever. With the entry the selection takes the Treasury in its place (a new one, or the growth
        // of the one it has), or passes the room over when nothing permitted lifts the limit (stock 0: the original).
        {ConStorageRecovery, "construction", "storage_recovery", Kind::PolicySwitch, 0, 1, 0, 0},
        // [creatures.elite]: the engine sends the elite creature of a room pattern (006A1998, 13 patterns) out of a Portal
        // of the keeper once in a match, at the Portal's next due moment while the pattern stands (004DCF50). The native
        // computer player never builds one. With the switch the room upkeep turns ordinary rooms of the keeper into a
        // pattern tile by tile, waits for the creature and builds the rooms back (stock 0: never).
        {ElEnabled, "creatures.elite", "enabled", Kind::PolicySwitch, 0, 1, 0, 0},
        // The order the elites are recruited in, the lowest number first; 0, the stock value: never.
        {ElPriFirefly, "creatures.elite.priority", "firefly", Kind::PolicyValue, 1, 13, 0, 32},
        {ElPriGoblin, "creatures.elite.priority", "goblin", Kind::PolicyValue, 1, 13, 0, 33},
        {ElPriWarlock, "creatures.elite.priority", "warlock", Kind::PolicyValue, 1, 13, 0, 34},
        {ElPriTroll, "creatures.elite.priority", "troll", Kind::PolicyValue, 1, 13, 0, 35},
        {ElPriDarkElf, "creatures.elite.priority", "dark_elf", Kind::PolicyValue, 1, 13, 0, 36},
        {ElPriSkeleton, "creatures.elite.priority", "skeleton", Kind::PolicyValue, 1, 13, 0, 37},
        {ElPriMistress, "creatures.elite.priority", "mistress", Kind::PolicyValue, 1, 13, 0, 38},
        {ElPriSalamander, "creatures.elite.priority", "salamander", Kind::PolicyValue, 1, 13, 0, 39},
        {ElPriRogue, "creatures.elite.priority", "rogue", Kind::PolicyValue, 1, 13, 0, 40},
        {ElPriBileDemon, "creatures.elite.priority", "bile_demon", Kind::PolicyValue, 1, 13, 0, 41},
        {ElPriVampire, "creatures.elite.priority", "vampire", Kind::PolicyValue, 1, 13, 0, 42},
        {ElPriBlackKnight, "creatures.elite.priority", "black_knight", Kind::PolicyValue, 1, 13, 0, 43},
        {ElPriDarkAngel, "creatures.elite.priority", "dark_angel", Kind::PolicyValue, 1, 13, 0, 44},
        {ElMinimumOrdinary, "creatures.elite", "minimum_ordinary", Kind::PolicyValue, 0, 50, 1, 0},
        {ElMinimumCreatures, "creatures.elite", "minimum_creatures", Kind::PolicyValue, 0, 100, 0, 0},
        {ElAfterTicks, "creatures.elite", "after_ticks", Kind::PolicyValue, 0, 100000, 0, 0},
        {ElRequiredRooms, "creatures.elite", "required_rooms", Kind::RoomList, 0, requestableRooms, 0, 0},
        {ElGoldReserve, "creatures.elite", "gold_reserve", Kind::PolicyValue, 0, 1000000, 0, 0},
        {ElMaximumCost, "creatures.elite", "maximum_cost", Kind::PolicyValue, 0, 1000000, 0, 0},
        {ElMaximumDigTiles, "creatures.elite", "maximum_dig_tiles", Kind::PolicyValue, 0, 49, 49, 0},
        {ElReusedTilesPercent, "creatures.elite", "reused_tiles_percent", Kind::PolicyValue, 0, 100, 0, 0},
        {ElFreeBeds, "creatures.elite", "free_beds", Kind::PolicyValue, 0, 50, 1, 0},
        {ElPortalWaitTicks, "creatures.elite", "portal_wait_ticks", Kind::PolicyValue, 0, 100000, 0, 0},
        {ElWaitLimitTicks, "creatures.elite", "wait_limit_ticks", Kind::PolicyValue, 60, 100000, 2400, 0},
        {ElPrepareLimitTicks, "creatures.elite", "prepare_limit_ticks", Kind::PolicyValue, 60, 100000, 1200, 0},
        {ElAttempts, "creatures.elite", "attempts", Kind::PolicyValue, 1, 20, 2, 0},
        {ElRetryTicks, "creatures.elite", "retry_ticks", Kind::PolicyValue, 0, 100000, 2400, 0},
        {ElDuringAttack, "creatures.elite", "during_attack", Kind::PolicySwitch, 0, 1, 0, 0},
        {ElCheckIntervalTicks, "creatures.elite", "check_interval_ticks", Kind::PolicyValue, 15, 10000, 240, 0},
        // [hard_strategy]: the switch of the whole strategy, then its parts, each with a switch of its own. Without
        // `enabled` nothing of it is asked. rooms: the keeper develops its rooms by stages, several at a time beside the
        // task slot, in place of the room planning; the rooms of no stage are held back until secondary_* allow them.
        {HsEnabled, "hard_strategy", "enabled", Kind::PolicySwitch, 0, 1, 0, 0},
        {HsRooms, "hard_strategy.rooms", "enabled", Kind::PolicySwitch, 0, 1, 0, 0},
        {HsPrimaryRooms, "hard_strategy.rooms", "primary_rooms", Kind::RoomSequence, 0, selectableRooms, 0, 0},
        {HsParallelRooms, "hard_strategy.rooms", "parallel_rooms", Kind::PolicyValue, 1, 4, 2, 0},
        {HsTilesPerTick, "hard_strategy.rooms", "tiles_per_tick", Kind::PolicyValue, 1, 8, 2, 0},
        {HsEliteLayouts, "hard_strategy.rooms", "elite_layouts", Kind::PolicySwitch, 0, 1, 0, 0},
        {HsTreasuryOnGold, "hard_strategy.rooms", "treasury_on_gold", Kind::PolicySwitch, 0, 1, 0, 0},
        {HsLairSpareBeds, "hard_strategy.rooms", "lair_spare_beds", Kind::PolicyValue, 0, 40, 3, 0},
        {HsLairMaximumTiles, "hard_strategy.rooms", "lair_maximum_tiles", Kind::PolicyValue, 9, 100, 64, 0},
        {HsLibraryTiles, "hard_strategy.rooms", "library_target_tiles", Kind::PolicyValue, 9, 100, 25, 0},
        {HsCombatPitTiles, "hard_strategy.rooms", "combat_pit_target_tiles", Kind::PolicyValue, 9, 100, 49, 0},
        {HsTempleTiles, "hard_strategy.rooms", "temple_target_tiles", Kind::PolicyValue, 9, 100, 25, 0},
        {HsTargetOrder, "hard_strategy.rooms", "target_order", Kind::RoomSequence, 0, hardTargetRooms, 0, 0},
        {HsLayoutsAfter, "hard_strategy.rooms", "layouts_after", Kind::PolicyValue, 0, 3, 1, 0},
        {HsGrowByNeed, "hard_strategy.rooms", "grow_by_need", Kind::PolicySwitch, 0, 1, 0, 0},
        {HsRecruitPlaces, "hard_strategy.rooms", "recruit_places", Kind::PolicyValue, 0, 60, 8, 0},
        {HsRecruits, "hard_strategy.rooms", "recruits", Kind::CreatureList, 0, recruitNameCount, 0, 3},
        {HsPitTilesPerFighter, "hard_strategy.rooms", "pit_tiles_per_fighter", Kind::PolicyValue, 1, 20, 3, 0},
        {HsCreaturesPerHatcheryTile, "hard_strategy.rooms", "creatures_per_hatchery_tile", Kind::PolicyValue, 1, 20, 2, 0},
        {HsSecondaryFighters, "hard_strategy.rooms", "secondary_fighters", Kind::PolicyValue, 0, 50, 8, 0},
        {HsSecondaryLevel, "hard_strategy.rooms", "secondary_level", Kind::PolicyValue, 1, 10, 3, 0},
        {HsSecondaryWaitTicks, "hard_strategy.rooms", "secondary_wait_ticks", Kind::PolicyValue, 0, 100000, 4800, 0},
        {HsExcludedRooms, "hard_strategy.rooms", "excluded_rooms", Kind::RoomList, 0, selectableRooms, 0, 0},
        {HsShortGoldTicks, "hard_strategy.rooms", "short_gold_ticks", Kind::PolicyValue, 0, 100000, 600, 0},
        {HsKeepMana, "hard_strategy.exchanges", "keep_mana", Kind::PolicySwitch, 0, 1, 0, 0},
        {HsKeepManaImps, "hard_strategy.exchanges", "keep_mana_imps", Kind::PolicyValue, 0, 60, 8, 0},
        {HsKeepManaFor, "hard_strategy.exchanges", "keep_mana_for", Kind::CreatureList, 0, creatureNameCount, 0, 1},
        {HsKeepManaSpells, "hard_strategy.exchanges", "keep_mana_spells", Kind::SpellList, 0, spellMask, 0, 0},
        {HsKeepManaTicks, "hard_strategy.exchanges", "keep_mana_ticks", Kind::PolicyValue, 30, 100000, 3600, 0},
        {HsWizardsAfterResearch, "hard_strategy.exchanges", "wizards_after_research", Kind::PolicySwitch, 0, 1, 0, 0},
        {HsWizardSpells, "hard_strategy.exchanges", "wizard_spells", Kind::SpellList, 0, spellMask, 0, 0},
        {HsExchangesBeforeTraining, "hard_strategy.exchanges", "before_training", Kind::PolicySwitch, 0, 1, 0, 0},
        {HsReservedCreatures, "hard_strategy.exchanges", "reserved_creatures", Kind::PolicyValue, 1, 64, 64, 0},
        {HsReserveLimitTicks, "hard_strategy.exchanges", "reserve_limit_ticks", Kind::PolicyValue, 30, 100000, 480, 0},
        {HsExchangeIntervalTicks, "hard_strategy.exchanges", "interval_ticks", Kind::PolicyValue, 0, 100000, 0, 0},
        {HsHand, "hard_strategy.hand", "enabled", Kind::PolicySwitch, 0, 1, 0, 0},
        {HsHandMoves, "hard_strategy.hand", "moves_per_tick", Kind::PolicyValue, 1, 8, 2, 0},
        {HsHandWalk, "hard_strategy.hand", "minimum_walk_tiles", Kind::PolicyValue, 2, 60, 3, 0},
        {HsHandImpWalk, "hard_strategy.hand", "imp_walk_tiles", Kind::PolicyValue, 2, 60, 4, 0},
        {HsHandAgainTicks, "hard_strategy.hand", "again_after_ticks", Kind::PolicyValue, 10, 300, 40, 0},
        {HsHandImpAgainTicks, "hard_strategy.hand", "imp_again_after_ticks", Kind::PolicyValue, 1, 300, 8, 0},
        {HsHandReservePercent, "hard_strategy.hand", "reserve_percent", Kind::PolicyValue, 0, 100, 50, 0},
        {HsHandWounded, "hard_strategy.hand.priority", "wounded", Kind::PolicyValue, 0, 9, 1, 0},
        {HsHandHome, "hard_strategy.hand.priority", "home", Kind::PolicyValue, 0, 9, 2, 0},
        {HsHandCare, "hard_strategy.hand.priority", "care", Kind::PolicyValue, 0, 9, 3, 0},
        {HsHandTraining, "hard_strategy.hand.priority", "training", Kind::PolicyValue, 0, 9, 4, 0},
        {HsHandResearch, "hard_strategy.hand.priority", "research", Kind::PolicyValue, 0, 9, 5, 0},
        {HsHandGold, "hard_strategy.hand.priority", "gold", Kind::PolicyValue, 0, 9, 6, 0},
        {HsResearchersKept, "hard_strategy.training", "researchers_kept", Kind::PolicyValue, 0, 40, 0, 0},
        {HsTrainAfterSpells, "hard_strategy.training", "train_after_spells", Kind::SpellList, 0, spellMask, 0, 0},
        {HsClaimFirst, "hard_strategy.imps", "claim_first", Kind::PolicySwitch, 0, 1, 0, 0},
        {HsSpreadOut, "hard_strategy.imps", "spread_out", Kind::PolicySwitch, 0, 1, 0, 0},
        {HsRouteImps, "hard_strategy.imps", "route_imps", Kind::PolicyValue, 1, 16, 0, 0},
        {HsPortalRouteImps, "hard_strategy.imps", "portal_route_imps", Kind::PolicyValue, 1, 16, 0, 0},
        {HsRouteMiners, "hard_strategy.imps", "route_takes_miners", Kind::PolicySwitch, 0, 1, 0, 0},
        {HsReserve, "hard_strategy.gold", "reserve", Kind::PolicySwitch, 0, 1, 0, 0},
        {HsReachablePercent, "hard_strategy.gold", "reachable_percent", Kind::PolicyValue, 0, 100, 50, 0},
        {HsPaydayPercent, "hard_strategy.gold", "payday_percent", Kind::PolicyValue, 0, 300, 100, 0},
        {HsPayableRoutes, "hard_strategy.gold", "payable_routes", Kind::PolicySwitch, 0, 1, 0, 0},
        {HsSellForBridges, "hard_strategy.gold", "sell_for_bridges", Kind::PolicySwitch, 0, 1, 0, 0},
        {HsSellRooms, "hard_strategy.gold", "sell_rooms", Kind::RoomList, 0, requestableRooms, 0, 0},
        {HsDevicesLevel, "hard_strategy.gold", "devices_level", Kind::PolicyValue, 0, 10, 0, 0},
        {HsDangerPercent, "hard_strategy.gold", "danger_percent", Kind::PolicyValue, 0, 1000, 0, 0},
        {HsGoldReachTiles, "hard_strategy.gold", "reach_tiles", Kind::PolicyValue, 1, 100, 24, 0},
        // expansion: the army against the defenders of a guarded objective, without [attack.force] and with a share of its
        // own for each kind.
        {HsGuardedByStrength, "hard_strategy.expansion", "guarded_by_strength", Kind::PolicySwitch, 0, 1, 0, 0},
        {HsGuardedPortalPercent, "hard_strategy.expansion", "portal_percent", Kind::PolicyValue, 25, 1000, 150, 0},
        {HsGuardedGoldPercent, "hard_strategy.expansion", "infinite_gold_percent", Kind::PolicyValue, 25, 1000, 150, 0},
        {HsGuardedOtherPercent, "hard_strategy.expansion", "other_percent", Kind::PolicyValue, 25, 1000, 150, 0},
        {HsGuardedKeepPercent, "hard_strategy.expansion", "keep_percent", Kind::PolicyValue, 25, 1000, 100, 0},
        {HsGuardedStrengthOnly, "hard_strategy.expansion", "strength_only", Kind::PolicySwitch, 0, 1, 0, 0},
        // mana: what a spell of the battle step has to leave, healing and attacking ones apart.
        {HsHealReserve, "hard_strategy.mana", "heal_reserve", Kind::PolicyValue, 0, 1000000, 0, 0},
        {HsAttackReserve, "hard_strategy.mana", "attack_reserve", Kind::PolicyValue, 0, 1000000, 0, 0},
        // Not set: the army's Call to Arms leaves its own cost again (armyCallManaFactor).
        {HsCallReserve, "hard_strategy.mana", "call_to_arms_reserve", Kind::PolicyValue, 1, 1000000, 0, 0},
        // create_gold: when and for what mana [spells] create_gold casts. gold_threshold not set: the
        // profile's gold_search_threshold; maximum_income not set: whatever is mined; first_below_gold not set: never.
        {HsCgThreshold, "hard_strategy.create_gold", "gold_threshold", Kind::PolicyValue, 1, 1000000, 0, 0},
        {HsCgMinimumMana, "hard_strategy.create_gold", "minimum_mana", Kind::PolicyValue, 0, 1000000, 0, 0},
        {HsCgIntervalTicks, "hard_strategy.create_gold", "interval_ticks", Kind::PolicyValue, 1, 100000, 30, 0},
        {HsCgPolicy, "hard_strategy.create_gold", "policy", Kind::PolicyChoice, 0, 1, 0, 1},
        {HsCgBeforeExchanges, "hard_strategy.create_gold", "before_exchanges", Kind::PolicySwitch, 0, 1, 0, 0},
        {HsCgBeforeImps, "hard_strategy.create_gold", "before_imps", Kind::PolicySwitch, 0, 1, 0, 0},
        {HsCgBeforeBattle, "hard_strategy.create_gold", "before_battle_spells", Kind::PolicySwitch, 0, 1, 0, 0},
        {HsCgIncomeTicks, "hard_strategy.create_gold", "income_ticks", Kind::PolicyValue, 60, 100000, 600, 0},
        {HsCgExpectedTicks, "hard_strategy.create_gold", "expected_ticks", Kind::PolicyValue, 0, 100000, 600, 0},
        {HsCgMaximumIncome, "hard_strategy.create_gold", "maximum_income", Kind::PolicyValue, 1, 1000000, 0, 0},
        {HsCgFirstBelow, "hard_strategy.create_gold", "first_below_gold", Kind::PolicyValue, 1, 1000000, 0, 0},
        // Every profile (src/land_and_gold.inc).
        {HsRmStall, "hard_strategy.rooms", "stall_ticks", Kind::PolicyValue, 60, 100000, 900, 0},
        {HsRmRetry, "hard_strategy.rooms", "retry_ticks", Kind::PolicyValue, 10, 100000, 600, 0},
        {HsRmLayoutRetry, "hard_strategy.rooms", "layout_retry_ticks", Kind::PolicyValue, 10, 100000, 2400, 0},
        {HsRmLoad, "hard_strategy.rooms", "load_per_imp", Kind::PolicyValue, 1, 100, 4, 0},
        {HsRmLairTiles, "hard_strategy.rooms", "second_lair_tiles", Kind::PolicyValue, 9, 100, 9, 0},
        {HsRmStoreFull, "hard_strategy.rooms", "treasury_full_percent", Kind::PolicyValue, 1, 100, 85, 0},
        {HsRmTreasuryStep, "hard_strategy.rooms", "treasury_step", Kind::PolicyValue, 1, 50, 6, 0},
        {HsRmHatcheryStep, "hard_strategy.rooms", "hatchery_step", Kind::PolicyValue, 1, 50, 3, 0},
        {HsRmPitStep, "hard_strategy.rooms", "combat_pit_step", Kind::PolicyValue, 1, 50, 7, 0},
        {HsRmLibraryStep, "hard_strategy.rooms", "library_step", Kind::PolicyValue, 1, 50, 5, 0},
        {HsRmTempleStep, "hard_strategy.rooms", "temple_step", Kind::PolicyValue, 1, 50, 5, 0},
        {HsRmRecruitStep, "hard_strategy.rooms", "recruit_step", Kind::PolicyValue, 1, 50, 0, 0},
        {HsGoldPayWait, "hard_strategy.gold", "payable_wait_ticks", Kind::PolicyValue, 1, 100000, 0, 0},
        {HsUrgentPercent, "hard_strategy.expansion", "urgent_percent", Kind::PolicyValue, 1, 1000, 0, 0},
        {HsHandPause, "hard_strategy.hand", "pause_ticks", Kind::PolicyValue, 1, 300, 0, 0},
        {HsOffRecovery, "hard_strategy.offence", "recovery_limit_ticks", Kind::PolicyValue, 1, 100000, 0, 0},
        {HsOffHandGoesOn, "hard_strategy.offence", "hand_goes_on", Kind::PolicySwitch, 0, 1, 0, 0},
        {HsOffAttackTurn, "hard_strategy.offence", "attack_turn_ticks", Kind::PolicyValue, 1, 100000, 0, 0},
        {HsOffHomeFighters, "hard_strategy.offence", "home_minimum_fighters", Kind::PolicyValue, 1, 50, 1, 0},
        {HsOffHomePercent, "hard_strategy.offence", "home_minimum_percent", Kind::PolicyValue, 1, 1000, 0, 0},
        {HsOffHomeHold, "hard_strategy.offence", "home_hold_ticks", Kind::PolicyValue, 1, 100000, 0, 0},
        {HsSchEvery, "hard_strategy.scheduler", "every_tick", Kind::PolicySwitch, 0, 1, 0, 0},
        {HsSchReserved, "hard_strategy.scheduler", "reserved_actions", Kind::PolicyValue, 1, 16, 0, 0},
        {HsSchOperations, "hard_strategy.scheduler", "during_operations", Kind::PolicySwitch, 0, 1, 0, 0},
        {HsRmFull, "hard_strategy.rooms", "full_ticks", Kind::PolicyValue, 1, 100000, 240, 0},
        {HsRmLayoutReuse, "hard_strategy.rooms", "layout_reuse_percent", Kind::PolicyValue, 1, 100, 0, 0},
        {HsRmLayoutFirst, "hard_strategy.rooms", "library_layout_first", Kind::PolicySwitch, 0, 1, 1, 0},
        {HsGoldBridgePatience, "hard_strategy.gold", "bridge_patience_ticks", Kind::PolicyValue, 1, 100000, 240, 0},
        {HsGoldMineReach, "hard_strategy.gold", "mine_reach_tiles", Kind::PolicyValue, 1, 40, 12, 0},
        {HsGoldMineBatch, "hard_strategy.gold", "mine_batch_tiles", Kind::PolicyValue, 1, 40, 8, 0},
        {HsGoldMineTicks, "hard_strategy.gold", "mine_interval_ticks", Kind::PolicyValue, 1, 10000, 30, 0},
        {HsHandErrandAgain, "hard_strategy.hand", "errand_again_ticks", Kind::PolicyValue, 10, 100000, 300, 0},
        {HsHandHaul, "hard_strategy.hand", "haul_ticks", Kind::PolicyValue, 10, 10000, 120, 0},
        {ExpClaimLand, "expansion", "claim_land", Kind::PolicySwitch, 0, 1, 0, 0},
        {SplCreateGold, "spells", "create_gold", Kind::PolicySwitch, 0, 1, 0, 0},
        {SplCreateGoldReserve, "spells", "create_gold_mana_reserve", Kind::PolicyValue, 0, 1000000, 0, 0},
        // Off under the stock value: a trap of the heroes is removed only where a route meets it.
        {DevClearThreats, "expansion.devices", "clear_threats", Kind::PolicySwitch, 0, 1, 0, 0},
        // The defence of the Heart behind a standing Call to Arms. Stock 0: off, the keeper answers as before.
        {DefHeartDefencePercent, "defence", "heart_defence_percent", Kind::PolicyValue, 1, 1000, 0, 0},
        {DefHeartThreatPercent, "defence", "heart_threat_percent", Kind::PolicyValue, 1, 1000, 0, 0},
        {DefHeartHealthPercent, "defence", "heart_health_percent", Kind::PolicyValue, 1, 100, 0, 0},
        // Stock 0: an offering asks for no health.
        {SacMinimumHealthPercent, "creatures.sacrifice", "minimum_health_percent", Kind::PolicyValue, 1, 100, 0, 0},
        // Stock 0: a trap that threatens the keeper's land has its fixed place before every ranked goal.
        {PrTrap, "expansion.priority", "trap", Kind::PolicyValue, 1, 7, 0, 0},
        // The stock values are the numbers that were fixed in the code.
        {ArmyNoFrontlineTicks, "attack.army", "no_frontline_ticks", Kind::PolicyValue, 30, 10000, 240, 0},
        {DevApproachPatienceTicks, "expansion.devices", "approach_patience_ticks", Kind::PolicyValue, 30, 10000, 240, 0},
        {DevLastResortCalls, "expansion.devices", "last_resort_calls", Kind::PolicyValue, 0, 10, 3, 0},
        {GuardedGuardSteps, "expansion.guarded_objectives", "guard_steps", Kind::PolicyValue, 1, 8, 8, 0},
        // The recovery after a retreat. "fixed" (stock): the hold of retreat_hold_ticks, as before.
        {HsOffRecoveryMode, "hard_strategy.offence", "recovery_mode", Kind::PolicyChoice, 0, 2, 0, 2},
        {HsOffRecoveryMinimum, "hard_strategy.offence", "recovery_minimum_ticks", Kind::PolicyValue, 1, 100000, 0, 0},
        {HsOffRecoveryReassess, "hard_strategy.offence", "recovery_reassess_ticks", Kind::PolicyValue, 30, 100000, 300, 0},
        {HsOffRecoveryStrength, "hard_strategy.offence", "recovery_strength_percent", Kind::PolicyValue, 1, 1000, 100, 0},
        {HsOffRecoveryGain, "hard_strategy.offence", "recovery_gain_percent", Kind::PolicyValue, 0, 1000, 10, 0},
        {HsCombatPitMaximum, "hard_strategy.rooms", "combat_pit_maximum_tiles", Kind::PolicyValue, 9, 100, 100, 0},
    }};

    static_assert([] {
        for (unsigned i = 0; i < Count; ++i)
            if (unsigned(descriptors[i].id) != i) return false;
        return true;
    }(), "the descriptors stand in the order of the ids: descriptors[id] is the entry of id");

    // The configurable Temple recipes as the 1.7 data holds them (Data/editor/GlobalVariables.kwd, variable id 43; the
    // decoder of logs/investigations/temple-sacrifice-20261221), for the configuration manager and the documents: the
    // creature each rewards and its items in their order (kind 1 a creature type, 3 a keeper spell). The game reads the
    // loaded level's own table (CWorld +0x2E70) and matches a [creatures.sacrifice.recipes] entry by its reward.
    struct SacrificeRecipeInfo {
        const char *key;
        uint8_t reward;
        uint8_t count;
        uint8_t kinds[3];
        uint8_t ids[3];
    };
    inline constexpr SacrificeRecipeInfo sacrificeRecipes[] = {
        {"bile_demon", 3, 2, {1, 1, 0}, {8, 8, 0}},      {"warlock", 5, 2, {1, 1, 0}, {10, 10, 0}},
        {"mistress", 4, 2, {1, 1, 0}, {11, 11, 0}},      {"troll", 10, 2, {1, 1, 0}, {6, 6, 0}},
        {"goblin", 7, 2, {1, 1, 0}, {5, 5, 0}},          {"salamander", 11, 2, {1, 1, 0}, {24, 24, 0}},
        {"dark_elf", 6, 3, {1, 1, 1}, {9, 9, 12}},       {"vampire", 8, 2, {1, 1, 0}, {22, 22, 0}},
        {"rogue", 24, 2, {1, 1, 0}, {3, 3, 0}},          {"skeleton", 9, 2, {1, 1, 0}, {4, 4, 0}},
        {"knight", 13, 2, {1, 3, 0}, {22, 7, 0}},        {"dwarf", 14, 2, {1, 3, 0}, {7, 4, 0}},
        {"giant", 15, 3, {1, 1, 3}, {3, 11, 8}},         {"wizard", 16, 2, {1, 3, 0}, {5, 9, 0}},
        {"elven_archer", 17, 2, {1, 3, 0}, {6, 1, 0}},   {"thief", 18, 2, {1, 3, 0}, {4, 13, 0}},
        {"fairy", 20, 3, {1, 1, 3}, {4, 12, 6}},         {"guard", 25, 3, {1, 1, 3}, {24, 6, 3}},
    };

    // The value table of a PolicyChoice (choiceNames).
    constexpr unsigned choiceTable(const Descriptor &entry) { return unsigned(entry.room); }

    // The keeper profile's creature skill level ([attack] minimum_creature_level): bits 19 to 22 of the dword at
    // MyComputerPlayer +0x4B2 (the readers shift right by 0x13 and mask 0xF: 004FAB43, 004FF6FB, 004FF478; the writer is
    // the profile loader 004F8750 at 004F88C5..004F88E8). Writing it keeps every other bit of the dword.
    namespace skillLevelField {
        constexpr unsigned shift = 19;
        constexpr uint32_t mask = 0xFu << shift;
        constexpr unsigned read(uint32_t flags) { return (flags & mask) >> shift; }
        constexpr uint32_t write(uint32_t flags, unsigned level) { return (flags & ~mask) | (uint32_t(level) << shift & mask); }
    }
    static_assert(skillLevelField::read(0xFFFFFFFFu) == 0xF && skillLevelField::write(0xFFFFFFFFu, 0) == 0xFF87FFFFu &&
                  skillLevelField::write(0, 8) == 0x00400000u && skillLevelField::read(skillLevelField::write(0x12345678u, 10)) == 10,
                  "the skill level field is bits 19 to 22");

    // The attack planner's fields of the two flags dwords (its reader 004FAEF0: +0x4B6 bits 3 and 4 the
    // start room, 5 and 6 the target room, 11 to 14 BreachAtXPoints; +0x4B2 bits 23 to 25 its three gates). Writing one
    // keeps every other bit.
    template <unsigned Shift, unsigned Bits> struct FlagsField {
        static constexpr unsigned shift = Shift;
        static constexpr uint32_t mask = ((1u << Bits) - 1) << Shift;
        static constexpr unsigned read(uint32_t flags) { return (flags & mask) >> shift; }
        static constexpr uint32_t write(uint32_t flags, unsigned value) {
            return (flags & ~mask) | (uint32_t(value) << shift & mask);
        }
    };
    using attackStartRoomField = FlagsField<3, 2>;
    using attackTargetRoomField = FlagsField<5, 2>;
    using breachPointsField = FlagsField<11, 4>;
    using attackAfterAllRoomsField = FlagsField<23, 1>;
    using attackAfterResearchField = FlagsField<24, 1>;
    using attackOnlyAttackersField = FlagsField<25, 1>;
    using recallUnreinforcedField = FlagsField<30, 1>;
    static_assert(breachPointsField::read(0x056D955Au) == 2 && breachPointsField::write(0xFFFFFFFFu, 0) == 0xFFFF87FFu &&
                  attackTargetRoomField::mask == 0x60u && attackStartRoomField::mask == 0x18u &&
                  attackOnlyAttackersField::mask == 0x2000000u, "the attack planner's bit fields");

    // The keeper profile's prisoner handling ([profile] prisoner_action): bits 28 and 29 of the dword at
    // MyComputerPlayer +0x4B6 (the reader 00500787 shifts right by 0x1C and masks 3; the writers are the profile
    // loaders 004F8C60 at 004F92E4..004F92F8 and 004F8750 at 004F8BCD..004F8BDB). Writing it keeps every other bit.
    namespace prisonerActionField {
        constexpr unsigned shift = 28;
        constexpr uint32_t mask = 0x3u << shift;
        constexpr unsigned read(uint32_t flags) { return (flags & mask) >> shift; }
        constexpr uint32_t write(uint32_t flags, unsigned action) { return (flags & ~mask) | (uint32_t(action) << shift & mask); }
    }
    static_assert(prisonerActionField::read(0xFFFFFFFFu) == 3 && prisonerActionField::write(0xFFFFFFFFu, 0) == 0xCFFFFFFFu &&
                  prisonerActionField::write(0, 2) == 0x20000000u &&
                  prisonerActionField::read(prisonerActionField::write(0x12345678u, 3)) == 3,
                  "the prisoner handling field is bits 28 and 29");

    struct Setting {
        bool set = false; // false: native (the engine's own value or call)
        int value = 0;    // a RoomList: the mask; a RoomOrder or ObjectiveList: the number of entries
        // A RoomOrder or RoomSequence: the listed room types; an ObjectiveList: objectives; a CreatureList: creature types.
        std::array<uint8_t, listLength> rooms{};
    };

    struct Config {
        std::array<Setting, Count> settings{};

        const Setting &operator[](Id id) const { return settings[id]; }
        // A switch that is not set is native, which means the call is made.
        bool enabled(Id id) const { return !settings[id].set || settings[id].value != 0; }
        // A reconstruction entry that is not set is native, which means the original machine code runs.
        bool reconstructed(Id id) const { return settings[id].set && settings[id].value != 0; }
        // A correction that is not set is native, which means it does nothing; its tick parameter is then 0.
        bool corrected(Id id) const { return settings[id].set && settings[id].value != 0; }
        int correctionTicks(Id id) const { return settings[id].set ? settings[id].value : 0; }
        int valueOr(Id id, int native) const { return settings[id].set ? settings[id].value : native; }
        // The file names a value for the entry (not "native").
        bool explicitlySet(Id id) const { return settings[id].set; }
        // A policy switch, its stock (native) value when not set.
        bool policySwitch(Id id) const { return valueOr(id, descriptors[id].stock) != 0; }
        // A policy value or count, its stock value when not set.
        int policyValue(Id id) const { return valueOr(id, descriptors[id].stock); }
        // A room list; `native` when not set.
        uint32_t roomList(Id id, uint32_t native) const { return settings[id].set ? uint32_t(settings[id].value) : native; }
        unsigned overrides() const {
            unsigned count = 0;
            for (const auto &setting : settings) count += setting.set;
            return count;
        }
        // The launcher's test switch -Reconstruction NATIVE (DK2_AAO_RECONSTRUCTION=NATIVE): every
        // [reconstruction] entry is treated as not set, so the original machine code runs, after the file has been
        // validated as usual. Nothing else changes. Returns the number of entries that were set.
        unsigned clearReconstruction() {
            unsigned cleared = 0;
            for (const auto &entry : descriptors)
                if (entry.kind == Kind::Reconstruction && settings[entry.id].set) {
                    settings[entry.id] = {};
                    ++cleared;
                }
            return cleared;
        }
        // The configured area for a DK2 room type; 0 when the room keeps the native area.
        unsigned roomArea(unsigned roomType) const {
            for (const auto &entry : descriptors)
                if (entry.kind == Kind::RoomArea && entry.room == roomType && settings[entry.id].set)
                    return unsigned(settings[entry.id].value);
            return 0;
        }
    };

    // One reason why a file is rejected.
    struct Problem {
        unsigned line = 0;
        std::string entry;  // "section.key", "[section]", or empty for a line that is neither
        std::string value;  // the value as written (shortened), or the line itself when its syntax is the problem
        std::string reason;
    };

    struct ParseResult {
        Config config;
        // "line N: section.key = value: reason" (the parts that apply); any error rejects the whole file. The first
        // errorLimit errors are kept; `rejections` counts all of them.
        std::vector<std::string> errors;
        std::vector<Problem> problems; // the same errors in their parts
        unsigned rejections = 0;
        unsigned entries = 0;
        bool ok() const { return errors.empty(); }
    };

    inline std::string_view trim(std::string_view text) {
        while (!text.empty() && (text.front() == ' ' || text.front() == '\t' || text.front() == '\r'))
            text.remove_prefix(1);
        while (!text.empty() && (text.back() == ' ' || text.back() == '\t' || text.back() == '\r'))
            text.remove_suffix(1);
        return text;
    }

    inline bool identifier(std::string_view text, bool dotted) {
        if (text.empty() || text.front() == '.' || text.back() == '.') return false;
        for (const char c : text) {
            const bool word = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_';
            if (!word && !(dotted && c == '.')) return false;
        }
        return true;
    }

    inline const Descriptor *find(std::string_view section, std::string_view key) {
        for (const auto &entry : descriptors)
            if (section == entry.section && key == entry.key) return &entry;
        return nullptr;
    }

    // A room name of roomNames, or 0.
    inline unsigned roomByName(std::string_view name) {
        for (unsigned type = 1; type < sizeof(roomNames) / sizeof(roomNames[0]); ++type)
            if (roomNames[type] && name == roomNames[type]) return type;
        return 0;
    }

    // An objective name of objectiveNames, or 0.
    inline unsigned objectiveByName(std::string_view name) {
        for (unsigned kind = 1; kind < sizeof(objectiveNames) / sizeof(objectiveNames[0]); ++kind)
            if (name == objectiveNames[kind]) return kind;
        return 0;
    }

    // A spell name of spellNames, or 0.
    inline unsigned spellByName(std::string_view name) {
        for (unsigned spell = 1; spell < sizeof(spellNames) / sizeof(spellNames[0]); ++spell)
            if (spellNames[spell] && name == spellNames[spell]) return spell;
        return 0;
    }

    // A creature name of creatureNames (its type id), or 0; and the name of a type, or null.
    inline unsigned creatureByName(std::string_view name) {
        for (const auto &creature : creatureNames)
            if (name == creature.name) return creature.type;
        return 0;
    }
    inline const char *creatureName(unsigned type) {
        for (const auto &creature : creatureNames)
            if (creature.type == type) return creature.name;
        for (const auto &creature : heroNames) // the names of a prisoner list
            if (creature.type == type) return creature.name;
        return nullptr;
    }
    // A name a prisoner list may hold (creatureNames or heroNames), or 0.
    inline unsigned prisonerByName(std::string_view name) {
        if (const unsigned type = creatureByName(name)) return type;
        for (const auto &creature : heroNames)
            if (name == creature.name) return creature.type;
        return 0;
    }
    // A name a researcher list may hold (researcherNames), or 0.
    inline unsigned researcherByName(std::string_view name) {
        for (const auto &creature : researcherNames)
            if (name == creature.name) return creature.type;
        return 0;
    }

    // A name [hard_strategy.rooms] recruits may hold (recruitNames), or 0.
    inline unsigned recruitByName(std::string_view name) {
        for (const auto &creature : recruitNames)
            if (name == creature.name) return creature.type;
        return 0;
    }

    constexpr unsigned errorLimit = 32;

    // Text of the file as an error shows it: at most 60 characters, control characters as '?'.
    inline std::string excerpt(std::string_view text) {
        std::string result;
        for (const char c : text.substr(0, 60)) result += (unsigned char)(c) < 0x20 ? '?' : c;
        if (text.size() > 60) result += "...";
        return result;
    }

    // The names an entry accepts, for the error of a name it does not.
    template <size_t N> std::string allowedNames(const char *const (&names)[N], int allowed) {
        std::string result;
        for (unsigned type = 1; type < N; ++type)
            if (((allowed >> type) & 1) && names[type]) result += (result.empty() ? "" : ", ") + std::string(names[type]);
        return result;
    }

    // Where a key that is unknown in its section belongs, or an empty string.
    inline std::string keyElsewhere(std::string_view key) {
        std::string result;
        unsigned found = 0;
        for (const auto &entry : descriptors) {
            if (key != entry.key) continue;
            if (++found > 3) return {}; // a table key of many sections says nothing
            result += (result.empty() ? "[" : ", [") + std::string(entry.section) + "]";
        }
        return result;
    }

    // What the names of a one-line array are.
    enum class Names : uint8_t { Rooms, Objectives, Creatures, Prisoners /* creatures and heroes */, Spells,
        Researchers /* researcherNames */, Recruits /* recruitNames */ };

    // A one-line array of quoted room names: ["treasury", "lair"] (or of objective names, `objectives`).
    // Empty arrays are allowed. Returns an error message, or an empty string with the entries in order.
    inline std::string parseRoomArray(std::string_view value, int allowed, std::vector<unsigned> &rooms,
                                      Names names = Names::Rooms) {
        rooms.clear();
        const bool objectives = names == Names::Objectives;
        const bool creatures = names == Names::Creatures || names == Names::Prisoners || names == Names::Researchers ||
            names == Names::Recruits;
        const bool spells = names == Names::Spells;
        const char *const what = objectives ? "objective" : creatures ? "creature" : spells ? "spell" : "room";
        if (value.size() < 2 || value.front() != '[' || value.back() != ']')
            return std::string("expects an array of ") + what + " names on one line, for example [\"" +
                (objectives ? "portal" : creatures ? "goblin" : spells ? "heal" : "treasury") + "\"]" +
                (!value.empty() && value.front() == '[' ? "; the closing ] is missing" : "");
        std::string_view items = trim(value.substr(1, value.size() - 2));
        while (!items.empty()) {
            const auto comma = items.find(',');
            const std::string_view item = trim(items.substr(0, comma));
            items = comma == std::string_view::npos ? std::string_view{} : trim(items.substr(comma + 1));
            if (item.size() < 2 || item.front() != '"' || item.back() != '"')
                return std::string("expects quoted ") + what + " names";
            const std::string_view name = item.substr(1, item.size() - 2);
            if (name.find('"') != std::string_view::npos) return "a comma is missing between two names: " + excerpt(item);
            const unsigned type = objectives ? objectiveByName(name) : names == Names::Prisoners ? prisonerByName(name)
                : names == Names::Researchers ? researcherByName(name) : names == Names::Recruits ? recruitByName(name)
                : creatures ? creatureByName(name) : spells ? spellByName(name) : roomByName(name);
            // A creature list may name every creature of creatureNames (their type ids go beyond a mask's 31).
            if (!type && names == Names::Researchers) { // the creatures that can research
                std::string allowedResearchers;
                for (const auto &creature : researcherNames)
                    allowedResearchers += (allowedResearchers.empty() ? "" : ", ") + std::string(creature.name);
                return "'" + excerpt(name) + "' is not a creature that can research; allowed: " + allowedResearchers;
            }
            if (!type && names == Names::Recruits)
                return "'" + excerpt(name) + "' is not a creature a room is enlarged for; allowed: black_knight, warlock, mistress, "
                    "bile_demon, dark_angel";
            if (!type || (!creatures && !((allowed >> type) & 1)))
                return "'" + excerpt(name) + "' is not " + (objectives ? "an objective" : creatures ? "a creature" : spells ? "a spell" : "a room") +
                    " this entry may name" + (creatures ? std::string() : "; allowed: " +
                        (objectives ? allowedNames(objectiveNames, allowed) : spells ? allowedNames(spellNames, allowed)
                            : allowedNames(roomNames, allowed)));
            for (const unsigned seen : rooms)
                if (seen == type) return "'" + std::string(name) + "' is named twice";
            rooms.push_back(type);
            if (comma != std::string_view::npos && items.empty()) return "trailing comma";
        }
        return {};
    }

    // The supported subset of TOML: comments, [section] and [section.sub] headers, and `key = value` lines whose value
    // is a decimal integer, true, false, the string "native" or (room lists) a one-line array of quoted room names (or
    // of objective names; and the string "all" for a PolicyCount); an array of creature names for a CreatureList; the
    // empty array [] for a RoomSequence, a CreatureList and a RoomList; headers
    // of any depth ([expansion.portal_requirements.owned_1]); and the header of a parent table of a known section
    // ([creatures] of [creatures.expel]), which may stand alone and holds no key; a quoted name for a
    // PolicyChoice ("never" or "after_escalation"). Nothing else is accepted: an unknown
    // section or key, a duplicate, a value out of range or any other syntax is an error, and one error rejects the
    // file, so a typing mistake can never half-apply a configuration.
    inline ParseResult parse(std::string_view text) {
        ParseResult result;
        std::array<bool, Count> seen{};
        std::string section;
        bool sectionKnown = false, sectionParent = false;
        unsigned line = 0;
        // Every error names the line, the entry, the value as written and the reason.
        const auto fail = [&](const std::string &entry, std::string_view value, const std::string &reason) {
            ++result.rejections;
            if (result.errors.size() >= errorLimit) return;
            Problem problem{line, entry, excerpt(value), reason};
            std::string text = "line " + std::to_string(line) + ": " + entry;
            if (!problem.value.empty()) text += (entry.empty() ? "" : " = ") + problem.value;
            if (!entry.empty() || !problem.value.empty()) text += ": ";
            result.errors.push_back(text + reason);
            result.problems.push_back(std::move(problem));
        };
        if (text.size() >= 3 && text.substr(0, 3) == "\xEF\xBB\xBF") text.remove_prefix(3);
        while (!text.empty()) {
            const auto end = text.find('\n');
            std::string_view row = text.substr(0, end);
            text.remove_prefix(end == std::string_view::npos ? text.size() : end + 1);
            ++line;
            bool quoted = false;
            for (size_t i = 0; i < row.size(); ++i) {
                if (row[i] == '"') quoted = !quoted;
                else if (row[i] == '#' && !quoted) { row = row.substr(0, i); break; }
            }
            row = trim(row);
            if (row.empty()) continue;
            if (row.front() == '[') {
                sectionKnown = false;
                if (row.back() != ']' || !identifier(trim(row.substr(1, row.size() - 2)), true)) {
                    fail("", row, "malformed section header: expected [section] or [section.sub]");
                    section.clear();
                    continue;
                }
                section = std::string(trim(row.substr(1, row.size() - 2)));
                // A parent table of a known section ("rooms" of "rooms.size", "creatures" of "creatures.expel") may be
                // written on its own; it has no keys.
                bool parent = false;
                for (const auto &entry : descriptors) {
                    const std::string_view known = entry.section;
                    sectionKnown |= section == known;
                    parent |= known.size() > section.size() && known.substr(0, section.size()) == section &&
                        known[section.size()] == '.';
                }
                sectionParent = !sectionKnown && parent;
                if (!sectionKnown && !parent) fail("[" + section + "]", "", "unknown section");
                continue;
            }
            const auto equals = row.find('=');
            if (equals == std::string_view::npos) {
                fail("", row, "expected key = value (a value or an array must stand on one line)");
                continue;
            }
            const std::string_view key = trim(row.substr(0, equals));
            const std::string_view value = trim(row.substr(equals + 1));
            if (!identifier(key, false)) { fail("", row, "malformed key"); continue; }
            const std::string name = section.empty() ? std::string(key) : section + "." + std::string(key);
            const auto unknown = [&] {
                const std::string elsewhere = keyElsewhere(key);
                return "unknown key in this section" + (elsewhere.empty() ? elsewhere : "; the key belongs to " + elsewhere);
            };
            if (!sectionKnown) {
                if (section.empty()) fail(name, value, "the key stands outside a section");
                else if (sectionParent) fail(name, value, unknown());
                continue; // an unknown section was reported at its header
            }
            const Descriptor *entry = find(section, key);
            if (!entry) { fail(name, value, unknown()); continue; }
            if (seen[entry->id]) { fail(name, value, "the key is set twice"); continue; }
            seen[entry->id] = true;
            ++result.entries;
            if (value == "\"native\"") continue;
            if (value.empty()) { fail(name, value, "the value is missing"); continue; }
            if (quoted) { fail(name, value, "a quotation mark is not closed"); continue; }
            Setting setting;
            setting.set = true;
            if (entry->kind == Kind::RoomList || entry->kind == Kind::RoomOrder || entry->kind == Kind::ObjectiveList ||
                entry->kind == Kind::RoomSequence || entry->kind == Kind::CreatureList || entry->kind == Kind::SpellList) {
                std::vector<unsigned> rooms;
                const bool objectives = entry->kind == Kind::ObjectiveList;
                const bool sequence = entry->kind == Kind::RoomSequence || entry->kind == Kind::CreatureList;
                const std::string error = parseRoomArray(value, entry->maximum, rooms, objectives ? Names::Objectives
                    : entry->kind == Kind::CreatureList ? (entry->room == 1 ? Names::Prisoners
                        : entry->room == 2 ? Names::Researchers : entry->room == 3 ? Names::Recruits : Names::Creatures)
                    : entry->kind == Kind::SpellList ? Names::Spells : Names::Rooms);
                if (!error.empty()) { fail(name, value, error); continue; }
                const size_t capacity = entry->kind == Kind::CreatureList ? listLength : roomOrderLength;
                if (rooms.size() > capacity) {
                    fail(name, value, "names more than " + std::to_string(capacity) + " entries");
                    continue;
                }
                if (sequence) { // an empty list is allowed
                    setting.value = int(rooms.size());
                    for (size_t i = 0; i < rooms.size(); ++i) setting.rooms[i] = uint8_t(rooms[i]);
                } else if (entry->kind == Kind::RoomOrder || objectives) {
                    if (rooms.empty()) {
                        fail(name, value, std::string("names no ") + (objectives ? "objective" : "room"));
                        continue;
                    }
                    setting.value = int(rooms.size());
                    for (size_t i = 0; i < rooms.size(); ++i) setting.rooms[i] = uint8_t(rooms[i]);
                } else {
                    uint32_t mask = 0;
                    for (const unsigned type : rooms) mask |= 1u << type;
                    setting.value = int(mask);
                }
            } else if (entry->kind == Kind::Switch || entry->kind == Kind::Reconstruction ||
                       entry->kind == Kind::Correction || entry->kind == Kind::PolicySwitch ||
                       entry->kind == Kind::ProfileSwitch) {
                if (value == "true") setting.value = 1;
                else if (value == "false") setting.value = 0;
                else { fail(name, value, "expects true, false or \"native\""); continue; }
            } else if (entry->kind == Kind::PolicyCount && value == "\"all\"") {
                setting.value = 0; // every one
            } else if (entry->kind == Kind::PolicyChoice) { // a quoted name of its table
                const ChoiceNames table = choiceNames(choiceTable(*entry));
                int index = -1;
                for (int i = 0; i < int(table.count); ++i)
                    if (value == "\"" + std::string(table.names[i]) + "\"") index = i;
                if (index < 0 || index < entry->minimum || index > entry->maximum) {
                    std::string expected = "expects ";
                    for (unsigned i = 0; i < table.count; ++i)
                        expected += "\"" + std::string(table.names[i]) + "\", ";
                    fail(name, value, expected + "or \"native\"");
                    continue;
                }
                setting.value = index;
            } else {
                long long number = 0;
                bool digits = !value.empty() && value.size() <= 9;
                for (const char c : value) {
                    if (c < '0' || c > '9') { digits = false; break; }
                    number = number * 10 + (c - '0');
                }
                if (!digits) {
                    fail(name, value, std::string("expects a whole number ") + std::to_string(entry->minimum) + ".." +
                        std::to_string(entry->maximum) + (entry->kind == Kind::PolicyCount ? ", \"all\"" : "") +
                        " or \"native\"");
                    continue;
                }
                if (number < entry->minimum || number > entry->maximum) {
                    fail(name, value, "outside the allowed range " + std::to_string(entry->minimum) + ".." +
                        std::to_string(entry->maximum));
                    continue;
                }
                setting.value = int(number);
            }
            result.config.settings[entry->id] = setting;
        }
        if (!result.ok()) result.config = Config{};
        return result;
    }

    // Reads a whole file. False when it cannot be opened or exceeds the size limit (a configuration is a few KiB).
    inline bool readFile(const wchar_t *path, std::string &text) {
        FILE *file = nullptr;
        if (_wfopen_s(&file, path, L"rb") || !file) return false;
        text.clear();
        char buffer[4096];
        bool ok = true;
        for (size_t count; (count = std::fread(buffer, 1, sizeof(buffer), file)) > 0;) {
            text.append(buffer, count);
            if (text.size() > 256 * 1024) { ok = false; break; }
        }
        ok = ok && !std::ferror(file);
        std::fclose(file);
        return ok;
    }

    // The native computer player's ordinary room selection (004F93B0) never chooses these room types, so no area
    // applies to them: Portal 3, Dungeon Heart 5, Wooden Bridge 8, Stone Bridge 17, and type 22.
    // The Guard Room 9 has an area of [rooms.size] like the ordinary rooms; the native planning reads it for a Guard Room
    // a creature asks for, and the reconstructed selection for one of the room order.
    constexpr bool roomAreaApplies(unsigned roomType) {
        return roomType != 0 && roomType != 3 && roomType != 5 && roomType != 8 && roomType != 17 && roomType != 22;
    }

    // The room type a native build token names (MyComputerPlayer +0x98 / +0x99), or 0 when the token names no ordinary
    // room: 0 is "none", 0xE5 is the native special token, 0x19 is the portal path of 004FC690, and bit 0x80 marks the
    // expansion of an existing room of the type in the low seven bits.
    constexpr unsigned tokenRoomType(unsigned token) {
        if (token == 0 || token == 0xE5) return 0;
        const unsigned type = token & 0x7F;
        return type == 0x19 || !roomAreaApplies(type) ? 0 : type;
    }

    // The area the native readers must see for this build token: the configured area of its room type, or `native`.
    constexpr unsigned effectiveRoomArea(const Config &config, unsigned token, unsigned native) {
        const unsigned type = tokenRoomType(token);
        if (!type) return native;
        for (const auto &entry : descriptors)
            if (entry.kind == Kind::RoomArea && entry.room == type && config.settings[entry.id].set)
                return unsigned(config.settings[entry.id].value);
        return native;
    }
}

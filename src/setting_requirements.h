// Created and maintained by GeroyAnekdotov.
// Copyright (c) 2026 GeroyAnekdotov.
#pragma once

// Which settings another setting needs before it does anything, which one takes another's place, and which switch a
// detail belongs to. One table for all readers: the launcher (config-manager/src/requirements.cpp), which tells the player
// that a setting is on and does nothing, and the catalogue of the settings (setting_catalogue.h).
//
// The game turns a capability off without a word when a setting it is built on is off (readConfiguration,
// src/native_keeper.cpp, and a few conditions of the steps themselves). tests/test_setting_requirements.py evaluates those
// conditions for random configurations and requires the same answer of these tables, in both directions.
//
// The game reads it for one record only (BEHAVIOR_IDLE, src/native_keeper.cpp), never for a decision.

#include "behavior_config.h"

#include <string_view>
#include <vector>

namespace aao::behavior {
    // One way to meet a need: the setting (or any one of a range of neighbouring entries, first to last) asked for, with
    // a value of at least `atLeast`, and working itself. atLeast 0: the setting has to be off.
    struct Way {
        Id first;
        int atLeast = 1;
        Id last = Count; // Count: only `first`
        Id end() const { return last == Count ? first : last; }
    };
    // `setting` needs one of `ways`. Several rows of one setting are all needed.
    struct Rule {
        Id setting;
        std::vector<Way> ways;
    };
    // While `by` is asked for (`whileIdle`) or working, the keeper does not use `replaced`.
    struct Replacement {
        Id by, replaced;
        bool whileIdle = false;
    };

    // The first part repeats the conditions of readConfiguration (src/native_keeper.cpp), one row per condition; the
    // second part ("steps") those a step of the keeper asks itself. The test reads both parts from this file: keep the form
    // "{B::X, {{B::Y}}}," with one row on a line.
    inline const std::vector<Rule> &requirementRules() {
        namespace B = aao::behavior;
        static const std::vector<Rule> table = {
            // Gold and construction.
            {B::ConStorageRecovery, {{B::ReRoomSelection}}},
            {B::ConStorageRecovery, {{B::ReRoomPlanning}}},
            {B::EcoGoldMarkBatchTiles, {{B::ReGoldSearch}}},
            {B::EcoGoldMarkBatchTiles, {{B::ReGoldDepositScan}}},
            {B::EcoGoldMarkBatchTiles, {{B::ReGoldSeamDig}}},
            {B::EcoGoldMarkBatchTiles, {{B::ReRoomPlanning}}},
            {B::EcoRemarkInfiniteGold, {{B::ReGoldSearch}}},
            {B::EcoGoldMarksByDemand, {{B::ReGoldSeamDig}}},
            {B::LtEnabled, {{B::ReRoomPlanning}}},
            {B::LtEnabled, {{B::ReRoomTileBuild}}},
            {B::LtBeforeObjectives, {{B::LtEnabled}}},
            {B::LtNearHeartDistance, {{B::PlcHeartCentred}}},
            {B::MrEnabled, {{B::ReGoldSeamDig}}},
            {B::CoverEnabled, {{B::ReGoldSeamDig}}},
            {B::CoverEnabled, {{B::ExpObjectives}}},
            // The placement of rooms.
            {B::PlcHeartCentred, {{B::ReRoomSiteSelection}}},
            {B::PlcHeartCentred, {{B::ReRoomPlanning}}},
            {B::PlcValidatePlots, {{B::PlcHeartCentred}}},
            {B::PlcValidatePlots, {{B::ReRoomPlotDig}}},
            {B::PlcPlotStallTicks, {{B::PlcValidatePlots}}},
            {B::PlcExtendedConnectionTiles, {{B::PlcHeartCentred}}},
            {B::PlcExtendedConnectionTiles, {{B::ReRoomPlotDig}}},
            {B::PlcExtendedConnectionTiles, {{B::RtPlanner}}},
            {B::PlcOpenHeartRing, {{B::PlcHeartCentred}, {B::RtPlanner}}},
            {B::PlcPassageHeroLand, {{B::PlcHeartCentred}}},
            {B::PlcPassageHeroLand, {{B::ReRoomPlotDig}}},
            {B::PlcPassageHeroLand, {{B::RtPlanner}}},
            {B::PlcPassageHeroLand, {{B::DbEnabled}}},
            {B::PlcFullSizeSites, {{B::PlcValidatePlots}}},
            {B::PlcFarConnectionTiles, {{B::PlcFullSizeSites}}},
            {B::PlcFarConnectionTiles, {{B::PlcExtendedConnectionTiles}}},
            {B::PlcNeutralRoomClaimTicks, {{B::ReRoomPlanning}}},
            {B::PlcClearOwnDevices, {{B::PlcValidatePlots}}},
            {B::PlcClearOwnDevices, {{B::ReRoomTileBuild}}},
            {B::GrStrategicPlacement, {{B::PlcHeartCentred}}},
            {B::GrStrategicPlacement, {{B::ReRoomPlotDig}}},
            {B::GrStrategicPlacement, {{B::RtPlanner}}},
            // The upkeep of rooms, and what is built on it.
            {B::UpRestoreDamaged, {{B::PlcValidatePlots}}},
            {B::UpRestoreDamaged, {{B::ReRoomTileBuild}}},
            {B::UpExpandUndersized, {{B::PlcValidatePlots}}},
            {B::UpExpandUndersized, {{B::ReRoomTileBuild}}},
            {B::UpRequiredRooms, {{B::UpExpandUndersized}}},
            {B::UpRebuildDestroyed, {{B::PlcValidatePlots}}},
            {B::UpRebuildDestroyed, {{B::ReRoomTileBuild}}},
            {B::UpRestoreAccess, {{B::PlcValidatePlots}}},
            {B::UpRestoreAccess, {{B::ReRoomTileBuild}}},
            {B::UpRestoreAccess, {{B::ExpObjectives}}},
            {B::UpDisposeBridges, {{B::PlcValidatePlots}}},
            {B::UpDisposeBridges, {{B::ReRoomTileBuild}}},
            {B::UpRebuildIsolated, {{B::PlcValidatePlots}}},
            {B::UpRebuildIsolated, {{B::ReRoomTileBuild}}},
            {B::ElEnabled, {{B::PlcValidatePlots}}},
            {B::ElEnabled, {{B::ReRoomTileBuild}}},
            {B::NrWorkshop, {{B::PlcValidatePlots}}},
            {B::NrWorkshop, {{B::ReRoomTileBuild}}},
            {B::NrTortureChamber, {{B::PlcValidatePlots}}},
            {B::NrTortureChamber, {{B::ReRoomTileBuild}}},
            // Expansion, routes and operations.
            {B::ExpObjectives, {{B::ReRoomPlanning}}},
            {B::ExpObjectives, {{B::ReRouteDig}}},
            {B::ExpStagedPortals, {{B::ExpObjectives}}},
            {B::ExpGuardedObjectives, {{B::ExpObjectives}}},
            {B::ExpClaimLand, {{B::ExpObjectives}}},
            {B::ExpClaimLand, {{B::RtPlanner}}},
            {B::SplCreateGold, {{B::ReGoldSearch}}},
            {B::PrAttack, {{B::ExpObjectives}}},
            {B::RtPlanner, {{B::ReRouteDig}}},
            {B::DbEnabled, {{B::RtPlanner}}},
            {B::DbEnabled, {{B::ExpObjectives}}},
            {B::DevAvoid, {{B::RtPlanner}}},
            {B::DevSuspendMining, {{B::ReGoldSeamDig}}},
            {B::DevRemoval, {{B::RtPlanner}}},
            {B::DevRemoval, {{B::ExpObjectives}}},
            {B::DevClearThreats, {{B::DevRemoval}}},
            {B::PrTrap, {{B::DevClearThreats}}},
            {B::DefHeartDefencePercent, {{B::ArmyEnabled}}},
            {B::DefHeartDefencePercent, {{B::ReAttackResponse}}},
            {B::DefHeartThreatPercent, {{B::DefHeartDefencePercent}}},
            {B::DefHeartHealthPercent, {{B::DefHeartDefencePercent}}},
            {B::SacMinimumHealthPercent, {{B::SacEnabled}}},
            {B::DevAttackingDoors, {{B::DevAvoid}, {B::DevSuspendMining}, {B::DevRemoval}, {B::ExpGuardedObjectives}}},
            {B::DevDeviceDefence, {{B::DbEnabled}, {B::DevRemoval}}},
            {B::DevWorkingPositions, {{B::ExpObjectives}}},
            {B::DevWorkingPositions, {{B::ExpGuardedObjectives}, {B::DevRemoval}}},
            {B::DevPlannedGround, {{B::RtPlanner}}},
            {B::DevPlannedGround, {{B::DevAvoid}, {B::DevSuspendMining}, {B::DevRemoval}, {B::ExpGuardedObjectives}}},
            {B::RetEnabled, {{B::ArmyEnabled}, {B::DbEnabled}, {B::DevRemoval}}},
            // The army and its attacks.
            {B::AtkCountCombatReady, {{B::ReAttackPlanning}}},
            {B::AtkResumeFirstTunnel, {{B::ReAttackPlanning}}},
            {B::AtkPrimaryOpponent, {{B::ReAttackPlanning}}},
            {B::AtkRoutePlanner, {{B::RtPlanner}}},
            {B::AtkRouteHeroLand, {{B::AtkRoutePlanner}}},
            {B::AtkPlanResumedTunnels, {{B::AtkRoutePlanner}}},
            {B::AtkFailedRouteRefund, {{B::ReRouteDig}}},
            {B::AtkUseOpenRoute, {{B::AtkFailedRouteRefund}}},
            {B::AtkUseOpenRoute, {{B::ArmyEnabled}}},
            {B::ArmyDropInSight, {{B::ArmyEnabled}}},
            {B::ExpGoldRouteYields, {{B::ExpYieldTicks}}},
            {B::ArmyAdvancePercent, {{B::ArmyDropInSight}}},
            {B::ArmyHoldFromProgress, {{B::ArmyEnabled}}},
            {B::ArmyBannerMoveWait, {{B::ArmyDropInSight}}},
            {B::ArmyBannerPlaceLimit, {{B::ArmyDropInSight}}},
            {B::ArmyRecastDelay, {{B::ArmyDropInSight}}},
            {B::ArmyOffensiveLimit, {{B::ArmyEnabled}}},
            {B::ArmyCallRemovalAfter, {{B::ArmyEnabled}}},
            {B::ArmyCallRemovalEnemy, {{B::ArmyEnabled}}},
            {B::ArmyCallRemovalRange, {{B::ArmyEnabled}}},
            {B::ArmyCallRemovalOwn, {{B::ArmyEnabled}}},
            {B::ArmyContactRetryTicks, {{B::ArmyContactLimitTicks}}},
            {B::ArmyContactRetryTicks, {{B::ArmyWithoutCall}}},
            {B::AfEnabled, {{B::ArmyDropInSight}}},
            {B::AfEnabled, {{B::ArmyWithoutCall}}},
            {B::AfContinueWhenAhead, {{B::AfEnabled}}},
            {B::AfBannerForAllOnly, {{B::AfEnabled}}},
            {B::AfGuardedByStrength, {{B::AfEnabled}}},
            {B::AfGuardedStrengthOnly, {{B::AfGuardedByStrength}}},
            {B::HcEnabled, {{B::RePositionThreat}}},
            {B::HcEnabled, {{B::ReBattleStep}}},
            // Creatures, training and prisoners.
            {B::SacEnabled, {{B::ReResearcherRoom}}},
            {B::TrnTrainToLevel, {{B::ReArmyReadiness}}},
            {B::TrnTrainToLevel, {{B::ReTrainingMoves}}},
            {B::TrnTrainToLevel, {{B::ReWoundedRetreat}}},
            {B::TrnPitPairs, {{B::ReTrainingMoves}}},
            {B::TrnPitEvacuateBelowPercent, {{B::ReWoundedRetreat}}},
            {B::AdvLevelGrantToLevel, {{B::ReArmyReadiness}}},
            {B::ResEnabled, {{B::ReTrainingMoves}}},
            {B::ResEnabled, {{B::ReJobMoves}}},
            {B::WfHoldNeedy, {{B::WfEnabled}}},
            {B::WfHoldNeedy, {{B::ReTrainingMoves}}},
            {B::WfHoldNeedy, {{B::ReJobMoves}}},
            {B::WfCarryHungry, {{B::WfEnabled}}},
            {B::WfCarryUnpaid, {{B::WfEnabled}}},
            {B::WfKeepAngryWithRemedy, {{B::WfEnabled}}},
            {B::WfKeepAngryWithRemedy, {{B::ReMessageHandling}}},
            {B::WfCriticalRecovery, {{B::WfEnabled}}},
            {B::PrisConversionPriorities, {{B::RePrisonerMoves}}},
            {B::PrisHealTortured, {{B::RePrisonerMoves}}},
            {B::PrisKillUnwanted, {{B::PrisConversionPriorities}}},
            // Several tasks at once.
            {B::IlClaimObjectives, {{B::IlEnabled}}},
            {B::IlRealCapacity, {{B::IlEnabled}}},
            {B::IlGoldFromWalls, {{B::IlEnabled}}},
            {B::ScParkRooms, {{B::ScEnabled}}},
            {B::ScParkRooms, {{B::ReRoomTileBuild}}},
            {B::ScParkRooms, {{B::ReRoomPlanning}}},
            {B::ScParkRooms, {{B::ReRoomPlotDig}}},
            {B::ScParkRooms, {{B::ReRoomSiteSelection}}},
            {B::ScPrepareRoom, {{B::ScParkRooms}}},
            {B::ScPrepareRoom, {{B::IlEnabled}}},
            {B::ScPrepareRoom, {{B::PlcValidatePlots}}},
            // steps: conditions of the steps themselves (src/native_ai_reconstruction.cpp).
            // manageWorkforce: without the scheduler the last action of a turn is left to the steps behind.
            {B::IlEnabled, {{B::ScEnabled}, {B::ActionsPerTick, 2}}},
            // eliteLook: a kind without a rank is passed over.
            {B::ElEnabled, {{B::ElPriFirefly, 1, B::ElPriDarkAngel}}},
            // loanDue and buildParkedRoom.
            {B::ScTilesPerTick, {{B::ScParkRooms}}},
            {B::ScLoanAfterTicks, {{B::ScParkRooms}}},
            {B::ScLoanMinimumImps, {{B::ScLoanAfterTicks}}},
            // [hard_strategy]: the step beside the task slot (buildBesideSlot) has its turn through the scheduler alone.
            {B::HsReserve, {{B::ScEnabled}}},
            {B::HsSchEvery, {{B::ScEnabled}}},
            {B::HsSchReserved, {{B::ScEnabled}}},
            {B::HsSchOperations, {{B::ScEnabled}}},
            // armyRecovered, handGoesOn, forceReady at home: rules of the retreat, of the attack by hand and of [attack.force].
            {B::HsOffRecovery, {{B::RetEnabled}}},
            {B::HsOffRecoveryMode, {{B::RetEnabled}}},
            {B::HsOffHandGoesOn, {{B::ArmyWithoutCall}}},
            {B::HsOffHomeFighters, {{B::AfEnabled}}},
            {B::HsOffHomePercent, {{B::AfEnabled}}},
            {B::HsOffHomeHold, {{B::AfEnabled}}},
            // expansionBeforeAttack: only an attack with a rank among the objectives is held back by them.
            {B::HsOffAttackTurn, {{B::PrAttack}}},
            // armyAttack: the army's own call waits for mana only where the hand can go on without it.
            {B::HsCallReserve, {{B::ArmyWithoutCall}}},
            // hardRoutePayable's wait.
            {B::HsGoldPayWait, {{B::HsPayableRoutes}}},
        };
        return table;
    }

    inline const std::vector<Replacement> &replacementRules() {
        namespace B = aao::behavior;
        static const std::vector<Replacement> table = {
            {B::IlEnabled, B::IrEnabled, true}, // manageWorkforce asks for the logistics first, whether or not it can act
            {B::ConStartTiles, B::ConInitialTilesPercent},
            {B::AfEnabled, B::ArmyReserveFighters},
            {B::AfGuardedStrengthOnly, B::ExpGuardedMinCreatures},
            {B::AfGuardedStrengthOnly, B::ExpGuardedMinAverageLevel},
        };
        return table;
    }

    // The same for [hard_strategy], which the launcher does not show.
    inline const std::vector<Rule> &hardRequirementRules() {
        namespace B = aao::behavior;
        static const std::vector<Rule> table = {
            {B::HsRooms, {{B::ScEnabled}}},
            {B::HsRooms, {{B::PlcHeartCentred}}},
            {B::HsRooms, {{B::PlcValidatePlots}}},
            {B::HsRooms, {{B::ReRoomPlanning}}},
            {B::HsRooms, {{B::ReRoomTileBuild}}},
            {B::HsRooms, {{B::ReRoomSelection}}},
            {B::HsEliteLayouts, {{B::HsRooms}}},
            {B::HsEliteLayouts, {{B::ElEnabled}}},
            {B::HsKeepMana, {{B::SacEnabled}}},
            {B::HsKeepManaSpells, {{B::HsKeepMana}}},
            {B::HsKeepManaSpells, {{B::ReBattleStep}}},
            {B::HsWizardsAfterResearch, {{B::SacEnabled}}},
            {B::HsExchangesBeforeTraining, {{B::SacEnabled}}},
            {B::HsTrainAfterSpells, {{B::ReTrainingMoves}}},
            {B::HsTrainAfterSpells, {{B::TrnCombatPitFirst}}},
            {B::HsClaimFirst, {{B::IlEnabled}}},
            {B::HsSpreadOut, {{B::IlEnabled}}},
            {B::HsRouteImps, {{B::IlEnabled}}},
            {B::HsPortalRouteImps, {{B::IlEnabled}}},
            {B::HsRouteMiners, {{B::IlEnabled}}},
            {B::HsPayableRoutes, {{B::RtPlanner}}},
            {B::HsSellForBridges, {{B::ConFreeRoomTiles, 0}}},
            {B::HsGuardedByStrength, {{B::ExpGuardedObjectives}}},
            {B::HsHealReserve, {{B::ReBattleStep}}},
            {B::HsAttackReserve, {{B::ReBattleStep}}},
            {B::HsDevicesLevel, {{B::ExpGuardedObjectives}}},
            {B::HsDangerPercent, {{B::ExpGuardedObjectives}}},
            {B::HsUrgentPercent, {{B::ExpGuardedObjectives}}},
        };
        return table;
    }
    inline const std::vector<Replacement> &hardReplacementRules() {
        namespace B = aao::behavior;
        static const std::vector<Replacement> table = {
            {B::HsRooms, B::ScPrepareRoom},
            {B::HsRooms, B::ScPrepareMinimumImps},
            {B::HsRooms, B::ScPreparePassageTiles},
            {B::HsRooms, B::ScPrepareWithinTicks},
            {B::HsRooms, B::ScLoanAfterTicks},
            {B::HsRooms, B::ScLoanMinimumImps},
            {B::HsRooms, B::UpExpandUndersized},
            {B::HsRooms, B::UpRequiredRooms},
            {B::HsRooms, B::UpPreferCombatPit},
            {B::HsRooms, B::UpRequiredWaitTicks},
            {B::HsGuardedStrengthOnly, B::ExpGuardedMinCreatures},
            {B::HsGuardedStrengthOnly, B::ExpGuardedMinAverageLevel},
            // With the strength alone deciding, the level for devices and the share of the danger change no verdict.
            {B::HsGuardedStrengthOnly, B::HsDevicesLevel},
            {B::HsGuardedStrengthOnly, B::HsDangerPercent},
        };
        return table;
    }

    // The switch a detail belongs to: the `enabled` of its own section or of the nearest one above it, unless a row says
    // otherwise (Count: none). While that switch is off the detail rests with it.
    struct Detail {
        Id detail, owner;
    };
    inline const std::vector<Detail> &detailRows() {
        namespace B = aao::behavior;
        static const std::vector<Detail> table = {
            {B::ScPrepareRoom, B::ScParkRooms}, {B::ScPrepareMinimumImps, B::ScPrepareRoom},
            {B::ScPreparePassageTiles, B::ScPrepareRoom}, {B::ScPrepareWithinTicks, B::ScPrepareRoom},
            {B::AdvLevelGrantToLevel, B::AdvLevelGrant}, {B::LtNearHeartDistance, B::Count},
            {B::PlcPlotStallTicks, B::PlcValidatePlots}, {B::PlcFarConnectionTiles, B::PlcFullSizeSites},
            {B::NrHeartRing, B::NrWorkshop}, {B::NrMaximumTiles, B::NrHeartRing},
            {B::UpQuietTicks, B::UpRestoreDamaged}, {B::UpRequiredRooms, B::UpExpandUndersized},
            {B::UpPreferCombatPit, B::UpExpandUndersized}, {B::UpRequiredWaitTicks, B::UpExpandUndersized},
            {B::ExpYieldAfterWall, B::ExpYieldTicks}, {B::ExpGoldRouteYields, B::ExpYieldTicks}, {B::ExpStage1All, B::ExpStagedPortals},
            {B::ExpStage1Any2, B::ExpStagedPortals}, {B::ExpStage1Any3, B::ExpStagedPortals},
            {B::ExpStage2All, B::ExpStagedPortals}, {B::ExpStage2Any2, B::ExpStagedPortals},
            {B::ExpStage2Any3, B::ExpStagedPortals}, {B::ExpStage3All, B::ExpStagedPortals},
            {B::ExpStage3Any2, B::ExpStagedPortals}, {B::ExpStage3Any3, B::ExpStagedPortals},
            {B::RtTileLength, B::RtPlanner}, {B::RtPassageDetour, B::RtPlanner}, {B::RtOpenGround, B::RtPlanner},
            {B::RtEarth, B::RtPlanner}, {B::RtGold, B::RtPlanner}, {B::RtWaterBridge, B::RtPlanner},
            {B::RtLavaBridge, B::RtPlanner}, {B::RtHostileFloor, B::RtPlanner}, {B::RtHostileDoor, B::RtPlanner},
            {B::RtHostileWall, B::RtPlanner}, {B::RtGuardedTile, B::RtPlanner}, {B::RtGuardReachTiles, B::RtPlanner},
            {B::RtBend, B::RtPlanner}, {B::RtBesideOwnFloor, B::RtPlanner}, {B::DevDropInSight, B::DevRemoval},
            {B::DevThreatenedTile, B::DevAvoid}, {B::DevDropSteps, B::DevRemoval},
            {B::DevApproachPatienceTicks, B::DevRemoval}, {B::DevLastResortCalls, B::DevRemoval},
            {B::ArmyNoFrontlineTicks, B::ArmyDropInSight}, {B::GuardedGuardSteps, B::ExpGuardedObjectives},
            {B::IlMinimumWorkTicks, B::IlRealCapacity}, {B::TrRedropTicks, B::TrReturnHealthPercent},
            {B::AtkPrimaryUnreachableTicks, B::AtkPrimaryOpponent}, {B::AtkRouteHeroLand, B::AtkRoutePlanner},
            {B::AtkPlanResumedTunnels, B::AtkRoutePlanner}, {B::ArmyContactRetryTicks, B::ArmyContactLimitTicks},
            {B::ArmyHandRedeployTicks, B::ArmyWithoutCall}, {B::RetAfterLosses, B::RetEnabled},
            {B::RetHoldTicks, B::RetEnabled}, {B::RetLimitTicks, B::RetEnabled},
            {B::ArmyReturnLimitTicks, B::ArmyReturn}, {B::AfGuardedStrengthOnly, B::AfGuardedByStrength},
            {B::DefHomeRadiusTiles, B::AtkPrimaryOpponent}, {B::GrHeartDistance, B::GrStrategicPlacement},
            {B::GrSupportLairTiles, B::GrStrategicPlacement}, {B::GrSupportHatcheryTiles, B::GrStrategicPlacement},
            {B::GrSupportDistance, B::GrStrategicPlacement}, {B::GrSiteDistance, B::GrStrategicPlacement},
            {B::GrConnectionTiles, B::GrStrategicPlacement}, {B::GrSharedApproachValue, B::GrStrategicPlacement},
            {B::GrDepthCost, B::GrStrategicPlacement}, {B::GrNarrowValue, B::GrStrategicPlacement},
            {B::GrCrossingValue, B::GrStrategicPlacement}, {B::GrCheckIntervalTicks, B::GrStrategicPlacement},
            {B::PrisKillUnwanted, B::PrisConversionPriorities}, {B::PrisHeroVeryHigh, B::PrisConversionPriorities},
            {B::PrisHeroHigh, B::PrisConversionPriorities}, {B::PrisHeroMedium, B::PrisConversionPriorities},
            {B::PrisHeroLow, B::PrisConversionPriorities}, {B::PrisHeroMinimal, B::PrisConversionPriorities},
            {B::PrisHeroDoNotConvert, B::PrisConversionPriorities},
            {B::PrisKeeperVeryHigh, B::PrisConversionPriorities}, {B::PrisKeeperHigh, B::PrisConversionPriorities},
            {B::PrisKeeperMedium, B::PrisConversionPriorities}, {B::PrisKeeperLow, B::PrisConversionPriorities},
            {B::PrisKeeperMinimal, B::PrisConversionPriorities},
            {B::PrisKeeperDoNotConvert, B::PrisConversionPriorities},
            {B::PrisHealBelowHealthPercent, B::PrisHealTortured}, {B::PrisHealManaReserve, B::PrisHealTortured},
            {B::PrisHealRepeatTicks, B::PrisHealTortured},
            {B::HsLayoutsAfter, B::HsEliteLayouts}, {B::HsRecruitPlaces, B::HsGrowByNeed}, {B::HsRecruits, B::HsGrowByNeed},
            {B::HsPitTilesPerFighter, B::HsGrowByNeed}, {B::HsCombatPitMaximum, B::HsGrowByNeed},
             {B::HsCreaturesPerHatcheryTile, B::HsGrowByNeed},
            {B::HsSecondaryLevel, B::HsSecondaryFighters}, {B::HsKeepManaImps, B::HsKeepMana}, {B::HsKeepManaFor, B::HsKeepMana},
            {B::HsKeepManaSpells, B::HsKeepMana}, {B::HsKeepManaTicks, B::HsKeepMana},
            {B::HsWizardSpells, B::HsWizardsAfterResearch}, {B::HsReservedCreatures, B::HsExchangesBeforeTraining},
            {B::HsReserveLimitTicks, B::HsExchangesBeforeTraining}, {B::HsExchangeIntervalTicks, B::HsExchangesBeforeTraining},
            {B::HsResearchersKept, B::HsTrainAfterSpells}, {B::HsReachablePercent, B::HsReserve}, {B::HsPaydayPercent, B::HsReserve},
            {B::HsGoldReachTiles, B::HsReserve}, {B::HsSellRooms, B::HsSellForBridges},
            {B::HsGuardedPortalPercent, B::HsGuardedByStrength}, {B::HsGuardedGoldPercent, B::HsGuardedByStrength},
            {B::HsGuardedOtherPercent, B::HsGuardedByStrength}, {B::HsGuardedKeepPercent, B::HsGuardedByStrength},
            {B::HsGuardedStrengthOnly, B::HsGuardedByStrength},
            // The numbers of the rooms' growth, of the patterns and of the gold.
            {B::HsRmLayoutRetry, B::HsEliteLayouts}, {B::HsRmHatcheryStep, B::HsGrowByNeed}, {B::HsRmPitStep, B::HsGrowByNeed},
            {B::HsRmLibraryStep, B::HsGrowByNeed}, {B::HsRmTempleStep, B::HsGrowByNeed}, {B::HsRmRecruitStep, B::HsGrowByNeed},
            {B::HsGoldPayWait, B::HsPayableRoutes}, {B::HsUrgentPercent, B::Count}, {B::HsHandPause, B::Count},
            {B::HsRmLayoutReuse, B::HsEliteLayouts}, {B::HsRmLayoutFirst, B::HsEliteLayouts}, {B::HsGoldBridgePatience, B::HsSellForBridges},
            {B::HsGoldMineReach, B::HsRooms}, {B::HsGoldMineBatch, B::HsRooms}, {B::HsGoldMineTicks, B::HsRooms},
            {B::HsOffRecovery, B::Count}, {B::HsOffHandGoesOn, B::Count}, {B::HsOffAttackTurn, B::Count},
            {B::HsOffRecoveryMode, B::Count}, {B::HsOffRecoveryMinimum, B::HsOffRecoveryMode},
            {B::HsOffRecoveryReassess, B::HsOffRecoveryMode}, {B::HsOffRecoveryStrength, B::HsOffRecoveryMode},
            {B::HsOffRecoveryGain, B::HsOffRecoveryMode},
            {B::HsOffHomeFighters, B::Count}, {B::HsOffHomePercent, B::Count}, {B::HsOffHomeHold, B::Count},
            {B::HsSchEvery, B::Count}, {B::HsSchReserved, B::Count}, {B::HsSchOperations, B::Count},
            // Create Gold: the common reserve and every number of [hard_strategy.create_gold] rest with the switch.
            {B::SplCreateGoldReserve, B::SplCreateGold}, {B::HsCgThreshold, B::SplCreateGold}, {B::HsCgMinimumMana, B::SplCreateGold},
            {B::HsCgIntervalTicks, B::SplCreateGold}, {B::HsCgPolicy, B::SplCreateGold}, {B::HsCgBeforeExchanges, B::SplCreateGold},
            {B::HsCgBeforeImps, B::SplCreateGold}, {B::HsCgBeforeBattle, B::SplCreateGold}, {B::HsCgIncomeTicks, B::SplCreateGold},
            {B::HsCgExpectedTicks, B::SplCreateGold}, {B::HsCgMaximumIncome, B::SplCreateGold}, {B::HsCgFirstBelow, B::SplCreateGold},
        };
        return table;
    }
    // What of a configuration is asked for and does nothing, for the game's record and the tests. `asked`: the value the keeper
    // would use is not 0 (a switch that is on natively counts while the file does not turn it off).
    struct IdleSetting {
        Id setting, need; // need: the first setting it lacks (off, or idle itself); or the one that takes its place
        bool replaced;
    };
    Id detailOwner(Id id);
    inline bool settingAsked(const Config &config, Id id) { return config.valueOr(id, descriptors[id].stock) != 0; }
    inline bool settingWorks(const Config &config, Id id, Id *lacks = nullptr, unsigned depth = 0) {
        if (!settingAsked(config, id) || depth > 16) return false;
        for (const auto *const rules : {&requirementRules(), &hardRequirementRules()})
            for (const Rule &rule : *rules) {
                if (rule.setting != id) continue;
                bool met = false;
                for (const Way &way : rule.ways)
                    for (int other = way.first; other <= way.end() && !met; ++other) {
                        const Id need = Id(other);
                        if (way.atLeast == 0) met = !settingAsked(config, need);
                        else met = settingAsked(config, need) && config.valueOr(need, descriptors[need].stock) >= way.atLeast &&
                                (detailOwner(need) == id || settingWorks(config, need, nullptr, depth + 1));
                    }
                if (met) continue;
                if (lacks) *lacks = rule.ways.front().first;
                return false;
            }
        return true;
    }
    // The settings the file names (not "native") that are asked for and idle: a need is not met, the switch they are a detail
    // of is off, or another setting has taken their place.
    inline std::vector<IdleSetting> idleSettings(const Config &config) {
        std::vector<IdleSetting> idle;
        for (const Descriptor &entry : descriptors) {
            const Id id = entry.id;
            if (!config.explicitlySet(id) || !settingAsked(config, id)) continue;
            Id need = Count;
            if (!settingWorks(config, id, &need)) {
                idle.push_back({id, need, false});
                continue;
            }
            bool rests = false;
            unsigned steps = 0;
            for (Id owner = detailOwner(id); owner != Count && steps < 8 && !rests; owner = detailOwner(owner), ++steps)
                if (!settingAsked(config, owner) || !settingWorks(config, owner)) {
                    idle.push_back({id, owner, false});
                    rests = true;
                }
            if (rests) continue;
            for (const auto *const rules : {&replacementRules(), &hardReplacementRules()})
                for (const Replacement &row : *rules)
                    if (row.replaced == id && !rests && (row.whileIdle ? settingAsked(config, row.by) : settingWorks(config, row.by))) {
                        idle.push_back({id, row.by, true});
                        rests = true;
                    }
        }
        return idle;
    }

    inline Id detailOwner(Id id) {
        for (const auto &row : detailRows())
            if (row.detail == id) return row.owner;
        std::string_view section = descriptors[id].section;
        while (!section.empty()) {
            for (const auto &entry : descriptors)
                if (entry.id != id && section == entry.section && std::string_view(entry.key) == "enabled") return entry.id;
            const auto dot = section.rfind('.');
            section = dot == std::string_view::npos ? std::string_view{} : section.substr(0, dot);
        }
        return Count;
    }
}

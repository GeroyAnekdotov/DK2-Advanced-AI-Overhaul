// Created and maintained by GeroyAnekdotov.
// Copyright (c) 2026 GeroyAnekdotov.
// AAO (Native Foundation): the configured native keeper.
//
// The decisions of the keeper are the original DK2 1.7 computer player's: the reconstructed tick in
// Flame/src/dk2/MyComputerPlayer.cpp and the original sub-handlers in the EXE. This module decides nothing. It reads
// AAO_Behavior.toml (behavior_config.h) at every match start and hands the configured values to the native code:
//   - profile fields are written once, when the configured keeper first ticks in the match;
//   - the tick's constants and calls are returned as a TickPolicy;
//   - the room area per room type is set around the two native readers by RoomAreaScope;
//   - the first reconstructed functions (room selection, room planning, room site selection, gold search) run as the
//     original machine code or as its C++ reconstruction (native_ai_reconstruction.cpp), whichever the policy names;
//   - the [economy] corrections (economic_stability.h) act around three of those calls and at one call
//     of the tick; this module only hands them the keeper and the policy.
// Every other computer keeper, and every mode other than Active, gets the stock policy and is never written to.
//
// AAO plays any number of keepers of a match (designateKeepers): those the player gave an AAO profile
// in the Skirmish lobby (lobby_keepers.h), the launcher's designated keeper, and in a loaded game those the save marks.
// Each has its own profile (aao_profiles.h), whose configuration is read at the match start; what a keeper remembers,
// plans and spends is its own as well, also between keepers of one profile.

#include "aao_core.h"
#include "ai_diagnostics.h"
#include "behavior_config.h"
#include "setting_requirements.h"
#include "diagnostic_room_names.h"
#include "diagnostic_scene_objects.h"
#include "aao_profiles.h"
#include "ai_vs_ai.h"
#include "lobby_keepers.h"
#include "spell_prisoner_diagnostics.h"
#include "strategy_view.h"
#include "native_ai_model.h"
#include "work_facts.h"

#include <algorithm>
#include <array>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <string>
#include <Windows.h>
#include <dk2/CWorld.h>
#include <dk2/MyComputerPlayer.h>
#include <dk2/computer_player_flags.h>
#include <dk2/entities/CPlayer.h>
#include <dk2/resources/MyResources.h>
#include <dk2_globals.h>

using namespace aao;
namespace behavior = aao::behavior;

namespace {
    constexpr int skirmishMode = 2;
    constexpr unsigned keeperSlots = 10;

    enum class ConfigStatus { NotRead, Loaded, Missing, Unreadable, Rejected };

    const char *statusName(ConfigStatus status) {
        switch (status) {
            case ConfigStatus::Loaded: return "loaded";
            case ConfigStatus::Missing: return "missing";
            case ConfigStatus::Unreadable: return "unreadable";
            case ConfigStatus::Rejected: return "rejected";
            case ConfigStatus::NotRead: break;
        }
        return "not_read";
    }

    struct KeeperRecord {
        bool seen = false;   // the loaded profile was recorded this match
        bool active = false; // the configuration is applied to this keeper
        // The last room area resolution recorded, so one record is written per change and not per tick.
        int areaSite = -1;
        unsigned areaToken = 0, areaValue = 0;
        // Calls of the reconstructed call sites this match (NATIVE_AI_FUNCTION), indexed by PilotSite.
        std::array<unsigned, 21> pilotCalls{};
    };

    // The behaviour configuration of one profile, as read at the match start.
    struct ProfileConfiguration {
        ConfigStatus status = ConfigStatus::NotRead;
        behavior::Config config;
        std::vector<std::string> errors;
        std::vector<behavior::Problem> problems; // the same errors in their parts
        unsigned rejections = 0;                 // all of them, those beyond the kept ones included
        unsigned entries = 0;
        // The launcher's -Reconstruction NATIVE for this run (DK2_AAO_RECONSTRUCTION=NATIVE): every [reconstruction]
        // entry of a valid file is treated as not set. A test switch for the A/B match comparison, not a setting.
        bool reconstructionOverride = false;
        std::wstring path;
        bool fromDefault = false; // the profile's own file is missing, its supplied default was read
        bool fromLegacy = false, legacyRejected = false; // the file of the earlier name (aao_profiles.h)
        TickPolicy configured;
        bool anyRoomArea = false;
        bool noticeShown = false; // the message about an unusable file, once per match
    };

    struct State {
        bool supportedMatch = false;
        std::array<ProfileConfiguration, profiles::count> configurations;
        // The profile AAO plays each logical keeper with (index of profiles::table), or profiles::none.
        std::array<int, keeperSlots> profile = [] {
            std::array<int, keeperSlots> none{};
            none.fill(profiles::none);
            return none;
        }();
        const char *source = "none"; // where they were named: lobby, launcher, save
        bool fromSave = false;       // the running match was loaded from a save (designateKeepers)
        std::array<KeeperRecord, keeperSlots> keepers{};
    };

    State state;
    // The original computer player, with the one guard every keeper has: a passage that ends in a gem seam does not hang the game.
    const TickPolicy stockPolicy = [] {
        TickPolicy policy;
        policy.reconstruction.endlessWalkGuard = true;
        return policy;
    }();

    uint32_t designatedKeepers() {
        uint32_t keepers = 0;
        for (unsigned number = 0; number < keeperSlots; ++number)
            if (state.profile[number] != profiles::none) keepers |= 1u << number;
        return keepers;
    }
    // The configuration of a keeper AAO plays. Any other keeper has none; the callers ask only for a designated one.
    ProfileConfiguration &configurationOf(const dk2::MyComputerPlayer &cp) {
        const int profile = state.profile[unsigned(cp.cplayer->playerNumber)];
        return state.configurations[profile == profiles::none ? profiles::defaultProfile : unsigned(profile)];
    }

    // How the game was started. Menu: without DK2_AAO_ROOM_MODE, the lobby alone names the AAO keepers.
    enum class Launch { Menu, Off, Shadow, Active };
    Launch launch() {
        static const auto mode = [] {
            wchar_t value[24]{};
            const auto length = GetEnvironmentVariableW(L"DK2_AAO_ROOM_MODE", value, DWORD(std::size(value)));
            if (!length) return Launch::Menu;
            if (length < std::size(value)) {
                if (_wcsicmp(value, L"ACTIVE") == 0) return Launch::Active;
                if (_wcsicmp(value, L"SHADOW") == 0) return Launch::Shadow;
                if (_wcsicmp(value, L"MENU") == 0) return Launch::Menu;
            }
            return Launch::Off;
        }();
        return mode;
    }

    // The mark of an AAO keeper in a saved game. The save holds the computer player's 0x4F9 bytes as they are
    // (004F8710, 004F86B0); the profile byte +0x4D6 ("flexibility") is written by the two profile loaders, is 0 in
    // every profile and is read by no decision, only by the network checksum 005039F0 and the dump 00503F50
    // (docs/DK2_NATIVE_AI_PROFILES.md). So the format does not change and the original game loads the save.
    // It names the keeper's AAO profile (profiles::markOf).
    void readSaveMarks() {
        auto &world = dk2::CWorld_instance;
        aao::SceneTags seen;
        for (unsigned tag = world.playerList.allocatedList; tag;) {
            const auto *player = aao::sceneObject<dk2::CPlayer>(tag, seen);
            if (!player || player->plist != &world.playerList) break;
            tag = player->nextIdx;
            if (player->computerPlayerOn && player->pComputerPlayer && unsigned(player->playerNumber) < keeperSlots)
                state.profile[unsigned(player->playerNumber)] = profiles::fromMark(player->pComputerPlayer->flexibility);
        }
    }

    // The profile's file: in the folder AAO beside the game executable when it is there (the layout of the release,
    // tools/Build-Release.ps1), else beside the executable (a prepared development build, which has no such folder).
    // DK2_AAO_BEHAVIOR names another file for the launcher's profile, for a single run (tests).
    // The file DK2_AAO_BEHAVIOR names, "" when none.
    std::wstring environmentBehaviorPath() {
        wchar_t value[1024]{};
        const auto length = GetEnvironmentVariableW(L"DK2_AAO_BEHAVIOR", value, DWORD(std::size(value)));
        return length && length < std::size(value) ? std::wstring(value, length) : std::wstring();
    }

    std::wstring configurationPath(unsigned profile) {
        const std::wstring file = profiles::table[profile].file;
        if (const std::wstring named = environmentBehaviorPath(); profile == aao::launcherProfile() && !named.empty())
            return named;
        wchar_t module[1024]{};
        const auto size = GetModuleFileNameW(nullptr, module, DWORD(std::size(module)));
        if (!size || size >= std::size(module)) return file;
        std::wstring path(module, size);
        const auto slash = path.find_last_of(L"\\/");
        path.resize(slash == std::wstring::npos ? 0 : slash + 1);
#ifdef AAO_FLAME_MODULE
        // A module of the Flame Mod Loader: the player's file is in the settings folder of the mod.
        return path + L"flame\\settings\\aao\\" + file;
#endif
        const std::wstring folder = path + L"AAO";
        const DWORD attributes = GetFileAttributesW(folder.c_str());
        if (attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY)) return folder + L"\\" + file;
        return path + file;
    }

    // DK2_AAO_RECONSTRUCTION=NATIVE (tools/Run-Game.cmd -Reconstruction NATIVE): run B of the A/B match
    // comparison, which must differ from run A only in [reconstruction], without editing the file.
    bool reconstructionOverrideRequested() {
        wchar_t value[16]{};
        const auto length = GetEnvironmentVariableW(L"DK2_AAO_RECONSTRUCTION", value, DWORD(std::size(value)));
        return length && length < std::size(value) && _wcsicmp(value, L"NATIVE") == 0;
    }

    void readConfiguration(unsigned profile) {
        auto &own = state.configurations[profile];
        own.config = {};
        own.errors.clear();
        own.problems.clear();
        own.rejections = 0;
        own.entries = 0;
        own.configured = {};
        own.anyRoomArea = false;
        own.reconstructionOverride = reconstructionOverrideRequested();
        own.fromDefault = false;
        own.path = configurationPath(profile);
        std::string text;
        // AAO - Normal's file had another name before 0.9.7 (profiles::Profile::legacyFile). Until the launcher has
        // carried it into the present name, the old file is read, if this version accepts it as it is; an old file with
        // retired entries is left to the launcher, and the supplied default is read (legacyRejected).
        own.fromLegacy = own.legacyRejected = false;
        if (const wchar_t *const legacy = profiles::table[profile].legacyFile;
            legacy && GetFileAttributesW(own.path.c_str()) == INVALID_FILE_ATTRIBUTES &&
            own.path != environmentBehaviorPath()) {
            const auto slash = own.path.find_last_of(L"\\/");
            const std::wstring earlier = own.path.substr(0, slash == std::wstring::npos ? 0 : slash + 1) + legacy;
            std::string bytes;
            if (behavior::readFile(earlier.c_str(), bytes)) {
                own.fromLegacy = behavior::parse(bytes).ok();
                own.legacyRejected = !own.fromLegacy;
                if (own.fromLegacy) own.path = earlier;
            }
        }
        // A release archive holds only the supplied default of each profile (AAO_Behavior_Normal.default.toml
        // beside AAO_Behavior_Normal.toml), so that extracting an update never replaces the player's settings; the
        // configuration manager makes the profile's own file from it when the player first opens the profile. Until
        // then the default is read. A file named by DK2_AAO_BEHAVIOR has no such fallback.
        if (GetFileAttributesW(own.path.c_str()) == INVALID_FILE_ATTRIBUTES && own.path.size() > 5 &&
            _wcsicmp(own.path.c_str() + own.path.size() - 5, L".toml") == 0 &&
            own.path.find(L".default.toml") == std::wstring::npos && own.path != environmentBehaviorPath()) {
            std::wstring fallback = own.path.substr(0, own.path.size() - 5) + L".default.toml";
#ifdef AAO_FLAME_MODULE
            // The supplied defaults belong to the mod's package, which puts them into <game>\\AAO.
            if (const auto settings = fallback.rfind(L"flame\\settings\\aao\\"); settings != std::wstring::npos)
                fallback.replace(settings, std::wcslen(L"flame\\settings\\aao\\"), L"AAO\\");
#endif
            if (GetFileAttributesW(fallback.c_str()) != INVALID_FILE_ATTRIBUTES) {
                own.path = fallback;
                own.fromDefault = true;
            }
        }
        if (GetFileAttributesW(own.path.c_str()) == INVALID_FILE_ATTRIBUTES) {
            own.status = ConfigStatus::Missing;
            return;
        }
        if (!behavior::readFile(own.path.c_str(), text)) {
            own.status = ConfigStatus::Unreadable;
            return;
        }
        auto parsed = behavior::parse(text);
        own.entries = parsed.entries;
        if (!parsed.ok()) {
            own.status = ConfigStatus::Rejected;
            own.errors = std::move(parsed.errors);
            own.problems = std::move(parsed.problems);
            own.rejections = parsed.rejections;
            return;
        }
        own.status = ConfigStatus::Loaded;
        own.config = parsed.config;
        if (own.reconstructionOverride) own.config.clearReconstruction();
        const auto &config = own.config;
        auto &policy = own.configured;
        policy.taskTimeoutTicks = config.valueOr(behavior::TaskTimeoutTicks, stockPolicy.taskTimeoutTicks);
        policy.trainingReviewChance =
            unsigned(config.valueOr(behavior::TrainingReviewChance, int(stockPolicy.trainingReviewChance)));
        policy.defensiveReviewChance =
            unsigned(config.valueOr(behavior::DefensiveReviewChance, int(stockPolicy.defensiveReviewChance)));
        policy.roomPlanning = config.enabled(behavior::FnRoomPlanning);
        policy.goldSearch = config.enabled(behavior::FnGoldSearch);
        policy.impCreation = config.enabled(behavior::FnImpCreation);
        policy.readinessAndTraining = config.enabled(behavior::FnReadinessAndTraining);
        policy.specials = config.enabled(behavior::FnSpecials);
        policy.prisoners = config.enabled(behavior::FnPrisoners);
        policy.research = config.enabled(behavior::FnResearch);
        policy.offensivePlanning = config.enabled(behavior::FnOffensivePlanning);
        policy.defensivePlacement = config.enabled(behavior::FnDefensivePlacement);
        policy.sightOfEvil = config.enabled(behavior::FnSightOfEvil);
        policy.slap = config.enabled(behavior::FnSlap);
        policy.reconstruction.makeHappy = config.enabled(behavior::FnMakeHappy);
        policy.reconstruction.roomSelection = config.reconstructed(behavior::ReRoomSelection);
        policy.reconstruction.roomPlanning = config.reconstructed(behavior::ReRoomPlanning);
        policy.reconstruction.roomSiteSelection = config.reconstructed(behavior::ReRoomSiteSelection);
        policy.reconstruction.goldSearch = config.reconstructed(behavior::ReGoldSearch);
        policy.reconstruction.roomPlotDig = config.reconstructed(behavior::ReRoomPlotDig);
        policy.reconstruction.roomTileBuild = config.reconstructed(behavior::ReRoomTileBuild);
        policy.reconstruction.roomExpansion = config.reconstructed(behavior::ReRoomExpansion);
        policy.reconstruction.claimRouteTile = config.reconstructed(behavior::ReClaimRouteTile);
        policy.reconstruction.messageHandling = config.reconstructed(behavior::ReMessageHandling);
        policy.reconstruction.goldUntag = config.reconstructed(behavior::ReGoldUntag);
        policy.reconstruction.goldRouteStart = config.reconstructed(behavior::ReGoldRouteStart);
        policy.reconstruction.goldSeamDig = config.reconstructed(behavior::ReGoldSeamDig);
        policy.reconstruction.goldDepositScan = config.reconstructed(behavior::ReGoldDepositScan);
        policy.reconstruction.routeDig = config.reconstructed(behavior::ReRouteDig);
        policy.reconstruction.enemyLandTest = config.reconstructed(behavior::ReEnemyLandTest);
        policy.reconstruction.endlessWalkGuard = true; // as for the original computer player, whatever the profile
        policy.reconstruction.armyReadiness = config.reconstructed(behavior::ReArmyReadiness);
        policy.reconstruction.trainingMoves = config.reconstructed(behavior::ReTrainingMoves);
        policy.reconstruction.jobMoves = config.reconstructed(behavior::ReJobMoves);
        policy.reconstruction.researchJobTest = config.reconstructed(behavior::ReResearchJobTest);
        policy.reconstruction.trainingJobTest = config.reconstructed(behavior::ReTrainingJobTest);
        policy.reconstruction.researcherRoom = config.reconstructed(behavior::ReResearcherRoom);
        policy.reconstruction.angryCreatureDisposal = config.reconstructed(behavior::ReAngryCreatureDisposal);
        policy.reconstruction.specialActivation = config.reconstructed(behavior::ReSpecialActivation);
        policy.reconstruction.prisonerMoves = config.reconstructed(behavior::RePrisonerMoves);
        policy.reconstruction.woundedRetreat = config.reconstructed(behavior::ReWoundedRetreat);
        policy.reconstruction.attackManagement = config.reconstructed(behavior::ReAttackManagement);
        policy.reconstruction.attackFront = config.reconstructed(behavior::ReAttackFront);
        policy.reconstruction.callToArmsRemoval = config.reconstructed(behavior::ReCallToArmsRemoval);
        policy.reconstruction.attackPlanning = config.reconstructed(behavior::ReAttackPlanning);
        policy.reconstruction.furthestRoom = config.reconstructed(behavior::ReFurthestRoom);
        policy.reconstruction.tilePosition = config.reconstructed(behavior::ReTilePosition);
        policy.reconstruction.levelThreat = config.reconstructed(behavior::ReLevelThreat);
        policy.reconstruction.localStrength = config.reconstructed(behavior::ReLocalStrength);
        policy.reconstruction.positionThreat = config.reconstructed(behavior::RePositionThreat);
        policy.reconstruction.roomThreat = config.reconstructed(behavior::ReRoomThreat);
        policy.reconstruction.battleStep = config.reconstructed(behavior::ReBattleStep);
        // A behaviour control inside reconstructed code (it acts only while army_readiness is reconstructed).
        policy.reconstruction.levelGrant = config.enabled(behavior::AdvLevelGrant);
        // The policy branches of the gold economy, the construction and the room requests inside the reconstructed
        // functions. Each acts only while its function runs as its reconstruction.
        policy.economy.failedGoldRoute = config.corrected(behavior::EcoFailedGoldRoute);
        policy.economy.seamAccessCheck = config.corrected(behavior::EcoGoldSeamAccessCheck);
        policy.economy.stallReleaseTicks = config.correctionTicks(behavior::EcoGoldStallReleaseTicks);
        policy.economy.failedDepositRetryTicks = config.correctionTicks(behavior::EcoFailedDepositRetryTicks);
        auto &use = policy.reconstruction;
        use.goldRouteFailure = policy.economy.failedGoldRoute;
        use.goldSeamAccessCheck = policy.economy.seamAccessCheck;
        use.failedGoldSites = policy.economy.failedDepositRetryTicks > 0;
        use.reportPriceBlock = policy.economy.stallReleaseTicks > 0;
        use.initialTilesPercent = unsigned(config.valueOr(behavior::ConInitialTilesPercent, 100));
        use.freeRoomTiles = config.enabled(behavior::ConFreeRoomTiles);
        // A policy branch of the reconstructed selection; the fitted Treasury is planned by the reconstructed planning.
        use.storageRecovery = config.policySwitch(behavior::ConStorageRecovery) && use.roomSelection && use.roomPlanning;
        use.creatureRequestRooms = config.roomList(behavior::PriAllowedCreatureRequests, recon::allRooms);
        use.expansionRequestRooms = config.roomList(behavior::PriAllowedExpansionRequests, recon::allRooms);
        use.basicRooms = config.roomList(behavior::PriBasicRooms, 0);
        use.capacityUntagRooms = config.roomList(behavior::EcoCapacityRequestGoldUntag, recon::allRooms);
        // The Combat Pit preference of the training moves 004FF5C0.
        use.combatPitFirst = config.policySwitch(behavior::TrnCombatPitFirst);
        use.pitPairing = config.policySwitch(behavior::TrnPitPairs) && use.trainingMoves;
        // The scattered finite gold. The batch gate and the skip of marked seams and tiles need the gold
        // search, the deposit scan and the seam dig reconstructed (a native seam dig would hand a marked tile to the
        // action handler again); without them the entry stays native.
        const bool goldPath = use.goldSearch && use.goldDepositScan && use.goldSeamDig && use.roomPlanning;
        use.goldMarkBatchTiles = goldPath ? unsigned(config.policyValue(behavior::EcoGoldMarkBatchTiles)) : 0;
        use.depositSizeWeight = unsigned(config.policyValue(behavior::EcoDepositSizeWeight));
        use.miningRadius = unsigned(config.policyValue(behavior::EcoMiningAreaRadius));
        use.seamTilesPerAction = unsigned(config.policyValue(behavior::EcoSeamTilesPerAction));
        use.connectingEarthTiles = unsigned(config.policyValue(behavior::EcoConnectingEarthTiles));
        use.routeDigAhead = unsigned(config.policyValue(behavior::EcoRouteDigAhead));
        // The expansion step owns the Portal path of the reconstructed room planning and
        // classifies the ends of its routes in the reconstructed route dig; without both it stays off.
        const auto &objectives = config[behavior::ExpObjectives];
        use.expansion = objectives.set && objectives.value > 0 && use.roomPlanning && use.routeDig;
        use.objectiveCount = use.expansion ? uint8_t(objectives.value < 6 ? objectives.value : 6) : 0;
        for (unsigned i = 0; i < use.objectiveCount; ++i) use.objectives[i] = objectives.rooms[i];
        // [expansion.priority]: a rank per objective; 0 (native) is its position in the list.
        static constexpr behavior::Id rankEntries[7] = {behavior::Count, behavior::PrPortal, behavior::PrInfiniteGold,
            behavior::PrFiniteGold, behavior::PrManaVault, behavior::PrNeutralCreature, behavior::PrMagicItem};
        for (unsigned kind = 1; kind < 7; ++kind)
            use.objectiveRank[kind] = uint8_t(config.policyValue(rankEntries[kind]));
        use.neutralCreatureMaxDistance = unsigned(config.policyValue(behavior::ExpNeutralCreatureMaxDistance));
        use.magicItemMaxDistance = unsigned(config.policyValue(behavior::ExpMagicItemMaxDistance));
        use.expansionCheckTicks = unsigned(config.policyValue(behavior::ExpCheckIntervalTicks));
        use.portalMaxDistance = unsigned(config.policyValue(behavior::ExpPortalMaxDistance));
        use.infiniteGoldMaxDistance = unsigned(config.policyValue(behavior::ExpInfiniteGoldMaxDistance));
        use.infiniteGoldDeposits = unsigned(config.policyValue(behavior::ExpInfiniteGoldDeposits));
        use.manaVaultMaxDistance = unsigned(config.policyValue(behavior::ExpManaVaultMaxDistance));
        use.expansionRetryTicks = unsigned(config.policyValue(behavior::ExpRetryTicks));
        use.expansionStallTicks = unsigned(config.policyValue(behavior::ExpStallTicks));
        // Room planning gets a turn of the one task slot while an objective's route is long.
        use.expansionYieldTicks = unsigned(config.policyValue(behavior::ExpYieldTicks));
        use.yieldAfterWall = config.policySwitch(behavior::ExpYieldAfterWall);
        use.goldRouteYields = use.expansionYieldTicks && config.policySwitch(behavior::ExpGoldRouteYields);
        // Controlled expansion and dungeon development. Each branch acts only while the reconstruction it lives in
        // runs: the staged Portals in the expansion step and the room selection's dispatcher; the Heart-centred
        // placement in the site selection and room planning; the Guard Room switch in the message handler and room
        // planning; a local Treasury through room planning's step and the tile build.
        use.stagedPortals = use.expansion && config.policySwitch(behavior::ExpStagedPortals);
        static constexpr behavior::Id stageEntries[3][3] = {
            {behavior::ExpStage1All, behavior::ExpStage1Any2, behavior::ExpStage1Any3},
            {behavior::ExpStage2All, behavior::ExpStage2Any2, behavior::ExpStage2Any3},
            {behavior::ExpStage3All, behavior::ExpStage3Any2, behavior::ExpStage3Any3}};
        for (unsigned stage = 0; stage < 3; ++stage) {
            auto &target = use.portalStages[stage];
            target = {};
            const struct { uint8_t *rooms; uint8_t *count; } groups[3] = {{target.all, &target.allCount},
                {target.any2, &target.any2Count}, {target.any3, &target.any3Count}};
            for (unsigned group = 0; group < 3; ++group) {
                const auto &setting = config[stageEntries[stage][group]];
                if (!setting.set) continue;
                const int count = setting.value < 15 ? setting.value : 15;
                for (int i = 0; i < count; ++i) groups[group].rooms[i] = setting.rooms[size_t(i)];
                *groups[group].count = uint8_t(count > 0 ? count : 0);
            }
        }
        // The guarded objective policy of the expansion step and the route dig.
        use.guardedObjectives = use.expansion && config.policySwitch(behavior::ExpGuardedObjectives);
        use.guardedMinCreatures = unsigned(config.policyValue(behavior::ExpGuardedMinCreatures));
        use.guardedMinAverageLevel = unsigned(config.policyValue(behavior::ExpGuardedMinAverageLevel));
        use.guardedKeepReady = config.policySwitch(behavior::GpKeepReady);
        use.guardedRetryTicks = unsigned(config.policyValue(behavior::GpRetryTicks));
        use.guardedKeepPercent = unsigned(config.policyValue(behavior::GpKeepFightersPercent));
        use.guardWalkTiles = unsigned(config.policyValue(behavior::ExpGuardWalkTiles));
        {
            auto &target = use.guardedRooms;
            target = {};
            const struct { behavior::Id id; uint8_t *rooms; uint8_t *count; } groups[3] = {
                {behavior::ExpGuardedRoomsAll, target.all, &target.allCount},
                {behavior::ExpGuardedRoomsAny2, target.any2, &target.any2Count},
                {behavior::ExpGuardedRoomsAny3, target.any3, &target.any3Count}};
            for (const auto &group : groups) {
                const auto &setting = config[group.id];
                if (!setting.set) continue;
                const int count = setting.value < 15 ? setting.value : 15;
                for (int i = 0; i < count; ++i) group.rooms[i] = setting.rooms[size_t(i)];
                *group.count = uint8_t(count > 0 ? count : 0);
            }
        }
        // [expansion.requirements] and [expansion.priority] attack: an objective's own entry replaces the
        // common one; the common entries ask nothing of Portals, whose rooms are [expansion.portal_requirements].
        use.attackRank = use.expansion ? unsigned(config.policyValue(behavior::PrAttack)) : 0;
        for (auto &requirement : use.requirements) requirement = {};
        if (use.expansion) {
            struct Entries {
                recon::Memory::Objective kind;
                behavior::Id rooms[3], creatures, level, after, takeGuarded, guardedCreatures, guardedLevel;
            };
            using Objective = recon::Memory::Objective;
            using namespace behavior;
            static constexpr Entries entries[] = {
                {Objective::Portal, {Count, Count, Count}, ReqPortalMinCreatures, ReqPortalMinAverageLevel,
                    ReqPortalAfterTicks, ReqPortalTakeGuarded, ReqPortalGuardedMinCreatures,
                    ReqPortalGuardedMinAverageLevel},
                {Objective::InfiniteGold, {ReqInfiniteGoldRoomsAll, ReqInfiniteGoldRoomsAny2, ReqInfiniteGoldRoomsAny3},
                    ReqInfiniteGoldMinCreatures, ReqInfiniteGoldMinAverageLevel, ReqInfiniteGoldAfterTicks,
                    ReqInfiniteGoldTakeGuarded, ReqInfiniteGoldGuardedMinCreatures, ReqInfiniteGoldGuardedMinAverageLevel},
                {Objective::ManaVault, {ReqManaVaultRoomsAll, ReqManaVaultRoomsAny2, ReqManaVaultRoomsAny3},
                    ReqManaVaultMinCreatures, ReqManaVaultMinAverageLevel, ReqManaVaultAfterTicks, ReqManaVaultTakeGuarded,
                    ReqManaVaultGuardedMinCreatures, ReqManaVaultGuardedMinAverageLevel},
                {Objective::NeutralCreature,
                    {ReqNeutralCreatureRoomsAll, ReqNeutralCreatureRoomsAny2, ReqNeutralCreatureRoomsAny3},
                    ReqNeutralCreatureMinCreatures, ReqNeutralCreatureMinAverageLevel, ReqNeutralCreatureAfterTicks,
                    ReqNeutralCreatureTakeGuarded, ReqNeutralCreatureGuardedMinCreatures,
                    ReqNeutralCreatureGuardedMinAverageLevel},
                {Objective::MagicItem, {ReqMagicItemRoomsAll, ReqMagicItemRoomsAny2, ReqMagicItemRoomsAny3},
                    ReqMagicItemMinCreatures, ReqMagicItemMinAverageLevel, ReqMagicItemAfterTicks, ReqMagicItemTakeGuarded,
                    ReqMagicItemGuardedMinCreatures, ReqMagicItemGuardedMinAverageLevel}};
            static constexpr Id commonRooms[3] = {ReqRoomsAll, ReqRoomsAny2, ReqRoomsAny3};
            for (const Entries &entry : entries) {
                auto &target = use.requirements[unsigned(entry.kind)];
                const bool portal = entry.kind == Objective::Portal;
                const struct { uint8_t *rooms; uint8_t *count; } groups[3] = {{target.rooms.all, &target.rooms.allCount},
                    {target.rooms.any2, &target.rooms.any2Count}, {target.rooms.any3, &target.rooms.any3Count}};
                for (unsigned group = 0; group < 3 && !portal; ++group) {
                    const auto &setting = config[entry.rooms[group]].set ? config[entry.rooms[group]] : config[commonRooms[group]];
                    if (!setting.set) continue;
                    const int count = setting.value < 15 ? setting.value : 15;
                    for (int i = 0; i < count; ++i) groups[group].rooms[i] = setting.rooms[size_t(i)];
                    *groups[group].count = uint8_t(count > 0 ? count : 0);
                }
                const auto own = [&](Id id, Id common) {
                    return unsigned(config[id].set || portal ? config.policyValue(id) : config.policyValue(common));
                };
                target.minCreatures = own(entry.creatures, ReqMinCreatures);
                target.minAverageLevel = own(entry.level, ReqMinAverageLevel);
                target.afterTicks = unsigned(config.policyValue(entry.after));
                target.takeGuarded = config.policySwitch(entry.takeGuarded);
                target.guardedOwnCreatures = config[entry.guardedCreatures].set;
                target.guardedMinCreatures = unsigned(config.policyValue(entry.guardedCreatures));
                target.guardedOwnLevel = config[entry.guardedLevel].set;
                target.guardedMinAverageLevel = unsigned(config.policyValue(entry.guardedLevel));
            }
        }
        use.heartCentred = config.policySwitch(behavior::PlcHeartCentred) && use.roomSiteSelection && use.roomPlanning;
        // The checks of a planned plot and the further site belong to the Heart-centred placement, whose
        // plots they are.
        use.validatePlots = config.policySwitch(behavior::PlcValidatePlots) && use.heartCentred && use.roomPlotDig;
        use.plotStallTicks = use.validatePlots ? unsigned(config.policyValue(behavior::PlcPlotStallTicks)) : 0;
        use.extendedConnectionTiles = use.heartCentred && use.roomPlotDig && config.policySwitch(behavior::RtPlanner) &&
            use.routeDig ? unsigned(config.policyValue(behavior::PlcExtendedConnectionTiles)) : 0;
        // The two wider passages of the extended search.
        use.openHeartRing = config.policySwitch(behavior::PlcOpenHeartRing) && use.heartCentred && use.roomPlotDig;
        use.passageHeroLand = config.policySwitch(behavior::PlcPassageHeroLand) && use.heartCentred && use.roomPlotDig &&
            config.policySwitch(behavior::RtPlanner) && config.policySwitch(behavior::DbEnabled);
        use.nearGoldDistance = use.heartCentred ? unsigned(config.policyValue(behavior::LtNearHeartDistance)) : 0;
        use.remarkInfiniteGold = config.policySwitch(behavior::EcoRemarkInfiniteGold) && use.goldSearch;
        use.goldMarksByDemand = config.policySwitch(behavior::EcoGoldMarksByDemand) && use.goldSeamDig;
        use.guardRoomConstruction = config.policySwitch(behavior::ConGuardRoom) ||
            !(use.messageHandling && use.roomPlanning);
        use.localTreasury = config.policySwitch(behavior::LtEnabled) && use.roomPlanning && use.roomTileBuild;
        use.treasuryFirst = config.policySwitch(behavior::LtBeforeObjectives) && use.localTreasury;
        use.localTreasuryMinDistance = unsigned(config.policyValue(behavior::LtMinDistance));
        use.localTreasuryMaxTiles = unsigned(config.policyValue(behavior::LtMaxTiles));
        use.localTreasuryMinTiles = unsigned(config.policyValue(behavior::LtMinTiles));
        if (use.localTreasuryMinTiles > use.localTreasuryMaxTiles) use.localTreasuryMinTiles = use.localTreasuryMaxTiles;
        use.localTreasuryMinDepositTiles = unsigned(config.policyValue(behavior::LtMinDepositTiles));
        use.expelAlwaysCount = 0;
        use.expelIfRoomsCount = 0;
        // The expulsion uses the hand and the Portal drop of the researcher room 004FA8D0. Like every policy branch it
        // is off while that function runs as its original (-Reconstruction NATIVE), so the rules are not handed over.
        if (const auto &always = config[behavior::ExpelAlways]; always.set && use.researcherRoom)
            for (int i = 0; i < always.value && use.expelAlwaysCount < std::size(use.expelAlways); ++i)
                use.expelAlways[use.expelAlwaysCount++] = always.rooms[size_t(i)];
        for (const auto &entry : behavior::descriptors) {
            if (!use.researcherRoom) break;
            if (std::strcmp(entry.section, "creatures.expel.if_rooms_exist") != 0) continue;
            const auto &setting = config[entry.id];
            if (!setting.set || setting.value == 0 || use.expelIfRoomsCount >= std::size(use.expelIfRooms)) continue;
            use.expelIfRooms[use.expelIfRoomsCount++] = {uint8_t(entry.room), uint32_t(setting.value)};
        }
        // The population limits; a keep value acts with the type's room rule.
        std::memset(use.expelMaximum, 0, sizeof(use.expelMaximum));
        std::memset(use.expelKeep, 0, sizeof(use.expelKeep));
        use.expelLimits = false;
        for (const auto &entry : behavior::descriptors) {
            if (!use.researcherRoom) break;
            const bool maximum = std::strcmp(entry.section, "creatures.expel.maximum") == 0;
            if ((!maximum && std::strcmp(entry.section, "creatures.expel.keep") != 0) || !config[entry.id].set) continue;
            if (size_t(entry.room) >= std::size(use.expelKeep)) continue;
            (maximum ? use.expelMaximum : use.expelKeep)[entry.room] = uint8_t(config[entry.id].value);
            use.expelLimits |= maximum;
        }
        use.expelCheckTicks = unsigned(config.policyValue(behavior::ExpelCheckIntervalTicks));
        use.replenishTicks = unsigned(config.policyValue(behavior::ExpelReplenishTicks));
        // [creatures.sacrifice]: the rules while the keeper has a Temple, and the recipes it may complete. Read with the
        // expulsion (the researcher room's hand and drop).
        std::memset(use.templeMaximum, 0, sizeof(use.templeMaximum));
        use.sacrificeRecipes = 0;
        use.templeAlwaysCount = 0;
        use.templeLimits = false;
        use.templeExchange = 0;
        if (const auto &exchange = config[behavior::SacExchangeOnly]; exchange.set && use.researcherRoom)
            for (int i = 0; i < exchange.value; ++i)
                if (exchange.rooms[size_t(i)] < 64) use.templeExchange |= uint64_t(1) << exchange.rooms[size_t(i)];
        if (const auto &always = config[behavior::SacAlways]; always.set && use.researcherRoom)
            for (int i = 0; i < always.value && use.templeAlwaysCount < std::size(use.templeAlways); ++i)
                use.templeAlways[use.templeAlwaysCount++] = always.rooms[size_t(i)];
        for (const auto &entry : behavior::descriptors) {
            if (!use.researcherRoom) break;
            const auto &setting = config[entry.id];
            if (!setting.set || size_t(entry.room) >= std::size(use.templeMaximum)) continue;
            if (std::strcmp(entry.section, "creatures.sacrifice.maximum") == 0) {
                use.templeMaximum[entry.room] = uint8_t(setting.value);
                use.templeLimits = true;
            } else if (std::strcmp(entry.section, "creatures.sacrifice.recipes") == 0 && setting.value)
                use.sacrificeRecipes |= uint64_t(1) << entry.room;
        }
        use.sacrifice = config.policySwitch(behavior::SacEnabled) && use.researcherRoom;
        use.sacrificeMaxLevel = unsigned(config.policyValue(behavior::SacMaximumLevel));
        use.sacrificeMinHealthPercent = use.sacrifice ? unsigned(config.policyValue(behavior::SacMinimumHealthPercent)) : 0;
        // [prisoners]: branches of the reconstructed prisoner moves 005006D0; like every policy branch
        // they are off while that function runs as its original (-Reconstruction NATIVE).
        use.prisonerPriorities = config.policySwitch(behavior::PrisConversionPriorities) && use.prisonerMoves;
        use.prisonerHealing = config.policySwitch(behavior::PrisHealTortured) && use.prisonerMoves;
        use.killUnwanted = config.policySwitch(behavior::PrisKillUnwanted) && use.prisonerPriorities;
        use.healBelowPercent = unsigned(config.policyValue(behavior::PrisHealBelowHealthPercent));
        use.healManaReserve = unsigned(config.policyValue(behavior::PrisHealManaReserve));
        use.healRepeatTicks = unsigned(config.policyValue(behavior::PrisHealRepeatTicks));
        std::memset(use.heroCategory, 0, sizeof(use.heroCategory));
        std::memset(use.keeperCategory, 0, sizeof(use.keeperCategory));
        {
            // A type named in two lists takes the first of them in this order (the higher category; do_not_convert
            // last).
            using Category = recon::PrisonerCategory;
            const struct { behavior::Id id; Category category; uint8_t *table; } lists[] = {
                {behavior::PrisHeroVeryHigh, Category::VeryHigh, use.heroCategory},
                {behavior::PrisHeroHigh, Category::High, use.heroCategory},
                {behavior::PrisHeroMedium, Category::Medium, use.heroCategory},
                {behavior::PrisHeroLow, Category::Low, use.heroCategory},
                {behavior::PrisHeroMinimal, Category::Minimal, use.heroCategory},
                {behavior::PrisHeroDoNotConvert, Category::DoNotConvert, use.heroCategory},
                {behavior::PrisKeeperVeryHigh, Category::VeryHigh, use.keeperCategory},
                {behavior::PrisKeeperHigh, Category::High, use.keeperCategory},
                {behavior::PrisKeeperMedium, Category::Medium, use.keeperCategory},
                {behavior::PrisKeeperLow, Category::Low, use.keeperCategory},
                {behavior::PrisKeeperMinimal, Category::Minimal, use.keeperCategory},
                {behavior::PrisKeeperDoNotConvert, Category::DoNotConvert, use.keeperCategory}};
            for (const auto &list : lists) {
                const auto &setting = config[list.id];
                if (!setting.set) continue;
                for (int i = 0; i < setting.value && i < int(setting.rooms.size()); ++i) {
                    const uint8_t type = setting.rooms[size_t(i)];
                    if (type < sizeof(use.heroCategory) && !list.table[type]) list.table[type] = uint8_t(list.category);
                }
            }
            // One category for a type, whoever owned the creature: a rival's Knight is a Knight, its Dwarf a Dwarf.
            uint64_t heroTypes = 0;
            for (const auto &hero : behavior::heroNames)
                if (hero.type < 64) heroTypes |= uint64_t(1) << hero.type;
            recon::unitePrisonerCategories(use.heroCategory, use.keeperCategory, unsigned(sizeof(use.heroCategory)), heroTypes);
        }
        // The route planner and the door breach are branches of the reconstructed route dig. The
        // breach belongs to the planner's path of an objective route, so it needs the planner and the expansion step.
        use.routePlanner = config.policySwitch(behavior::RtPlanner) && use.routeDig;
        use.claimLand = config.policySwitch(behavior::ExpClaimLand) && use.expansion && use.routePlanner;
        use.heartRingRoutes = config.policySwitch(behavior::PlcOpenHeartRing) && use.routePlanner;
        use.routeCosts.openGround = unsigned(config.policyValue(behavior::RtOpenGround));
        use.routeCosts.earth = unsigned(config.policyValue(behavior::RtEarth));
        use.routeCosts.gold = unsigned(config.policyValue(behavior::RtGold));
        use.routeCosts.waterBridge = unsigned(config.policyValue(behavior::RtWaterBridge));
        use.routeCosts.lavaBridge = unsigned(config.policyValue(behavior::RtLavaBridge));
        use.routeCosts.hostileFloor = unsigned(config.policyValue(behavior::RtHostileFloor));
        use.routeCosts.hostileDoor = unsigned(config.policyValue(behavior::RtHostileDoor));
        use.routeCosts.hostileWall = unsigned(config.policyValue(behavior::RtHostileWall)); // 0: closed
        use.routeCosts.guarded = unsigned(config.policyValue(behavior::RtGuardedTile)); // 0: no cost
        use.routeCosts.guardReach = unsigned(config.policyValue(behavior::RtGuardReachTiles));
        use.routeCosts.tileLength = unsigned(config.policyValue(behavior::RtTileLength)); // 0: no cost
        use.routeCosts.bend = unsigned(config.policyValue(behavior::RtBend));
        use.routeCosts.besideOwnFloor = unsigned(config.policyValue(behavior::RtBesideOwnFloor));
        use.doorBreach = config.policySwitch(behavior::DbEnabled) && use.routePlanner && use.expansion;
        use.breachFightersUndefended = unsigned(config.policyValue(behavior::DbFightersUndefended));
        use.breachFightersDefended = unsigned(config.policyValue(behavior::DbFightersDefended));
        use.breachFightersMax = unsigned(config.policyValue(behavior::DbFightersMax));
        use.breachSuperiorityPercent = unsigned(config.policyValue(behavior::DbSuperiorityPercent));
        use.breachDefenceSteps = unsigned(config.policyValue(behavior::DbDefenceSteps));
        use.breachMinimumHealthPercent = unsigned(config.policyValue(behavior::DbMinimumHealthPercent));
        use.breachEngageTicks = unsigned(config.policyValue(behavior::DbEngageTicks));
        use.breachEscalations = unsigned(config.policyValue(behavior::DbEscalations));
        use.breachLimitTicks = unsigned(config.policyValue(behavior::DbLimitTicks));
        use.breachCallToArms = config.policyValue(behavior::DbCallToArms) == 1;
        use.breachFullParty = config.policySwitch(behavior::DbFullParty);
        use.breachMilitaryWaitTicks = unsigned(config.policyValue(behavior::DbMilitaryWaitTicks));
        use.breachWaitWhenShort = config.policySwitch(behavior::DbMilitaryWaitWhenShort);
        use.breachIdleRedropTicks = unsigned(config.policyValue(behavior::DbIdleRedropTicks));
        // Hostile ranged devices. Avoidance and removal are the planner's; the mining
        // suspension is the seam dig's (the reconstructed gold route). The removal is an operation like the door
        // breach and needs what the breach needs, the breach's own switch apart.
        use.devicesAvoid = config.policySwitch(behavior::DevAvoid) && use.routePlanner;
        use.routeCosts.threatened = use.devicesAvoid ? unsigned(config.policyValue(behavior::DevThreatenedTile)) : 0;
        use.devicesSuspendMining = config.policySwitch(behavior::DevSuspendMining) && use.goldSeamDig;
        use.devicesRemoval = config.policySwitch(behavior::DevRemoval) && use.routePlanner && use.expansion;
        use.deviceDropSteps = unsigned(config.policyValue(behavior::DevDropSteps));
        use.deviceBridge = config.policySwitch(behavior::DevBridgeToDevice);
        use.deviceDropInSight = config.policySwitch(behavior::DevDropInSight);
        use.clearThreats = config.policySwitch(behavior::DevClearThreats) && use.devicesRemoval;
        use.approachPatienceTicks = unsigned(config.policyValue(behavior::DevApproachPatienceTicks));
        use.lastResortCalls = unsigned(config.policyValue(behavior::DevLastResortCalls));
        use.trapRank = use.clearThreats ? unsigned(config.policyValue(behavior::PrTrap)) : 0;
        use.guardSteps = unsigned(config.policyValue(behavior::GuardedGuardSteps));
        // The retreat of an operation (a door breach, a device removal).
        use.retreat = config.policySwitch(behavior::RetEnabled) && (use.doorBreach || use.devicesRemoval);
        use.retreatAfterLosses = unsigned(config.policyValue(behavior::RetAfterLosses));
        use.retreatLimitTicks = unsigned(config.policyValue(behavior::RetLimitTicks));
        use.retreatHoldTicks = unsigned(config.policyValue(behavior::RetHoldTicks));
        // The tick's choice between the fight branch and the Imp creation. It
        // needs no reconstruction: the tick is Flame's and the classification reads the creatures.
        use.sparringIsNoFight = config.policySwitch(behavior::TickSparringIsNoFight);
        // The training level is read by three reconstructed functions (the readiness test, the
        // training moves and the wounded retreat); it acts only while all three run as their reconstruction, so that the
        // readers never disagree. The grant ceiling lives in the readiness test alone.
        use.trainToLevel = use.armyReadiness && use.trainingMoves && use.woundedRetreat
            ? unsigned(config.policyValue(behavior::TrnTrainToLevel)) : 0;
        use.levelGrantToLevel = use.armyReadiness ? unsigned(config.policyValue(behavior::AdvLevelGrantToLevel)) : 0;
        // The confirmation of the native Call to Arms removal, a branch of the removal's
        // dispatcher (the tick's call and the attack management's); it needs no reconstruction of 004FEFC0.
        use.callToArmsConfirmTicks = unsigned(config.policyValue(behavior::DefCallToArmsConfirmTicks));
        // The reconstructed offensive functions; no profile field is presented. The readiness count is a branch of the
        // reconstructed planner 004FAEF0; the attack route planner needs the route planner of [expansion.route] (and so
        // the reconstructed route dig); the refund lives in the reconstructed route dig and the tick's task timeout.
        use.attackReadinessCount = config.policySwitch(behavior::AtkCountCombatReady) && use.attackPlanning;
        use.attackRoutePlanner = config.policySwitch(behavior::AtkRoutePlanner) && use.routePlanner;
        use.attackHeroLand = config.policySwitch(behavior::AtkRouteHeroLand) && use.attackRoutePlanner;
        use.attackRefund = config.policySwitch(behavior::AtkFailedRouteRefund) && use.routeDig;
        // The open route needs the army that uses it and the refund that ends a route.
        use.attackOpenRoute = config.policySwitch(behavior::AtkUseOpenRoute) && use.attackRefund &&
            config.policySwitch(behavior::ArmyEnabled);
        use.attackPlanResumed = config.policySwitch(behavior::AtkPlanResumedTunnels) && use.attackRoutePlanner;
        use.attackResumeFirst = config.policySwitch(behavior::AtkResumeFirstTunnel) && use.attackPlanning;
        // [attack.army]: a branch of the dispatchers of the attack management and of the Call to Arms
        // removal, and a step of the tick; it needs no reconstruction of either function. The level native (0) is the
        // attack level.
        use.army = config.policySwitch(behavior::ArmyEnabled);
        use.armyMinimumLevel = unsigned(config.policyValue(behavior::ArmyMinimumLevel));
        use.armyMinimumHealthPercent = unsigned(config.policyValue(behavior::ArmyMinimumHealthPercent));
        use.armyMinimumFighters = unsigned(config.policyValue(behavior::ArmyMinimumFighters));
        use.armyReserveFighters = unsigned(config.policyValue(behavior::ArmyReserveFighters));
        use.armyMusterPercent = unsigned(config.policyValue(behavior::ArmyMusterPercent));
        use.armyMusterLimitTicks = unsigned(config.policyValue(behavior::ArmyMusterLimitTicks));
        use.armyReinforce = config.policySwitch(behavior::ArmyReinforce);
        use.armyRedeployTicks = unsigned(config.policyValue(behavior::ArmyRedeployTicks));
        use.armyFrontTiles = unsigned(config.policyValue(behavior::ArmyFrontTiles));
        use.armyCallHoldTicks = unsigned(config.policyValue(behavior::ArmyCallHoldTicks));
        use.armyReturn = config.policySwitch(behavior::ArmyReturn);
        use.armyReturnLimitTicks = unsigned(config.policyValue(behavior::ArmyReturnLimitTicks));
        use.armyWithoutCall = config.policySwitch(behavior::ArmyWithoutCall);
        use.armyHandRedeployTicks = unsigned(config.policyValue(behavior::ArmyHandRedeployTicks));
        // The contact limit of every attack, with the Call to Arms too; the retry rule is the attack by hand's alone.
        use.armyContactLimitTicks = unsigned(config.policyValue(behavior::ArmyContactLimitTicks));
        use.armyContactRetryTicks = use.armyContactLimitTicks && use.armyWithoutCall ?
            unsigned(config.policyValue(behavior::ArmyContactRetryTicks)) : 0;
        // drop_in_sight: the frontline rule of both attack paths; the army's own call is cast at the front only through
        // the reconstructed attack management.
        use.armyDropInSight = use.army && config.policySwitch(behavior::ArmyDropInSight);
        use.armyCastAtFront = use.armyDropInSight && config.reconstructed(behavior::ReAttackManagement);
        // The banner follows the frontline of an army that is far stronger than the enemies at it; the hold of an
        // offensive counts from its last gain.
        use.armyAdvancePercent = use.armyDropInSight ? unsigned(config.policyValue(behavior::ArmyAdvancePercent)) : 0;
        use.armyHoldFromProgress = use.army && config.policySwitch(behavior::ArmyHoldFromProgress);
        use.armyBannerMoveWait = use.armyDropInSight ? unsigned(config.policyValue(behavior::ArmyBannerMoveWait)) : 0;
        use.armyBannerPlaceLimit = use.armyDropInSight ? unsigned(config.policyValue(behavior::ArmyBannerPlaceLimit)) : 0;
        use.armyRecastDelay = use.armyDropInSight ? unsigned(config.policyValue(behavior::ArmyRecastDelay)) : 0;
        use.armyOffensiveLimit = use.army ? unsigned(config.policyValue(behavior::ArmyOffensiveLimit)) : 0;
        use.armyNoFrontlineTicks = unsigned(config.policyValue(behavior::ArmyNoFrontlineTicks));
        // The removal conditions of the army's own call in an offensive: the value plus 1; 0 (not set): the profile's
        // value of [defence] remove_call_to_arms_*, which every other call keeps in any case.
        use.armyCallAfter = use.army && config[behavior::ArmyCallRemovalAfter].set ? unsigned(config.policyValue(behavior::ArmyCallRemovalAfter)) + 1 : 0;
        use.armyCallEnemy = use.army && config[behavior::ArmyCallRemovalEnemy].set ? unsigned(config.policyValue(behavior::ArmyCallRemovalEnemy)) + 1 : 0;
        use.armyCallRange = use.army && config[behavior::ArmyCallRemovalRange].set ? unsigned(config.policyValue(behavior::ArmyCallRemovalRange)) + 1 : 0;
        use.armyCallOwn = use.army && config[behavior::ArmyCallRemovalOwn].set ? unsigned(config.policyValue(behavior::ArmyCallRemovalOwn)) + 1 : 0;
        // [attack.force]: the army step with the frontline rule, and the attack by hand, which a part of the army needs.
        use.force = use.armyDropInSight && use.armyWithoutCall && config.policySwitch(behavior::AfEnabled);
        use.forceStart = unsigned(config.policyValue(behavior::AfStartPercent));
        use.forceSend = unsigned(config.policyValue(behavior::AfSendPercent));
        if (use.forceSend < use.forceStart) use.forceSend = use.forceStart;
        use.forceMinimum = unsigned(config.policyValue(behavior::AfMinimumPercent));
        if (use.forceMinimum > use.forceStart) use.forceMinimum = use.forceStart;
        use.forceDistant = unsigned(config.policyValue(behavior::AfDistantPercent));
        use.forceGather = unsigned(config.policyValue(behavior::AfGatherPercent));
        use.forceWaitLimit = unsigned(config.policyValue(behavior::AfWaitLimitTicks));
        use.forceReassess = unsigned(config.policyValue(behavior::AfReassessTicks));
        use.forceProgress = unsigned(config.policyValue(behavior::AfProgressTicks));
        use.forceContinue = use.force && config.policySwitch(behavior::AfContinueWhenAhead);
        use.forceBannerAll = use.force && config.policySwitch(behavior::AfBannerForAllOnly);
        use.guardedByStrength = use.force && config.policySwitch(behavior::AfGuardedByStrength);
        use.guardedStrengthOnly = use.guardedByStrength && config.policySwitch(behavior::AfGuardedStrengthOnly);
        // [creatures.rescue]: a step of the tick of its own; it needs no reconstruction.
        use.rescue = config.policySwitch(behavior::RescueEnabled);
        use.rescueDuringCombat = config.policySwitch(behavior::RescueDuringCombat);
        use.rescueImpsPerCreature = unsigned(config.policyValue(behavior::RescueImpsPerCreature));
        use.rescueRetryTicks = unsigned(config.policyValue(behavior::RescueRetryTicks));
        use.rescueKeepImps = unsigned(config.policyValue(behavior::RescueKeepImps));
        use.rescueDistance = unsigned(config.policyValue(behavior::RescueMaxDistance));
        // The attack response 004FE0B0 and Flame's two corrections of it.
        use.attackResponse = config.reconstructed(behavior::ReAttackResponse);
        use.responseOnOwnLand = config.policySwitch(behavior::DefResponseFix);
        use.responseSkipsBlocked = config.policySwitch(behavior::DefBlockingResponseFix);
        // [defence] evacuate_wounded_in_combat lives in the reconstructed wounded retreat 004FF260.
        use.evacuateWounded = config.policySwitch(behavior::DefEvacuateWounded) || !use.woundedRetreat;
        // An explicit value of the same entry passes over a creature the
        // hand cannot take without spending an action; "native" keeps the original accounting.
        use.woundedPassUntakeable = use.woundedRetreat && config.explicitlySet(behavior::DefEvacuateWounded);
        // The Combat Pit's own threshold lives in the reconstructed
        // wounded retreat, its Heal switch in the reconstructed battle step; each is the original without its function.
        use.pitEvacuateBelowPercent = use.woundedRetreat
            ? unsigned(config.policyValue(behavior::TrnPitEvacuateBelowPercent)) : 0;
        use.pitHeal = config.policySwitch(behavior::TrnPitHeal) || !config.reconstructed(behavior::ReBattleStep);
        use.healImps = config.policySwitch(behavior::SplHealImps) || !config.reconstructed(behavior::ReBattleStep);
        use.createGold = config.policySwitch(behavior::SplCreateGold) && use.goldSearch; // the reconstructed search leaves its own cast out
        use.createGoldReserve = unsigned(config.policyValue(behavior::SplCreateGoldReserve));
        // [operations.retreat] retreat covers the army's offensives too.
        use.armyRetreat = config.policySwitch(behavior::RetEnabled) && use.army;
        // Every part reads the device model of the hostile devices. Doors are devices wherever
        // devices are read; the device defence sizes an operation (a door breach or a device removal); the working
        // positions belong to the expansion's infinite gold objective; the planned ground to the route planner.
        const bool devicesRead = use.devicesAvoid || use.devicesSuspendMining || use.devicesRemoval || use.guardedObjectives;
        use.attackingDoors = config.policySwitch(behavior::DevAttackingDoors) && devicesRead;
        use.deviceDefence = config.policySwitch(behavior::DevDeviceDefence) && (use.doorBreach || use.devicesRemoval);
        use.workingPositions = config.policySwitch(behavior::DevWorkingPositions) && use.expansion &&
            (use.guardedObjectives || use.devicesRemoval);
        use.plannedGround = config.policySwitch(behavior::DevPlannedGround) && use.routePlanner && devicesRead;
        // The infinite gold cover: the rules live in the reconstructed seam dig and the expansion step,
        // whose survey finds the sites.
        use.infiniteGoldCover = config.policySwitch(behavior::CoverEnabled) && use.goldSeamDig && use.expansion;
        use.coverRangeMargin = unsigned(config.policyValue(behavior::CoverRangeMarginTiles));
        use.coverMemoryTicks = unsigned(config.policyValue(behavior::CoverMemoryTicks));
        // [rooms.captured]: the disposal of captured rooms, a step of the tick of its own. It needs no
        // reconstruction: it reads the map and hands the native sale action 0x30 to the engine.
        use.sellCapturedEnemy = config.policySwitch(behavior::CapSellEnemy);
        use.sellCapturedNeutral = config.policySwitch(behavior::CapSellNeutral);
        use.capturedCheckTicks = unsigned(config.policyValue(behavior::CapCheckIntervalTicks));
        // The walk a local Treasury would be built for (gemHaulTiles): a captured one serves the seam as well as that.
        use.capturedTreasuryGemTiles = config.policySwitch(behavior::CapKeepGoldTreasury) ?
            use.nearGoldDistance && use.nearGoldDistance < use.localTreasuryMinDistance ? use.nearGoldDistance
                                                                                        : use.localTreasuryMinDistance : 0;
        // The passage rule is the route planner's. The research policy needs both
        // functions that move creatures to training; the hero rule both that answer a fight; the Guard Room step the
        // site search, plot dig and planner it uses.
        use.routeCosts.passageDetour = unsigned(config.policyValue(behavior::RtPassageDetour));
        use.research = config.policySwitch(behavior::ResEnabled) && use.trainingMoves && use.jobMoves;
        use.researchCreatures = 0;
        const auto &researchers = config[behavior::ResCreatures];
        for (int i = 0; researchers.set && i < researchers.value; ++i)
            use.researchCreatures |= 1ull << (researchers.rooms[size_t(i)] & 63);
        use.researchLevel = unsigned(config.policyValue(behavior::ResTrainToLevel));
        use.researchSpells = uint32_t(config.policyValue(behavior::ResRequiredSpells));
        use.researchUpgrades = uint32_t(config.policyValue(behavior::ResRequiredUpgradedSpells));
        use.researchRooms = config.roomList(behavior::ResRequiredRooms, 0);
        use.researchStallTicks = unsigned(config.policyValue(behavior::ResStallTicks));
        use.heroCombat = config.policySwitch(behavior::HcEnabled) && use.positionThreat && use.battleStep;
        use.heroAssetTiles = unsigned(config.policyValue(behavior::HcAssetTiles));
        use.heroRouteTiles = unsigned(config.policyValue(behavior::HcRouteTiles));
        // The Guard Room of the room order (the reconstructed selection chooses it while
        // [rooms.construction] guard_room lets the keeper build one), and its strategic site and support rooms.
        // [rooms.priority] order set: a lost room does not move the room the keeper saves for behind the next one.
        use.orderKeepsPlanned = config[behavior::PriOrder].set && use.roomSelection && use.messageHandling;
        use.requestsKeepLast = use.messageHandling &&
            (config[behavior::PriAllowedCreatureRequests].set || config[behavior::PriAllowedExpansionRequests].set);
        use.guardInOrder = false;
        if (config[behavior::PriOrder].set && use.roomSelection && use.guardRoomConstruction)
            for (int i = 0; i < config[behavior::PriOrder].value; ++i)
                use.guardInOrder |= config[behavior::PriOrder].rooms[size_t(i)] == 9;
        use.guardRooms = config.policySwitch(behavior::GrStrategicPlacement) && use.heartCentred && use.roomSiteSelection &&
            use.roomPlotDig && use.routePlanner;
        use.guardMaximum = unsigned(config.policyValue(behavior::GrMaximum));
        use.guardHeartDistance = unsigned(config.policyValue(behavior::GrHeartDistance));
        use.guardLairTiles = unsigned(config.policyValue(behavior::GrSupportLairTiles));
        use.guardHatcheryTiles = unsigned(config.policyValue(behavior::GrSupportHatcheryTiles));
        use.guardSupportDistance = unsigned(config.policyValue(behavior::GrSupportDistance));
        use.guardSiteDistance = unsigned(config.policyValue(behavior::GrSiteDistance));
        use.guardConnectionTiles = unsigned(config.policyValue(behavior::GrConnectionTiles));
        use.guardSharedValue = unsigned(config.policyValue(behavior::GrSharedApproachValue));
        use.guardDepthCost = unsigned(config.policyValue(behavior::GrDepthCost));
        use.guardNarrowValue = unsigned(config.policyValue(behavior::GrNarrowValue));
        use.guardCrossingValue = unsigned(config.policyValue(behavior::GrCrossingValue));
        use.guardCheckTicks = unsigned(config.policyValue(behavior::GrCheckIntervalTicks));
        const bool test23 = use.research || use.heroCombat || use.guardRooms || use.guardInOrder;
        // Each of the following policies needs the reconstructions whose
        // branches it is; without them it is off and the keeper's function stays the original one.
        use.fullSizeSites = config.policySwitch(behavior::PlcFullSizeSites) && use.validatePlots;
        use.farConnectionTiles = use.fullSizeSites && use.extendedConnectionTiles
            ? unsigned(config.policyValue(behavior::PlcFarConnectionTiles)) : 0;
        use.neutralClaimTicks = use.roomPlanning ? unsigned(config.policyValue(behavior::PlcNeutralRoomClaimTicks)) : 0;
        use.clearDevices = config.policySwitch(behavior::PlcClearOwnDevices) && use.validatePlots && use.roomTileBuild;
        const bool upkeep = use.validatePlots && use.roomTileBuild && use.roomPlanning;
        use.restoreRooms = config.policySwitch(behavior::UpRestoreDamaged) && upkeep;
        use.expandRooms = config.policySwitch(behavior::UpExpandUndersized) && upkeep;
        use.upkeepCheckTicks = unsigned(config.policyValue(behavior::UpCheckIntervalTicks));
        use.upkeepQuietTicks = unsigned(config.policyValue(behavior::UpQuietTicks));
        use.upkeepSafeTiles = unsigned(config.policyValue(behavior::UpSafeDistanceTiles));
        use.upkeepRequired = use.expandRooms ? config.roomList(behavior::UpRequiredRooms, 0) : 0;
        use.upkeepPreferPit = config.policySwitch(behavior::UpPreferCombatPit);
        use.upkeepRequiredWaitTicks = unsigned(config.policyValue(behavior::UpRequiredWaitTicks));
        // The rebuilding of lost rooms uses the same plot dig and tile build; the route that restores access is an
        // objective route, which the expansion step's route classification serves.
        use.rebuildDestroyed = config.policySwitch(behavior::UpRebuildDestroyed) && upkeep;
        use.restoreAccess = config.policySwitch(behavior::UpRestoreAccess) && upkeep && use.expansion;
        use.disposeBridges = config.policySwitch(behavior::UpDisposeBridges) && upkeep;
        use.rebuildIsolated = upkeep ? config.roomList(behavior::UpRebuildIsolated, 0) : 0;
        use.rebuildElsewhereTicks = unsigned(config.policyValue(behavior::UpRebuildElsewhereTicks));
        // [creatures.elite]: a step of the room upkeep's turn, with the same plot dig and the plots' own test.
        use.elite = config.policySwitch(behavior::ElEnabled) && upkeep;
        for (unsigned i = 0; i < 13; ++i)
            use.elitePriority[i] = uint8_t(config.policyValue(behavior::Id(behavior::ElPriFirefly + i)));
        use.eliteMinimumOrdinary = unsigned(config.policyValue(behavior::ElMinimumOrdinary));
        use.eliteMinimumCreatures = unsigned(config.policyValue(behavior::ElMinimumCreatures));
        use.eliteAfterTicks = unsigned(config.policyValue(behavior::ElAfterTicks));
        use.eliteRooms = config.roomList(behavior::ElRequiredRooms, 0);
        use.eliteGoldReserve = unsigned(config.policyValue(behavior::ElGoldReserve));
        use.eliteMaximumCost = unsigned(config.policyValue(behavior::ElMaximumCost));
        use.eliteMaximumDig = unsigned(config.policyValue(behavior::ElMaximumDigTiles));
        use.eliteReusedPercent = unsigned(config.policyValue(behavior::ElReusedTilesPercent));
        use.eliteFreeBeds = unsigned(config.policyValue(behavior::ElFreeBeds));
        use.elitePortalWaitTicks = unsigned(config.policyValue(behavior::ElPortalWaitTicks));
        use.eliteWaitLimitTicks = unsigned(config.policyValue(behavior::ElWaitLimitTicks));
        use.elitePrepareLimitTicks = unsigned(config.policyValue(behavior::ElPrepareLimitTicks));
        use.eliteAttempts = unsigned(config.policyValue(behavior::ElAttempts));
        use.eliteRetryTicks = unsigned(config.policyValue(behavior::ElRetryTicks));
        use.eliteDuringAttack = config.policySwitch(behavior::ElDuringAttack);
        use.eliteCheckTicks = unsigned(config.policyValue(behavior::ElCheckIntervalTicks));
        use.upkeepRooms = 0;
        for (const auto &entry : behavior::descriptors) { // the rooms with a configurable size, and the size set
            if (entry.kind != behavior::Kind::RoomArea || entry.room >= 32) continue;
            use.upkeepRooms |= uint32_t(1) << entry.room;
            use.roomTargetArea[entry.room] = config[entry.id].set ? uint8_t(config[entry.id].value) : uint8_t(0);
        }
        use.miningRelief = config.policySwitch(behavior::MrEnabled) && use.goldSeamDig;
        use.reliefHaulTiles = unsigned(config.policyValue(behavior::MrHaulDistanceTiles));
        use.reliefReserveGold = unsigned(config.policyValue(behavior::MrReserveGold));
        use.reliefResumeGold = unsigned(config.policyValue(behavior::MrResumeGold));
        if (use.reliefResumeGold > use.reliefReserveGold) use.reliefResumeGold = use.reliefReserveGold;
        use.reliefCheckTicks = unsigned(config.policyValue(behavior::MrCheckIntervalTicks));
        use.impRelocation = config.policySwitch(behavior::IrEnabled);
        use.relocationCheckTicks = unsigned(config.policyValue(behavior::IrCheckIntervalTicks));
        use.relocationWorkTiles = unsigned(config.policyValue(behavior::IrWorkDistanceTiles));
        use.relocationImpsAtWork = unsigned(config.policyValue(behavior::IrImpsAtWork));
        use.impLogistics = config.policySwitch(behavior::IlEnabled);
        use.logisticsPerImpTicks = unsigned(config.policyValue(behavior::IlPerImpTicks));
        use.logisticsMinimumWalk = unsigned(config.policyValue(behavior::IlMinimumWalkTiles));
        use.logisticsReinforcing = unsigned(config.policyValue(behavior::IlMinimumReinforcing));
        use.logisticsMoves = unsigned(config.policyValue(behavior::IlMovesPerTick));
        use.claimObjectives = use.impLogistics && config.policySwitch(behavior::IlClaimObjectives);
        use.realCapacity = use.impLogistics && config.policySwitch(behavior::IlRealCapacity);
        use.logisticsMinimumWork = unsigned(config.policyValue(behavior::IlMinimumWorkTicks));
        use.goldFromWalls = use.impLogistics && config.policySwitch(behavior::IlGoldFromWalls);
        use.trainingReturnHealth = unsigned(config.policyValue(behavior::TrReturnHealthPercent));
        use.trainingRedropTicks = unsigned(config.policyValue(behavior::TrRedropTicks));
        use.scheduler = config.policySwitch(behavior::ScEnabled);
        use.parkRooms = use.scheduler && config.policySwitch(behavior::ScParkRooms) && use.roomTileBuild && use.roomPlanning &&
            use.roomPlotDig && use.roomSiteSelection;
        use.parkedTilesPerTick = unsigned(config.policyValue(behavior::ScTilesPerTick));
        use.loanAfterTicks = unsigned(config.policyValue(behavior::ScLoanAfterTicks));
        use.loanMinimumImps = unsigned(config.policyValue(behavior::ScLoanMinimumImps));
        // The prepared ground needs the parked room it goes beside, the site rules it shares with every plot, and the
        // count of free places the Imp logistics makes.
        use.prepareRoom = use.parkRooms && use.impLogistics && use.heartCentred && use.validatePlots &&
            config.policySwitch(behavior::ScPrepareRoom);
        use.prepareMinimumImps = unsigned(config.policyValue(behavior::ScPrepareMinimumImps));
        use.preparePassageTiles = unsigned(config.policyValue(behavior::ScPreparePassageTiles));
        use.prepareWithinTicks = unsigned(config.policyValue(behavior::ScPrepareWithinTicks));
        // [rooms.narrow]: the site branch of the heart-centred selection, which checks its plots, and the room planning.
        const bool narrow = use.heartCentred && use.validatePlots && use.roomPlanning && use.roomSiteSelection &&
            use.roomTileBuild && use.roomPlotDig;
        use.narrowWorkshop = narrow && config.policySwitch(behavior::NrWorkshop);
        use.narrowTorture = narrow && config.policySwitch(behavior::NrTortureChamber);
        use.narrowRing = config.policySwitch(behavior::NrHeartRing);
        use.narrowFirst = unsigned(config.policyValue(behavior::NrFirstTiles));
        use.narrowStep = unsigned(config.policyValue(behavior::NrStepTiles));
        use.narrowLength = unsigned(config.policyValue(behavior::NrLengthTiles));
        if (use.narrowLength < use.narrowFirst) use.narrowLength = use.narrowFirst;
        use.narrowMaximum = unsigned(config.policyValue(behavior::NrMaximumTiles));
        if (use.narrowMaximum < use.narrowFirst) use.narrowMaximum = use.narrowFirst;
        use.narrowSpare = unsigned(config.policyValue(behavior::NrSparePlaces));
        use.narrowWallWait = unsigned(config.policyValue(behavior::NrWallWaitTicks));
        use.startTiles = unsigned(config.policyValue(behavior::ConStartTiles));
        use.routeWidth = unsigned(config.policyValue(behavior::EcoRouteWidth));
        use.welfare = config.policySwitch(behavior::WfEnabled);
        use.welfareHold = use.welfare && config.policySwitch(behavior::WfHoldNeedy) && use.trainingMoves && use.jobMoves;
        use.welfareFeed = use.welfare && config.policySwitch(behavior::WfCarryHungry);
        use.welfarePay = use.welfare && config.policySwitch(behavior::WfCarryUnpaid);
        use.welfareKeepAngry = use.welfare && config.policySwitch(behavior::WfKeepAngryWithRemedy) && use.messageHandling;
        use.welfareCheckTicks = unsigned(config.policyValue(behavior::WfCheckIntervalTicks));
        use.welfareNeedTicks = unsigned(config.policyValue(behavior::WfNeedTicks));
        use.welfareHoldLimitTicks = unsigned(config.policyValue(behavior::WfHoldLimitTicks));
        // The primary opponent lives in the reconstructed planner; the defence of home during its offensive in the
        // reconstructed attack response. The recovery of creatures in critical condition is a part of the welfare step.
        use.primaryOpponent = config.policySwitch(behavior::AtkPrimaryOpponent) && use.attackPlanning;
        use.primaryUnreachableTicks = unsigned(config.policyValue(behavior::AtkPrimaryUnreachableTicks));
        use.homeRadiusTiles = unsigned(config.policyValue(behavior::DefHomeRadiusTiles));
        // The defence of the Heart behind a standing call is the army's and the attack response's: both reconstructed. It asks
        // for no primary opponent, so that it holds in every AAO profile (AAO - Easy has none).
        use.heartDefencePercent = use.army && config.reconstructed(behavior::ReAttackResponse)
            ? unsigned(config.policyValue(behavior::DefHeartDefencePercent)) : 0;
        use.heartThreatPercent = use.heartDefencePercent ? unsigned(config.policyValue(behavior::DefHeartThreatPercent)) : 0;
        use.heartHealthPercent = use.heartDefencePercent ? unsigned(config.policyValue(behavior::DefHeartHealthPercent)) : 0;
        use.welfareCritical = use.welfare && config.policySwitch(behavior::WfCriticalRecovery);
        // [hard_strategy]: its rooms are built beside the task slot, whose waiting turns the scheduler makes free, by the
        // site rules of [rooms.placement]. They take the place of the room planning's own ways to more than one room at a
        // time, and of the growth of undersized rooms.
        if (config.policySwitch(behavior::HsEnabled)) {
            auto &hard = use.hard;
            hard.rooms = config.policySwitch(behavior::HsRooms) && use.scheduler && use.heartCentred && use.validatePlots &&
                use.roomPlanning && use.roomTileBuild && use.roomSelection;
            const behavior::Setting &primary = config[behavior::HsPrimaryRooms];
            for (int i = 0; primary.set && i < primary.value && i < int(std::size(hard.primary)); ++i)
                hard.primary[hard.primaryCount++] = primary.rooms[size_t(i)];
            hard.parallelRooms = unsigned(config.policyValue(behavior::HsParallelRooms));
            hard.tilesPerTick = unsigned(config.policyValue(behavior::HsTilesPerTick));
            hard.eliteLayouts = hard.rooms && use.elite && config.policySwitch(behavior::HsEliteLayouts);
            hard.treasuryOnGold = config.policySwitch(behavior::HsTreasuryOnGold);
            hard.lairSpareBeds = unsigned(config.policyValue(behavior::HsLairSpareBeds));
            hard.lairMaximum = unsigned(config.policyValue(behavior::HsLairMaximumTiles));
            hard.pitMaximum = unsigned(config.policyValue(behavior::HsCombatPitMaximum));
            hard.libraryTiles = unsigned(config.policyValue(behavior::HsLibraryTiles));
            hard.combatPitTiles = unsigned(config.policyValue(behavior::HsCombatPitTiles));
            hard.templeTiles = unsigned(config.policyValue(behavior::HsTempleTiles));
            const auto listed = [&config](behavior::Id id, auto &items, uint8_t &count) {
                const behavior::Setting &list = config[id];
                for (int i = 0; list.set && i < list.value && i < int(std::size(items)); ++i) items[count++] = list.rooms[size_t(i)];
            };
            listed(behavior::HsTargetOrder, hard.targets, hard.targetCount);
            hard.layoutsAfter = unsigned(config.policyValue(behavior::HsLayoutsAfter));
            hard.growByNeed = config.policySwitch(behavior::HsGrowByNeed);
            hard.recruitPlaces = unsigned(config.policyValue(behavior::HsRecruitPlaces));
            hard.secondaryFighters = unsigned(config.policyValue(behavior::HsSecondaryFighters));
            hard.secondaryLevel = unsigned(config.policyValue(behavior::HsSecondaryLevel));
            hard.secondaryWaitTicks = unsigned(config.policyValue(behavior::HsSecondaryWaitTicks));
            listed(behavior::HsRecruits, hard.recruits, hard.recruitCount);
            hard.pitTilesPerFighter = unsigned(config.policyValue(behavior::HsPitTilesPerFighter));
            hard.creaturesPerHatcheryTile = unsigned(config.policyValue(behavior::HsCreaturesPerHatcheryTile));
            hard.excludedRooms = config.roomList(behavior::HsExcludedRooms, 0);
            hard.shortGoldTicks = unsigned(config.policyValue(behavior::HsShortGoldTicks));
            hard.keepMana = config.policySwitch(behavior::HsKeepMana) && use.sacrifice;
            hard.keepManaImps = unsigned(config.policyValue(behavior::HsKeepManaImps));
            if (const auto &rewards = config[behavior::HsKeepManaFor]; rewards.set)
                for (int i = 0; i < rewards.value; ++i)
                    if (rewards.rooms[size_t(i)] < 64) hard.keepManaFor |= uint64_t(1) << rewards.rooms[size_t(i)];
            hard.keepManaSpells = hard.keepMana && use.battleStep ? uint32_t(config.policyValue(behavior::HsKeepManaSpells)) : 0;
            hard.keepManaTicks = unsigned(config.policyValue(behavior::HsKeepManaTicks));
            hard.healReserve = use.battleStep ? unsigned(config.policyValue(behavior::HsHealReserve)) : 0;
            hard.attackReserve = use.battleStep ? unsigned(config.policyValue(behavior::HsAttackReserve)) : 0;
            hard.callReserve = unsigned(config.policyValue(behavior::HsCallReserve));
            hard.stallTicks = unsigned(config.policyValue(behavior::HsRmStall));
            hard.retryTicks = unsigned(config.policyValue(behavior::HsRmRetry));
            hard.layoutRetryTicks = unsigned(config.policyValue(behavior::HsRmLayoutRetry));
            hard.loadPerImp = unsigned(config.policyValue(behavior::HsRmLoad));
            hard.secondLairTiles = unsigned(config.policyValue(behavior::HsRmLairTiles));
            hard.treasuryFullPercent = unsigned(config.policyValue(behavior::HsRmStoreFull));
            hard.treasuryStep = unsigned(config.policyValue(behavior::HsRmTreasuryStep));
            hard.hatcheryStep = unsigned(config.policyValue(behavior::HsRmHatcheryStep));
            hard.combatPitStep = unsigned(config.policyValue(behavior::HsRmPitStep));
            hard.libraryStep = unsigned(config.policyValue(behavior::HsRmLibraryStep));
            hard.templeStep = unsigned(config.policyValue(behavior::HsRmTempleStep));
            hard.recruitStep = unsigned(config.policyValue(behavior::HsRmRecruitStep));
            hard.payableWaitTicks = unsigned(config.policyValue(behavior::HsGoldPayWait));
            hard.urgentPercent = unsigned(config.policyValue(behavior::HsUrgentPercent));
            hard.pauseTicks = unsigned(config.policyValue(behavior::HsHandPause));
            hard.recoveryLimitTicks = unsigned(config.policyValue(behavior::HsOffRecovery));
            hard.recoveryMode = unsigned(config.policyValue(behavior::HsOffRecoveryMode));
            hard.recoveryMinimumTicks = unsigned(config.policyValue(behavior::HsOffRecoveryMinimum));
            hard.recoveryReassessTicks = unsigned(config.policyValue(behavior::HsOffRecoveryReassess));
            hard.recoveryStrengthPercent = unsigned(config.policyValue(behavior::HsOffRecoveryStrength));
            hard.recoveryGainPercent = unsigned(config.policyValue(behavior::HsOffRecoveryGain));
            hard.handGoesOn = config.policySwitch(behavior::HsOffHandGoesOn);
            hard.attackTurnTicks = unsigned(config.policyValue(behavior::HsOffAttackTurn));
            hard.homeFighters = unsigned(config.policyValue(behavior::HsOffHomeFighters));
            hard.homePercent = unsigned(config.policyValue(behavior::HsOffHomePercent));
            hard.homeHoldTicks = unsigned(config.policyValue(behavior::HsOffHomeHold));
            hard.everyTick = config.policySwitch(behavior::HsSchEvery);
            hard.reservedActions = unsigned(config.policyValue(behavior::HsSchReserved));
            hard.duringOperations = config.policySwitch(behavior::HsSchOperations);
            hard.fullTicks = unsigned(config.policyValue(behavior::HsRmFull));
            hard.layoutReusePercent = unsigned(config.policyValue(behavior::HsRmLayoutReuse));
            hard.libraryLayoutFirst = config.policySwitch(behavior::HsRmLayoutFirst);
            hard.bridgePatienceTicks = unsigned(config.policyValue(behavior::HsGoldBridgePatience));
            hard.mineReach = unsigned(config.policyValue(behavior::HsGoldMineReach));
            hard.mineBatch = unsigned(config.policyValue(behavior::HsGoldMineBatch));
            hard.mineTicks = unsigned(config.policyValue(behavior::HsGoldMineTicks));
            hard.handErrandAgainTicks = unsigned(config.policyValue(behavior::HsHandErrandAgain));
            hard.handHaulTicks = unsigned(config.policyValue(behavior::HsHandHaul));
            hard.createGold.goldThreshold = unsigned(config.policyValue(behavior::HsCgThreshold));
            hard.createGold.minimumMana = unsigned(config.policyValue(behavior::HsCgMinimumMana));
            hard.createGold.intervalTicks = unsigned(config.policyValue(behavior::HsCgIntervalTicks));
            hard.createGold.proactive = config.policyValue(behavior::HsCgPolicy) == 1;
            hard.createGold.beforeExchanges = config.policySwitch(behavior::HsCgBeforeExchanges);
            hard.createGold.beforeImps = config.policySwitch(behavior::HsCgBeforeImps);
            hard.createGold.beforeBattle = config.policySwitch(behavior::HsCgBeforeBattle);
            hard.createGold.incomeTicks = unsigned(config.policyValue(behavior::HsCgIncomeTicks));
            hard.createGold.expectedTicks = unsigned(config.policyValue(behavior::HsCgExpectedTicks));
            hard.createGold.maximumIncome = unsigned(config.policyValue(behavior::HsCgMaximumIncome));
            hard.createGold.firstBelow = unsigned(config.policyValue(behavior::HsCgFirstBelow));
            hard.wizardsLater = config.policySwitch(behavior::HsWizardsAfterResearch) && use.sacrifice;
            hard.wizardSpells = uint32_t(config.policyValue(behavior::HsWizardSpells));
            hard.exchangesFirst = config.policySwitch(behavior::HsExchangesBeforeTraining) && use.sacrifice;
            hard.exchangeReserve = unsigned(config.policyValue(behavior::HsReservedCreatures));
            hard.exchangeReserveTicks = unsigned(config.policyValue(behavior::HsReserveLimitTicks));
            hard.exchangeInterval = unsigned(config.policyValue(behavior::HsExchangeIntervalTicks));
            hard.hand = config.policySwitch(behavior::HsHand);
            constexpr behavior::Id handKinds[] = {behavior::HsHandWounded, behavior::HsHandHome, behavior::HsHandCare,
                behavior::HsHandTraining, behavior::HsHandResearch, behavior::HsHandGold};
            for (size_t i = 0; i < std::size(handKinds); ++i) hard.handPriority[i] = uint8_t(config.policyValue(handKinds[i]));
            hard.handMoves = unsigned(config.policyValue(behavior::HsHandMoves));
            hard.handWalk = unsigned(config.policyValue(behavior::HsHandWalk));
            hard.handImpWalk = unsigned(config.policyValue(behavior::HsHandImpWalk));
            hard.handAgainTicks = unsigned(config.policyValue(behavior::HsHandAgainTicks));
            hard.handImpAgainTicks = unsigned(config.policyValue(behavior::HsHandImpAgainTicks));
            hard.handReservePercent = unsigned(config.policyValue(behavior::HsHandReservePercent));
            hard.trainAfterSpells = use.trainingMoves && use.combatPitFirst ? uint32_t(config.policyValue(behavior::HsTrainAfterSpells)) : 0;
            hard.researchersKept = unsigned(config.policyValue(behavior::HsResearchersKept));
            hard.claimFirst = config.policySwitch(behavior::HsClaimFirst) && use.impLogistics;
            hard.spreadOut = config.policySwitch(behavior::HsSpreadOut) && use.impLogistics;
            hard.routeImps = use.impLogistics ? unsigned(config.policyValue(behavior::HsRouteImps)) : 0;
            hard.portalRouteImps = use.impLogistics ? unsigned(config.policyValue(behavior::HsPortalRouteImps)) : 0;
            hard.routeTakesMiners = config.policySwitch(behavior::HsRouteMiners) && use.impLogistics; // read with a number above
            hard.reserve = config.policySwitch(behavior::HsReserve);
            hard.reachablePercent = unsigned(config.policyValue(behavior::HsReachablePercent));
            hard.paydayPercent = unsigned(config.policyValue(behavior::HsPaydayPercent));
            hard.payableRoutes = config.policySwitch(behavior::HsPayableRoutes) && use.routePlanner;
            hard.sellForBridges = config.policySwitch(behavior::HsSellForBridges) && !use.freeRoomTiles;
            hard.sellRooms = config.roomList(behavior::HsSellRooms, 0);
            hard.devicesLevel = unsigned(config.policyValue(behavior::HsDevicesLevel));
            hard.dangerPercent = unsigned(config.policyValue(behavior::HsDangerPercent));
            hard.goldReachTiles = unsigned(config.policyValue(behavior::HsGoldReachTiles));
            hard.guardedByStrength = config.policySwitch(behavior::HsGuardedByStrength) && use.guardedObjectives;
            hard.guardedStrengthOnly = config.policySwitch(behavior::HsGuardedStrengthOnly);
            hard.guardedPercent[0] = unsigned(config.policyValue(behavior::HsGuardedPortalPercent));
            hard.guardedPercent[1] = unsigned(config.policyValue(behavior::HsGuardedGoldPercent));
            hard.guardedPercent[2] = unsigned(config.policyValue(behavior::HsGuardedOtherPercent));
            hard.guardedKeepPercent = unsigned(config.policyValue(behavior::HsGuardedKeepPercent));
            if (hard.rooms) {
                use.prepareRoom = use.expandRooms = false;
                use.loanAfterTicks = 0;
            }
        }
        const bool test24 = use.fullSizeSites || use.neutralClaimTicks || use.clearDevices || use.restoreRooms ||
            use.expandRooms || use.miningRelief || use.impRelocation || use.impLogistics || use.scheduler || use.welfare || use.rebuildDestroyed ||
            use.restoreAccess || use.rebuildIsolated || use.disposeBridges || use.elite || use.hard.any();
        const bool test15 = use.routePlanner || use.stagedPortals || use.heartCentred || !use.guardRoomConstruction || use.localTreasury ||
            use.expels();
        const bool mining = use.goldMarkBatchTiles || use.depositSizeWeight || use.miningRadius != 3 ||
            use.seamTilesPerAction != 1 || use.connectingEarthTiles || use.routeDigAhead != 1;
        const bool enhanced = policy.economy.any() || use.initialTilesPercent < 100 || !use.freeRoomTiles ||
            use.storageRecovery ||
            use.creatureRequestRooms != recon::allRooms || use.expansionRequestRooms != recon::allRooms ||
            use.basicRooms != 0 || use.capacityUntagRooms != recon::allRooms || use.combatPitFirst || use.pitPairing || use.killUnwanted || mining ||
            use.expansion || test15 || use.trainToLevel || use.levelGrantToLevel || use.sparringIsNoFight ||
            use.callToArmsConfirmTicks || use.attackReadinessCount || use.attackRoutePlanner || use.attackRefund ||
            use.infiniteGoldCover || use.sellCapturedEnemy || use.sellCapturedNeutral || use.army || !use.evacuateWounded ||
            use.woundedPassUntakeable || // its record
            (use.attackResponse && use.responseSkipsBlocked) ||
            use.rescue || test23 || test24 || use.primaryOpponent;
        use.memory = enhanced ? economy::memory(policy.economy, profile) : nullptr;
        for (const auto &entry : behavior::descriptors)
            own.anyRoomArea |= entry.kind == behavior::Kind::RoomArea && config[entry.id].set;
    }

    std::string quotedPath(const std::wstring &path); // below

    // Every profile a keeper of this match has, once; the others are not read.
    void readConfigurations() {
        for (auto &own : state.configurations) own = {};
        for (unsigned profile = 0; profile < profiles::count; ++profile)
            for (const int used : state.profile)
                if (used == int(profile)) {
                    readConfiguration(profile);
                    // In every diagnostic mode. A file that cannot be used leaves the original keeper.
                    const auto &own = state.configurations[profile];
                    if (own.status != ConfigStatus::Loaded) {
                        std::string text = "CONFIGURATION_NOT_USED status=";
                        text += statusName(own.status);
                        text += " path=" + quotedPath(own.path);
                        for (size_t i = 0; i < own.errors.size() && i < 8; ++i) text += " | " + own.errors[i];
                        reportError(text.c_str());
                    }
                    break;
                }
    }

    // The profile field a configuration entry names. Byte and word fields share one accessor pair.
    int readProfile(const dk2::MyComputerPlayer &cp, behavior::Id id) {
        switch (id) {
            case behavior::GoldSearchThreshold: return cp.tendancyMoney;
            case behavior::ActionsPerTick: return cp.tendancySpeed;
            case behavior::MaxImps: return cp.maximumImps;
            case behavior::TilesPerImp: return cp.tilesPerImpRatio;
            case behavior::RoomAreaDefault: return cp.defaultRoomSize;
            case behavior::TrapAndDoorUsage: return cp.trapAndDoorUsage;
            case behavior::ImprisonPercentage: return cp.imprisonPercentage;
            case behavior::PrisonerAction: return int(behavior::prisonerActionField::read(uint32_t(cp.flags2)));
            case behavior::AttackMinimumCreatures: return cp.iAMinimumCreatures;
            case behavior::AttackThreatSuperiority: return cp.iAThreatSuperiority;
            case behavior::AttackWaitBeforeAgain: return cp.waitBeforeAttackingAgain;
            case behavior::AttackMinimumCreatureLevel: return int(behavior::skillLevelField::read(cp.buildFlags));
            case behavior::DefenceThreatSuperiority: return cp.bAThreatSuperiority;
            case behavior::DefenceRetreatHealth: return cp.bARetreatHealth;
            case behavior::CallToArmsValue: return cp.bACallToArmsValue;
            case behavior::RemoveCallToArmsAfter: return cp.removeCallToArmsAfter;
            case behavior::RemoveCallToArmsEnemy: return cp.removeCallToArmsEnemyCreatures;
            case behavior::RemoveCallToArmsRange: return cp.removeCallToArmsWithinRange;
            case behavior::RemoveCallToArmsOwn: return cp.removeCallToArmsOwnCreatures;
            case behavior::AttackBreachPoints: return int(behavior::breachPointsField::read(uint32_t(cp.flags2)));
            case behavior::AttackTargetRoom: return int(behavior::attackTargetRoomField::read(uint32_t(cp.flags2)));
            case behavior::AttackStartRoom: return int(behavior::attackStartRoomField::read(uint32_t(cp.flags2)));
            case behavior::AttackAfterAllRooms:
                return int(behavior::attackAfterAllRoomsField::read(uint32_t(cp.buildFlags)));
            case behavior::AttackAfterResearch:
                return int(behavior::attackAfterResearchField::read(uint32_t(cp.buildFlags)));
            case behavior::AttackOnlyAttackers:
                return int(behavior::attackOnlyAttackersField::read(uint32_t(cp.buildFlags)));
            case behavior::DefRecallUnreinforced:
                return int(behavior::recallUnreinforcedField::read(uint32_t(cp.buildFlags)));
            default: return -1;
        }
    }

    template <class Field, class Dword> void writeField(Dword &flags, int value) {
        flags = Dword(Field::write(uint32_t(flags), unsigned(value)));
    }

    void writeProfile(dk2::MyComputerPlayer &cp, behavior::Id id, int value) {
        switch (id) {
            case behavior::GoldSearchThreshold: cp.tendancyMoney = uint16_t(value); break;
            case behavior::ActionsPerTick: cp.tendancySpeed = uint8_t(value); break;
            case behavior::MaxImps: cp.maximumImps = uint8_t(value); break;
            case behavior::TilesPerImp: cp.tilesPerImpRatio = uint8_t(value); break;
            case behavior::RoomAreaDefault: cp.defaultRoomSize = uint8_t(value); break;
            case behavior::TrapAndDoorUsage: cp.trapAndDoorUsage = uint8_t(value); break;
            case behavior::ImprisonPercentage: cp.imprisonPercentage = uint8_t(value); break;
            // A two-bit field of the second flags dword: only bits 28 and 29 change.
            case behavior::PrisonerAction:
                cp.flags2 = decltype(cp.flags2)(behavior::prisonerActionField::write(uint32_t(cp.flags2), unsigned(value)));
                break;
            case behavior::AttackMinimumCreatures: cp.iAMinimumCreatures = uint8_t(value); break;
            case behavior::AttackThreatSuperiority: cp.iAThreatSuperiority = uint16_t(value); break;
            case behavior::AttackWaitBeforeAgain: cp.waitBeforeAttackingAgain = uint8_t(value); break;
            // A four-bit field of the build flags dword: only bits 19 to 22 change.
            case behavior::AttackMinimumCreatureLevel:
                cp.buildFlags = decltype(cp.buildFlags)(behavior::skillLevelField::write(uint32_t(cp.buildFlags), unsigned(value)));
                break;
            case behavior::DefenceThreatSuperiority: cp.bAThreatSuperiority = uint16_t(value); break;
            case behavior::DefenceRetreatHealth: cp.bARetreatHealth = uint8_t(value); break;
            case behavior::CallToArmsValue: cp.bACallToArmsValue = uint16_t(value); break;
            case behavior::RemoveCallToArmsAfter: cp.removeCallToArmsAfter = uint16_t(value); break;
            case behavior::RemoveCallToArmsEnemy: cp.removeCallToArmsEnemyCreatures = uint8_t(value); break;
            case behavior::RemoveCallToArmsRange: cp.removeCallToArmsWithinRange = uint8_t(value); break;
            case behavior::RemoveCallToArmsOwn: cp.removeCallToArmsOwnCreatures = uint8_t(value); break;
            // Bit fields of the two flags dwords; every other bit is kept.
            case behavior::AttackBreachPoints: writeField<behavior::breachPointsField>(cp.flags2, value); break;
            case behavior::AttackTargetRoom: writeField<behavior::attackTargetRoomField>(cp.flags2, value); break;
            case behavior::AttackStartRoom: writeField<behavior::attackStartRoomField>(cp.flags2, value); break;
            case behavior::AttackAfterAllRooms:
                writeField<behavior::attackAfterAllRoomsField>(cp.buildFlags, value);
                break;
            case behavior::AttackAfterResearch:
                writeField<behavior::attackAfterResearchField>(cp.buildFlags, value);
                break;
            case behavior::AttackOnlyAttackers:
                writeField<behavior::attackOnlyAttackersField>(cp.buildFlags, value);
                break;
            case behavior::DefRecallUnreinforced:
                writeField<behavior::recallUnreinforcedField>(cp.buildFlags, value);
                break;
            default: break;
        }
    }

    // A room list or order as room names joined by '+' (the record's values are comma-separated); an objective list
    // as objective names; a policy count as its number or "all". `table` is the descriptor's room byte, which names
    // the table of a choice.
    std::string roomListText(behavior::Kind kind, const behavior::Setting &setting, unsigned table = 0) {
        if (kind == behavior::Kind::PolicyCount) return setting.value ? std::to_string(setting.value) : "all";
        if (kind == behavior::Kind::PolicyChoice) {
            const auto names = behavior::choiceNames(table);
            return unsigned(setting.value) < names.count ? names.names[size_t(setting.value)] : "?";
        }
        std::string text;
        const auto add = [&](unsigned type) {
            if (!text.empty()) text += '+';
            if (kind == behavior::Kind::ObjectiveList)
                text += type < std::size(behavior::objectiveNames) && behavior::objectiveNames[type]
                    ? behavior::objectiveNames[type] : "?";
            else if (kind == behavior::Kind::CreatureList)
                text += behavior::creatureName(type) ? behavior::creatureName(type) : "?";
            else if (kind == behavior::Kind::SpellList)
                text += type < std::size(behavior::spellNames) && behavior::spellNames[type] ? behavior::spellNames[type] : "?";
            else
                text += type < std::size(behavior::roomNames) && behavior::roomNames[type] ? behavior::roomNames[type] : "?";
        };
        if (kind == behavior::Kind::RoomOrder || kind == behavior::Kind::ObjectiveList ||
            kind == behavior::Kind::RoomSequence || kind == behavior::Kind::CreatureList) {
            for (int i = 0; i < setting.value; ++i) add(setting.rooms[size_t(i)]);
        } else {
            for (unsigned type = 1; type < 32; ++type)
                if ((uint32_t(setting.value) >> type) & 1) add(type);
        }
        return text.empty() ? "none" : text;
    }

    // The kinds whose value the records write as text (roomListText).
    bool listed(behavior::Kind kind) {
        return kind == behavior::Kind::RoomList || kind == behavior::Kind::RoomOrder ||
            kind == behavior::Kind::ObjectiveList || kind == behavior::Kind::PolicyCount ||
            kind == behavior::Kind::RoomSequence || kind == behavior::Kind::CreatureList ||
            kind == behavior::Kind::PolicyChoice || kind == behavior::Kind::SpellList;
    }

    // The configured order written into the profile's room order (+0x4C6, the fifteen bytes the selection
    // 004F93B0 reads): the listed rooms first, then the entries of the loaded order that are not listed, in their loaded
    // order (zeros included), cut to fifteen. The selection itself is unchanged.
    void writeRoomOrder(dk2::MyComputerPlayer &cp, const behavior::Setting &order) {
        uint8_t result[std::size(cp.roomList)]{};
        size_t length = 0;
        for (int i = 0; i < order.value && length < std::size(result); ++i) result[length++] = order.rooms[size_t(i)];
        for (const uint8_t room : cp.roomList) {
            if (length >= std::size(result)) break;
            bool listed = false;
            for (int i = 0; i < order.value; ++i) listed |= room != 0 && order.rooms[size_t(i)] == room;
            if (!listed) result[length++] = room;
        }
        std::memcpy(cp.roomList, result, sizeof(result));
    }

    // The buffer holds the longest single piece, the KEEPER_PROFILE field list (about 1,100 characters).
    void append(std::string &out, const char *format, ...) {
        char buffer[2048];
        va_list arguments;
        va_start(arguments, format);
        const int length = std::vsnprintf(buffer, sizeof(buffer), format, arguments);
        va_end(arguments);
        if (length > 0) out.append(buffer, std::min(size_t(length), sizeof(buffer) - 1));
    }

    // A quoted log value: the record format is space-separated key=value and the reader unescapes a backslash, so
    // quotes, backslashes and control characters inside a value are replaced.
    std::string quoted(std::string_view text) {
        std::string out = "\"";
        for (const char c : text)
            out += c == '"' ? '\'' : (c == '\\' ? '/' : (static_cast<unsigned char>(c) < 0x20 ? ' ' : c));
        return out + "\"";
    }

    std::string quotedPath(const std::wstring &path) {
        std::string utf8(path.size() * 4 + 1, '\0');
        const int length = WideCharToMultiByte(CP_UTF8, 0, path.c_str(), int(path.size()), utf8.data(),
            int(utf8.size()), nullptr, nullptr);
        utf8.resize(length > 0 ? size_t(length) : 0);
        for (auto &c : utf8)
            if (c == '\\') c = '/';
        return quoted(utf8);
    }

    // KEEPER_PROFILE: the profile exactly as the engine loaded it (preset tables, map-specific preset override or
    // level-authored values), before anything is applied. After a save load it is the saved profile, which contains
    // any profile field a previous session configured. With the start directions of the room search
    // (flag bits 10-11 and 12-13, written by 004F85F0 from the Heart position and the map centre) and that position.
    void recordProfile(const dk2::MyComputerPlayer &cp, bool controlled) {
        std::string fields;
        append(fields, "logical_player=%u configured_keeper=%u start_direction=%u centre_direction=%u heart_x=%u "
            "heart_y=%u gold_search_threshold=%u tendency_type=%u "
            "build_flags=0x%08X flags2=0x%08X feature_flags=0x%04X placing_researched_room_delay=%u room_area=%u "
            "trap_and_door_usage=%u max_imps=%u tiles_per_imp=%u imprison_percentage=%u retreat_health=%u "
            "special_search_chance=%u special_find_chance=%u flexibility=%u attack_minimum_creatures=%u "
            "attack_threat_superiority=%u defence_threat_superiority=%u call_to_arms_value=%u "
            "build_lost_room_after=%u special_range=%u neutral_room_range_heart=%u neutral_room_range_claimed=%u "
            "attack_use_creatures=%u actions_per_tick=%u openness=%u gold_value=%u mana_value=%u "
            "remove_call_to_arms_after=%u remove_call_to_arms_enemy=%u remove_call_to_arms_range=%u "
            "remove_call_to_arms_own=%u wait_before_attacking_again=%u attack_minimum_creature_level=%u "
            "prisoner_action=%u room_order=",
            unsigned(cp.cplayer->playerNumber), unsigned(controlled), unsigned((cp.flags >> 10) & 3),
            unsigned((cp.flags >> 12) & 3), unsigned(cp.cplayer->dungeonHeartPosition.x),
            unsigned(cp.cplayer->dungeonHeartPosition.y), unsigned(cp.tendancyMoney),
            unsigned(cp.tendancyType), unsigned(cp.buildFlags), unsigned(cp.flags2), unsigned(cp.flagsFFFF),
            unsigned(cp.minimumRandomTimeBeforePlacingReseachedRoom), unsigned(cp.defaultRoomSize),
            unsigned(cp.trapAndDoorUsage), unsigned(cp.maximumImps), unsigned(cp.tilesPerImpRatio),
            unsigned(cp.imprisonPercentage), unsigned(cp.bARetreatHealth), unsigned(cp.specialSearchChance),
            unsigned(cp.specialFindChance), unsigned(cp.flexibility), unsigned(cp.iAMinimumCreatures),
            unsigned(cp.iAThreatSuperiority), unsigned(cp.bAThreatSuperiority), unsigned(cp.bACallToArmsValue),
            unsigned(cp.buildLostRoomAfterMinimumTime), unsigned(cp.specialRange),
            unsigned(cp.neutralRoomRangeFromHeart), unsigned(cp.neutralRoomRangeFromClaimedArea),
            unsigned(cp.iAUseCreatures), unsigned(cp.tendancySpeed), unsigned(cp.openness), unsigned(cp.goldValue),
            unsigned(cp.manaValue), unsigned(cp.removeCallToArmsAfter), unsigned(cp.removeCallToArmsEnemyCreatures),
            unsigned(cp.removeCallToArmsWithinRange), unsigned(cp.removeCallToArmsOwnCreatures),
            unsigned(cp.waitBeforeAttackingAgain), behavior::skillLevelField::read(uint32_t(cp.buildFlags)),
            behavior::prisonerActionField::read(uint32_t(cp.flags2)));
        for (unsigned i = 0; i < std::size(cp.roomList); ++i)
            append(fields, "%s%u", i ? "," : "", unsigned(cp.roomList[i]));
        emitKeeperConfiguration("KEEPER_PROFILE", cp, fields.c_str());
    }

    // The parts of a list too long for one record (a record holds 12 KiB, the diagnostics add their
    // prefix). Cut between items, never inside one; an empty list is one empty part.
    std::vector<std::string> listParts(const std::string &text) {
        constexpr size_t partLength = 3500;
        std::vector<std::string> parts;
        size_t begin = 0;
        while (text.size() - begin > partLength) {
            size_t cut = text.rfind(',', begin + partLength);
            if (cut == std::string::npos || cut <= begin) cut = text.find(',', begin);
            if (cut == std::string::npos) break;
            parts.push_back(text.substr(begin, cut - begin));
            begin = cut + 1;
        }
        parts.push_back(text.substr(begin));
        return parts;
    }

    // BEHAVIOR_VALUES: the parts of a list of BEHAVIOR_CONFIG (of=values) or BEHAVIOR_APPLIED (of=policy_branches).
    void recordParts(const dk2::MyComputerPlayer &cp, const char *of, const std::vector<std::string> &parts) {
        for (size_t i = 0; i < parts.size(); ++i) {
            std::string fields;
            append(fields, "of=%s part=%u parts=%u values=", of, unsigned(i + 1), unsigned(parts.size()));
            fields += parts[i];
            emitKeeperConfiguration("BEHAVIOR_VALUES", cp, fields.c_str());
        }
    }

    // A file that cannot be used is never passed over in silence. The match goes on as the original
    // computer player (unchanged: an invalid file is applied in no part), and a message in its own thread, which holds
    // up neither the game nor the simulation, names the first errors. Once per match start with such a file.
    DWORD WINAPI showConfigurationNotice(void *text) {
        auto *const message = static_cast<std::wstring *>(text);
        MessageBoxW(nullptr, message->c_str(), L"Advanced AI Overhaul: a behaviour configuration was not applied",
            MB_OK | MB_ICONWARNING | MB_SETFOREGROUND | MB_TOPMOST);
        delete message;
        return 0;
    }

    void noticeUnusableConfiguration(const ProfileConfiguration &own) {
        std::string text = own.status == ConfigStatus::Rejected ? "The behaviour configuration is invalid" :
            "The behaviour configuration cannot be read";
        text += ", so no value of it is applied: its AAO keepers play this match as the original computer player.\n\n";
        for (size_t i = 0; i < own.errors.size() && i < 8; ++i) text += own.errors[i] + "\n";
        if (own.rejections > 8) append(text, "... and %u more, see the match log.\n", own.rejections - 8);
        std::wstring wide(text.size() + 1, L'\0');
        const int length = MultiByteToWideChar(CP_UTF8, 0, text.data(), int(text.size()), wide.data(), int(wide.size()));
        wide.resize(length > 0 ? size_t(length) : 0);
        wide += L"\nFile: " + own.path + L"\nCorrect the file and start a new match: it is read at every match start.";
        auto *const message = new std::wstring(std::move(wide));
        const HANDLE thread = CreateThread(nullptr, 0, showConfigurationNotice, message, 0, nullptr);
        if (thread) CloseHandle(thread);
        else delete message;
    }

    // BEHAVIOR_CONFIG: what was read and, in the BEHAVIOR_VALUES records after it, what every entry resolves to.
    void recordConfiguration(const dk2::MyComputerPlayer &cp, bool applied) {
        auto &own = configurationOf(cp);
        std::string fields;
        // The profile whose file it is.
        const int profile = state.profile[unsigned(cp.cplayer->playerNumber)];
        append(fields, "status=%s mode=%s applied=%u entries=%u overrides=%u errors=%u reconstruction_override=%s "
            "profile_name=%s file=%s path=",
            statusName(own.status), roomModeName(), unsigned(applied), own.entries, own.config.overrides(),
            own.rejections, own.reconstructionOverride ? "native" : "none",
            profiles::table[profile == profiles::none ? profiles::defaultProfile : unsigned(profile)].name,
            own.fromLegacy ? "own_earlier_name" : own.fromDefault ? "supplied_default" : "own");
        fields += quotedPath(own.path);
        // A file of the earlier name with entries this version retired: opening the launcher once carries it over.
        if (own.legacyRejected) fields += " earlier_file=not_accepted";
        if (!own.errors.empty()) {
            std::string joined;
            for (const auto &error : own.errors) {
                if (joined.size() > 1500) break;
                joined += joined.empty() ? "" : "; ";
                joined += error;
            }
            fields += " error_text=" + quoted(joined);
        }
        std::string values;
        for (const auto &entry : behavior::descriptors) {
            const auto &setting = own.config[entry.id];
            append(values, "%s%s.%s:", values.empty() ? "" : ",", entry.section, entry.key);
            if (!setting.set) values += "native";
            else if (listed(entry.kind))
                values += roomListText(entry.kind, setting, behavior::choiceTable(entry));
            else append(values, "%d", setting.value);
        }
        // The values follow in records of their own; one record could not hold them (RECORD_CLIPPED).
        const auto parts = listParts(values);
        append(fields, " listed=%u values_parts=%u", unsigned(std::size(behavior::descriptors)), unsigned(parts.size()));
        emitKeeperConfiguration("BEHAVIOR_CONFIG", cp, fields.c_str());
        for (size_t i = 0; i < own.problems.size(); ++i) {
            const auto &problem = own.problems[i];
            fields.clear();
            append(fields, "reason=CONFIGURATION_REJECTED error=%u errors=%u line=%u entry=", unsigned(i + 1),
                own.rejections, problem.line);
            fields += quoted(problem.entry) + " value=" + quoted(problem.value) + " problem=" + quoted(problem.reason);
            emitKeeperConfiguration("BEHAVIOR_CONFIG_ERROR", cp, fields.c_str());
        }
        recordParts(cp, "values", parts);
        if ((own.status == ConfigStatus::Rejected || own.status == ConfigStatus::Unreadable) && !own.noticeShown) {
            own.noticeShown = true;
            noticeUnusableConfiguration(own);
        }
    }

    // Writes the configured profile fields and records each loaded and configured value.
    void applyProfile(dk2::MyComputerPlayer &cp) {
        const auto &own = configurationOf(cp);
        std::string changes;
        unsigned writes = 0, changed = 0;
        for (const auto &entry : behavior::descriptors) {
            if ((entry.kind != behavior::Kind::Profile && entry.kind != behavior::Kind::ProfileSwitch) || !own.config[entry.id].set) continue;
            const int loaded = readProfile(cp, entry.id);
            // The number of Imps is a limit: a map preset with fewer (Caverns, Clover) keeps its own.
            const int value = entry.id == behavior::MaxImps && loaded >= 0 ? std::min(loaded, own.config[entry.id].value)
                                                                         : own.config[entry.id].value;
            writeProfile(cp, entry.id, value);
            append(changes, "%s%s.%s:%d>%d", writes ? "," : "", entry.section, entry.key, loaded, value);
            ++writes;
            changed += loaded != value;
        }
        // The room order, a fifteen-byte profile field.
        if (own.config[behavior::PriOrder].set) {
            const auto &order = own.config[behavior::PriOrder];
            std::string loaded, written;
            for (unsigned i = 0; i < std::size(cp.roomList); ++i) append(loaded, "%s%u", i ? "+" : "", unsigned(cp.roomList[i]));
            writeRoomOrder(cp, order);
            for (unsigned i = 0; i < std::size(cp.roomList); ++i) append(written, "%s%u", i ? "+" : "", unsigned(cp.roomList[i]));
            append(changes, "%srooms.priority.order:%s>%s", writes ? "," : "", loaded.c_str(), written.c_str());
            ++writes;
            changed += loaded != written;
        }
        std::string fields;
        append(fields, "profile_writes=%u profile_changed=%u room_areas=%u task_timeout_ticks=%d "
            "training_review_chance=%u defensive_review_chance=%u functions_disabled=",
            writes, changed, unsigned(own.anyRoomArea), own.configured.taskTimeoutTicks,
            own.configured.trainingReviewChance, own.configured.defensiveReviewChance);
        bool none = true;
        for (const auto &entry : behavior::descriptors)
            if (entry.kind == behavior::Kind::Switch && !own.config.enabled(entry.id)) {
                append(fields, "%s%s", none ? "" : ",", entry.key);
                none = false;
            }
        if (none) fields += "none";
        fields += " reconstructed=";
        none = true;
        for (const auto &entry : behavior::descriptors)
            if (entry.kind == behavior::Kind::Reconstruction && own.config.reconstructed(entry.id)) {
                append(fields, "%s%s", none ? "" : ",", entry.key);
                none = false;
            }
        if (none) fields += "none";
        // The [economy] corrections that act for this keeper.
        fields += " economy_corrections=";
        none = true;
        for (const auto &entry : behavior::descriptors) {
            const bool ticks = entry.kind == behavior::Kind::CorrectionTicks;
            if ((!ticks && entry.kind != behavior::Kind::Correction) || !own.config.corrected(entry.id)) continue;
            append(fields, "%s%s", none ? "" : ",", entry.key);
            if (ticks) append(fields, ":%d", own.config[entry.id].value);
            none = false;
        }
        if (none) fields += "none";
        // The other policy branches that act for this keeper. The list follows in BEHAVIOR_VALUES records
        // (of=policy_branches).
        std::string branches;
        none = true;
        for (const auto &entry : behavior::descriptors) {
            const auto kind = entry.kind;
            if (kind != behavior::Kind::PolicyValue && kind != behavior::Kind::PolicySwitch && !listed(kind)) continue;
            const auto &setting = own.config[entry.id];
            if (!setting.set) continue;
            append(branches, "%s%s.%s:", none ? "" : ",", entry.section, entry.key);
            if (listed(kind)) branches += roomListText(kind, setting, behavior::choiceTable(entry));
            else append(branches, "%d", setting.value);
            none = false;
        }
        if (none) branches = "none";
        const auto parts = listParts(branches);
        append(fields, " policy_branches_parts=%u changes=", unsigned(parts.size()));
        fields += writes ? changes : "none";
        emitKeeperConfiguration("BEHAVIOR_APPLIED", cp, fields.c_str());
        recordParts(cp, "policy_branches", parts);
        // BEHAVIOR_IDLE: what the file asks for and this keeper does not use, each with the setting it lacks or the one that has
        // taken its place. Written for every keeper, also with nothing idle, so that its absence is never read as "none".
        const auto idle = behavior::idleSettings(own.config);
        std::string lacking, replaced;
        unsigned lacks = 0, replacements = 0;
        const auto key = [](behavior::Id id) {
            return std::string(behavior::descriptors[id].section) + "." + behavior::descriptors[id].key;
        };
        for (const auto &entry : idle) {
            std::string &list = entry.replaced ? replaced : lacking;
            unsigned &count = entry.replaced ? replacements : lacks;
            if (list.size() < 3000) list += (count ? "," : "") + key(entry.setting) + ":" + (entry.need == behavior::Count ? "none" : key(entry.need));
            ++count;
        }
        std::string idleFields;
        append(idleFields, "reason=SETTINGS_IDLE count=%u idle=", lacks);
        idleFields += lacks ? lacking : "none";
        append(idleFields, " replaced_count=%u replaced=", replacements);
        idleFields += replacements ? replaced : "none";
        append(idleFields, " max_imps=%u actions_per_tick=%u", unsigned(cp.maximumImps), unsigned(cp.tendancySpeed));
        emitKeeperConfiguration("BEHAVIOR_IDLE", cp, idleFields.c_str());
    }

    bool validKeeper(const dk2::MyComputerPlayer &cp) {
        return cp.world == &dk2::CWorld_instance && cp.cplayer && cp.cplayer->computerPlayerOn &&
            unsigned(cp.cplayer->playerNumber) < keeperSlots && cp.cplayer->pComputerPlayer == &cp &&
            cp.cplayer->plist == &cp.world->playerList &&
            sceneObject<dk2::CPlayer>(cp.cplayer->f0_tagId) == cp.cplayer;
    }

    // The keeper the configuration is applied to, or null.
    KeeperRecord *activeKeeper(const dk2::MyComputerPlayer &cp) {
        if (!cp.cplayer || unsigned(cp.cplayer->playerNumber) >= keeperSlots) return nullptr;
        auto &record = state.keepers[unsigned(cp.cplayer->playerNumber)];
        return record.active ? &record : nullptr;
    }

    // NATIVE_AI_FUNCTION: which implementation a call site of a reconstructed function runs for the configured keeper,
    // at its first call and at every tenfold count. Written before the call; it reads only the policy and the counter.
    enum PilotSite : unsigned {
        PlanningSite, SiteSelectionSite, GoldSearchSite, PlotDigSite, TileBuildSite, MessageSite, RouteStartSite,
        SeamDigSite, RouteDigSite, ArmyReadinessSite, TrainingMovesSite, ResearcherRoomSite, JobMovesSite,
        SpecialsSite, PrisonerMovesSite, WoundedRetreatSite, AttackManagementSite, CallToArmsRemovalSite,
        AttackPlanningSite, BattleStepSite, AttackResponseSite
    };
    // One counter per site: a site added without growing the array would index past it.
    static_assert(AttackResponseSite + 1 == std::tuple_size<decltype(KeeperRecord::pilotCalls)>::value, "one counter per site");

    void recordPilotCall(const dk2::MyComputerPlayer &cp, PilotSite site, const recon::Use &use) {
        auto *record = activeKeeper(cp);
        if (!record) return;
        const unsigned count = ++record->pilotCalls[site];
        unsigned decade = 1;
        while (decade <= count / 10) decade *= 10;
        if (count != decade) return;
        static const char *const reconstructed = "reconstructed", *const original = "original";
        char fields[384]; // the attack planning record with its six callees needs more than 256
        switch (site) {
            case PlanningSite:
                // The callees 004FBE00 and 004FC3B0 run as their reconstruction only inside the reconstructed
                // planning; the original planning calls the originals, so the record shows the implementation that runs.
                // The deposit scan 00501C10 likewise.
                std::snprintf(fields, sizeof(fields),
                    "function=room_planning address=004FC690 implementation=%s room_selection_004F93B0=%s "
                    "room_expansion_004FBE00=%s claim_route_tile_004FC3B0=%s gold_deposit_scan_00501C10=%s calls=%u",
                    use.roomPlanning ? reconstructed : original, use.roomSelection ? reconstructed : original,
                    use.roomPlanning && use.roomExpansion ? reconstructed : original,
                    use.roomPlanning && use.claimRouteTile ? reconstructed : original,
                    use.roomPlanning && use.goldDepositScan ? reconstructed : original, count);
                break;
            case SiteSelectionSite:
                std::snprintf(fields, sizeof(fields),
                    "function=room_site_selection address=004FCE70 implementation=%s site_search_005012A0=%s calls=%u",
                    use.roomSiteSelection ? reconstructed : original,
                    use.roomSiteSelection ? reconstructed : original, count);
                break;
            case GoldSearchSite:
                // The reconstructed gold search calls the deposit scan through its dispatcher.
                std::snprintf(fields, sizeof(fields),
                    "function=gold_search address=004FD590 implementation=%s gold_deposit_scan_00501C10=%s calls=%u",
                    use.goldSearch ? reconstructed : original,
                    use.goldSearch && use.goldDepositScan ? reconstructed : original, count);
                break;
            case PlotDigSite:
                std::snprintf(fields, sizeof(fields),
                    "function=room_plot_dig address=004FD030 implementation=%s calls=%u",
                    use.roomPlotDig ? reconstructed : original, count);
                break;
            case TileBuildSite:
                std::snprintf(fields, sizeof(fields),
                    "function=room_tile_build address=004FD2B0 implementation=%s calls=%u",
                    use.roomTileBuild ? reconstructed : original, count);
                break;
            case MessageSite:
                // The reconstructed handler calls the room selection and the gold untag through their dispatchers;
                // the original handler calls the originals. The disposal of an angry creature likewise. The two
                // threat readers likewise, and the local strength 004FAC40 inside a
                // reconstructed reader. The reaction function 004F9710 stays original.
                std::snprintf(fields, sizeof(fields),
                    "function=message_handling address=004FA400 implementation=%s room_selection_004F93B0=%s "
                    "gold_untag_004FA7C0=%s angry_creature_disposal_004F9520=%s position_threat_004F9B90=%s "
                    "room_threat_004FA000=%s local_strength_004FAC40=%s calls=%u",
                    use.messageHandling ? reconstructed : original,
                    use.messageHandling && use.roomSelection ? reconstructed : original,
                    use.messageHandling && use.goldUntag ? reconstructed : original,
                    use.messageHandling && use.angryCreatureDisposal ? reconstructed : original,
                    use.messageHandling && use.positionThreat ? reconstructed : original,
                    use.messageHandling && use.roomThreat ? reconstructed : original,
                    use.messageHandling && (use.positionThreat || use.roomThreat) && use.localStrength ? reconstructed
                                                                                                      : original,
                    count);
                break;
            case RouteStartSite: // task phase 5
                std::snprintf(fields, sizeof(fields),
                    "function=gold_route_start address=004FD660 implementation=%s calls=%u",
                    use.goldRouteStart ? reconstructed : original, count);
                break;
            case SeamDigSite: // task phase 6
                std::snprintf(fields, sizeof(fields),
                    "function=gold_seam_dig address=004FD750 implementation=%s calls=%u",
                    use.goldSeamDig ? reconstructed : original, count);
                break;
            case RouteDigSite: // task phase 7; the enemy-land test runs reconstructed only inside the
                               // reconstructed route dig (the original route dig calls the original test)
                std::snprintf(fields, sizeof(fields),
                    "function=route_dig address=004FDC50 implementation=%s enemy_land_test_004FDB90=%s calls=%u",
                    use.routeDig ? reconstructed : original,
                    use.routeDig && use.enemyLandTest ? reconstructed : original, count);
                break;
            case ArmyReadinessSite: // the level grant switch acts only inside the reconstruction
                std::snprintf(fields, sizeof(fields),
                    "function=army_readiness address=004FAB10 implementation=%s level_grant=%s calls=%u",
                    use.armyReadiness ? reconstructed : original,
                    !use.armyReadiness || use.levelGrant ? "made" : "skipped", count);
                break;
            case TrainingMovesSite:
                std::snprintf(fields, sizeof(fields),
                    "function=training_moves address=004FF5C0 implementation=%s calls=%u",
                    use.trainingMoves ? reconstructed : original, count);
                break;
            case ResearcherRoomSite: // the tick's call of 004FA8D0
                std::snprintf(fields, sizeof(fields),
                    "function=researcher_room address=004FA8D0 implementation=%s calls=%u",
                    use.researcherRoom ? reconstructed : original, count);
                break;
            case JobMovesSite: // The job tests run reconstructed only inside the reconstructed job moves (the
                               // original job moves reach the original tests through the job table); the researcher
                               // room inside the research job test likewise only inside the reconstructed test, and the
                               // readiness test inside the training job test only inside the reconstructed test.
                std::snprintf(fields, sizeof(fields),
                    "function=job_moves address=00503690 implementation=%s research_job_test_00502E90=%s "
                    "training_job_test_00502EF0=%s researcher_room_004FA8D0=%s army_readiness_004FAB10=%s calls=%u",
                    use.jobMoves ? reconstructed : original,
                    use.jobMoves && use.researchJobTest ? reconstructed : original,
                    use.jobMoves && use.trainingJobTest ? reconstructed : original,
                    use.jobMoves && use.researchJobTest && use.researcherRoom ? reconstructed : original,
                    use.jobMoves && use.trainingJobTest && use.armyReadiness ? reconstructed : original, count);
                break;
            case SpecialsSite:
                std::snprintf(fields, sizeof(fields),
                    "function=special_activation address=00500520 implementation=%s calls=%u",
                    use.specialActivation ? reconstructed : original, count);
                break;
            case PrisonerMovesSite:
                std::snprintf(fields, sizeof(fields),
                    "function=prisoner_moves address=005006D0 implementation=%s calls=%u",
                    use.prisonerMoves ? reconstructed : original, count);
                break;
            case WoundedRetreatSite:
                std::snprintf(fields, sizeof(fields),
                    "function=wounded_retreat address=004FF260 implementation=%s calls=%u",
                    use.woundedRetreat ? reconstructed : original, count);
                break;
            case AttackManagementSite: // The attack front, and the removal test it calls, run reconstructed
                                       // only inside the reconstructed attack management (the original 004FECE0 calls
                                       // the originals).
                std::snprintf(fields, sizeof(fields),
                    "function=attack_management address=004FECE0 implementation=%s attack_front_004FE9C0=%s "
                    "call_to_arms_removal_004FEFC0=%s calls=%u",
                    use.attackManagement ? reconstructed : original,
                    use.attackManagement && use.attackFront ? reconstructed : original,
                    use.attackManagement && use.callToArmsRemoval ? reconstructed : original, count);
                break;
            case CallToArmsRemovalSite: // the tick's call of 004FEFC0
                std::snprintf(fields, sizeof(fields),
                    "function=call_to_arms_removal address=004FEFC0 implementation=%s calls=%u",
                    use.callToArmsRemoval ? reconstructed : original, count);
                break;
            case AttackPlanningSite: // The four helpers run reconstructed only inside the reconstructed attack
                                     // planning (the original 004FAEF0 calls the originals); so do its readiness test
                                     // and researcher room, which run under the native policy.
                std::snprintf(fields, sizeof(fields),
                    "function=attack_planning address=004FAEF0 implementation=%s furthest_room_004FADF0=%s "
                    "tile_position_004FBD80=%s level_threat_004FBDB0=%s local_strength_004FAC40=%s "
                    "army_readiness_004FAB10=%s researcher_room_004FA8D0=%s calls=%u",
                    use.attackPlanning ? reconstructed : original,
                    use.attackPlanning && use.furthestRoom ? reconstructed : original,
                    use.attackPlanning && use.tilePosition ? reconstructed : original,
                    use.attackPlanning && use.levelThreat ? reconstructed : original,
                    use.attackPlanning && use.localStrength ? reconstructed : original,
                    use.attackPlanning && use.armyReadiness ? reconstructed : original,
                    use.attackPlanning && use.researcherRoom ? reconstructed : original, count);
                break;
            case BattleStepSite: // The local strength runs reconstructed only inside the reconstructed
                                 // battle step (the original 00503060 calls the original 004FAC40).
                std::snprintf(fields, sizeof(fields),
                    "function=battle_step address=00503060 implementation=%s local_strength_004FAC40=%s calls=%u",
                    use.battleStep ? reconstructed : original,
                    use.battleStep && use.localStrength ? reconstructed : original, count);
                break;
            case AttackResponseSite: // not reconstructed, Flame's own C++ of the function runs
                std::snprintf(fields, sizeof(fields),
                    "function=attack_response address=004FE0B0 implementation=%s response_to_threat_fix=%u "
                    "blocking_response_to_threat_fix=%u calls=%u",
                    use.attackResponse ? reconstructed : "flame", unsigned(!use.attackResponse || use.responseOnOwnLand),
                    unsigned(!use.attackResponse || use.responseSkipsBlocked), count);
                break;
        }
        emitKeeperConfiguration("NATIVE_AI_FUNCTION", cp, fields);
    }
}

aao::RoomMode aao::configuredRoomMode() {
    switch (launch()) {
        case Launch::Active: return RoomMode::Active;
        case Launch::Shadow: return RoomMode::Shadow;
        case Launch::Menu: return designatedKeepers() ? RoomMode::Active : RoomMode::Off;
        case Launch::Off: break;
    }
    return RoomMode::Off;
}

const char *aao::roomModeName() {
    switch (configuredRoomMode()) {
        case RoomMode::Active: return "active";
        case RoomMode::Shadow: return "shadow";
        case RoomMode::Off: break;
    }
    return launch() == Launch::Menu ? "menu" : "off";
}

bool aao::aaoOffered() { return launch() == Launch::Menu || launch() == Launch::Active; }

namespace {
    // DK2_AAO_PROFILE: the profile's name; read once, as the other launcher variables are.
    struct LauncherProfile {
        int profile = profiles::none; // none: the variable names no profile of the table
        bool named = false;           // the variable is set
    };
    const LauncherProfile &launcherProfileVariable() {
        static const LauncherProfile chosen = [] {
            LauncherProfile result;
            char value[40]{};
            const auto length = GetEnvironmentVariableA("DK2_AAO_PROFILE", value, DWORD(std::size(value)));
            result.named = length != 0;
            if (length && length < std::size(value)) result.profile = profiles::fromName(value);
            return result;
        }();
        return chosen;
    }
}

unsigned aao::launcherProfile() {
    const auto &chosen = launcherProfileVariable();
    return chosen.profile == profiles::none ? profiles::defaultProfile : unsigned(chosen.profile);
}

const char *aao::launcherProfileName() {
    const auto &chosen = launcherProfileVariable();
    return chosen.named && chosen.profile == profiles::none ? "unknown" : profiles::table[launcherProfile()].name;
}

unsigned aao::designatedKeeper() { return launch() == Launch::Active ? configuredRoomKeeper() : 0; }

uint32_t aao::aaoKeepers() { return designatedKeepers(); }

// The designation outlives the running match: the match log opens before beginKeeperMatch and closes after
// endKeeperMatch, and its records name the keepers all the same. designateKeepers clears it at every map load.
bool aao::keeperDesignated(unsigned logicalPlayer) {
    return configuredRoomMode() == RoomMode::Active && logicalPlayer < keeperSlots &&
        state.profile[logicalPlayer] != profiles::none;
}

const char *aao::keeperProfileName(unsigned logicalPlayer) {
    return keeperDesignated(logicalPlayer) ? profiles::table[state.profile[logicalPlayer]].name : nullptr;
}

const wchar_t *aao::keeperProfileLabel(unsigned logicalPlayer) {
    return keeperControlledByAao(logicalPlayer) ? profiles::table[state.profile[logicalPlayer]].label : nullptr;
}

// The Observer HUD's Strategy Inspector asks for one keeper per game tick. Reads only: the player list, the keeper's
// record of this module and, through economy::strategyView, fields of the native computer player and of AAO's memory.
bool aao::strategyView(unsigned logicalPlayer, strategy::View &view) {
    view = strategy::View{};
    view.number = uint8_t(logicalPlayer);
    if (logicalPlayer >= keeperSlots) return false;
    auto &world = dk2::CWorld_instance;
    SceneTags seen;
    for (unsigned tag = world.playerList.allocatedList; tag;) {
        const auto *player = sceneObject<dk2::CPlayer>(tag, seen);
        if (!player || player->plist != &world.playerList) break;
        tag = player->nextIdx;
        if (unsigned(player->playerNumber) != logicalPlayer) continue;
        if (!player->computerPlayerOn || !player->pComputerPlayer) {
            view.source = strategy::Source::Human;
            return true;
        }
        const dk2::MyComputerPlayer &computer = *player->pComputerPlayer;
        if (!validKeeper(computer)) return false;
        // The policy the keeper's tick runs with (nativeKeeperTick): its profile's once applied, else the original.
        const bool active = state.keepers[logicalPlayer].active;
        const recon::Use &use = (active ? configurationOf(computer).configured : stockPolicy).reconstruction;
        view.source = !active ? strategy::Source::Original
            : use.memory ? strategy::Source::Aao : strategy::Source::AaoNative;
        economy::strategyView(computer, use, world.getGameTick(), view);
        return true;
    }
    return false;
}

// Diagnostics only (work_facts.h). The slot's native fields are the same for every computer keeper; what AAO's memory
// knows is added for a keeper AAO plays.
bool aao::workFacts(const dk2::MyComputerPlayer &computer, bool supply, work::KeeperFacts &facts) {
    facts = {};
    if (!validKeeper(computer)) return false;
    const unsigned number = unsigned(computer.cplayer->playerNumber);
    if (number >= keeperSlots) return false;
    const bool active = state.keepers[number].active;
    const recon::Use &use = (active ? configurationOf(computer).configured : stockPolicy).reconstruction;
    facts.slot.phase = (uint32_t(computer.flags) >> 22) & 0xF;
    facts.slot.next = (uint32_t(computer.flags) >> 26) & 0xF;
    facts.slot.allBuilt = (computer.flags & MCPF_AllRoomsBuilt) != 0;
    facts.trainingLevel = use.trainToLevel ? use.trainToLevel : aao::model::skillLevel(computer);
    // The reads take the keeper as the decisions do; workSupply changes nothing of it.
    const recon::WorkSupply seen = recon::workSupply(const_cast<dk2::MyComputerPlayer &>(computer), use, supply);
    facts.slot.tileKnown = seen.tileKnown;
    facts.slot.solid = seen.solid;
    facts.slot.liquid = seen.liquid;
    facts.slot.own = seen.own;
    facts.slot.bridgeUnpaid = seen.bridgeUnpaid;
    facts.slot.parkedRoom = seen.parkedRoom;
    facts.plotTiles = seen.plotTiles;
    facts.rooms = seen.rooms;
    if (active && use.memory) economy::workView(computer, use, computer.world->getGameTick(), facts);
    return true;
}

aao::KeeperList aao::aaoKeeperList() { return keeperList(designatedKeepers()); }

aao::KeeperList aao::keeperList(uint32_t numbers) {
    KeeperList list{};
    size_t used = 0;
    for (unsigned number = 0; number < keeperSlots; ++number)
        if ((numbers >> number & 1) != 0 && used + 2 < std::size(list.text)) {
            if (used) list.text[used++] = '+';
            list.text[used++] = char('0' + number);
        }
    if (!used) std::memcpy(list.text, "none", 5);
    return list;
}

// A new Skirmish: the keepers chosen in the lobby, where the launcher's keeper is the choice of an
// untouched row, and the local keeper when the launcher names it (number 3; the AI vs AI mode; the lobby has no
// choice for it). The local keeper is the one the computer player took over (ai_vs_ai.cpp): keeper 3 in the original
// seating, the keeper of the local row's colour otherwise.
// A loaded game: the keepers the save marks; a save without marks follows the launcher.
// The launcher's keeper gets the launcher's profile (DK2_AAO_PROFILE, else the default profile).
void aao::designateKeepers(bool loadedFromSave) {
    state.fromSave = loadedFromSave;
    if (!loadedFromSave) economy::forgetLoadedMemory();
    state.profile.fill(profiles::none);
    state.source = "none";
    const auto mode = launch();
    const auto &config = dk2::MyResources_instance.gameCfg;
    if (mode == Launch::Off || config.useFe_playMode != skirmishMode || config.useFe3d || config.useFe2d_unk1) return;
    const auto followLauncher = [](unsigned keeper) {
        state.profile[keeper] = int(launcherProfile());
        state.source = "launcher";
        // The launchers name only profiles of the table; any other name is an error of the launch, not a choice.
        if (std::strcmp(launcherProfileName(), "unknown") == 0)
            reportError("LAUNCHER_PROFILE_UNKNOWN variable=DK2_AAO_PROFILE played=default");
    };
    if (mode == Launch::Shadow) return followLauncher(configuredRoomKeeper());
    if (loadedFromSave) {
        readSaveMarks();
        state.source = "save";
        if (!designatedKeepers() && mode == Launch::Active) followLauncher(configuredRoomKeeper());
        return;
    }
    for (unsigned keeper = 0; keeper < keeperSlots; ++keeper) state.profile[keeper] = lobby::chosenProfile(keeper);
    if (designatedKeepers()) state.source = "lobby";
    if (designatedKeeper() == 3) {
        const bool lobbyToo = designatedKeepers() != 0;
        const unsigned local = aiVsAiLocalKeeper();
        followLauncher(local >= 3 && local < keeperSlots ? local : 3u);
        if (lobbyToo) state.source = "launcher_and_lobby";
    }
}

// The launcher's keeper: the keeper AAO plays without a choice in the lobby. The number names a row of the lobby in
// its original seating (3 the local row, 4 the first computer row, and so on): the row keeps the launcher's profile
// when the lobby gives it another colour (lobby_keepers.cpp, designateKeepers). Number 3, the local row, is
// accepted as well; it is a computer keeper only in the AI vs AI mode (ai_vs_ai.cpp hands it to the native computer
// player), so with any other launch nothing ticks for it and nothing is applied. Without the variable the number is 4.
unsigned aao::configuredRoomKeeper() {
    static const auto keeper = [] {
        wchar_t value[4]{};
        const auto length = GetEnvironmentVariableW(L"DK2_AAO_ROOM_KEEPER", value, DWORD(std::size(value)));
        return length == 1 && value[0] >= L'3' && value[0] <= L'9' ? unsigned(value[0] - L'0') : 4u;
    }();
    return keeper;
}

bool aao::keeperControlledByAao(unsigned logicalPlayer) {
    return keeperDesignated(logicalPlayer) && state.supportedMatch;
}

// Skirmish only: the campaign, My Pet Dungeon and network play keep the original computer player.
void aao::beginKeeperMatch() {
    const auto &config = dk2::MyResources_instance.gameCfg;
    state.supportedMatch = config.useFe_playMode == skirmishMode && !config.useFe3d && !config.useFe2d_unk1;
    state.keepers = {};
    economy::reset();
    readConfigurations(); // none without an AAO keeper
}

void aao::endKeeperMatch() {
    state.supportedMatch = false;
    state.keepers = {};
    economy::reset();
}

// An in-place load replaces every keeper's fields with the saved ones: record and apply again at the next tick.
// The memory of the [economy] corrections is temporary state and starts again as well.
void aao::loadKeeperMatch() {
    state.keepers = {};
    economy::reset();
    const auto before = state.profile;
    designateKeepers(true);
    if (state.profile != before) readConfigurations();
}

const aao::TickPolicy &aao::nativeKeeperTick(dk2::MyComputerPlayer &computer) {
    if (!validKeeper(computer)) return stockPolicy;
    auto &record = state.keepers[unsigned(computer.cplayer->playerNumber)];
    if (!record.seen) {
        record.seen = true;
        const auto mode = configuredRoomMode();
        const bool configuredKeeper = mode != RoomMode::Off && state.supportedMatch &&
            state.profile[unsigned(computer.cplayer->playerNumber)] != profiles::none &&
            dk2::MyResources_instance.packetRecord.state == 0;
        recordProfile(computer, configuredKeeper);
        if (configuredKeeper) {
            const bool apply = mode == RoomMode::Active && configurationOf(computer).status == ConfigStatus::Loaded;
            observeAaoEngagement(computer,
                mode == RoomMode::Active ? match::Authority::Controller : match::Authority::Observe);
            const unsigned profile = unsigned(state.profile[unsigned(computer.cplayer->playerNumber)]);
            if (mode == RoomMode::Active) computer.flexibility = profiles::markOf(profile);
            char designated[200];
            std::snprintf(designated, sizeof(designated),
                "reason=DESIGNATED profile_name=%s profile_id=%u source=%s aao_keepers=%s launcher_profile=%s",
                profiles::table[profile].name, unsigned(profiles::table[profile].id), state.source, aaoKeeperList().text,
                launcherProfileName());
            emitKeeperConfiguration("AAO_KEEPER", computer, designated);
            recordConfiguration(computer, apply);
            if (apply) {
                applyProfile(computer);
                record.active = true;
                // A loaded game: the keeper's memory comes from the save's memory file; without one (or without its
                // sections of the running routes) the task the saved slot holds is taken up again from the world.
                if (state.fromSave &&
                    (economy::restoreKeeper(computer) & economy::routeSections) != economy::routeSections)
                    recon::restoreFromSave(computer, configurationOf(computer).configured.reconstruction);
                if (state.fromSave)
                    recon::takeBackSavedCall(computer, configurationOf(computer).configured.reconstruction);
            }
        }
    }
    return record.active ? configurationOf(computer).configured : stockPolicy;
}

void aao::planRoom(dk2::MyComputerPlayer &computer, const TickPolicy &policy) {
    recordPilotCall(computer, PlanningSite, policy.reconstruction);
    recon::planRoom(computer, policy.reconstruction);
}

uint8_t aao::selectRoomSite(dk2::MyComputerPlayer &computer, uint8_t actionsLeft, const TickPolicy &policy) {
    recordPilotCall(computer, SiteSelectionSite, policy.reconstruction);
    return uint8_t(recon::selectRoomSite(computer, char(actionsLeft), policy.reconstruction));
}

void aao::searchGold(dk2::MyComputerPlayer &computer, const TickPolicy &policy) {
    recordPilotCall(computer, GoldSearchSite, policy.reconstruction);
    recon::searchGold(computer, policy.reconstruction);
}

bool aao::goldGateOpen(dk2::MyComputerPlayer &computer, const TickPolicy &policy) {
    return recon::goldGateOpen(computer, policy.reconstruction);
}

bool aao::pursueObjective(dk2::MyComputerPlayer &computer, const TickPolicy &policy) {
    return recon::pursueObjective(computer, policy.reconstruction);
}

int aao::expansionBeforeAttack(dk2::MyComputerPlayer &computer, const TickPolicy &policy) {
    return int(recon::expansionBeforeAttack(computer, policy.reconstruction));
}

uint8_t aao::digRoomPlot(dk2::MyComputerPlayer &computer, uint8_t actionsLeft, const TickPolicy &policy) {
    recordPilotCall(computer, PlotDigSite, policy.reconstruction);
    return uint8_t(recon::digRoomPlot(computer, char(actionsLeft), policy.reconstruction));
}

uint8_t aao::buildRoomTiles(dk2::MyComputerPlayer &computer, uint8_t actionsLeft, const TickPolicy &policy) {
    recordPilotCall(computer, TileBuildSite, policy.reconstruction);
    return uint8_t(recon::buildRoomTiles(computer, char(actionsLeft), policy.reconstruction));
}

void aao::handleMessages(dk2::MyComputerPlayer &computer, const TickPolicy &policy) {
    recordPilotCall(computer, MessageSite, policy.reconstruction);
    recon::handleMessages(computer, policy.reconstruction);
}

uint8_t aao::startGoldRoute(dk2::MyComputerPlayer &computer, uint8_t actionsLeft, const TickPolicy &policy) {
    recordPilotCall(computer, RouteStartSite, policy.reconstruction);
    return uint8_t(recon::startGoldRoute(computer, char(actionsLeft), policy.reconstruction));
}

uint8_t aao::digGoldSeam(dk2::MyComputerPlayer &computer, uint8_t actionsLeft, const TickPolicy &policy) {
    recordPilotCall(computer, SeamDigSite, policy.reconstruction);
    return uint8_t(recon::digGoldSeam(computer, char(actionsLeft), policy.reconstruction));
}

uint8_t aao::digRoute(dk2::MyComputerPlayer &computer, uint8_t actionsLeft, const TickPolicy &policy) {
    recordPilotCall(computer, RouteDigSite, policy.reconstruction);
    const unsigned stopped = recon::endlessWalksStopped, x = computer.digRoomAtX, y = computer.digRoomAtY;
    const uint8_t left = uint8_t(recon::digRoute(computer, char(actionsLeft), policy.reconstruction));
    if (recon::endlessWalksStopped != stopped) {
        char fields[160];
        std::snprintf(fields, sizeof(fields), "reason=ENDLESS_WALK_STOPPED native_function=00502230 target_x=%u target_y=%u "
            "cursor_x=%u cursor_y=%u", x, y, unsigned(computer.digRoomAtCurrentX), unsigned(computer.digRoomAtCurrentY));
        emitPolicyBranch("ENGINE_GUARD", computer, fields);
    }
    return left;
}

void aao::untagStalledGold(dk2::MyComputerPlayer &computer, const TickPolicy &policy) {
    economy::untagStalledGold(computer, policy.economy, policy.reconstruction);
    // The scan of the cover of infinite gold sites, beside the untag step it releases
    // marks through. Returns at once without [economy.infinite_gold_cover].
    recon::scanInfiniteGoldCover(computer, policy.reconstruction);
}

int aao::checkArmyReadiness(dk2::MyComputerPlayer &computer, const TickPolicy &policy) {
    recordPilotCall(computer, ArmyReadinessSite, policy.reconstruction);
    return recon::checkArmyReadiness(computer, policy.reconstruction);
}

uint8_t aao::moveToTraining(dk2::MyComputerPlayer &computer, uint8_t actionsLeft, const TickPolicy &policy) {
    recordPilotCall(computer, TrainingMovesSite, policy.reconstruction);
    return uint8_t(recon::moveToTraining(computer, char(actionsLeft), policy.reconstruction));
}

void aao::makeRoomForResearcher(dk2::MyComputerPlayer &computer, const TickPolicy &policy) {
    recordPilotCall(computer, ResearcherRoomSite, policy.reconstruction);
    recon::makeRoomForResearcher(computer, policy.reconstruction);
}

uint8_t aao::moveToJobs(dk2::MyComputerPlayer &computer, uint8_t actionsLeft, const TickPolicy &policy) {
    recordPilotCall(computer, JobMovesSite, policy.reconstruction);
    // The original tick pushes the byte zero-extended (00501063 "and edx, 0xff") and keeps the low byte of the answer.
    return uint8_t(recon::moveToJobs(computer, int(actionsLeft), policy.reconstruction));
}

void aao::activateSpecials(dk2::MyComputerPlayer &computer, const TickPolicy &policy) {
    recordPilotCall(computer, SpecialsSite, policy.reconstruction);
    recon::activateSpecials(computer, policy.reconstruction);
}

uint8_t aao::movePrisoners(dk2::MyComputerPlayer &computer, uint8_t actionsLeft, const TickPolicy &policy) {
    recordPilotCall(computer, PrisonerMovesSite, policy.reconstruction);
    notePrisonerHealPolicy(computer, policy.reconstruction.prisonerHealing); // diagnostics only
    // The original tick pushes the budget as a dword (Flame's tick passes its byte); 005006D0 reads and returns a byte.
    return uint8_t(recon::movePrisoners(computer, char(actionsLeft), policy.reconstruction));
}

bool aao::sparringAlone(dk2::MyComputerPlayer &computer, const TickPolicy &policy) {
    // A question of the tick with no native counterpart; it reads only. For
    // every other keeper and with the entry "native" the answer is false and the tick tests the flag alone.
    return recon::sparringAlone(computer, policy.reconstruction);
}

// The tick's task timeout is about to reset the task; an attack route ends as failed.
void aao::taskTimedOut(dk2::MyComputerPlayer &computer, const TickPolicy &policy) {
    recon::attackRouteTimedOut(computer, policy.reconstruction);
}

uint8_t aao::commandArmy(dk2::MyComputerPlayer &computer, uint8_t actionsLeft, const TickPolicy &policy) {
    // [attack.army]: an AAO step of the tick with no native counterpart; without the army policy (every
    // other keeper, the native-equivalent file) or a running operation it returns the budget at once.
    return uint8_t(recon::commandArmy(computer, char(actionsLeft), policy.reconstruction));
}

uint8_t aao::rescueFallen(dk2::MyComputerPlayer &computer, uint8_t actionsLeft, const TickPolicy &policy) {
    // [creatures.rescue]: an AAO step of the tick with no native counterpart; off (every other keeper,
    // the native-equivalent file) it returns the budget at once.
    return uint8_t(recon::rescueFallen(computer, char(actionsLeft), policy.reconstruction));
}

uint8_t aao::manageWorkforce(dk2::MyComputerPlayer &computer, uint8_t actionsLeft, const TickPolicy &policy) {
    // [economy.mining_relief], [creatures.imp_relocation]: an AAO step of the tick with no native
    // counterpart; off (every other keeper, the native-equivalent file) it returns the budget at once.
    return uint8_t(recon::manageWorkforce(computer, char(actionsLeft), policy.reconstruction));
}

// [scheduler]: the task slot of the tick, with no native counterpart. Off (every other keeper, the native-equivalent file)
// a turn is never taken for a wait, no room is parked, nothing is lent and the budget comes back at once.
aao::SlotTurn::SlotTurn(dk2::MyComputerPlayer &computer, uint8_t actionsLeft, const TickPolicy &policy)
    : mark_(recon::slotMark(computer, policy.reconstruction)), actionsLeft_(actionsLeft) {}

namespace {
    // The phases of a loan: the functions of the tick's phases 0 to 2, each with the area its room is planned with.
    struct TickPhases final : aao::recon::LoanPhases {
        static constexpr uint8_t enough = 64; // units of the two phases: a loan costs one unit however long they search
        const aao::TickPolicy &policy;
        explicit TickPhases(const aao::TickPolicy &used) : policy(used) {}

        void plan(dk2::MyComputerPlayer &computer) override {
            aao::RoomAreaScope roomArea(computer, aao::RoomAreaScope::Site::Planning);
            aao::planRoom(computer, policy);
        }
        void site(dk2::MyComputerPlayer &computer) override {
            aao::RoomAreaScope roomArea(computer, aao::RoomAreaScope::Site::Search);
            aao::selectRoomSite(computer, enough, policy);
        }
        void mark(dk2::MyComputerPlayer &computer) override { aao::digRoomPlot(computer, enough, policy); }
    };
}

bool aao::SlotTurn::waited(dk2::MyComputerPlayer &computer, uint8_t &actionsLeft, const TickPolicy &policy) const {
    const recon::Use &use = policy.reconstruction;
    if (!recon::slotWaited(computer, use, mark_)) return false;
    actionsLeft = actionsLeft_;
    if (!recon::loanDue(computer, use)) return true;
    TickPhases phases(policy);
    if (recon::lendSlot(computer, use, phases) && actionsLeft) --actionsLeft;
    return true;
}

aao::BesideSlot::BesideSlot(dk2::MyComputerPlayer &computer, uint8_t &actionsLeft, TickBudget &budget, const TickPolicy &policy)
    : computer_(computer), actionsLeft_(actionsLeft), budget_(budget), policy_(policy) {
    const auto &use = policy.reconstruction;
    if (!use.scheduler) return;
    every_ = use.hard.everyTick;
    kept_ = uint8_t(std::min<unsigned>(use.hard.reservedActions, actionsLeft ? actionsLeft - 1u : 0u)); // one is always the tick's
    actionsLeft_ = uint8_t(actionsLeft_ - kept_);
    budget_.counterMoved(-int(kept_)); // no step's units, in any record of the budget
}

bool aao::BesideSlot::begins() {
    if (kept_) {
        // The records of the budget are told: the step that ran last keeps exactly the units it took, and the share that
        // comes back is nobody's.
        actionsLeft_ = uint8_t(actionsLeft_ + kept_);
        budget_.counterMoved(int(kept_));
    }
    kept_ = 0;
    done_ = true;
    return actionsLeft_ || every_;
}

aao::BesideSlot::~BesideSlot() {
    if (done_ || (!every_ && !kept_)) return;
    begins();
    budget_.at(BudgetTaskPhase + 3);
    actionsLeft_ = buildBesideSlot(computer_, actionsLeft_, policy_);
    budget_.at(BudgetWorkforce);
    actionsLeft_ = sendSpareImps(computer_, actionsLeft_, policy_);
}

bool aao::parkRoom(dk2::MyComputerPlayer &computer, const TickPolicy &policy) {
    return recon::parkRoom(computer, policy.reconstruction);
}

bool aao::impsWaitForMana(dk2::MyComputerPlayer &computer, const TickPolicy &policy) {
    return recon::impsWaitForMana(computer, policy.reconstruction);
}

uint8_t aao::buildBesideSlot(dk2::MyComputerPlayer &computer, uint8_t actionsLeft, const TickPolicy &policy) {
    return uint8_t(recon::buildBesideSlot(computer, char(actionsLeft), policy.reconstruction));
}

uint8_t aao::sendSpareImps(dk2::MyComputerPlayer &computer, uint8_t actionsLeft, const TickPolicy &policy) {
    const recon::Use &use = policy.reconstruction;
    uint8_t left = uint8_t(recon::sendSpareImps(computer, char(actionsLeft), use));
    if (!use.prepareRoom || !left) return left;
    TickPhases phases(policy);
    if (recon::prepareRoom(computer, use, phases)) --left;
    return left;
}

uint8_t aao::tendCreatures(dk2::MyComputerPlayer &computer, uint8_t actionsLeft, const TickPolicy &policy) {
    // [creatures.welfare]: an AAO step of the tick with no native counterpart; off it returns the budget
    // at once.
    const uint8_t left = uint8_t(recon::tendCreatures(computer, char(actionsLeft), policy.reconstruction));
    // [hard_strategy.hand]: reserve_percent of the tick's budget stays with the steps behind it.
    const unsigned reserve = unsigned(computer.tendancySpeed) * policy.reconstruction.hard.handReservePercent / 100;
    const char hand = recon::manageHand(computer, char(left), char(reserve), policy.reconstruction);
    return uint8_t(recon::castCreateGold(computer, hand, policy.reconstruction)); // [spells] create_gold, off for the stock policy
}

uint8_t aao::evacuatePit(dk2::MyComputerPlayer &computer, uint8_t actionsLeft, const TickPolicy &policy) {
    // [training] combat_pit_evacuate_below_percent: an AAO step of the tick with no native counterpart; with the entry
    // "native" (every other keeper, the native-equivalent file) it returns the budget at once.
    const char left = recon::evacuatePit(computer, char(actionsLeft), policy.reconstruction);
    return uint8_t(recon::movePitFighter(computer, left, policy.reconstruction));
}

uint8_t aao::evacuateFighters(dk2::MyComputerPlayer &computer, uint8_t actionsLeft, const TickPolicy &policy) {
    // [operations.retreat]: an AAO step of the tick with no native counterpart; without a
    // running retreat (every other keeper, the native-equivalent file) it returns the budget at once.
    return uint8_t(recon::evacuateFighters(computer, char(actionsLeft), policy.reconstruction));
}

uint8_t aao::expelCreatures(dk2::MyComputerPlayer &computer, uint8_t actionsLeft, const TickPolicy &policy) {
    // [creatures.expel]: an AAO step of the tick with no native counterpart; without a rule (every
    // other keeper, the native-equivalent file) it returns the budget at once.
    return uint8_t(recon::expelCreatures(computer, char(actionsLeft), policy.reconstruction));
}

uint8_t aao::sellCapturedRooms(dk2::MyComputerPlayer &computer, uint8_t actionsLeft, const TickPolicy &policy) {
    // [rooms.captured]: an AAO step of the tick with no native counterpart; with both switches off
    // (every other keeper, the native-equivalent file) it returns the budget at once.
    return uint8_t(recon::sellCapturedRooms(computer, char(actionsLeft), policy.reconstruction));
}

aao::RoomAreaScope::RoomAreaScope(dk2::MyComputerPlayer &computer, Site site) {
    auto *record = activeKeeper(computer);
    if (!record) return;
    const auto &own = configurationOf(computer);
    // Without a configured room size only the storage recovery can ask for another area (its fitted Treasury).
    if (!own.anyRoomArea && !own.configured.reconstruction.storageRecovery && !own.configured.reconstruction.narrowRooms()) return;
    unsigned token = computer.currentRoomToBuild;
    if (site == Site::Planning) {
        // 004FC690 begins with exactly these two steps (004FC6F1: current build token = 0; 004FC6F7: call 004F93B0)
        // and only then reads the room it will plan from the next build token. Verified in the pinned EXE:
        //   - nothing before 004FC6F7 in 004FC690 changes state or draws a random number (two calls of the getter
        //     004C5F50);
        //   - 004F93B0 returns at once when the next build token is set (flag 0x10), and otherwise always leaves it
        //     set (a room of the order, the 0xE5 token, or the portal token 3 with flags |= 0x30);
        //   - its only writes are the next build token and that flag. It can draw random numbers (004C6460
        //     findRoomOfType picks a random room of a type the keeper already has).
        // So running the two steps here moves the one execution of the selection in front of the call: the selection
        // inside 004FC690 then returns at once. The room, the state and the sequence of random draws are the ones of
        // the original; the room is only known before the cost test at 004FC98A reads the area.
        //
        // The selection runs as the implementation the policy names. The planning call that follows
        // (aao::planRoom) finds the next build token set whichever implementation it is.
        //
        // With an unfinished plot held and the next build token free, the planning resumes the
        // plot instead of selecting (it reads the price of one tile, not the area), so the selection is not run here.
        if (!own.configured.reconstruction.freeRoomTiles && (computer.flags & MCPF_NextRoomToBuildSet) == 0 &&
            economy::plotHeld(computer)) return;
        computer.currentRoomToBuild = 0;
        recon::selectRoom(computer, own.configured.reconstruction);
        if ((computer.flags & MCPF_NextRoomToBuildSet) == 0) return;
        token = computer.nextRoomToBuild;
    }
    const unsigned loaded = computer.defaultRoomSize;
    unsigned area = behavior::effectiveRoomArea(own.config, token, loaded);
    if (const unsigned narrow = recon::narrowArea(computer, own.configured.reconstruction, token)) area = narrow; // [rooms.narrow]
    // [construction] storage_recovery: the Treasury the selection chose for a room the keeper cannot store the funds of
    // is planned no larger than its store pays for.
    if (const unsigned fitted = recon::storageFittedArea(computer, own.configured.reconstruction, token);
        fitted && fitted < area)
        area = fitted;
    if (record->areaSite != int(site) || record->areaToken != token || record->areaValue != area) {
        record->areaSite = int(site);
        record->areaToken = token;
        record->areaValue = area;
        const unsigned type = behavior::tokenRoomType(token);
        char fields[256];
        std::snprintf(fields, sizeof(fields),
            "site=%s token=0x%02X room=%u room_name=%s expansion=%u loaded_area=%u area=%u changed=%u money=%d",
            site == Site::Planning ? "planning_004FC690" : "site_search_004FCE70", token, type,
            type ? diagnosticRoomName(type) : "none", unsigned(type && (token & 0x80) != 0), loaded, area,
            unsigned(area != loaded), int(computer.cplayer->money));
        emitKeeperConfiguration("AAO_ROOM_AREA", computer, fields);
    }
    if (area == loaded) return;
    computer_ = &computer;
    loaded_ = uint8_t(loaded);
    computer.defaultRoomSize = uint8_t(area);
}

aao::RoomAreaScope::~RoomAreaScope() {
    if (computer_) computer_->defaultRoomSize = loaded_;
}

// The tick's attack response 004FE0B0.
uint8_t aao::respondToAttack(dk2::MyComputerPlayer &computer, uint8_t actionsLeft, const TickPolicy &policy) {
    recordPilotCall(computer, AttackResponseSite, policy.reconstruction);
    return uint8_t(recon::respondToAttack(computer, char(actionsLeft), policy.reconstruction));
}

uint8_t aao::retreatWounded(dk2::MyComputerPlayer &computer, uint8_t actionsLeft, const TickPolicy &policy) {
    recordPilotCall(computer, WoundedRetreatSite, policy.reconstruction);
    // The original tick pushes the budget as a dword (00500DDB; Flame's tick passes its byte); 004FF260 reads and returns
    // a byte.
    return uint8_t(recon::retreatWounded(computer, char(actionsLeft), policy.reconstruction));
}

// The tick's attack management 004FECE0 and Call to Arms removal test 004FEFC0.
uint8_t aao::manageAttack(dk2::MyComputerPlayer &computer, uint8_t actionsLeft, const TickPolicy &policy) {
    recordPilotCall(computer, AttackManagementSite, policy.reconstruction);
    // The original tick pushes the budget as a dword; 004FECE0 reads and returns a byte.
    return uint8_t(recon::manageAttack(computer, char(actionsLeft), policy.reconstruction));
}

void aao::testCallToArmsRemoval(dk2::MyComputerPlayer &computer, const TickPolicy &policy) {
    recordPilotCall(computer, CallToArmsRemovalSite, policy.reconstruction);
    recon::testCallToArmsRemoval(computer, policy.reconstruction); // the tick discards the answer
}

// The tick's attack planning 004FAEF0.
int aao::planAttack(dk2::MyComputerPlayer &computer, const TickPolicy &policy) {
    recordPilotCall(computer, AttackPlanningSite, policy.reconstruction);
    return recon::planAttack(computer, policy.reconstruction);
}

// The tick's battle step 00503060.
uint8_t aao::stepBattle(dk2::MyComputerPlayer &computer, uint8_t actionsLeft, const TickPolicy &policy) {
    recordPilotCall(computer, BattleStepSite, policy.reconstruction);
    // The original tick pushes the byte zero-extended (00500E9B "and ecx, 0xff") and keeps the low byte of the answer
    // (00500EA9 "mov bl, al").
    return uint8_t(recon::stepBattle(computer, int(actionsLeft), policy.reconstruction));
}

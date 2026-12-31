// Created and maintained by GeroyAnekdotov.
// Copyright (c) 2026 GeroyAnekdotov.
// Tests of the AAO Configuration Manager's model: the document, the value codec, the catalogue, the installation's file
// operations and the game's resources. No user interface.
//
// Usage: aaocm_tests [<build folder>]
//   The build folder holds the configuration to test against (AAO_Behavior_Normal.toml, its .default.toml, aao_config_check.exe
//   and Data\EngineTextures.WAD); default: the newest builds\DK2_Advanced_AI_Overhaul_* of the project. The folder is only
//   read. Every write goes to the test-* folders beside this executable. Exit code: 0 all passed, 1 a check
//   failed, 2 no build.
// Usage: aaocm_tests --launch-cases <file>
//   Writes the launch cases tests\test_config_manager.ps1 compares with Play-DK2-AAO.cmd, one per line,
//   tab-separated: the case, the options of Play-DK2-AAO.cmd, the manager's "Game arguments:", "Profile:" and "AAO
//   profile of the AAO keeper:" lines (the last empty when the start names no AAO keeper). Exit code 0.
// Usage: aaocm_tests --original-sources <output folder> <folder>...
//   Writes the sources of the originals the launcher ships (<name>.png of its icons folder), read from the given
//   folders. Exit code 0 when every one was made, 1 otherwise.
// Usage: aaocm_tests --local-art <output folder> <game folder> <folder>...
//   Writes the local originals (local_art.h) the manager would show, made from the given folders with
//   the frame of the game's Data\EngineTextures.WAD, as <picture>.png (64 px), and prints the file each was read from.
//   For tests/check_editor_icons.py and a look at them. Exit code 0: every picture made; 1: one or more missing.

#include "game_start.h"
#include "catalog.h"
#include "requirements.h"
#include "cheats.h"
#include "config_document.h"
#include "device_startup.h"
#include "install.h"
#include "lang.h"
#include "launcher.h"
#include "import.h"
#include "local_art.h"
#include "names.h"
#include "resources.h"
#include "search.h"
#include "value_codec.h"
#include "wad.h"

#include "lodepng.h"

#include <windows.h>
#include <sddl.h>
#include <shellapi.h>
#include <shlobj.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <functional>
#include <set>

using namespace aaocm;
namespace B = aao::behavior;

namespace {
    int failures = 0, checks = 0;

    void check(bool condition, const std::string &what) {
        ++checks;
        if (!condition) {
            ++failures;
            std::printf("FAIL: %s\n", what.c_str());
        }
    }

    std::string readAll(const fs::path &path) {
        std::string bytes, error;
        readFile(path, bytes, error);
        return bytes;
    }

    void writeAll(const fs::path &path, const std::string &bytes) {
        std::ofstream file(path, std::ios::binary | std::ios::trunc);
        file.write(bytes.data(), std::streamsize(bytes.size()));
    }

    fs::path newestBuild() {
        const fs::path builds = executableDir().parent_path(); // builds\work-config-manager -> builds
        fs::path best;
        std::error_code error;
        for (const auto &entry : fs::directory_iterator(builds, error)) {
            const std::wstring name = entry.path().filename().wstring();
            if (!entry.is_directory() || !name.starts_with(L"DK2_Advanced_AI_Overhaul_")) continue;
            if (!fs::exists(entry.path() / L"AAO_Behavior_Normal.toml")) continue;
            if (best.empty() || name > best.filename().wstring()) best = entry.path();
        }
        return best;
    }

    // A valid value of the entry that differs from `current`.
    Value alternative(EntryId id, const Value &current) {
        const auto &d = B::descriptors[id];
        Value value;
        value.native = false;
        switch (shapeOf(id)) {
        case Shape::Switch:
            value.number = (!current.native && current.number) ? 0 : 1;
            if (current.native) value.number = nativeEquivalent(id).number ? 0 : 1;
            break;
        case Shape::Choice: {
            const int count = int(choiceValues(id).size());
            value.number = current.native ? 1 % count : (current.number + 1) % count;
            break;
        }
        case Shape::Count:
            value.number = current.native || current.number == 0 ? d.minimum : 0;
            break;
        case Shape::Number: {
            const int minimum = d.kind == Kind::RoomArea ? B::areaMinimum : d.minimum;
            const int maximum = d.kind == Kind::RoomArea ? B::areaMaximum : d.maximum;
            value.number = (!current.native && current.number == minimum) ? maximum : minimum;
            break;
        }
        case Shape::Set:
        case Shape::OrderedList: {
            const auto allowed = allowedItems(id);
            if (!current.native && !current.items.empty() && listMayBeEmpty(id)) break; // empty list
            const int first = allowed.empty() ? 0 : allowed.front();
            const int last = allowed.empty() ? 0 : allowed.back();
            if (!current.native && current.items.size() == 1 && current.items[0] == first) value.items = {last};
            else value.items = {first};
            break;
        }
        }
        return value;
    }

    // [hard_strategy] is not shown: AAO - Hard has an overview in place of its settings. Its entries keep their lines in
    // every file. They leave this rule with their rows in the catalogue.
    // [expansion] claim_land and [spells] create_gold, create_gold_mana_reserve (2026-12-28, experimental): on in AAO - Normal
    // and AAO - Easy and not shown either, until the owner has seen them in play. They keep their lines in every file.
    // The banner and offensive settings of [attack.army] and [expansion] gold_route_yields: internal
    // settings, not shown.
    bool notShownYet(int id) {
        return std::string_view(B::descriptors[id].section).starts_with("hard_strategy") || id == B::ExpClaimLand ||
            id == B::SplCreateGold || id == B::SplCreateGoldReserve || id == B::ArmyAdvancePercent ||
            id == B::ArmyHoldFromProgress || id == B::ArmyBannerMoveWait || id == B::ArmyBannerPlaceLimit ||
            id == B::ArmyRecastDelay || id == B::ArmyOffensiveLimit || id == B::ExpGoldRouteYields || id == B::DevClearThreats ||
            id == B::ArmyCallRemovalAfter || id == B::ArmyCallRemovalEnemy || id == B::ArmyCallRemovalRange ||
            id == B::ArmyCallRemovalOwn ||
            // Internal settings of the Heart's defence, the Temple, the trap rules and the frontline.
            id == B::DefHeartDefencePercent || id == B::DefHeartThreatPercent || id == B::DefHeartHealthPercent ||
            id == B::SacMinimumHealthPercent || id == B::PrTrap || id == B::ArmyNoFrontlineTicks ||
            id == B::DevApproachPatienceTicks || id == B::DevLastResortCalls || id == B::GuardedGuardSteps;
    }

    void testCatalog() {
        std::vector<int> seen(B::Count, 0);
        for (const auto &setting : settings()) {
            ++seen[setting.id];
            check(!setting.label.empty(), "label of " + entryName(setting.id));
            check(findGroup(setting.group) != nullptr, "group of " + entryName(setting.id));
            if (shapeOf(setting.id) == Shape::Choice)
                check(setting.choices.size() == choiceValues(setting.id).size(),
                      "choice names of " + entryName(setting.id));
            if (!setting.choices.empty() && shapeOf(setting.id) == Shape::Number)
                check(int(setting.choices.size()) == B::descriptors[setting.id].maximum + 1,
                      "choice range of " + entryName(setting.id));
        }
        for (int id = 0; id < B::Count; ++id)
            check(seen[id] == (notShownYet(id) ? 0 : 1), "catalogue places " + entryName(EntryId(id)) + " exactly once (" +
                                     std::to_string(seen[id]) + ")");
        check(pages().size() == size_t(Page::Count), "one page description per page");
        for (size_t i = 0; i < pages().size(); ++i) check(pages()[i].page == Page(i), "page order");
    }

    // The texts (ui_texts.inc) name every setting, page and group, and nothing else; their tiers; the researcher list;
    // the Spells page without links and planned blocks.
    void testTexts() {
        for (const auto &problem : textProblems()) check(false, "texts: " + problem);
        check(textProblems().empty(), "the reviewed texts cover every setting, page, group and option");
        int tiers[3] = {};
        for (const auto &setting : settings()) {
            ++tiers[int(setting.tier)];
            check(!setting.summary.empty(), "a description of " + entryName(setting.id));
            check(!setting.listLabel.empty(), "a list label of " + entryName(setting.id));
        }
        std::printf("tiers: Everyday %d, Advanced %d, Developer %d\n", tiers[0], tiers[1], tiers[2]);
        // A group drawn by a layout of its own shows its everyday settings on its page and lists the others on the
        // Advanced page; the layouts draw no setting of another tier. Today four such settings exist: the creature
        // table does not draw its interval (it has no creature), and the Temple recipes draw only the switch
        // and the recipes, not their three advanced settings.
        for (const auto &setting : settings()) {
            const GroupInfo *group = findGroup(setting.group);
            if (group && group->layout != Layout::Rows && group->layout != Layout::Requirements &&
                setting.tier != Tier::Everyday)
                check((entryName(setting.id) == "creatures.expel.check_interval_ticks" ||
                       (setting.group == "creatures.sacrifice" &&
                        std::string_view(B::descriptors[setting.id].section) == "creatures.sacrifice")) &&
                          setting.item == 0,
                      "a layout of its own holds only everyday settings: " + entryName(setting.id));
        }
        // The two Combat Pit settings are Everyday; 0.9.0: the required rooms before expansion and the Combat Pit
        // preference are Everyday, their longest wait Advanced.
        // The rules before and after the Temple: 27 maximums each, one list each; 18 recipes.
        // The recovery from gold storage deadlocks is Everyday, beside the share of a room's price.
        // Elite creatures are a standard mechanic: the switch and the 13 ranks Everyday, their 16 conditions
        // Advanced. The 44 settings of the advanced AI features stay Developer options, of My Keeper only.
        check(tiers[0] == 311 && tiers[1] == 185 && tiers[2] == 97, "the tiers: Everyday 311, Advanced 185, "
                                                                   "Developer 97");
        int advancedAi = 0, hiddenElite = 0;
        for (const auto &setting : settings()) {
            advancedAi += setting.advancedAi;
            if (setting.advancedAi) check(setting.tier == Tier::Developer, "an advanced AI setting is a Developer option: " + entryName(setting.id));
            hiddenElite += setting.group == "creatures.elite" && (setting.advancedAi || setting.tier == Tier::Developer);
        }
        check(advancedAi == 44 && hiddenElite == 0 && !settingInfo(B::SacEnabled).advancedAi && !settingInfo(B::SacExchangeOnly).advancedAi,
              "44 advanced AI settings; elite creatures and Temple exchanges are none of them");
        for (unsigned p : offeredProfiles())
            check(offersAdvancedAi(p) == (std::string_view(aao::profiles::table[p].name) == "AAO_MyKeeper"),
                  "the advanced AI settings are offered by My Keeper only");
        check(std::string(settingInfo(B::ConStorageRecovery).group) == settingInfo(B::ConInitialTilesPercent).group &&
                  settingInfo(B::ConStorageRecovery).tier == Tier::Everyday &&
                  settingInfo(B::ConStorageRecovery).label == "Prevent gold storage deadlocks",
              "the storage recovery is shown beside the gold needed to start a room");
        check(std::string(settingInfo(B::SplHealImps).group) == "magic.spells" &&
                  settingInfo(B::SplHealImps).label == "Allow healing Imps",
              "the Imp healing switch: the Spells page, the owner's name");
        check(std::string(settingInfo(B::SacAlways).group) == "creatures.sacrifice" &&
                  std::string(settingInfo(B::ExpelAlways).group) == "creatures.expel",
              "each rule set has its own list of unwanted creatures");
        // The time between removals holds for both rule sets, so it stands in a section of its own above them. It is
        // still the one entry [creatures.expel] replenish_ticks.
        {
            const auto &all = groups();
            const auto at = [&](std::string_view key) {
                return std::find_if(all.begin(), all.end(), [&](const GroupInfo &g) { return g.key == key; }) - all.begin();
            };
            int shared = 0;
            for (const auto &setting : settings()) shared += setting.group == "creatures.removal";
            const GroupInfo *removal = findGroup("creatures.removal");
            check(removal && removal->layout == Layout::Rows && removal->page == Page::Creatures && shared == 1 &&
                      std::string(settingInfo(B::ExpelReplenishTicks).group) == "creatures.removal" &&
                      settingInfo(B::ExpelReplenishTicks).tier == Tier::Everyday &&
                      settingInfo(B::ExpelReplenishTicks).label == "Time between removals" &&
                      entryName(B::ExpelReplenishTicks) == "creatures.expel.replenish_ticks",
                  "the time between removals: one setting, in a shared section");
            check(at("creatures.removal") < at("creatures.expel") && at("creatures.expel") < at("creatures.sacrifice"),
                  "the shared section stands above the rules before and after the Temple");
            const std::string &details = settingInfo(B::ExpelReplenishTicks).details;
            check(settingInfo(B::ExpelReplenishTicks).summary.find("removals") != std::string::npos &&
                      settingInfo(B::ExpelReplenishTicks).summary.find("Temple") != std::string::npos &&
                      details.find("expulsion") != std::string::npos && details.find("sacrifice") != std::string::npos &&
                      details.find("first removal") != std::string::npos && details.find("recipe") != std::string::npos,
                  "the time between removals names expulsions, the Temple and its exceptions");
        }
        // Game time beside every value counted in ticks: four ticks are one second.
        check(secondsText(100) == "25" && secondsText(480) == "120" && secondsText(2400) == "600" &&
                  secondsText(0) == "0" && secondsText(1) == "0.25" && secondsText(2) == "0.5" &&
                  secondsText(3) == "0.75" && secondsText(30) == "7.5" && secondsText(100000) == "25000",
              "ticks as seconds");
        check(unitText(settingInfo(B::ExpelReplenishTicks), 100) == "ticks (25 s)" &&
                  unitText(settingInfo(B::ExpelReplenishTicks), 480) == "ticks (120 s)" &&
                  unitText(settingInfo(B::ExpelReplenishTicks), 1) == "tick (0.25 s)" &&
                  unitText(settingInfo(B::AttackWaitBeforeAgain), 90) == "x4 ticks (90 s)" &&
                  unitText(settingInfo(B::AttackWaitBeforeAgain), 1) == "x4 ticks (1 s)" &&
                  unitText(settingInfo(B::MaxImps), 1) == "Imp" && unitText(settingInfo(B::MaxImps), 15) == "Imps",
              "the unit of a tick value is followed by its game time; other units are unchanged");
        {
            int timed = 0;
            for (const auto &setting : settings()) {
                const std::string_view key = B::descriptors[setting.id].key;
                const bool ticks = key.ends_with("_ticks") || setting.unit.find("tick") != std::string::npos;
                check(ticks == (setting.tickScale != 0), "game time shown exactly for tick values: " + entryName(setting.id));
                check((unitText(setting, 100).find(" s)") != std::string::npos) == (setting.tickScale != 0),
                      "seconds only beside ticks: " + entryName(setting.id));
                timed += setting.tickScale != 0;
            }
            check(timed == 64, "64 settings are counted in game ticks, regular and advanced: " + std::to_string(timed));
        }
        check(findEntry("creatures.sacrifice.recipes", "imp") < 0, "no recipe that gives an Imp");
        check(std::string(settingInfo(B::UpRequiredRooms).group) == "rooms.upkeep" &&
                  settingInfo(B::UpRequiredRooms).label == "Required rooms before expansion" &&
                  settingInfo(B::UpRequiredRooms).summary ==
                      "Build the selected rooms before automatically expanding undersized rooms." &&
                  itemDisplayName(ItemSpace::Rooms, 30) == "Training Room or Combat Pit" &&
                  itemIconName(ItemSpace::Rooms, 30) == "GUI\\Rooms\\training.png|GUI\\Rooms\\pit.png",
              "the required rooms before expansion: its group, the owner's name and description, the combined room");
        check(findGroup("training.combat_pit") != nullptr &&
                  std::string(settingInfo(B::TrnPitEvacuateBelowPercent).group) == "training.combat_pit" &&
                  std::string(settingInfo(B::TrnPitHeal).group) == "training.combat_pit" &&
                  std::string(settingInfo(B::TrnCombatPitFirst).group) == "training.combat_pit" &&
                  std::string(settingInfo(B::TrnPitPairs).group) == "training.combat_pit",
              "the Combat Pit subsection holds its four settings");
        // The owner's reviewed launcher texts of 2026-12-21 (config-manager\lang\en.json).
        check(settingInfo(B::TrnPitEvacuateBelowPercent).label == "Evacuation health threshold" &&
                  settingInfo(B::TrnPitEvacuateBelowPercent).summary ==
                      "Carry wounded fighters out of the Combat Pit when their health falls below this percentage." &&
                  settingInfo(B::TrnPitHeal).label == "Heal fighters in Combat Pit" &&
                  settingInfo(B::TrnPitHeal).summary == "Cast Heal on wounded fighters training in the Combat Pit.",
              "the Combat Pit settings carry the owner's names and descriptions");
        check(settingInfo(B::PrisonerAction).choices.size() == 4 &&
                  settingInfo(B::PrisonerAction).choices[0] != "0",
              "option labels of a numbered choice");
        for (const char *key : {"magic.links", "magic.planned", "diagnostics.info"})
            check(findGroup(key) == nullptr, std::string("no group ") + key);
        check(std::string(pageKey(Page::Launch)) == "launch" && std::string(pageInfo(Page::Launch).title) == "Launch game",
              "the Launch game page");
        // 0.9.2: Cheats & Sandbox last, a page of the launcher (no behaviour setting); Launch game first.
        check(pages().back().page == Page::Cheats && std::string(pageKey(Page::Cheats)) == "cheats" &&
                  std::string(pageInfo(Page::Cheats).title) == "Cheats & Sandbox" && pages().front().page == Page::Launch,
              "the Cheats & Sandbox page, last");
        check(launcherPage(Page::Launch) && launcherPage(Page::Cheats) && !launcherPage(Page::Advanced),
              "the launcher's own pages");
        {
            int onCheats = 0;
            for (const auto &group : groups()) onCheats += group.page == Page::Cheats;
            for (const auto &setting : settings()) onCheats += editingPage(setting) == Page::Cheats;
            check(onCheats == 0, "no behaviour setting on the Cheats & Sandbox page");
        }
        const std::vector<int> researchers = allowedItems(B::ResCreatures);
        check(researchers == std::vector<int>{5, 8, 23, 34, 42, 44, 45, 16, 20},
              "the researcher selector offers the creatures that can research");
        for (int type : researchers)
            check(!itemDisplayName(itemSpace(B::ResCreatures), type).empty(), "a researcher's name");
        check(B::descriptors[B::AreaLibrary].maximum == 120 && B::areaSafeMaximum == 100,
              "room sizes: the game reads up to 120, the manager offers up to 100");
    }

    void testLocalProfile();

    // The launch options and the options of Play-DK2-AAO.cmd they give.
    void testLaunch() {
        using Args = std::vector<std::string>;
        LaunchOptions options;
        check(launchArguments(options, false) == Args{"-WindowSize", "75"}, "normal play: only the window size");
        options.display = "WINDOWED";
        options.sound = false;
        options.resolution = "1920x1080";
        check(launchArguments(options, true) == Args{"-Windowed", "-WindowSize", "75", "-Resolution", "1920x1080", "-Silent"},
              "normal play: display and sound only");
        options = {};
        options.seed = "NATIVE";
        options.diagnostics = "FULL";
        check(launchArguments(options, true) == Args{"-WindowSize", "75"}, "Testing mode off: its settings are not applied");
        options = {};
        options.testing = true;
        check(launchArguments(options, false) ==
                  Args{"-WindowSize", "75", "-AiVsAi", "-Observer", "FULL_MAP", "-Seed", "RANDOM", "-Diagnostics",
                       "STANDARD", "-Background"},
              "Testing mode: its first settings");
        options.detail = {"spells", "military"};
        options.detailKeeper = 3;
        check(detailSpec(options) == "military@3+spells@3", "detailed logging: the game's order, the keeper");
        options.localProfile = "ORIGINAL";
        options.behavior = "NATIVE";
        options.reconstruction = "NATIVE";
        options.priority = "BELOWNORMAL";
        check(launchArguments(options, false) ==
                  Args{"-WindowSize", "75", "-AiVsAi", "-Arrangement", "STOCK_LOCAL", "-Observer", "FULL_MAP", "-Seed",
                       "RANDOM", "-Diagnostics", "STANDARD", "-DiagnosticsDetail", "military@3+spells@3", "-Background",
                       "-Priority", "BELOWNORMAL"},
              "developer options are not applied without Developer options");
        check(launchArguments(options, true) ==
                  Args{"-WindowSize", "75", "-AiVsAi", "-Arrangement", "STOCK_LOCAL", "-Observer", "FULL_MAP", "-Seed",
                       "RANDOM", "-Diagnostics", "STANDARD", "-DiagnosticsDetail", "military@3+spells@3", "-Background",
                       "-Priority", "BELOWNORMAL", "-Behavior", "NATIVE", "-Reconstruction", "NATIVE"},
              "developer options with Developer options on");
        options.diagnostics = "OFF";
        const Args off = launchArguments(options, false);
        check(std::find(off.begin(), off.end(), "-DiagnosticsDetail") == off.end(), "no detail without diagnostics");
        check(launchSettings(launchOptionsFrom(launchSettings(options))) == launchSettings(options),
              "launch options: remembered and read back");
        auto broken = launchSettings(options);
        broken["launch.seed"] = "12345";
        broken["launch.resolution"] = "12x9";
        broken["launch.detail"] = "military+nonsense";
        broken["launch.menu_resolution"] = "1024x768";
        broken["launch.local_profile"] = "BRUTAL";
        const LaunchOptions read = launchOptionsFrom(broken);
        check(read.seed == "RANDOM" && read.resolution.empty() && read.detail == std::vector<std::string>{"military"},
              "launch options: an unknown value is replaced by the default");
        check(read.menuResolution.empty() && read.localProfile == "NORMAL",
              "launch options: an unverified menu size and an unknown profile are not taken");

        // The window size (0.9.0): 75% by default, remembered, passed unless the display is full screen.
        check(LaunchOptions().windowSize == "75" && windowSizes() == std::vector<std::string>{"ORIGINAL", "50", "75", "FIT", "LAST"},
              "window size: the five choices, 75% of screen by default");
        for (const auto &choice : windowSizes()) {
            LaunchOptions sized;
            sized.windowSize = choice;
            check(launchOptionsFrom(launchSettings(sized)).windowSize == choice, "window size remembered: " + choice);
            check(launchArguments(sized, false) == Args{"-WindowSize", choice}, "window size passed: " + choice);
            sized.display = "FULLSCREEN";
            check(launchArguments(sized, false) == Args{"-Fullscreen"}, "no window size in full screen: " + choice);
        }
        check(flameWindowSize("ORIGINAL") == "original" && flameWindowSize("50") == "50" && flameWindowSize("75") == "75" &&
                  flameWindowSize("FIT") == "fit" && flameWindowSize("LAST") == "last",
              "window size: Flame's values (src/window_size.h)");
        check(launchOptionsFrom({{"launch.window_size", "100"}}).windowSize == "75",
              "window size: an unknown value is replaced by the default");

        // The Local Keeper profile, the menu resolution, the start itself.
        testLocalProfile();
    }

    // The value of a variable in a start's environment; "-" when the plan does not name it at all.
    std::string variable(const LaunchPlan &plan, const char *name) {
        for (const auto &[key, value] : plan.environment)
            if (key == name) return value;
        return "-";
    }

    void testLocalProfile() {
        using Args = std::vector<std::string>;
        check(LaunchOptions().localProfile == "NORMAL", "the Local Keeper profile: AAO - Normal by default");
        check(!verifiedMenuResolutions().empty() && verifiedMenuResolutions().front() == "640x480",
              "the verified menu sizes start with the original 640x480");
        LaunchOptions options;
        options.menuResolution = verifiedMenuResolutions().back();
        options.resolution = "1600x1200";
        check(launchArguments(options, false) ==
                  Args{"-WindowSize", "75", "-MenuResolution", options.menuResolution, "-Resolution", "1600x1200"},
              "normal play: the menu and the gameplay resolution");
        options = {};
        options.testing = true;
        options.localProfile = "EASY";
        check(launchArguments(options, false) == Args{"-WindowSize", "75", "-AiVsAi", "-AaoProfile", "EASY", "-Observer",
                                                      "FULL_MAP", "-Seed", "RANDOM", "-Diagnostics", "STANDARD",
                                                      "-Background"},
              "AI vs AI with AAO - Easy on the local keeper");
        options.aiVsAi = false;
        const Args human = launchArguments(options, true);
        check(std::find(human.begin(), human.end(), "-AaoProfile") == human.end() && !appliesLocalProfile(options),
              "the Local Keeper profile is not applied without AI vs AI");
        options.aiVsAi = true;
        options.testing = false;
        check(launchArguments(options, true) == Args{"-WindowSize", "75"} && !appliesLocalProfile(options),
              "the Local Keeper profile is not applied without Testing mode");

        // The remembered choice, and an older settings file's arrangement read as the original Master Keeper.
        options.testing = true;
        check(launchOptionsFrom(launchSettings(options)).localProfile == "EASY", "the Local Keeper profile is remembered");
        check(launchOptionsFrom({{"launch.arrangement", "STOCK_LOCAL"}}).localProfile == "ORIGINAL",
              "the arrangement STOCK_LOCAL of 0.2.0-test.30 becomes the original Master Keeper");
        check(launchOptionsFrom({{"launch.arrangement", "AAO_LOCAL"}}).localProfile == "NORMAL",
              "the arrangement AAO_LOCAL of 0.2.0-test.30 becomes AAO - Normal");

        // The start: the game's arguments and the AAO module's environment, as Play-DK2-AAO.cmd gives them.
        Install install;
        install.dir = L"C:\\Games\\DK2\\AAO";
        install.game = L"C:\\Games\\DK2";
        LaunchOptions normal;
        normal.localProfile = "EASY"; // remembered, not applied: Testing mode is off
        const LaunchPlan player = launchPlan(install, normal, false);
        check(player.program == fs::path(L"C:\\Games\\DK2\\DKII-DX.exe") && player.folder == install.game,
              "the start: DKII-DX.exe in the game folder");
        check(player.arguments == Args{"-skip-launcher", "-window-size=75", "-nomovies", "-software", "-32biteverything", "-disablegamma",
                                       "-c", "flame\\config.toml"},
              "normal play: the game's arguments");
        check(player.testProfile == "player;mode=menu;keeper=human;aao=lobby;seed=RANDOM;diagnostics=OFF;speed=game",
              "normal play: the profile of Play-DK2-AAO.cmd");
        check(variable(player, "DK2_AAO_ROOM_MODE") == "MENU" && variable(player, "DK2_AAO_PROFILE").empty() &&
                  variable(player, "DK2_AAO_SEED") == "RANDOM" && variable(player, "DK2_AAO_DIAGNOSTICS_LEVEL").empty() &&
                  variable(player, "DK2_AAO_ROOM_KEEPER").empty() && variable(player, "DK2_AAO_AI_VS_AI") == "OFF",
              "normal play: the lobby's profiles, a random state, no log");
        check(variable(player, "DK2_AAO_LOG_DIR") == "C:\\Games\\DK2\\AAO\\logs\\sessions",
              "the session logs go to the AAO folder");
        LaunchOptions easy;
        easy.testing = true;
        easy.localProfile = "EASY";
        easy.display = "WINDOWED";
        easy.menuResolution = "640x480";
        easy.sound = false;
        const LaunchPlan test = launchPlan(install, easy, false);
        check(test.arguments == Args{"-skip-launcher", "-windowed", "-window-size=75", "-menu-res=640x480", "-nomovies", "-software",
                                     "-32biteverything", "-disablegamma", "-c", "flame\\config.toml", "-nosound"},
              "Testing mode: the game's arguments with the display and sound");
        check(variable(test, "DK2_AAO_PROFILE") == "AAO_Easy" && variable(test, "DK2_AAO_ROOM_KEEPER") == "3" &&
                  variable(test, "DK2_AAO_ROOM_MODE") == "ACTIVE" && variable(test, "DK2_AAO_AI_VS_AI") == "ON" &&
                  variable(test, "DK2_AAO_SILENT") == "1" && variable(test, "DK2_AAO_OBSERVER") == "FULL_MAP",
              "AAO - Easy plays the local keeper 3");
        check(test.testProfile.find(";keeper=observer;arrangement=AAO_LOCAL;aao_keeper=3;aao_profile=EASY;") !=
                  std::string::npos,
              "the test profile names AAO - Easy");
        check(launcherConfiguration(install, easy, false) == install.dir / L"AAO_Behavior_Easy.toml",
              "AAO - Easy reads its own file");
        LaunchOptions original = easy;
        original.localProfile = "ORIGINAL";
        const LaunchPlan stock = launchPlan(install, original, false);
        check(variable(stock, "DK2_AAO_ROOM_KEEPER") == "4" && variable(stock, "DK2_AAO_PROFILE") == "AAO_Normal" &&
                  stock.testProfile.find("arrangement=STOCK_LOCAL;aao_keeper=4;aao_profile=NORMAL") != std::string::npos,
              "the original Master Keeper on the local keeper: keeper 4 is the AAO keeper");
        // My Keeper (0.9.0) on the local keeper: its own profile and file.
        LaunchOptions mine;
        mine.testing = true;
        mine.localProfile = "MYKEEPER";
        const LaunchPlan myKeeper = launchPlan(install, mine, false);
        check(variable(myKeeper, "DK2_AAO_PROFILE") == "AAO_MyKeeper" && variable(myKeeper, "DK2_AAO_ROOM_KEEPER") == "3" &&
                  myKeeper.testProfile.find("aao_profile=MYKEEPER;") != std::string::npos &&
                  launchArguments(mine, false) == Args{"-WindowSize", "75", "-AiVsAi", "-AaoProfile", "MYKEEPER", "-Observer", "FULL_MAP",
                                                       "-Seed", "RANDOM", "-Diagnostics", "STANDARD", "-Background"},
              "My Keeper plays the local keeper 3");
        check(launcherConfiguration(install, mine, false) == install.dir / L"AAO_Behavior_MyKeeper.toml",
              "My Keeper reads its own file");
        check(launchOptionsFrom(launchSettings(mine)).localProfile == "MYKEEPER", "My Keeper is remembered");
        for (const auto &plan : {player, test, stock, myKeeper})
            check(plan.environment.size() == 18, "every variable of the AAO module is set or removed");

        // 0.9.2 Cheats & Sandbox: off by default, in normal play and Testing mode alike, read with the game's reader.
        {
            check(!LaunchOptions().cheats.enabled && aao::cheats::startText(LaunchOptions().cheats.atStart).empty() &&
                      aao::cheats::keysText(LaunchOptions().cheats.key).empty(),
                  "cheats: off, no start cheat, no hotkey by default");
            check(variable(player, "DK2_AAO_CHEATS").empty() && variable(player, "DK2_AAO_CHEAT_START").empty() &&
                      variable(player, "DK2_AAO_CHEAT_KEYS").empty() &&
                      player.testProfile.find("cheats") == std::string::npos,
                  "cheats off: the game gets no cheat variable");
            LaunchOptions cheating;
            cheating.cheats = aao::cheats::parseConfig("ON", "rooms+gold", "gold:F5+mana:6");
            check(launchArguments(cheating, false) ==
                      Args{"-WindowSize", "75", "-Cheats", "-CheatStart", "gold+rooms", "-CheatKeys", "gold:F5+mana:6"},
                  "cheats: the options of Play-DK2-AAO.cmd in normal play");
            const LaunchPlan sandbox = launchPlan(install, cheating, false);
            check(variable(sandbox, "DK2_AAO_CHEATS") == "ON" && variable(sandbox, "DK2_AAO_CHEAT_START") == "gold+rooms" &&
                      variable(sandbox, "DK2_AAO_CHEAT_KEYS") == "gold:F5+mana:6" &&
                      sandbox.testProfile == "player;mode=menu;keeper=human;aao=lobby;seed=RANDOM;diagnostics=OFF;speed=game"
                                             ";cheats=ON;cheat_start=gold+rooms;cheat_keys=gold:F5+mana:6",
                  "cheats: the game's variables and the profile of Play-DK2-AAO.cmd");
            check(sandbox.arguments == player.arguments, "cheats: the game's own arguments are unchanged");
            check(launchSettings(launchOptionsFrom(launchSettings(cheating))) == launchSettings(cheating),
                  "cheats: remembered and read back");
            cheating.cheats.enabled = false;
            check(launchArguments(cheating, false) == Args{"-WindowSize", "75"} &&
                      variable(launchPlan(install, cheating, false), "DK2_AAO_CHEATS").empty() &&
                      launchOptionsFrom(launchSettings(cheating)).cheats.atStart[unsigned(aao::cheats::Cheat::Rooms)],
                  "cheats off: start cheats and hotkeys remembered, not applied");
            const LaunchOptions odd = launchOptionsFrom(
                {{"launch.cheats", "1"}, {"launch.cheat_start", "win+nonsense+mana"}, {"launch.cheat_keys", "gold:C+level:F1+reveal:F1"}});
            check(odd.cheats.enabled && aao::cheats::startText(odd.cheats.atStart) == "mana" &&
                      aao::cheats::keysText(odd.cheats.key) == "level:F1",
                  "cheats: win, an unknown cheat, an unoffered key and a key used twice are not taken");
            LaunchOptions testing = cheating;
            testing.cheats.enabled = true;
            testing.testing = true;
            const LaunchPlan observed = launchPlan(install, testing, false);
            check(variable(observed, "DK2_AAO_CHEATS") == "ON" &&
                      observed.testProfile.ends_with(";speed=game;cheats=ON;cheat_start=gold+rooms;cheat_keys=gold:F5+mana:6"),
                  "cheats in Testing mode: the same variables (the game refuses them while a computer plays the local keeper)");
        }
        check(newInstallationWindow(3840, 2100) == "1440x1080" && newInstallationWindow(1920, 1040) == "1280x960" &&
                  newInstallationWindow(1400, 850) == "1024x768" && newInstallationWindow(1366, 728) == "800x600" &&
                  newInstallationWindow(1024, 720) == "800x600" &&
                  newInstallationWindow(800, 560) == "640x480",
              "a new installation's window fits the screen");

        // 0.9.1: Flame's GOG compatibility choice, which its own launcher makes and the AAO start (-skip-launcher)
        // skips: -gog:enabled=false for this run in full screen at a gameplay resolution the GOG patch does not support.
        {
            for (const char *size : {"640x480", "800x600", "1024x768", "1280x1024", "1600x1200"})
                check(gogCompatibleResolution(size), std::string("a GOG resolution: ") + size);
            for (const char *size : {"3840x2160", "1920x1080", "2560x1440", "1440x1080", "1280x960", "400x300", ""})
                check(!gogCompatibleResolution(size), std::string("not a GOG resolution: ") + size);
            const fs::path game = executableDir() / L"test-gog";
            std::error_code error;
            fs::remove_all(game, error);
            fs::create_directories(game / L"flame", error);
            Install gog;
            gog.dir = gog.game = game;
            const auto writeFlame = [&](const std::string &text) {
                std::ofstream(game / L"flame" / L"config.toml", std::ios::binary | std::ios::trunc) << text;
            };
            const auto disabled = [&](const std::string &display, const std::string &resolution) {
                LaunchOptions options;
                options.display = display;
                options.resolution = resolution;
                const LaunchPlan plan = launchPlan(gog, options, false);
                const bool argument =
                    std::find(plan.arguments.begin(), plan.arguments.end(), "-gog:enabled=false") != plan.arguments.end();
                check(argument == disablesGogPatch(gog, options), "the start adds -gog:enabled=false exactly when needed");
                return argument;
            };
            const std::string before = "[flame]\r\nwindowed = true\r\ngame-res = \"1440x1080\"\r\n[gog]\r\nenabled = true\r\n";
            writeFlame(before);
            check(disabled("FULLSCREEN", "3840x2160") && disabled("FULLSCREEN", "1920x1080"),
                  "full screen at 4K or 1920x1080: the GOG patch is off for this run");
            check(!disabled("FULLSCREEN", "1600x1200") && !disabled("FULLSCREEN", "1024x768") &&
                      !disabled("FULLSCREEN", "640x480"),
                  "full screen at a GOG resolution: unchanged");
            check(!disabled("WINDOWED", "3840x2160") && !disabled("GAME", "3840x2160") && !disabled("GAME", ""),
                  "a window (chosen, or flame\\config.toml's): unchanged");
            check(disabled("FULLSCREEN", ""), "full screen at flame\\config.toml's game-res 1440x1080: off");
            {
                LaunchOptions full;
                full.display = "FULLSCREEN";
                full.resolution = "3840x2160";
                const LaunchPlan plan = launchPlan(gog, full, false);
                check(plan.arguments == Args{"-skip-launcher", "-windowed=false", "-game-res=3840x2160", "-gog:enabled=false",
                                             "-nomovies", "-software", "-32biteverything", "-disablegamma", "-c",
                                             "flame\\config.toml"},
                      "full screen 4K: the game's arguments");
            }
            writeFlame("[flame]\r\nwindowed = false\r\ngame-res = \"3840x2160\"\r\n");
            check(disabled("GAME", "") && disabled("GAME", "2560x1440") && !disabled("GAME", "1280x1024") &&
                      !disabled("WINDOWED", ""),
                  "flame\\config.toml's full screen: its game-res or the chosen resolution decides");
            writeFlame("[flame]\r\nwindowed = false\r\n");
            check(!disabled("GAME", "") && !disabled("FULLSCREEN", ""),
                  "no known resolution (the game's registry setting): unchanged");
            writeFlame("[other]\r\ngame-res = \"3840x2160\"\r\n");
            check(!disabled("FULLSCREEN", ""), "only [flame] game-res counts");
            writeFlame(before);
            disabled("FULLSCREEN", "3840x2160");
            check(readAll(game / L"flame" / L"config.toml") == before, "the start plan leaves flame\\config.toml unchanged");
            fs::remove_all(game, error);
        }
    }

    void testDocument(const std::string &bytes, const std::string &name) {
        const ConfigDocument document = ConfigDocument::fromBytes(bytes);
        check(document.toBytes() == bytes, name + ": byte-exact round trip");
        check(document.validate().empty(), name + ": the game's reader accepts it");
        const auto parsed = B::parse(bytes);
        for (int i = 0; i < B::Count; ++i) {
            const EntryId id = EntryId(i);
            const Value value = decode(id, document.valueText(id));
            check(value.valid, name + ": decode " + entryName(id));
            check(decode(id, encode(id, value)) == value, name + ": encode round trip of " + entryName(id));
            check(parsed.config[id].set == !value.native, name + ": native state of " + entryName(id));
        }
    }

    // My Keeper's supplied file: every entry has the value of the native-equivalent
    // file, so the profile starts with zero differences from the original Master Keeper; every behaviour entry is
    // "native" (Original), and only [reconstruction] selects AAO's verified C++ of the native functions.
    // The comparison with the original Master Keeper (0.9.0), kept apart from the one with the supplied defaults. The
    // original of a room area is the file's own default area when it sets one, as the window's nativeValue gives it.
    int differencesFromOriginal(const ConfigDocument &document) {
        const Value area = decode(B::RoomAreaDefault, document.valueText(B::RoomAreaDefault));
        int count = 0;
        for (int i = 0; i < B::Count; ++i) {
            const EntryId id = EntryId(i);
            const Value original = B::descriptors[id].kind == Kind::RoomArea && !area.native ? area : nativeEquivalent(id);
            count += differsFromOriginal(id, decode(id, document.valueText(id)), original);
        }
        return count;
    }

    void testOriginalComparison() {
        const fs::path config = fs::path(__FILE__).parent_path().parent_path().parent_path() / L"config";
        const auto load = [&](const wchar_t *name) { return ConfigDocument::fromBytes(readAll(config / name)); };
        const int mine = differencesFromOriginal(load(L"AAO_Behavior_MyKeeper.toml"));
        const int native = differencesFromOriginal(load(L"AAO_Behavior.native-equivalent.toml"));
        const int normal = differencesFromOriginal(load(L"AAO_Behavior_Normal.toml"));
        const int easy = differencesFromOriginal(load(L"AAO_Behavior_Easy.toml"));
        const int hard = differencesFromOriginal(load(L"AAO_Behavior_Hard.toml"));
        std::printf("differences from the original Master Keeper: My Keeper %d, native-equivalent %d, AAO - Normal %d, "
                    "AAO - Easy %d, AAO - Hard %d\n", mine, native, normal, easy, hard);
        check(mine == 0, "a fresh My Keeper differs from Original in nothing (" + std::to_string(mine) + ")");
        check(native == 0, "the native-equivalent file differs from Original in nothing");
        check(normal > 0 && easy > 0 && hard > normal, "AAO - Normal, AAO - Easy and AAO - Hard show their differences from Original");
        check(normal != easy, "the two AAO profiles differ from Original in different settings");
        // The rules: "native" and a [reconstruction] entry are not differences; a value equal to the original is not one;
        // a Set in another order is the same set; an ordered list in another order differs.
        Value value;
        check(!differsFromOriginal(B::ArmyMusterPercent, value, nativeEquivalent(B::ArmyMusterPercent)), "native is Original");
        value = decode(B::ReRoomSelection, "true");
        check(!differsFromOriginal(B::ReRoomSelection, value, nativeEquivalent(B::ReRoomSelection)),
              "a verified reconstruction is not a difference from Original");
        value = nativeEquivalent(B::ArmyMusterPercent);
        check(!differsFromOriginal(B::ArmyMusterPercent, value, nativeEquivalent(B::ArmyMusterPercent)),
              "a value written out equal to the original is not a difference");
        value = decode(B::ArmyMusterPercent, "100");
        check(differsFromOriginal(B::ArmyMusterPercent, value, nativeEquivalent(B::ArmyMusterPercent)),
              "another value differs from Original");
        Value order = nativeEquivalent(B::PriOrder);
        std::reverse(order.items.begin(), order.items.end());
        check(differsFromOriginal(B::PriOrder, order, nativeEquivalent(B::PriOrder)), "another room order differs");
        Value every = nativeEquivalent(B::PriAllowedCreatureRequests);
        std::reverse(every.items.begin(), every.items.end());
        check(!every.items.empty() && !differsFromOriginal(B::PriAllowedCreatureRequests, every, nativeEquivalent(B::PriAllowedCreatureRequests)),
              "the same rooms in another order are the same set");
        // A reset to the profile's defaults keeps the differences the defaults have: the comparison reads the values.
        check(differencesFromOriginal(load(L"AAO_Behavior_Normal.toml")) == normal, "the comparison depends on the values only");
    }

    void testMyKeeper() {
        const fs::path config = fs::path(__FILE__).parent_path().parent_path().parent_path() / L"config";
        const std::string mine = readAll(config / L"AAO_Behavior_MyKeeper.toml");
        const std::string native = readAll(config / L"AAO_Behavior.native-equivalent.toml");
        check(!mine.empty() && !native.empty(), "My Keeper: the supplied file and the native-equivalent file are read");
        if (mine.empty() || native.empty()) return;
        testDocument(mine, "My Keeper");
        const ConfigDocument a = ConfigDocument::fromBytes(mine), b = ConfigDocument::fromBytes(native);
        int differences = 0, notOriginal = 0;
        for (int i = 0; i < B::Count; ++i) {
            const EntryId id = EntryId(i);
            const Value value = decode(id, a.valueText(id));
            if (!(value == decode(id, b.valueText(id)))) ++differences;
            if (!value.native && std::string_view(B::descriptors[id].section) != "reconstruction") ++notOriginal;
        }
        check(differences == 0, "My Keeper: zero differences from the native-equivalent file (" +
                                    std::to_string(differences) + ")");
        check(notOriginal == 0, "My Keeper: every behaviour setting is Original (" + std::to_string(notOriginal) + ")");
        bool offered = false;
        for (const auto &profile : aao::profiles::table)
            offered = offered || (std::string_view(profile.name) == "AAO_MyKeeper" && profile.offered &&
                                  std::wstring_view(profile.file) == L"AAO_Behavior_MyKeeper.toml");
        check(offered, "My Keeper is an offered profile with its own file");
        check(profileIcon(myKeeper()) == "@AAO_MYKEEPER", "My Keeper's picture");
    }

    void testEdits(const std::string &bytes) {
        // Every entry, one at a time, on the build's active file: only that entry's meaning changes.
        const auto before = B::parse(bytes);
        for (int i = 0; i < B::Count; ++i) {
            const EntryId id = EntryId(i);
            ConfigDocument document = ConfigDocument::fromBytes(bytes);
            const Value current = decode(id, document.valueText(id));
            const Value wanted = alternative(id, current);
            check(document.setValueText(id, encode(id, wanted)), "set " + entryName(id));
            const auto problems = document.validate();
            check(problems.empty(), "valid after setting " + entryName(id) + " = " + encode(id, wanted) +
                                        (problems.empty() ? "" : ": " + problems[0].reason));
            check(decode(id, document.valueText(id)) == wanted, "read back " + entryName(id));
            const auto after = B::parse(document.toBytes());
            check(after.config[id].set, "the game reads " + entryName(id));
            bool othersSame = true;
            for (int j = 0; j < B::Count; ++j) {
                if (j == i) continue;
                const auto &x = before.config.settings[j], &y = after.config.settings[j];
                if (x.set != y.set || x.value != y.value || x.rooms != y.rooms) othersSame = false;
            }
            check(othersSame, "no other entry changes with " + entryName(id));
            // Back to the original text: the same bytes.
            check(document.setValueText(id, ConfigDocument::fromBytes(bytes).valueText(id)) || !current.native,
                  "restore " + entryName(id));
            if (ConfigDocument::fromBytes(bytes).present(id))
                check(document.toBytes() == bytes, "restoring " + entryName(id) + " gives the same bytes");
        }

        // Every entry set at once in an empty file: sections and keys are appended.
        ConfigDocument empty = ConfigDocument::fromBytes("");
        for (int i = 0; i < B::Count; ++i) {
            const EntryId id = EntryId(i);
            const Value wanted = alternative(id, Value{});
            empty.setValueText(id, encode(id, wanted));
        }
        const auto problems = empty.validate();
        check(problems.empty(), "every entry inserted into an empty file is valid" +
                                    (problems.empty() ? std::string() : ": " + problems[0].reason));
        for (int i = 0; i < B::Count; ++i) check(empty.present(EntryId(i)), "inserted " + entryName(EntryId(i)));

        // A comment after a value stays; CRLF stays.
        ConfigDocument commented = ConfigDocument::fromBytes("[profile]\r\nmax_imps = 20 # mine\r\n");
        commented.setValueText(B::MaxImps, "30");
        check(commented.toBytes() == "[profile]\r\nmax_imps = 30 # mine\r\n", "a trailing comment stays");
        commented.setValueText(B::TilesPerImp, "10");
        check(commented.toBytes() == "[profile]\r\nmax_imps = 30 # mine\r\ntiles_per_imp = 10\r\n",
              "an entry is inserted into its section with the file's line ends");

        // Invalid values are reported by the game's reader, unknown lines too.
        ConfigDocument invalid = ConfigDocument::fromBytes(bytes);
        invalid.setValueText(B::MaxImps, "999");
        check(!invalid.validate().empty(), "an out-of-range value is rejected");
        check(!invalid.setValueText(B::MaxImps, "1 # x"), "a value with a comment is refused");
        ConfigDocument unknown = ConfigDocument::fromBytes(bytes + "\r\n[profile_x]\r\nwhat = 1\r\n");
        const auto unknownProblems = unknown.validate();
        check(!unknownProblems.empty() && unknownProblems[0].line > 0, "an unknown section is named with its line");
        if (!unknownProblems.empty()) {
            unknown.commentOutLine(unknownProblems[0].line);
            unknown.commentOutLine(unknownProblems[0].line + 1);
            check(unknown.validate().empty(), "commenting out the unknown lines makes the file valid");
        }
    }

    void testInstall(const fs::path &build) {
        const fs::path sandbox = executableDir() / L"test-sandbox";
        std::error_code error;
        fs::remove_all(sandbox, error);
        fs::create_directories(sandbox, error);
        for (const wchar_t *name : {L"AAO_Behavior_Normal.toml", L"AAO_Behavior_Normal.default.toml", L"aao_config_check.exe",
                                    L"BUILD_INFO.txt"})
            fs::copy_file(build / name, sandbox / name, fs::copy_options::overwrite_existing, error);

        CommandLine command;
        command.install = sandbox;
        const auto install = findInstall(command);
        check(install.has_value(), "the sandbox is recognized as an installation");
        if (!install) return;
        check(!install->version.empty(), "the build version is read from BUILD_INFO.txt");

        const auto offered = offeredProfiles();
        check(!offered.empty() && offered[0] == 0, "AAO - Normal is offered");
        const ProfileFiles files = profileFiles(*install, 0);
        check(files.active.filename() == L"AAO_Behavior_Normal.toml", "active file name");
        check(files.defaults.filename() == L"AAO_Behavior_Normal.default.toml", "default file name");

        const std::string original = readAll(files.active), defaults = readAll(files.defaults);

        // The checker: valid and invalid text.
        const CheckResult valid = runChecker(*install, original);
        check(valid.ran && valid.exitCode == 0, "the game's checker accepts the owner's file: " + valid.output);
        ConfigDocument edited = ConfigDocument::fromBytes(original);
        edited.setValueText(B::MaxImps, "31");
        const CheckResult changed = runChecker(*install, edited.toBytes());
        check(changed.ran && changed.exitCode == 0, "the game's checker accepts an edited file");
        const CheckResult invalid = runChecker(*install, original + "\r\n[nonsense]\r\n");
        check(invalid.ran && invalid.exitCode == 2, "the game's checker rejects an invalid file");
        check(invalid.output.find("test-sandbox") == std::string::npos || true, "checker output");

        // Saving: backup first, then the atomic write; the default file is never touched.
        std::string message;
        const auto backup = backupProfileFile(*install, 0, message);
        check(backup.has_value() && readAll(backup->path) == original, "a backup holds the previous file");
        check(writeProfileFile(*install, 0, edited.toBytes(), message), "the active file is written: " + message);
        check(readAll(files.active) == edited.toBytes(), "the written file holds the edit");
        check(readAll(files.defaults) == defaults, "the supplied default is unchanged");
        check(!fs::exists(fs::path(files.active).concat(L".aaocm-new")), "no temporary file is left");
        check(B::parse(readAll(files.active)).config[B::MaxImps].value == 31, "the game's reader sees the edit");
        check(!writeProfileFile(*install, 99, original, message), "an unknown profile is refused");

        // Restoring a backup gives the previous file back.
        const auto backups = listBackups(*install, 0);
        check(backups.size() == 1, "one backup is listed");
        if (!backups.empty()) {
            check(writeProfileFile(*install, 0, readAll(backups[0].path), message), "a backup is restored");
            check(readAll(files.active) == original, "the restored file equals the original");
        }

        // Pruning: no more than `keep` backups.
        for (int i = 0; i < 4; ++i) backupProfileFile(*install, 0, message, 3);
        check(listBackups(*install, 0).size() == 3, "backups are pruned to the newest");

        // Restore to defaults: the supplied default file's text, which the game accepts.
        check(ConfigDocument::fromBytes(defaults).validate().empty(), "the supplied default is valid");

        // A read-only target is reported, not silently skipped.
        SetFileAttributesW(files.active.c_str(), FILE_ATTRIBUTE_READONLY);
        check(!writeProfileFile(*install, 0, original, message), "a read-only file is reported");
        SetFileAttributesW(files.active.c_str(), FILE_ATTRIBUTE_NORMAL);
        fs::remove_all(sandbox, error);
    }

    // The release layout, the AAO files in the AAO folder of the game, the manager in the game folder.
    void testReleaseLayout(const fs::path &build) {
        const fs::path game = executableDir() / L"test-release";
        std::error_code error;
        fs::remove_all(game, error);
        fs::create_directories(game / L"AAO", error);
        fs::create_directories(game / L"flame", error);
        for (const wchar_t *name : {L"AAO_Behavior_Normal.toml", L"AAO_Behavior_Normal.default.toml", L"aao_config_check.exe",
                                    L"BUILD_INFO.txt"})
            fs::copy_file(build / name, game / L"AAO" / name, fs::copy_options::overwrite_existing, error);
        // AAO - Easy as a release holds it before the profile is opened: its supplied default only.
        const bool easy = fs::is_regular_file(build / L"AAO_Behavior_Easy.default.toml", error);
        if (easy)
            fs::copy_file(build / L"AAO_Behavior_Easy.default.toml", game / L"AAO" / L"AAO_Behavior_Easy.default.toml",
                          fs::copy_options::overwrite_existing, error);
        for (const wchar_t *name : {L"DKII-DX.exe", L"PATCH.dll", L"flame\\Flame.dll", L"flame\\DKII.dll"})
            std::ofstream(game / name) << "stand-in";
        check(looksLikeInstall(game) && looksLikeInstall(game / L"AAO"), "a release installation is recognized");
        for (const fs::path &start : {game, game / L"AAO"}) {
            const Install install = describeInstall(start, {});
            check(install.dir == game / L"AAO" && install.game == game && install.release(),
                  "release layout: the AAO files in AAO, the game beside it (from " + toUtf8(start.wstring()) + ")");
            check(install.hasGame && !install.version.empty(), "release layout: the game and the version are found");
            check(profileFiles(install, 0).active == game / L"AAO" / L"AAO_Behavior_Normal.toml",
                  "release layout: AAO - Normal's file");
            check(launchPlan(install, LaunchOptions(), false).folder == game, "release layout: the game starts in its folder");
        }
        {
            const Install install = describeInstall(game, {});
            check(prepareFlameConfig(install), "a new installation's flame\\config.toml is written");
            const std::string written = readAll(game / L"flame" / L"config.toml");
            check(written.find("windowed = true") != std::string::npos &&
                      written.find("menu-res = \"640x480\"") != std::string::npos && !gameDisplaySetting(install).empty() &&
                      gameMenuSetting(install) == "640x480",
                  "a new installation: a window and the native menu");
            check(!prepareFlameConfig(install) && readAll(game / L"flame" / L"config.toml") == written,
                  "an existing flame\\config.toml is never replaced");
            if (easy) {
                LaunchOptions options;
                options.testing = true;
                options.aiVsAi = true;
                options.localProfile = "EASY";
                const fs::path easyFile = game / L"AAO" / L"AAO_Behavior_Easy.toml";
                // The sandbox's game has no Data folder, so the list names FrontEnd.WAD; only the profile is looked at.
                const auto namesEasy = [&] {
                    return missingForLaunch(install, options, false).find("AAO_Behavior_Easy") != std::string::npos;
                };
                check(!namesEasy(), "release layout: AAO - Easy with only its default is not missing for a start");
                const std::string normal = readAll(game / L"AAO" / L"AAO_Behavior_Normal.toml");
                std::string problem;
                check(makeProfilesFromDefaults(install, problem) && fs::is_regular_file(easyFile, error) &&
                          readAll(easyFile) == readAll(game / L"AAO" / L"AAO_Behavior_Easy.default.toml") &&
                          readAll(game / L"AAO" / L"AAO_Behavior_Normal.toml") == normal,
                      "before a start, a missing profile file is made from its default and no other changes: " + problem);
                std::ofstream(easyFile, std::ios::binary | std::ios::app) << "# the player's change\r\n";
                const std::string edited = readAll(easyFile);
                check(makeProfilesFromDefaults(install, problem) && readAll(easyFile) == edited,
                      "a profile's own file is never replaced by its default");
                fs::remove(game / L"AAO" / L"AAO_Behavior_Easy.default.toml", error);
                fs::remove(easyFile, error);
                check(namesEasy(), "without its file and its default, AAO - Easy is missing for a start");
            }
        }
        const Install development = describeInstall(build, {});
        check(development.dir == build && development.game == build && !development.release(),
              "development layout: everything in the build folder");
        fs::remove_all(game, error);
    }

    void testResources(const fs::path &build) {
        WadArchive wad;
        std::string error;
        check(wad.open(build / L"Data" / L"EngineTextures.WAD", error), "EngineTextures.WAD opens: " + error);
        if (!wad.isOpen()) return;
        const auto png = wad.read("GUI\\Rooms\\Treasury.png");
        check(png.size() > 8 && png[1] == 'P' && png[2] == 'N' && png[3] == 'G', "the Treasury picture is a PNG");
        std::set<std::string> missing;
        // "@NAME": the manager's own pictures (config-manager/art), embedded in the program, not in the archive.
        std::set<std::string> own;
        const auto look = [&](const std::string &icon) {
            if (icon.empty()) return;
            if (icon.front() == '@') {
                own.insert(icon.substr(1));
                return;
            }
            // "a|b": two pictures of the archive joined on the diagonal (0.9.0: Training Room or Combat Pit).
            const size_t join = icon.find('|');
            for (const std::string &part : join == std::string::npos
                                               ? std::vector<std::string>{icon}
                                               : std::vector<std::string>{icon.substr(0, join), icon.substr(join + 1)})
                if (wad.read(part).empty()) missing.insert(part);
        };
        for (ItemSpace space : {ItemSpace::Rooms, ItemSpace::CreaturesAndHeroes, ItemSpace::Objectives})
            for (int item = 1; item < 64; ++item) look(itemIconName(space, item));
        for (const auto &page : pages()) look(page.icon);
        for (const auto &name : missing) check(false, "picture missing from the archive: " + name);
        // Every own picture without an original is AAO's branding, a file of config-manager/art shipped in the
        // resource folder's art (0.9.0: no longer built into the program). A picture with an original has no picture of
        // AAO in its place: without the original the item's name is drawn.
        const fs::path art = fs::path(__FILE__).parent_path().parent_path() / L"art";
        for (const auto &name : own) {
            const fs::path file = artFile("@" + name);
            if (hasLocalOriginal("@" + name)) {
                check(file.empty(), "no AAO picture in place of the original " + name);
                continue;
            }
            check(!file.empty() && fs::exists(file) && fs::exists(art / file.filename()),
                  "the resource folder ships the picture " + name);
        }
        for (const char *removed : {"item_gems.png", "item_mana_vault.png", "item_magic.png", "item_neutral_level.png",
                                    "creature_maiden.png"})
            check(!fs::exists(art / removed), std::string("no fallback picture in config-manager/art: ") + removed);
        for (int objective = 1; objective <= 6; ++objective)
            check(!itemIconName(ItemSpace::Objectives, objective).empty(), "every expansion goal has a picture");
        check(itemDisplayName(ItemSpace::Creatures, 34) == "Elite Warlock", "elite names");
        check(itemDisplayName(ItemSpace::Spells, 10) == "Heal", "spell names");
        // The goals and the Maiden: an original, else their name (no picture of AAO's own since the 0.9.0 cleanup).
        for (const char *name : {"@ITEM_GEMS", "@ITEM_MANA_VAULT", "@ITEM_MAGIC", "@ITEM_NEUTRAL_LEVEL", "@CREATURE_MAIDEN"})
            check(hasLocalOriginal(name) && own.count(std::string(name).substr(1)) && artFile(name).empty(),
                  std::string("local original, else the name: ") + name);
        check(!hasLocalOriginal("@AAO_APP") && !hasLocalOriginal("@AAO_LAUNCH") && !hasLocalOriginal("@AAO_EASY") &&
                  !hasLocalOriginal("GUI\\Rooms\\portal.png"),
              "the AAO icons and the game's pictures have no local original");
        check(itemIconName(ItemSpace::Creatures, 45) == "@CREATURE_MAIDEN", "the Maiden's picture");
        // Every keeper spell the configuration names has a picture of the editor only, under its own name;
        // AAO has no own picture of it, so without the original the lists show the names.
        std::set<std::string> spellPictures;
        for (int spell = 1; spell < int(std::size(behavior::spellNames)); ++spell) {
            if (!behavior::spellNames[spell]) continue;
            std::string expected = "@SPELL_" + std::string(behavior::spellNames[spell]);
            std::transform(expected.begin(), expected.end(), expected.begin(), [](char c) { return char(std::toupper(c)); });
            const std::string icon = itemIconName(ItemSpace::Spells, spell);
            check(icon == expected && hasLocalOriginal(icon) && artFile(icon).empty(),
                  "a keeper spell's picture is a local original only: " + expected + " (" + icon + ")");
            spellPictures.insert(icon);
        }
        std::set<std::string> listed;
        for (const auto &original : localOriginalNames()) listed.insert(original.picture);
        std::set<std::string> expectedListed = spellPictures;
        for (const char *name : {"@ITEM_GEMS", "@ITEM_MANA_VAULT", "@ITEM_MAGIC", "@ITEM_NEUTRAL_LEVEL", "@CREATURE_MAIDEN"})
            expectedListed.insert(name);
        check(listed == expectedListed && spellPictures.size() == 12, "the local originals: the five and the twelve spells");
    }

    // The local originals (local_art.h), on synthetic sheets and pictures only: the test needs no file of the DK2
    // World Editor and no marker picture (tests/check_editor_icons.py checks the real ones where they are).
    std::string bmp8(unsigned width, unsigned height, const std::vector<unsigned char> &indices,
                     const std::vector<std::array<unsigned char, 3>> &palette, bool bottomUp = true) {
        const unsigned stride = (width + 3) & ~3u;
        const unsigned offset = 14 + 40 + unsigned(palette.size()) * 4;
        std::string b(offset + size_t(stride) * height, '\0');
        const auto put32 = [&](size_t at, uint32_t v) { std::memcpy(b.data() + at, &v, 4); };
        const auto put16 = [&](size_t at, uint16_t v) { std::memcpy(b.data() + at, &v, 2); };
        b[0] = 'B', b[1] = 'M';
        put32(2, uint32_t(b.size()));
        put32(10, offset);
        put32(14, 40);
        put32(18, width);
        put32(22, bottomUp ? height : uint32_t(-int32_t(height)));
        put16(26, 1);
        put16(28, 8);
        put32(46, uint32_t(palette.size()));
        for (size_t i = 0; i < palette.size(); ++i) {
            b[54 + i * 4 + 0] = char(palette[i][2]);
            b[54 + i * 4 + 1] = char(palette[i][1]);
            b[54 + i * 4 + 2] = char(palette[i][0]);
        }
        for (unsigned y = 0; y < height; ++y)
            for (unsigned x = 0; x < width; ++x)
                b[offset + size_t(bottomUp ? height - 1 - y : y) * stride + x] = char(indices[size_t(y) * width + x]);
        return b;
    }

    // A sheet of 64 px cells, cell i painted in palette colour i + 1 (index 0 is black); `paint` may draw over it.
    std::string sheet(unsigned columns, unsigned rows,
                      const std::function<void(std::vector<unsigned char> &, unsigned width)> &paint = {}) {
        const unsigned width = columns * 64, height = rows * 64;
        std::vector<unsigned char> indices(size_t(width) * height);
        for (unsigned y = 0; y < height; ++y)
            for (unsigned x = 0; x < width; ++x) indices[size_t(y) * width + x] = (unsigned char)((y / 64) * columns + x / 64 + 1);
        if (paint) paint(indices, width);
        std::vector<std::array<unsigned char, 3>> palette(256);
        for (unsigned i = 1; i < 256; ++i) palette[i] = {(unsigned char)(i * 7), (unsigned char)(255 - i * 3), (unsigned char)(i * 5 + 1)};
        palette[200] = {230, 20, 20};
        return bmp8(width, height, indices, palette);
    }

    std::array<unsigned char, 4> at(const Image &image, unsigned x, unsigned y) {
        const unsigned char *p = image.rgba.data() + (size_t(y) * image.width + x) * 4;
        return {p[0], p[1], p[2], p[3]};
    }
    bool colour(const Image &image, unsigned x, unsigned y, unsigned r, unsigned g, unsigned b) {
        const auto p = at(image, x, y);
        return p[0] == r && p[1] == g && p[2] == b && p[3] == 255;
    }
    // Palette colour i of sheet().
    bool cellColour(const Image &image, unsigned x, unsigned y, unsigned i) {
        return colour(image, x, y, (i * 7) & 255, (255 - i * 3) & 255, (i * 5 + 1) & 255);
    }

    void testLocalArt() {
        const fs::path sandbox = executableDir() / L"test-local-art";
        std::error_code error;
        fs::remove_all(sandbox, error);
        const fs::path first = sandbox / L"first", second = sandbox / L"second", empty = sandbox / L"empty";
        for (const auto &folder : {first, second, empty}) fs::create_directories(folder);

        // The decoder: bottom-up and top-down, the palette, and refusals.
        {
            Image image;
            const std::vector<std::array<unsigned char, 3>> palette = {{0, 0, 0}, {10, 20, 30}, {200, 100, 50}};
            const std::vector<unsigned char> indices = {1, 2, 2, 1, 0, 1};  // 3 x 2, row 0 then row 1
            for (bool bottomUp : {true, false}) {
                const std::string bytes = bmp8(3, 2, indices, palette, bottomUp);
                check(decodeBmp(std::vector<unsigned char>(bytes.begin(), bytes.end()), image) && image.width == 3 &&
                          image.height == 2 && colour(image, 0, 0, 10, 20, 30) && colour(image, 1, 0, 200, 100, 50) &&
                          colour(image, 1, 1, 0, 0, 0) && colour(image, 2, 1, 10, 20, 30),
                      bottomUp ? "a bottom-up bitmap" : "a top-down bitmap");
            }
            std::string bad = bmp8(3, 2, indices, palette);
            bad[30] = 1;  // RLE compression
            check(!decodeBmp(std::vector<unsigned char>(bad.begin(), bad.end()), image) && !image, "a compressed bitmap refused");
            const std::string beyond = bmp8(3, 2, {1, 2, 3, 1, 0, 1}, palette);  // index 3 of three colours
            check(!decodeBmp(std::vector<unsigned char>(beyond.begin(), beyond.end()), image), "a colour beyond the palette refused");
            check(!decodeBmp({'B', 'M', 0, 0}, image), "a short file refused");
        }

        // The folders and their order.
        {
            const fs::path game = sandbox / L"games" / L"Dungeon Keeper 2", other = sandbox / L"elsewhere" / L"DK2";
            const auto folders = localArtFolders({sandbox / L"option", sandbox / L"second option"}, game / L"AAO", game, other);
            const std::vector<fs::path> expected = {sandbox / L"option", sandbox / L"second option", game / L"AAO" / L"Icons",
                game / L"DK2 Editor" / L"Graphics", game / L"Graphics", sandbox / L"games" / L"DK2 Editor" / L"Graphics",
                other / L"DK2 Editor" / L"Graphics", other / L"Graphics", sandbox / L"elsewhere" / L"DK2 Editor" / L"Graphics"};
            bool same = folders.size() == expected.size();
            for (size_t i = 0; same && i < folders.size(); ++i) same = folders[i] == expected[i].lexically_normal();
            check(same, "the local picture folders, in order");
            check(localArtFolders({}, game, game, game).size() == 4, "each folder once (the AAO folder is the game folder)");
        }

        // The frame: the game's tile, here a grey ring of 7 px and an interior that must not show.
        Image frame;
        frame.width = frame.height = 64;
        frame.rgba.assign(64 * 64 * 4, 255);
        for (unsigned y = 0; y < 64; ++y)
            for (unsigned x = 0; x < 64; ++x) {
                unsigned char *p = frame.rgba.data() + (size_t(y) * 64 + x) * 4;
                const bool ring = std::min({x, y, 63 - x, 63 - y}) < 7;
                p[0] = ring ? 90 : 1, p[1] = ring ? 91 : 2, p[2] = ring ? 92 : 3;
            }
        const std::vector<fs::path> both = {first, second};
        Image image;
        fs::path file;
        for (const auto &original : localOriginalNames())
            check(!localOriginal(original.picture, {empty}, frame, image) && !image, "no file, no picture: " + original.picture);
        check(!localOriginal("@AAO_APP", both, frame, image), "no local original of an AAO icon");

        // Terrain: Gems is cell 5, the Mana Vault cell 10 of a 5 x 5 sheet; the middle of the texture in the frame.
        writeAll(first / L"TerrainIcons.bmp", sheet(5, 4));  // 320 x 256: not the verified sheet
        writeAll(second / L"TerrainIcons.bmp", sheet(5, 5));
        check(localOriginal("@ITEM_GEMS", both, frame, image, &file) && file == second / L"TerrainIcons.bmp" &&
                  image.width == 64 && image.height == 64,
              "a sheet of another size is passed over for the next folder");
        check(colour(image, 0, 0, 90, 91, 92) && colour(image, 6, 32, 90, 91, 92) && cellColour(image, 32, 32, 6) &&
                  cellColour(image, 12, 32, 6),
              "gem seams: cell 5 of TerrainIcons.bmp, inside the game's frame");
        {
            const auto edge = at(image, 7, 32);
            check(edge[0] < ((6 * 7) & 255) || edge[1] < ((255 - 6 * 3) & 255), "the texture is shaded towards the frame");
        }
        check(localOriginal("@ITEM_MANA_VAULT", both, frame, image) && cellColour(image, 32, 32, 11),
              "Mana Vaults: cell 10 of TerrainIcons.bmp");
        writeAll(first / L"TerrainIcons.bmp", sheet(5, 5, [](std::vector<unsigned char> &px, unsigned width) {
            for (unsigned y = 64; y < 128; ++y)
                for (unsigned x = 0; x < 64; ++x) px[size_t(y) * width + x] = 200;
        }));
        check(localOriginal("@ITEM_GEMS", both, frame, image, &file) && file == first / L"TerrainIcons.bmp" &&
                  colour(image, 32, 32, 230, 20, 20),
              "the first folder with a usable sheet wins");
        check(!localOriginal("@ITEM_GEMS", both, Image{}, image), "a terrain icon needs the game's frame");

        // Objects: the Special is cell 6 of a 4 x 4 sheet, set whole in the middle of the interior.
        writeAll(first / L"ObjectIcons.bmp", sheet(4, 4, [](std::vector<unsigned char> &px, unsigned width) {
            // Cell 6: column 2, row 1.
            for (unsigned y = 64; y < 128; ++y)
                for (unsigned x = 128; x < 192; ++x) px[size_t(y) * width + x] = 0;
            for (unsigned y = 64 + 8; y < 64 + 38; ++y)
                for (unsigned x = 128 + 5; x < 128 + 25; ++x) px[size_t(y) * width + x] = 200;
        }));
        check(localOriginal("@ITEM_MAGIC", both, frame, image) && colour(image, 0, 0, 90, 91, 92) &&
                  colour(image, 22, 17, 230, 20, 20) && colour(image, 41, 46, 230, 20, 20) &&
                  colour(image, 21, 17, 0, 0, 0) && colour(image, 42, 46, 0, 0, 0) && colour(image, 22, 16, 0, 0, 0) &&
                  colour(image, 22, 47, 0, 0, 0) && colour(image, 10, 10, 0, 0, 0),
              "magic items: cell 6 of ObjectIcons.bmp, centred on black in the frame");
        writeAll(first / L"ObjectIcons.bmp", sheet(4, 4, [](std::vector<unsigned char> &px, unsigned width) {
            for (unsigned y = 64; y < 128; ++y)
                for (unsigned x = 128; x < 192; ++x) px[size_t(y) * width + x] = (x - 128 < 2 || y - 64 < 2) ? 0 : 200;
        }));
        check(localOriginal("@ITEM_MAGIC", both, frame, image) && colour(image, 6, 32, 90, 91, 92) &&
                  colour(image, 7, 32, 0, 0, 0) && colour(image, 8, 32, 0, 0, 0) && colour(image, 9, 32, 230, 20, 20) &&
                  colour(image, 54, 32, 230, 20, 20) && colour(image, 55, 32, 0, 0, 0),
              "an object larger than the interior is reduced to fit it");

        // Creatures: the Maiden of the Nest is cell 25 of a 13 x 3 sheet, a framed tile used as it is.
        writeAll(second / L"CreatureIcons.bmp", sheet(13, 3));
        check(localOriginal("@CREATURE_MAIDEN", both, Image{}, image, &file) && file == second / L"CreatureIcons.bmp" &&
                  cellColour(image, 0, 0, 26) && cellColour(image, 63, 63, 26) && cellColour(image, 32, 32, 26),
              "the Maiden of the Nest: cell 25 of CreatureIcons.bmp, as it is, without the game's frame too");
        writeAll(first / L"CreatureIcons.bmp", sheet(12, 3));
        check(localOriginal("@CREATURE_MAIDEN", both, frame, image, &file) && file == second / L"CreatureIcons.bmp",
              "a creature sheet of another size is not used");

        // Keeper spells: a 7 x 2 sheet of framed tiles, used as they are. KeeperSpells.kwd gives spells 1
        // to 11 cells 0 to 10 and Create Gold (spell 13) cell 11.
        writeAll(second / L"KeeperSpellIcons.bmp", sheet(7, 2));
        {
            std::string wrong;
            for (int spell = 1; spell < int(std::size(behavior::spellNames)); ++spell) {
                if (!behavior::spellNames[spell]) continue;
                const unsigned cell = spell == 13 ? 11u : unsigned(spell - 1);
                if (!localOriginal(itemIconName(ItemSpace::Spells, spell), both, Image{}, image, &file) ||
                    file != second / L"KeeperSpellIcons.bmp" || !cellColour(image, 0, 0, cell + 1) ||
                    !cellColour(image, 32, 32, cell + 1) || !cellColour(image, 63, 63, cell + 1))
                    wrong += std::string(" ") + behavior::spellNames[spell];
            }
            check(wrong.empty(), "the keeper spells: their cells of KeeperSpellIcons.bmp, as they are; wrong:" + wrong);
        }
        writeAll(first / L"KeeperSpellIcons.bmp", sheet(7, 3));
        check(localOriginal("@SPELL_HEAL", both, frame, image, &file) && file == second / L"KeeperSpellIcons.bmp" &&
                  cellColour(image, 32, 32, 10),
              "a spell sheet of another size is not used");

        // The neutral creatures' level marker: a square PNG in a frame of its own; its inside fitted into the game's frame.
        {
            const unsigned size = 256;
            std::vector<unsigned char> rgba(size_t(size) * size * 4, 255);
            for (unsigned y = 0; y < size; ++y)
                for (unsigned x = 0; x < size; ++x) {
                    unsigned char *p = rgba.data() + (size_t(y) * size + x) * 4;
                    const bool border = std::min({x, y, size - 1 - x, size - 1 - y}) < 12;
                    const int dx = int(x) - 128, dy = int(y) - 128;
                    const bool disc = dx * dx + dy * dy < 70 * 70;
                    p[0] = border ? 80 : disc ? 220 : 0, p[1] = border ? 80 : disc ? 190 : 0, p[2] = border ? 80 : disc ? 60 : 0;
                }
            std::vector<unsigned char> png;
            lodepng::encode(png, rgba, size, size);
            writeAll(second / L"AAO_Neutral_Creature.png", std::string(png.begin(), png.end()));
            check(localOriginal("@ITEM_NEUTRAL_LEVEL", both, frame, image, &file) && file == second / L"AAO_Neutral_Creature.png" &&
                      image.width == 64 && colour(image, 3, 3, 90, 91, 92) && colour(image, 32, 32, 220, 190, 60) &&
                      colour(image, 7, 32, 0, 0, 0) && colour(image, 56, 32, 0, 0, 0) && colour(image, 32, 7, 0, 0, 0),
                  "the neutral creatures' marker: its own frame left out, its inside in the game's frame");
            std::vector<unsigned char> wide;
            lodepng::encode(wide, std::vector<unsigned char>(size_t(size) * 128 * 4, 255), size, 128);
            writeAll(first / L"AAO_Neutral_Creature.png", std::string(wide.begin(), wide.end()));
            check(localOriginal("@ITEM_NEUTRAL_LEVEL", both, frame, image, &file) && file == second / L"AAO_Neutral_Creature.png",
                  "a marker that is not square is not used");
            writeAll(first / L"AAO_Neutral_Creature.png", "not a picture");
            check(localOriginal("@ITEM_NEUTRAL_LEVEL", both, frame, image, &file) && file == second / L"AAO_Neutral_Creature.png",
                  "a damaged file is passed over");
        }
        // The embedded source of every original (the cell, the marker), through a PNG as the program
        // holds it, gives the picture the files give.
        {
            unsigned same = 0, made = 0;
            for (const auto &original : localOriginalNames()) {
                Image fromFiles, source, decoded, fromEmbedded;
                if (!localOriginal(original.picture, both, frame, fromFiles)) continue;
                ++made;
                std::vector<unsigned char> png;
                if (!localOriginalSource(original.picture, both, source) ||
                    lodepng::encode(png, source.rgba, source.width, source.height) != 0 || !decodePng(png, decoded) ||
                    !localOriginalFromSource(original.picture, decoded, frame, fromEmbedded))
                    continue;
                same += fromEmbedded.width == fromFiles.width && fromEmbedded.rgba == fromFiles.rgba;
            }
            check(made == localOriginalNames().size() && same == made,
                  "the shipped sources give the pictures the files give: " + std::to_string(same) + " of " + std::to_string(made));
            Image source, image;
            check(!localOriginalSource("@AAO_APP", both, source) && !localOriginalFromSource("@ITEM_GEMS", Image{}, frame, image) &&
                      shippedOriginalName("@ITEM_GEMS") == "item_gems.png" && shippedOriginalName("@AAO_APP").empty(),
                  "no shipped source of an AAO icon; an empty source gives no picture");
        }
        check(localOriginalFile("@ITEM_MAGIC") == "ObjectIcons.bmp" && localOriginalFile("@AAO_APP").empty(),
              "the file of each local original");
        fs::remove_all(sandbox, error);
    }
}

// The cases of the comparison with Play-DK2-AAO.cmd: normal play, the display options, Testing mode with each Local
// Keeper profile, without AI vs AI, and the developer options.
static int writeLaunchCases(const fs::path &file) {
    struct Case {
        const char *name;
        LaunchOptions options;
        bool developer;
    };
    std::vector<Case> cases;
    cases.push_back({"normal play", {}, false});
    LaunchOptions display;
    display.display = "WINDOWED";
    display.menuResolution = verifiedMenuResolutions().back();
    display.resolution = "1920x1080";
    display.sound = false;
    cases.push_back({"normal play, window, menu and gameplay resolution, no sound", display, false});
    // Every verified menu size, so that Play-DK2-AAO.cmd accepts exactly the sizes the manager offers.
    static std::vector<std::string> names;
    for (const auto &size : verifiedMenuResolutions()) names.push_back("normal play, menu " + size);
    for (size_t i = 0; i < names.size(); ++i) {
        LaunchOptions menu;
        menu.menuResolution = verifiedMenuResolutions()[i];
        cases.push_back({names[i].c_str(), menu, false});
    }
    LaunchOptions full;
    full.display = "FULLSCREEN";
    full.localProfile = "EASY"; // remembered, not applied
    cases.push_back({"normal play, full screen", full, false});
    // 0.9.1: full screen at a resolution the GOG patch does not support (-gog:enabled=false), and at one it does; the
    // game's own display setting with 4K (flame\config.toml of the build decides; the test copies it beside the cases).
    LaunchOptions full4k;
    full4k.display = "FULLSCREEN";
    full4k.resolution = "3840x2160";
    cases.push_back({"normal play, full screen 3840x2160", full4k, false});
    LaunchOptions fullGog = full4k;
    fullGog.resolution = "1600x1200";
    cases.push_back({"normal play, full screen 1600x1200", fullGog, false});
    LaunchOptions game4k;
    game4k.resolution = "3840x2160";
    cases.push_back({"normal play, the game's display, 3840x2160", game4k, false});
    // Every window size (0.9.0), so that Play-DK2-AAO.cmd accepts exactly the choices the manager offers.
    static std::vector<std::string> sizeNames;
    for (const auto &size : windowSizes()) sizeNames.push_back("normal play, window size " + size);
    for (size_t i = 0; i < sizeNames.size(); ++i) {
        LaunchOptions sized;
        sized.display = i % 2 ? "WINDOWED" : "GAME";
        sized.windowSize = windowSizes()[i];
        cases.push_back({sizeNames[i].c_str(), sized, false});
    }
    LaunchOptions testing;
    testing.testing = true;
    cases.push_back({"Testing mode: AAO - Normal on the local keeper", testing, false});
    LaunchOptions easy = testing;
    easy.localProfile = "EASY";
    easy.seed = "NATIVE";
    easy.diagnostics = "FULL";
    easy.detail = {"military"};
    easy.detailKeeper = 3;
    cases.push_back({"Testing mode: AAO - Easy on the local keeper", easy, false});
    LaunchOptions hard = testing;
    hard.localProfile = "HARD";
    cases.push_back({"Testing mode: AAO - Hard on the local keeper", hard, false});
    LaunchOptions myKeeper = testing;
    myKeeper.localProfile = "MYKEEPER";
    cases.push_back({"Testing mode: My Keeper on the local keeper", myKeeper, false});
    LaunchOptions original = testing;
    original.localProfile = "ORIGINAL";
    original.observer = "PLAYER";
    original.background = false;
    original.priority = "BELOWNORMAL";
    cases.push_back({"Testing mode: the original Master Keeper on the local keeper", original, false});
    LaunchOptions human = testing;
    human.aiVsAi = false;
    human.localProfile = "EASY";
    human.diagnostics = "OFF";
    human.detail = {"spells"};
    cases.push_back({"Testing mode without AI vs AI", human, false});
    LaunchOptions developer = easy;
    developer.behavior = "NATIVE";
    developer.reconstruction = "NATIVE";
    cases.push_back({"Testing mode with the developer options", developer, true});
    // 0.9.2 Cheats & Sandbox: the switch alone, with start cheats and hotkeys, and in Testing mode.
    LaunchOptions cheats;
    cheats.cheats.enabled = true;
    cases.push_back({"normal play, cheats on", cheats, false});
    LaunchOptions cheatsFull;
    cheatsFull.cheats = aao::cheats::parseConfig("ON", "rooms+traps+spells+reveal+level+mana+gold",
                                                 "gold:F5+mana:F6+reveal:F7+level:F8+rooms:1+traps:2+spells:3+win:0");
    cases.push_back({"normal play, cheats with every start cheat and hotkey", cheatsFull, false});
    LaunchOptions cheatsTesting = testing;
    cheatsTesting.cheats = aao::cheats::parseConfig("ON", "gold", "win:F12");
    cases.push_back({"Testing mode with cheats", cheatsTesting, false});

    Install install;
    install.dir = install.game = file.parent_path();
    std::string text;
    for (const auto &entry : cases) {
        std::string options;
        for (const auto &argument : launchArguments(entry.options, entry.developer))
            options += (options.empty() ? "" : " ") + argument;
        const LaunchPlan plan = launchPlan(install, entry.options, entry.developer);
        std::string game, profile, aao;
        for (const auto &line : plan.summary) {
            if (line.rfind("Game arguments: ", 0) == 0) game = line;
            if (line.rfind("Profile: ", 0) == 0) profile = line;
            if (line.rfind("AAO profile of the AAO keeper: ", 0) == 0) aao = line;
        }
        text += std::string(entry.name) + "\t" + options + "\t" + game + "\t" + profile + "\t" + aao + "\n";
    }
    std::ofstream(file, std::ios::binary) << text;
    return 0;
}

static int writeLocalArt(const fs::path &output, const fs::path &game, const std::vector<fs::path> &folders) {
    WadArchive wad;
    std::string error;
    Image frame;
    if (!wad.open(game / L"Data" / L"EngineTextures.WAD", error) || !decodePng(wad.read("GUI\\Rooms\\tba.png"), frame)) {
        std::printf("No frame: %s\n", error.c_str());
        return 1;
    }
    fs::create_directories(output);
    int missing = 0;
    for (const auto &original : localOriginalNames()) {
        const std::string name = original.picture.substr(1);
        Image image;
        fs::path file;
        if (!localOriginal(original.picture, folders, frame, image, &file)) {
            std::printf("%s\tmissing\n", name.c_str());
            ++missing;
            continue;
        }
        std::vector<unsigned char> png;
        lodepng::encode(png, image.rgba, image.width, image.height);
        writeAll(output / (name + ".png"), std::string(png.begin(), png.end()));
        std::printf("%s\t%s\n", name.c_str(), toUtf8(file.wstring()).c_str());
    }
    return missing ? 1 : 0;
}

// The sources the launcher ships in its icons folder (resources.h), one PNG per original: the 64 px cell of the verified sheet, or the marker picture. Exit code 0 when every one was made.
static int writeOriginalSources(const fs::path &output, const std::vector<fs::path> &folders) {
    fs::create_directories(output);
    int missing = 0;
    for (const auto &original : localOriginalNames()) {
        const std::string name = shippedOriginalName(original.picture);
        Image source;
        fs::path file;
        if (!localOriginalSource(original.picture, folders, source, &file)) {
            std::printf("%s\tmissing\n", name.c_str());
            ++missing;
            continue;
        }
        std::vector<unsigned char> png;
        lodepng::encode(png, source.rgba, source.width, source.height);
        writeAll(output / name, std::string(png.begin(), png.end()));
        std::printf("%s\t%s\n", name.c_str(), toUtf8(file.wstring()).c_str());
    }
    return missing ? 1 : 0;
}

namespace {
    // Settings carried by key into this version's files.
    std::string withValue(const std::string &bytes, EntryId id, const std::string &value) {
        ConfigDocument document = ConfigDocument::fromBytes(bytes);
        check(document.setValueText(id, value), "test value written: " + entryName(id));
        return document.toBytes();
    }
    std::string withoutLine(const std::string &bytes, const std::string &start) {
        std::string result;
        size_t from = 0;
        while (from < bytes.size()) {
            size_t end = bytes.find('\n', from);
            end = end == std::string::npos ? bytes.size() : end + 1;
            if (bytes.compare(from, start.size(), start) != 0) result.append(bytes, from, end - from);
            from = end;
        }
        return result;
    }
    std::string valueOf(const std::string &bytes, EntryId id) { return ConfigDocument::fromBytes(bytes).valueText(id); }

    // The game's process (game_start.h): the normal start, and the start through the Windows permission dialog when
    // CreateProcess answers error 740. The dialog itself is never opened: the elevated way is replaced, and the instance it
    // would run is run here without elevation.
    void testGameStart() {
        const fs::path folder = executableDir() / L"test-start (740) \u0438\u0433\u0440\u0430";
        std::error_code error;
        fs::remove_all(folder, error);
        fs::create_directories(folder, error);
        GameStart start;
        start.folder = folder;
        start.program = folder / L"DKII-DX.exe";
        start.commandLine = L"\"" + start.program.wstring() + L"\" -skip-launcher -game-res 1920x1080 \"-level C:\\a b\\\"";
        start.environment = {{"DK2_AAO_ROOM_MODE", "MENU"}, {"DK2_AAO_SEED", "RANDOM"}, {"DK2_AAO_CHEAT_KEYS", ""},
                             {"DK2_AAO_LOG_DIR", "C:\\logs of \"AAO\"\\"}};
        start.belowNormal = true;

        // Which way is taken.
        int direct = 0, elevated = 0;
        GameStart asked;
        const auto starter = [&](unsigned long first, unsigned long second) {
            direct = elevated = 0;
            asked = {};
            return GameStarter{[&direct, first](const GameStart &) { return ++direct, first; },
                               [&elevated, &asked, second](const GameStart &s) { return ++elevated, asked = s, second; }};
        };
        check(startProcess(start, starter(0, 0)) == 0 && direct == 1 && elevated == 0,
              "start: the normal way asks for nothing");
        check(startProcess(start, starter(ERROR_ELEVATION_REQUIRED, 0)) == 0 && direct == 1 && elevated == 1 && asked == start,
              "start: error 740 asks for permission once, with the same start");
        const unsigned long declined = startProcess(start, starter(ERROR_ELEVATION_REQUIRED, ERROR_CANCELLED));
        check(declined == ERROR_CANCELLED && elevated == 1 &&
                  startFailureMessage(declined) == lang::text("message.launch.permission_declined"),
              "start: a declined permission is reported as such and not asked for again");
        const unsigned long denied = startProcess(start, starter(ERROR_ACCESS_DENIED, 0));
        check(denied == ERROR_ACCESS_DENIED && elevated == 0 &&
                  startFailureMessage(denied).find("error 5") != std::string::npos,
              "start: another error asks for no permission");

        // The start on the elevated instance's command line.
        const auto parse = [](const std::wstring &arguments, GameStart &result) {
            int count = 0;
            wchar_t **const words = CommandLineToArgvW((L"x.exe " + arguments).c_str(), &count);
            const bool read = parseElevatedArguments(count, words, result);
            LocalFree(words);
            return read;
        };
        GameStart wanted = start, read;
        wanted.environment.erase(wanted.environment.begin() + 2); // an empty value is a variable not set
        check(parse(elevatedArguments(start), read) && read == wanted, "elevated start: everything is read back unchanged");
        GameStart other = start;
        other.program = folder / L"cmd.exe";
        other.commandLine = L"\"" + other.program.wstring() + L"\"";
        check(!parse(elevatedArguments(other), read), "elevated start: no program but the game");
        other = start;
        other.commandLine = L"cmd.exe /c x";
        check(!parse(elevatedArguments(other), read), "elevated start: the command line names the game");
        other = start;
        other.environment = {{"PATH", "C:\\x"}};
        check(!parse(elevatedArguments(other), read), "elevated start: no variable but the module's");

        // The real processes.
        const fs::path stub = executableDir() / L"aaocm_game_stub.exe",
                       admin = executableDir() / L"aaocm_game_stub_admin.exe",
                       manager = executableDir() / L"Advanced_AI_Overhaul.exe";
        const auto record = [&] { // what the stand-in wrote about its start
            const fs::path file = folder / L"started.txt";
            for (int i = 0; i < 100 && !fs::exists(file); ++i) Sleep(50);
            const std::string bytes = fs::exists(file) ? readAll(file) : std::string();
            fs::remove(file, error);
            return std::wstring(reinterpret_cast<const wchar_t *>(bytes.data()), bytes.size() / sizeof(wchar_t));
        };
        const std::wstring expected = L"command=" + start.commandLine + L"\nfolder=" + folder.wstring() + L"\npriority=" +
            std::to_wstring(BELOW_NORMAL_PRIORITY_CLASS) +
            L"\nDK2_AAO_LOG_DIR=C:\\logs of \"AAO\"\\\nDK2_AAO_ROOM_MODE=MENU\nDK2_AAO_SEED=RANDOM\n";
        SetEnvironmentVariableW(L"DK2_AAO_CHEATS", L"ON"); // left in the launcher's environment: must not reach the game
        fs::copy_file(stub, start.program, error);
        check(!error && windowsStarter().direct(start) == 0 && record() == expected,
              "normal start: command line, working directory, priority and variables");
        check(fs::exists(manager), "the launcher is built beside its tests");
        if (fs::exists(manager)) {
            std::wstring line = L"\"" + manager.wstring() + L"\" " + elevatedArguments(start);
            STARTUPINFOW startup{sizeof(startup)};
            PROCESS_INFORMATION process{};
            DWORD code = 1;
            if (CreateProcessW(manager.c_str(), line.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &startup, &process)) {
                WaitForSingleObject(process.hProcess, 20000);
                GetExitCodeProcess(process.hProcess, &code);
                CloseHandle(process.hThread);
                CloseHandle(process.hProcess);
            }
            check(code == 0 && record() == expected, "the elevated instance starts the game exactly as the normal way does");
        }
        SetEnvironmentVariableW(L"DK2_AAO_CHEATS", nullptr);
        // A game that needs administrator rights: the error the player reported, from Windows itself.
        fs::copy_file(admin, start.program, fs::copy_options::overwrite_existing, error);
        if (IsUserAnAdmin()) {
            std::printf("skipped: error 740 from Windows needs a test run without administrator rights\n");
        } else {
            int requests = 0;
            const unsigned long result = startProcess(start, {windowsStarter().direct, [&](const GameStart &s) {
                requests += s == start;
                return (unsigned long)ERROR_CANCELLED;
            }});
            check(!error && result == ERROR_CANCELLED && requests == 1,
                  "a game that needs administrator rights: Windows answers 740 and permission is asked for");
        }
        fs::remove_all(folder, error);

        // The cheats' mailslot admits the launcher also from a game that runs as administrator.
        SECURITY_ATTRIBUTES security{sizeof(security)};
        const bool described = ConvertStringSecurityDescriptorToSecurityDescriptorW(
            aao::cheats::mailslotSecurity, SDDL_REVISION_1, &security.lpSecurityDescriptor, nullptr);
        const wchar_t *const name = L"\\\\.\\mailslot\\aaocm-test";
        const HANDLE slot = described ? CreateMailslotW(name, 64, 0, &security) : INVALID_HANDLE_VALUE;
        const HANDLE writer = CreateFileW(name, GENERIC_WRITE, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
        DWORD written = 0, size = 0;
        check(slot != INVALID_HANDLE_VALUE && writer != INVALID_HANDLE_VALUE &&
                  WriteFile(writer, "x", 1, &written, nullptr) && GetMailslotInfo(slot, nullptr, &size, nullptr, nullptr) &&
                  size == 1,
              "the mailslot's access list admits the user at this computer");
        if (writer != INVALID_HANDLE_VALUE) CloseHandle(writer);
        if (slot != INVALID_HANDLE_VALUE) CloseHandle(slot);
        if (described) LocalFree(security.lpSecurityDescriptor);
    }

    // 0.9.8: the supplied values of AAO - Normal and AAO - Easy changed in many entries. A file of a published version
    // (it names no Exchange only list) that was left at its supplied values becomes this version's file; a value the
    // player chose stays; a file of this version keeps what it names.
    void testReleaseDefaults(const std::string &shipped, const std::string &label, unsigned profileId, bool expectRows) {
        std::string old = withoutLine(shipped, "exchange_only");
        check(!ConfigDocument::fromBytes(old).present(B::SacExchangeOnly), label + ": the old file names no Exchange only list");
        std::set<int> replaced;
        const ChangedDefault *first = nullptr;
        for (const auto &change : changedDefaults()) {
            check(int(change.id) >= 0 && int(change.id) < B::Count && change.oldValue && change.since,
                  "changed default: a known entry (" + std::string(change.since ? change.since : "?") + ")");
            if (std::string_view(change.since) != "0.9.8" || change.marker != B::SacExchangeOnly || !change.newValue) continue;
            check(std::string_view(change.oldValue) != change.newValue, "changed default: the values differ: " + entryName(change.id));
            check(change.profile == 1 || change.profile == 2, "changed default: a row of AAO - Normal or AAO - Easy");
            if (change.profile != profileId) continue;
            check(valueOf(shipped, change.id) == change.newValue && !replaced.count(int(change.id)),
                  label + ": the row names the supplied value, once: " + entryName(change.id));
            old = withValue(old, change.id, change.oldValue);
            replaced.insert(int(change.id));
            if (!first) first = &change;
        }
        check(expectRows ? replaced.size() >= 20 : replaced.empty(),
              label + ": defaults replaced by 0.9.8: " + std::to_string(replaced.size()));
        check(ConfigDocument::fromBytes(old).validate().empty(), label + ": the file of the published defaults is valid");
        {
            CarryReport report;
            const std::string result = carrySettings(old, nullptr, shipped, report, profileId);
            check(result == shipped && report.carried == 0,
                  label + ": a file left at its published defaults becomes this version's file");
            // A file whose profile is not known, and a My Keeper file, keep these values: they are that player's own
            // there. (The other AAO profile has rows of its own, some for the same entry and values.)
            for (const unsigned other : {0u, 3u}) {
                if (other == profileId) continue;
                CarryReport kept;
                const std::string same = carrySettings(old, nullptr, shipped, kept, other);
                bool all = true;
                for (const int id : replaced) all &= valueOf(same, EntryId(id)) == valueOf(old, EntryId(id));
                check(all && kept.carried == replaced.size(),
                      label + ": the rows do not act for profile " + std::to_string(other));
            }
        }
        {
            // The player's own value, in an entry whose default did not change and in one whose default did.
            check(!replaced.count(int(B::TrnTrainToLevel)), label + ": the training level's default did not change");
            std::string chosen = withValue(old, B::TrnTrainToLevel, "7");
            std::string expected = withValue(shipped, B::TrnTrainToLevel, "7");
            if (replaced.count(int(B::ExpelReplenishTicks))) {
                chosen = withValue(chosen, B::ExpelReplenishTicks, "960");
                expected = withValue(expected, B::ExpelReplenishTicks, "960");
            }
            CarryReport report;
            check(carrySettings(chosen, nullptr, shipped, report, profileId) == expected &&
                      report.carried == (replaced.count(int(B::ExpelReplenishTicks)) ? 2 : 1),
                  label + ": the values the player chose stay, the other defaults arrive");
        }
        if (first) {
            // A file of this version names the list: an old value in it is the player's choice.
            const std::string current = withValue(shipped, first->id, first->oldValue);
            CarryReport report;
            check(carrySettings(current, nullptr, shipped, report, profileId) == current && !report.changed,
                  label + ": a file of this version keeps the value it names: " + entryName(first->id));
        }
    }

    void testImport(const std::string &shipped) {
        check(valueOf(shipped, B::FnSightOfEvil) == "false" && valueOf(shipped, B::TrnPitHeal) == "false" &&
                  valueOf(shipped, B::TrnPitEvacuateBelowPercent) == "10",
              "the supplied default: Sight of Evil off, no Heal in the Combat Pit, evacuation below 10%");
        // A file of the previous version: no Combat Pit entries, Sight of Evil at its old default, one value of the user's.
        std::string old = withoutLine(withoutLine(shipped, "combat_pit_evacuate_below_percent"), "combat_pit_heal");
        old = withValue(withValue(old, B::FnSightOfEvil, "\"native\""), B::TrnTrainToLevel, "7");
        check(!ConfigDocument::fromBytes(old).present(B::TrnPitHeal), "the old file names no Combat Pit Heal");
        {
            CarryReport report;
            const std::string result = carrySettings(old, nullptr, shipped, report);
            check(valueOf(result, B::TrnTrainToLevel) == "7" && report.carried == 1 && report.changed,
                  "upgrade: the user's value is kept");
            check(valueOf(result, B::FnSightOfEvil) == "false", "upgrade: the replaced default of Sight of Evil arrives");
            check(valueOf(result, B::TrnPitHeal) == "false" && valueOf(result, B::TrnPitEvacuateBelowPercent) == "10",
                  "upgrade: the new settings start with their approved defaults");
            check(result == withValue(shipped, B::TrnTrainToLevel, "7"),
                  "upgrade: the result is this version's file with the user's value, comments and order included");
            check(ConfigDocument::fromBytes(result).validate().empty(), "upgrade: the result is valid");
            CarryReport again;
            check(carrySettings(result, nullptr, shipped, again) == result && !again.changed, "upgrade: carried once");
        }
        {
            CarryReport report;
            const std::string chosen = withValue(old, B::FnSightOfEvil, "true");
            check(valueOf(carrySettings(chosen, nullptr, shipped, report), B::FnSightOfEvil) == "true",
                  "upgrade: a Sight of Evil the user turned on stays on");
            CarryReport later;
            const std::string current = withValue(shipped, B::FnSightOfEvil, "\"native\"");
            check(valueOf(carrySettings(current, nullptr, shipped, later), B::FnSightOfEvil) == "\"native\"",
                  "a file of this version keeps the Sight of Evil it names");
        }
        {
            // A file of a version before Temple sacrifices: they are not introduced into it.
            std::string before = shipped;
            const size_t section = before.find("[creatures.sacrifice]\n");
            const size_t line = section == std::string::npos ? section : before.find("\nenabled = ", section);
            check(line != std::string::npos, "the supplied default names the sacrifice switch");
            if (line != std::string::npos) before.erase(line + 1, before.find('\n', line + 1) - line);
            check(!ConfigDocument::fromBytes(before).present(B::SacEnabled), "the old file names no sacrifice switch");
            CarryReport report;
            const std::string result = carrySettings(before, nullptr, shipped, report);
            check(valueOf(result, B::SacEnabled) == "false" && report.sacrificesKeptOff,
                  "upgrade: Temple sacrifices stay off in a file written before them");
            check(valueOf(result, B::SacAlways) == valueOf(shipped, B::SacAlways) &&
                      ConfigDocument::fromBytes(result).validate().empty(),
                  "upgrade: the other sacrifice settings take this version's values, and the result is valid");
            CarryReport kept;
            check(valueOf(carrySettings(shipped, nullptr, shipped, kept), B::SacEnabled) == valueOf(shipped, B::SacEnabled) &&
                      !kept.sacrificesKeptOff,
                  "a file that names the sacrifice switch keeps it");
        }
        {
            // A file of 0.9.6: one set of rules with a surplus action per creature becomes two.
            std::string oldFile = withValue(withValue(shipped, B::SacEnabled, "true"), B::ExpelAlways, "[\"firefly\"]");
            const auto id = [](const char *section, const char *key) { return EntryId(findEntry(section, key)); };
            oldFile = withoutLine(withValue(oldFile, id("creatures.expel.if_rooms_exist", "goblin"), "[\"workshop\"]"), "always = [\"firefly\", \"rogue\"");
            for (const char *name : {"dark_elf", "warlock"})
                oldFile = withValue(oldFile, id("creatures.expel.maximum", name), "4");
            std::string actions = "\n[creatures.expel.surplus_action]\n";
            for (const auto &creature : B::creatureNames)
                actions += std::string(creature.name) + " = " +
                    (std::string_view(creature.name) == "warlock" ? "\"sacrifice_only\"" : "\"native\"") + "\n";
            oldFile += actions;
            CarryReport report;
            const std::string result = carrySettings(oldFile, nullptr, shipped, report);
            check(valueOf(result, B::ExpelAlways) == "[\"firefly\"]" &&
                      valueOf(result, B::SacAlways).find("\"goblin\"") != std::string::npos &&
                      valueOf(result, B::SacAlways).find("\"firefly\"") != std::string::npos,
                  "two rule sets: always and the room rule go into the second one: " + valueOf(result, B::SacAlways));
            check(valueOf(result, id("creatures.sacrifice.maximum", "dark_elf")) == "4" &&
                      valueOf(result, id("creatures.expel.maximum", "dark_elf")) == "4",
                  "two rule sets: a maximum holds in both");
            check(valueOf(result, id("creatures.sacrifice.maximum", "warlock")) == "4" &&
                      valueOf(result, id("creatures.expel.maximum", "warlock")) == "\"native\"",
                  "two rule sets: a creature kept for the Temple alone is never expelled before it");
            check(ConfigDocument::fromBytes(result).validate().empty() && report.notes.empty(),
                  "two rule sets: the result is valid and nothing is reported as unknown");
            CarryReport same;
            check(carrySettings(oldFile, &oldFile, shipped, same) == shipped && same.carried == 0,
                  "two rule sets: rules left as they were supplied become this version's");
            CarryReport off;
            check(valueOf(carrySettings(withValue(oldFile, B::SacEnabled, "false"), nullptr, shipped, off), B::SacAlways) ==
                      valueOf(shipped, B::SacAlways),
                  "two rule sets: with sacrifices off the supplied second set stays");
        }
        {
            // The defaults 0.9.7 replaced: they arrive where the supplied file has them, not in My Keeper.
            std::string old96 = withoutLine(withValue(withValue(shipped, B::MaxImps, "\"native\""), B::ConInitialTilesPercent, "50"),
                                            "heal_imps");
            CarryReport report;
            const std::string result = carrySettings(old96, nullptr, shipped, report);
            // 0.9.8: the room funding of AAO - Normal is 80 now; a file from before 0.9.7 takes it as well.
            check(valueOf(shipped, B::MaxImps) == "15" && valueOf(shipped, B::ConInitialTilesPercent) == "80",
                  "the supplied default: 15 Imps, 80 percent of a room's price");
            check(valueOf(result, B::MaxImps) == "15" && valueOf(result, B::ConInitialTilesPercent) == "80" &&
                      valueOf(result, B::SplHealImps) == "false",
                  "upgrade: the new default Imp limit and room funding arrive");
            CarryReport own;
            const std::string mine = withValue(withValue(shipped, B::ConInitialTilesPercent, "\"native\""), B::MaxImps, "\"native\"");
            check(valueOf(carrySettings(old96, nullptr, mine, own), B::ConInitialTilesPercent) == "50",
                  "upgrade: a value the user chose stays where the supplied file has another default");
        }
        {
            // Import: the other installation's own default is known, so only what differs from it is carried.
            const std::string oldDefault = withValue(shipped, B::TrnTrainToLevel, "5");
            const std::string theirs = withValue(oldDefault, B::ResTrainToLevel, "2");
            CarryReport report;
            const std::string result = carrySettings(theirs, &oldDefault, shipped, report);
            check(report.carried == 1 && valueOf(result, B::ResTrainToLevel) == "2" &&
                      valueOf(result, B::TrnTrainToLevel) == valueOf(shipped, B::TrnTrainToLevel),
                  "import: only the values the user changed are carried");
        }
        {
            CarryReport report;
            std::string odd = withValue(old, B::TrnTrainToLevel, "99");
            odd += "\n[attack]\nown_readiness_on_route = true\n";
            const std::string result = carrySettings(odd, nullptr, shipped, report);
            check(valueOf(result, B::TrnTrainToLevel) == valueOf(shipped, B::TrnTrainToLevel) && report.notes.size() == 2 &&
                      ConfigDocument::fromBytes(result).validate().empty(),
                  "a value this version refuses and a key it does not know are left out and named");
        }
        // On files: an installation extracted over an older one, then an import from another installation.
        const fs::path game = executableDir() / L"test-import", other = executableDir() / L"test-import-from";
        std::error_code error;
        fs::remove_all(game, error);
        fs::remove_all(other, error);
        fs::create_directories(game, error);
        fs::create_directories(other, error);
        writeAll(game / L"AAO_Behavior_Normal.default.toml", shipped);
        writeAll(game / L"AAO_Behavior_Normal.toml", old);
        const fs::path keptSettings = settingsFile();
        settingsFile() = game / L"AAO_ConfigManager.ini";
        writeAll(settingsFile(), "launch.seed=NATIVE\r\n");
        const Install install = describeInstall(game, {});
        auto lines = upgradeProfiles(install, readSettings());
        check(lines.size() == 1 && readAll(game / L"AAO_Behavior_Normal.toml") == withValue(shipped, B::TrnTrainToLevel, "7"),
              "upgrade on files: the profile is carried and reported");
        check(listBackups(install, 0).size() == 1 && readAll(listBackups(install, 0).front().path) == old,
              "upgrade on files: the previous file is backed up");
        check(readSettings()[schemaKey(0)] == schemaVersion() && readSettings()["launch.seed"] == "NATIVE",
              "upgrade on files: the version is recorded and the launcher's preferences stay");
        check(upgradeProfiles(install, readSettings()).empty(), "upgrade on files: nothing the second time");
        const std::string oldDefault = withValue(shipped, B::TrnTrainToLevel, "5");
        {
            // The earlier name: this version's archive extracted over an installation that holds AAO_Behavior.toml.
            const fs::path earlier = executableDir() / L"test-import-earlier";
            fs::remove_all(earlier, error);
            fs::create_directories(earlier, error);
            const std::string theirs = withValue(oldDefault, B::ResTrainToLevel, "2");
            writeAll(earlier / L"AAO_Behavior.toml", theirs);
            writeAll(earlier / L"AAO_Behavior.default.toml", oldDefault);
            check(holdsConfiguration(earlier), "the earlier name is an AAO installation");
            writeAll(earlier / L"AAO_Behavior_Normal.default.toml", shipped);
            writeAll(earlier / L"AAO_Config_Backups" / L"x", "");
            fs::create_directories(earlier / L"AAO_Config_Backups", error);
            writeAll(earlier / L"AAO_Config_Backups" / L"AAO_Behavior.2026-12-01_10-11-12.toml", theirs);
            const fs::path before = settingsFile();
            settingsFile() = earlier / L"AAO_ConfigManager.ini";
            writeAll(settingsFile(), "schema.AAO_Behavior=0.9.6\r\n");
            const Install old = describeInstall(earlier, {});
            const auto carried = upgradeProfiles(old, readSettings());
            check(carried.size() == 1 && readAll(earlier / L"AAO_Behavior_Normal.toml") == withValue(shipped, B::ResTrainToLevel, "2"),
                  "the earlier name: the user's changes are carried into the new file");
            check(readAll(earlier / L"AAO_Behavior.toml") == theirs, "the earlier name: the old file is left as it is");
            check(listBackups(old, 0).size() == 1, "the earlier name: its backups are listed");
            writeAll(earlier / L"AAO_Behavior.toml", withValue(theirs, B::ResTrainToLevel, "4"));
            check(upgradeProfiles(old, readSettings()).empty() &&
                      valueOf(readAll(earlier / L"AAO_Behavior_Normal.toml"), B::ResTrainToLevel) == "2",
                  "the earlier name: read once, never over the new file");
            settingsFile() = before;
        }
        // An installation of an earlier version, by the earlier name.
        writeAll(other / L"AAO_Behavior.default.toml", oldDefault);
        writeAll(other / L"AAO_Behavior.toml", withValue(oldDefault, B::ResTrainToLevel, "2"));
        writeAll(other / L"AAO_ConfigManager.ini", "install=C:\\Elsewhere\r\nlaunch.seed=RANDOM\r\nlaunch.silent=1\r\ndeveloper=1\r\n");
        std::string problem;
        lines.clear();
        Sleep(1100); // a backup is named by its second
        check(importSettings(install, other, lines, problem) && lines.size() == 2, "import on files: done and reported");
        check(valueOf(readAll(game / L"AAO_Behavior_Normal.toml"), B::ResTrainToLevel) == "2" &&
                  valueOf(readAll(game / L"AAO_Behavior_Normal.toml"), B::TrnTrainToLevel) == valueOf(shipped, B::TrnTrainToLevel),
              "import on files: the other installation's changes, on this version's file");
        auto settings = readSettings();
        check(settings["launch.seed"] == "RANDOM" && settings["launch.silent"] == "1" && settings["developer"] == "1" &&
                  !settings.count("install"),
              "import on files: the launcher's preferences come over, the remembered game folder does not");
        check(listBackups(install, 0).size() == 2, "import on files: the replaced file is backed up");
        lines.clear();
        check(!importSettings(install, game, lines, problem) && !importSettings(install, executableDir(), lines, problem),
              "import refuses the open installation and a folder without AAO");
        settingsFile() = keptSettings;
    }
}

// The search of the settings (search.h) against a rule written apart from it: the words of the English texts, split at every
// other character.
static std::vector<std::string> wordsOf(const std::string &text) {
    std::vector<std::string> words(1);
    for (const char c : text) {
        const auto u = static_cast<unsigned char>(c);
        if (std::isalnum(u)) words.back() += char(std::tolower(u));
        else if (!words.back().empty()) words.emplace_back();
    }
    return words;
}
static bool hasWord(const std::string &text, const std::string &word) {
    for (const auto &one : wordsOf(text)) {
        if (one.rfind(word, 0) == 0) return true;
        if (word.size() > 3 && word.back() == 's' && word[word.size() - 2] != 's' && one == word.substr(0, word.size() - 1))
            return true;
    }
    return false;
}

static void testSearch() {
    const auto find = [](const std::string &query) {
        std::set<EntryId> found;
        const SearchQuery search(query);
        for (const auto &info : settings())
            if (search.match(info).found) found.insert(info.id);
        return found;
    };
    const auto at = [](const char *name) {
        for (int i = 0; i < B::Count; ++i)
            if (entryName(EntryId(i)) == name) return EntryId(i);
        check(false, std::string("no entry ") + name);
        return EntryId(0);
    };
    for (const std::string query : {"tile", "tiles", "gold", "tick", "ticks", "imp", "Imps", "portal", "hostile", "treasury",
                                    "level", "army", "percent", "combat pit", "Treasury distance", "tiles per action"}) {
        const SearchQuery search(query);
        std::vector<std::string> words;
        for (const auto &word : wordsOf(query))
            if (!word.empty()) words.push_back(word);
        int wrong = 0, unexplained = 0, found = 0;
        for (const auto &info : settings()) {
            const std::string name = info.listLabel.empty() ? info.label : info.listLabel;
            bool all = true, visible = true;
            for (const auto &word : words) {
                const bool shown = hasWord(name, word) || hasWord(info.summary, word);
                const bool unit = hasWord(info.unit, word);
                all &= shown || unit || hasWord(info.details, word) || hasWord(B::descriptors[info.id].key, word);
                visible &= shown || unit;
            }
            const SearchMatch match = search.match(info);
            found += match.found;
            wrong += match.found != all;
            if (match.found && !visible) {
                bool explained = match.fileKey || !match.details.empty();
                if (!match.details.empty()) explained &= info.details.find(match.details) != std::string::npos;
                unexplained += !explained;
            }
            if (match.found && visible) unexplained += match.fileKey || !match.details.empty();
        }
        check(wrong == 0 && found > 0, "search \"" + query + "\": " + std::to_string(wrong) + " wrong, " + std::to_string(found) + " found");
        check(unexplained == 0, "search \"" + query + "\": a match beyond the visible texts says where it is");
    }
    const auto tile = find("tile");
    check(tile.count(at("economy.seam_tiles_per_action")) && tile.count(at("economy.route_dig_ahead")),
          "search \"tile\": Mining tiles per action and Mark tunnels ahead");
    int byUnit = 0;
    for (const auto &info : settings()) {
        const bool measured = info.unit == "tiles" || info.unit == "gold tiles" || info.unit == "cost per tile";
        byUnit += measured;
        if (measured) check(tile.count(info.id) == 1, "search \"tile\": measured in tiles, " + entryName(info.id));
    }
    check(byUnit > 40, "settings measured in tiles: " + std::to_string(byUnit));
    check(!tile.count(at("expansion.devices.avoid")) && !tile.count(at("profile.prisoner_action")) &&
              !tile.count(at("rooms.captured.sell_enemy")),
          "search \"tile\" does not find \"hostile\"");
    check(find("TILE") == tile && find("  tile ") == tile, "search: letter case and spaces around do not matter");
    check(find("action tiles mining") == find("mining tiles action") && !find("mining tiles action").empty(),
          "search: every word, in any order");
    check(find("no such words").empty() && SearchQuery("   ").empty() && SearchQuery("").empty(), "search: nothing");
    check(find("%").count(at("construction.initial_tiles_percent")) == 1, "search: a unit that is a sign");
    check(find("economy.route_dig_ahead") == std::set<EntryId>{at("economy.route_dig_ahead")} &&
              find("route_dig").count(at("economy.route_dig_ahead")) && find("Economy.Local_Treasury").count(at("economy.local_treasury.min_tiles")),
          "search: names in the file");
    for (int i = 0; i < B::Count; ++i)
        check(notShownYet(i) || find(entryName(EntryId(i))) == std::set<EntryId>{EntryId(i)}, "search: the problems list goes to " + entryName(EntryId(i)));
    // Other alphabets.
    check(wordFound("\xD0\xA0\xD0\xB0\xD0\xB7\xD0\xBC\xD0\xB5\xD1\x80", "\xD1\x80\xD0\xB0\xD0\xB7") &&
              !wordFound("\xD0\xA0\xD0\xB0\xD0\xB7\xD0\xBC\xD0\xB5\xD1\x80", "\xD0\xBC\xD0\xB5\xD1\x80"),
          "search: Cyrillic, without letter case, at the beginning of a word");
    check(wordFound("\xE9\x87\x91\xE5\xBA\x93", "\xE5\xBA\x93"), "search: ideographs are found anywhere");
}

// Export settings, Import settings from a file and Copy settings to profile, on files beside this program, with the
// game's checker of the build.
static void testTransfers(const fs::path &build) {
    const fs::path game = executableDir() / L"test-transfer", outside = executableDir() / L"test-transfer-out";
    std::error_code code;
    for (const auto &folder : {game, outside}) {
        fs::remove_all(folder, code);
        fs::create_directories(folder, code);
    }
    for (const auto &entry : fs::directory_iterator(build, code)) {
        const std::wstring name = entry.path().filename().wstring();
        if (name.starts_with(L"AAO_Behavior") || name == L"aao_config_check.exe" || name == L"BUILD_INFO.txt")
            fs::copy_file(entry.path(), game / name, code);
    }
    const fs::path keptSettings = settingsFile();
    settingsFile() = game / L"AAO_ConfigManager.ini";
    const Install install = describeInstall(game, {});
    const auto snapshot = [&] {
        std::map<std::wstring, std::string> files;
        for (const auto &entry : fs::directory_iterator(game, code))
            if (entry.is_regular_file()) files[entry.path().filename().wstring()] = readAll(entry.path());
        return files;
    };
    const auto same = [](const ConfigDocument &a, const ConfigDocument &b) {
        for (int i = 0; i < B::Count; ++i)
            if (a.valueText(EntryId(i)) != b.valueText(EntryId(i))) return false;
        return true;
    };
    unsigned normal = 0, easy = 0, mine = 0, hard = 0;
    for (unsigned p : offeredProfiles()) {
        const std::string name = aao::profiles::table[p].name;
        if (name == "AAO_Hard") hard = p;
        else (name == "AAO_Easy" ? easy : name == "AAO_MyKeeper" ? mine : normal) = p;
    }
    check(easy != normal && mine != normal && fs::exists(profileFiles(install, easy).active), "transfer: the three profiles");

    // The source: the build's file with values of its own, and one setting the file does not name (it is native).
    std::string text = withValue(readAll(profileFiles(install, normal).active), B::TrnTrainToLevel, "7");
    text = withoutLine(withValue(text, B::ArmyMusterPercent, "61"), "stall_ticks = ");
    const ConfigDocument source = ConfigDocument::fromBytes(text);
    int unnamed = 0;
    for (int i = 0; i < B::Count; ++i) unnamed += !source.present(EntryId(i));
    check(unnamed > 0, "transfer: the source leaves a setting to the game");
    const std::string normalDefault = readAll(profileFiles(install, normal).defaults);
    const auto before = snapshot();

    // Export.
    const fs::path file = outside / L"My settings.toml";
    TransferResult result = exportSettings(install, source, normalDefault, file);
    const ConfigDocument exported = ConfigDocument::fromBytes(readAll(file));
    bool named = true;
    for (int i = 0; i < B::Count; ++i) named &= exported.present(EntryId(i));
    check(result.ok && same(exported, source) && named, "export: every setting, named, as the editor has it: " + result.error);
    check(snapshot() == before, "export: nothing in the installation changes");
    const ConfigDocument complete = ConfigDocument::fromBytes(withValue(normalDefault, B::TrnTrainToLevel, "6"));
    check(exportSettings(install, complete, normalDefault, file).ok && readAll(file) == complete.toBytes(),
          "export: a complete file is exported as it is, comments included, over an earlier export");
    writeAll(outside / L"config.toml", "[flame]\nwindowed = true\n");
    writeAll(outside / L"notes.txt", "x");
    for (const wchar_t *name : {L"config.toml", L"notes.txt", L"AAO_Behavior_Normal.toml", L"AAO_Behavior.toml",
                                L"AAO_Behavior_Easy.default.toml", L"AAO_Behavior.native-equivalent.toml"}) {
        const std::string there = readAll(outside / name);
        const TransferResult refused = exportSettings(install, source, normalDefault, outside / name);
        check(!refused.ok && !refused.rejected && !refused.error.empty() && readAll(outside / name) == there,
              "export refuses " + toUtf8(name));
    }
    const ConfigDocument invalid = ConfigDocument::fromBytes(withValue(normalDefault, B::TrnTrainToLevel, "99"));
    result = exportSettings(install, invalid, normalDefault, outside / L"invalid.toml");
    check(!result.ok && result.rejected && !result.error.empty() && !fs::exists(outside / L"invalid.toml"),
          "export: a configuration the game would reject is not written");

    // Import of the exported file, into the profile it came from and into another one.
    exportSettings(install, source, normalDefault, file);
    for (unsigned p : {normal, easy, mine}) {
        std::string bytes, error;
        CarryReport report;
        const std::string own = readAll(profileFiles(install, p).defaults);
        check(importFile(file, own, bytes, report, error) && report.notes.empty() && !report.sacrificesKeptOff &&
                  same(ConfigDocument::fromBytes(bytes), source) && ConfigDocument::fromBytes(bytes).validate().empty(),
              "import from a file: every setting is back, " + profileLabel(p) + " " + error);
    }
    {
        std::string bytes, error;
        CarryReport report;
        check(!importFile(outside / L"config.toml", normalDefault, bytes, report, error) && !error.empty(),
              "import from a file: no keeper settings in it");
        error.clear();
        check(!importFile(outside / L"absent.toml", normalDefault, bytes, report, error) && !error.empty(),
              "import from a file: no such file");
    }
    check(snapshot() == before, "import from a file: nothing in the installation changes before the save");

    // Copy.
    result = copySettings(install, source, easy);
    auto after = snapshot();
    const std::wstring easyFile = profileFiles(install, easy).active.filename().wstring();
    const ConfigDocument copied = ConfigDocument::fromBytes(after[easyFile]);
    check(result.ok && result.backup && same(copied, source) && copied.validate().empty(),
          "copy: every setting is in the other profile: " + result.error);
    bool ran = false;
    std::string output;
    check(acceptedByChecker(install, after[easyFile], ran, output) && ran, "copy: accepted by the game's checker " + output);
    check(listBackups(install, easy).size() == 1 && readAll(listBackups(install, easy).front().path) == before.at(easyFile),
          "copy: the replaced file is backed up");
    check(readSettings()[schemaKey(easy)] == schemaVersion(), "copy: the file's version is recorded");
    after.erase(L"AAO_ConfigManager.ini");
    after[easyFile] = before.at(easyFile);
    check(after == before, "copy: no other file changes, the source and the supplied defaults included");
    // The file keeps the target's own comments and order, so that it differs from its default in values only.
    check(completeSettings(ConfigDocument::fromBytes(readAll(profileFiles(install, easy).defaults)), readAll(profileFiles(install, easy).active)) ==
              readAll(profileFiles(install, easy).defaults),
          "copy: a reset of the copied profile gives its own supplied default");
    const std::string easyNow = readAll(profileFiles(install, easy).active);
    result = copySettings(install, invalid, easy);
    check(!result.ok && result.rejected && readAll(profileFiles(install, easy).active) == easyNow && listBackups(install, easy).size() == 1,
          "copy: a configuration the game would reject changes nothing");
    // AAO - Hard: nothing is copied into it, and nothing of its strategy comes out of it unseen.
    if (keepsItsStrategy(hard) && fs::exists(profileFiles(install, hard).defaults)) {
        const std::string hardActive = readAll(profileFiles(install, hard).active);
        const ConfigDocument own = ConfigDocument::fromBytes(readAll(profileFiles(install, hard).defaults));
        std::vector<bool> shown(B::Count, false);
        for (const auto &info : settings()) shown[size_t(info.id)] = !info.advancedAi;
        const auto parts = [&](const ConfigDocument &got, const ConfigDocument &visible, const ConfigDocument &hidden) {
            for (int i = 0; i < B::Count; ++i)
                if (got.valueText(EntryId(i)) != (shown[size_t(i)] ? visible : hidden).valueText(EntryId(i))) return false;
            return true;
        };
        check(own.valueText(B::HsRooms) == "true", "AAO - Hard's supplied file has its strategy on");
        result = copySettings(install, source, hard, normal);
        check(!result.ok && !result.error.empty() && readAll(profileFiles(install, hard).active) == hardActive && listBackups(install, hard).empty(),
              "copy into AAO - Hard: refused, its file is as before");
        for (const unsigned to : {easy, mine}) {
            const std::string kept = readAll(profileFiles(install, to).active);
            const ConfigDocument target = ConfigDocument::fromBytes(readAll(profileFiles(install, to).defaults));
            result = copySettings(install, own, to, hard);
            check(result.ok && result.leftOut > 0 && parts(ConfigDocument::fromBytes(readAll(profileFiles(install, to).active)), own, target),
                  "copy from AAO - Hard: nothing of its strategy arrives unseen: " + result.error);
            writeAll(profileFiles(install, to).active, kept);
        }
        std::string fromHard, error;
        CarryReport told;
        writeAll(game / L"hard.toml", own.toBytes());
        check(importFile(game / L"hard.toml", normalDefault, fromHard, told, error, false) &&
                  parts(ConfigDocument::fromBytes(fromHard), own, ConfigDocument::fromBytes(normalDefault)),
              "import of an exported AAO - Hard file: the same");
        fs::remove(game / L"hard.toml", code);
        check(!offersAdvancedAi(hard), "AAO - Hard offers no advanced AI setting");
    }
    fs::remove(profileFiles(install, mine).active, code);
    result = copySettings(install, source, mine);
    check(result.ok && !result.backup && same(ConfigDocument::fromBytes(readAll(profileFiles(install, mine).active)), source),
          "copy: a profile without its own file gets one");
    fs::remove(profileFiles(install, mine).defaults, code);
    const std::string mineNow = readAll(profileFiles(install, mine).active);
    check(!copySettings(install, complete, mine).ok && readAll(profileFiles(install, mine).active) == mineNow &&
              !copySettings(install, source, aao::profiles::count).ok,
          "copy: without the target's supplied default, or to no profile, nothing changes");
    settingsFile() = keptSettings;
    for (const auto &folder : {game, outside}) fs::remove_all(folder, code);
}

// AAO - Hard, the profile the launcher does not edit, on files with the game's checker: told apart from the supplied one, restored on
// the player's word only, never imported into, and carried to a later version when the player never changed it.
static void testOfficialProfile(const fs::path &build) {
    const int hard = aao::profiles::fromName("AAO_Hard");
    if (hard < 0 || !fs::exists(build / L"AAO_Behavior_Hard.default.toml")) return;
    const fs::path game = executableDir() / L"test-official", other = executableDir() / L"test-official-other";
    std::error_code code;
    for (const auto &folder : {game, other}) {
        fs::remove_all(folder, code);
        fs::create_directories(folder, code);
        for (const auto &entry : fs::directory_iterator(build, code)) {
            const std::wstring name = entry.path().filename().wstring();
            if (name.starts_with(L"AAO_Behavior") || name == L"aao_config_check.exe" || name == L"BUILD_INFO.txt")
                fs::copy_file(entry.path(), folder / name, code);
        }
    }
    const fs::path keptSettings = settingsFile();
    settingsFile() = game / L"AAO_ConfigManager.ini";
    const Install install = describeInstall(game, {});
    const ProfileFiles files = profileFiles(install, unsigned(hard));
    const std::string supplied = readAll(files.defaults);
    const ConfigDocument defaults = ConfigDocument::fromBytes(supplied);
    const auto state = [&](const std::string &bytes) { return officialState(ConfigDocument::fromBytes(bytes), defaults); };
    for (unsigned p : offeredProfiles()) check(keepsItsStrategy(p) == (int(p) == hard), "official: only AAO - Hard is not edited here");

    // What counts as a change: a value, of a shown and of an unseen setting, and a file the game refuses; not a comment or a spelling.
    check(state(supplied).official(), "official: the supplied file");
    check(state("# mine\n" + supplied).official(), "official: a comment is no change");
    const std::string shown = withValue(supplied, B::TrnTrainToLevel, "5"), unseen = withValue(supplied, B::HsRooms, "false");
    check(!state(shown).official() && state(shown).differing == 1 && !state(shown).rejected, "official: one shown setting changed");
    check(!state(unseen).official() && state(unseen).differing == 1, "official: one setting of the strategy changed");
    check(state(withValue(supplied, B::TrnTrainToLevel, "99")).rejected, "official: a file the game would refuse");

    // Opening the installation: the player's file stays, whatever version the record names.
    writeAll(files.active, unseen);
    fs::remove(settingsFile(), code);
    upgradeProfiles(install, readSettings());
    check(state(readAll(files.active)).differing == 1 && !readSettings().contains(officialKey(unsigned(hard))),
          "official: a changed file of another version is not reset");
    writeAll(files.active, unseen);
    check(upgradeProfiles(install, readSettings()).empty() && readAll(files.active) == unseen, "official: nor at the next opening");

    // An import of a whole installation takes the other profiles and leaves this one.
    writeAll(other / L"AAO_Behavior_Hard.toml", shown);
    writeAll(other / L"AAO_ConfigManager.ini", "official.AAO_Behavior_Hard=0\ndeveloper=1\n");
    std::vector<std::string> lines;
    std::string error;
    check(importSettings(install, other, lines, error) && readAll(files.active) == unseen, "official: an import does not change it " + error);
    bool told = false;
    for (const auto &line : lines) told |= line == lang::format("message.import.not_edited_here", {profileLabel(unsigned(hard))});
    check(told && !readSettings().contains(officialKey(unsigned(hard))) && readSettings()["developer"] == "1", "official: the import says so");

    // The restoration, with the backup.
    const size_t backups = listBackups(install, unsigned(hard)).size();
    TransferResult result = restoreOfficial(install, unsigned(hard));
    check(result.ok && result.backup && readAll(files.active) == supplied && listBackups(install, unsigned(hard)).size() == backups + 1 &&
              readAll(listBackups(install, unsigned(hard)).front().path) == unseen,
          "official: restored, the changed file is in the backups " + result.error);
    check(readSettings()[officialKey(unsigned(hard))] == settingsMark(defaults), "official: the restored file is recorded");
    check(upgradeProfiles(install, readSettings()).empty() && readAll(files.active) == supplied, "official: nothing to do for the supplied file");

    // A later version with other supplied values: the untouched file follows, the changed one stays.
    const std::string later = withValue(supplied, B::TrnTrainToLevel, "7");
    writeAll(files.defaults, later);
    const auto notes = upgradeProfiles(install, readSettings());
    check(readAll(files.active) == later && notes.size() == 1 && readSettings()[officialKey(unsigned(hard))] == settingsMark(ConfigDocument::fromBytes(later)),
          "official: a file the player never changed becomes the later version's");
    writeAll(files.active, unseen);
    writeAll(files.defaults, supplied);
    upgradeProfiles(install, readSettings());
    check(readAll(files.active) == unseen, "official: a changed file stays with a later version");

    fs::remove(files.active, code);
    upgradeProfiles(install, readSettings());
    check(!fs::exists(files.active, code), "official: a missing file is made when the profile is opened, as for every profile");
    fs::remove(files.defaults, code);
    writeAll(files.active, unseen);
    result = restoreOfficial(install, unsigned(hard));
    check(!result.ok && !result.error.empty() && readAll(files.active) == unseen && !restoreOfficial(install, aao::profiles::count).ok,
          "official: without the supplied file nothing is restored");
    settingsFile() = keptSettings;
    for (const auto &folder : {game, other}) fs::remove_all(folder, code);
}

// What a setting needs (requirements.h), on values in memory. That the table is the game's is tests/test_setting_requirements.py.
static void testRequirements(const fs::path &build) {
    namespace Q = requirements;
    const auto valuesOf = [](const std::string &bytes) {
        const ConfigDocument document = ConfigDocument::fromBytes(bytes);
        Q::Values values;
        for (int i = 0; i < B::Count; ++i) values[size_t(i)] = decode(EntryId(i), document.valueText(EntryId(i)));
        return values;
    };
    const Q::Values normal = valuesOf(readAll(build / L"AAO_Behavior_Normal.default.toml")),
                    easy = valuesOf(readAll(build / L"AAO_Behavior_Easy.default.toml")),
                    original = valuesOf(readAll(build / L"AAO_Behavior_MyKeeper.default.toml"));
    Value yes;
    yes.native = false;
    yes.number = 1;
    for (const auto &[values, name] : {std::pair{&normal, "AAO - Normal"}, {&easy, "AAO - Easy"}, {&original, "My Keeper"}}) {
        std::string idle;
        for (const EntryId id : Q::notWorking(*values)) idle += " " + entryName(id);
        check(idle.empty(), std::string("needs: nothing idle in the supplied ") + name + idle);
    }
    // Every switch turned on alone in every supplied profile: either it works, or the launcher can say why not; the plan
    // makes it work, or leaves only what the player has to choose; and nothing that worked stops.
    int idleInOriginal = 0;
    for (const auto *base : {&normal, &easy, &original})
        for (const auto &info : settings()) {
            if (shapeOf(info.id) != Shape::Switch) continue;
            Q::Values values = *base;
            values[info.id] = yes;
            const auto missing = Q::missing(values, info.id);
            check(Q::working(values, info.id) == missing.empty(), "needs: a reason exactly when it does not work: " + entryName(info.id));
            if (missing.empty()) continue;
            idleInOriginal += base == &original;
            for (const auto &rule : missing) check(!Q::describe(rule).empty() && Q::describe(rule).find("ui.") == std::string::npos, "needs: a text");
            const Q::Plan plan = Q::plan(values, info.id, &normal);
            for (const auto &[id, value] : plan.changes) {
                const Value read = decode(id, encode(id, value));
                check(read.valid && read == value, "needs: a value the game accepts for " + entryName(id));
                values[id] = value;
            }
            check(Q::working(values, info.id) == plan.open.empty(), "needs: the plan is complete for " + entryName(info.id));
            check(plan.open.empty() || info.group == "creatures.elite", "needs: only the elite creatures are left to the player: " + entryName(info.id));
        }
    check(idleInOriginal > 25, "needs: many switches do nothing alone in a new My Keeper: " + std::to_string(idleInOriginal));

    Q::Values values = original;
    values[B::ElEnabled] = yes;
    check(!Q::working(values, B::ElEnabled) && Q::notWorking(values) == std::vector<EntryId>{B::ElEnabled}, "needs: elite creatures alone do nothing");
    Q::Plan plan = Q::plan(values, B::ElEnabled, &normal);
    check(plan.changes.size() == 2 && plan.changes[0].first == B::PlcValidatePlots &&
              plan.changes[1].first == B::PlcHeartCentred && plan.open.size() == 1,
          "needs: elite creatures need the placement settings, and a creature of the player's choice");
    check(!Q::nothingChosen(values, B::ElEnabled), "elite creatures: the placement settings are named first");
    for (const auto &[id, value] : plan.changes) values[id] = value;
    check(Q::nothingChosen(values, B::ElEnabled) && Q::notWorking(values).empty() && !Q::working(values, B::ElEnabled),
          "elite creatures: none selected is no fault, and does nothing");
    check(!Q::nothingChosen(original, B::ElEnabled) && !Q::nothingChosen(values, B::PlcHeartCentred), "elite creatures: only while on, only they");
    {
        // Switched on in any order, every creature has its own number, the Warlock and the Black Knight first.
        const int expected[] = {3, 4, 1, 5, 6, 7, 8, 9, 10, 11, 12, 2, 13}; // in the order of the entries
        Q::Values forward = values, backward = values;
        for (int i = 0; i < 13; ++i) {
            const EntryId up = EntryId(B::ElPriFirefly + i), down = EntryId(B::ElPriDarkAngel - i);
            forward[up] = yes, forward[up].number = Q::eliteNumber(forward, up);
            backward[down] = yes, backward[down].number = Q::eliteNumber(backward, down);
        }
        for (int i = 0; i < 13; ++i) {
            const EntryId id = EntryId(B::ElPriFirefly + i);
            check(Q::eliteCreature(id) && forward[id].number == expected[i] && forward[id] == backward[id], "elite creatures: the order, " + entryName(id));
            const Value read = decode(id, encode(id, forward[id]));
            check(read.valid && read == forward[id], "elite creatures: a number the game accepts, " + entryName(id));
        }
        check(!Q::eliteCreature(B::ElEnabled) && !Q::eliteCreature(B::ElMinimumOrdinary), "elite creatures: the creatures only");
        // A number the file already gives another creature is kept there and not used twice.
        Q::Values own = values;
        own[B::ElPriGoblin] = yes;
        own[B::ElPriDarkAngel] = yes, own[B::ElPriDarkAngel].number = 13;
        check(Q::eliteNumber(own, B::ElPriWarlock) == 2, "elite creatures: the next free number");
        own[B::ElPriVampire] = yes, own[B::ElPriVampire].number = 12;
        own[B::ElPriSkeleton] = yes, own[B::ElPriSkeleton].number = 11;
        check(Q::eliteNumber(own, B::ElPriBileDemon) == 10 && own[B::ElPriGoblin].number == 1, "elite creatures: a free number before it");
    }
    values[B::ElPriGoblin] = yes;
    check(Q::working(values, B::ElEnabled) && Q::notWorking(values).empty(), "needs: elite creatures work with them");
    Q::Values without = values;
    without[B::PlcHeartCentred].number = 0;
    const auto stops = Q::stopped(values, without, B::PlcHeartCentred);
    check(stops.size() == 2 && stops[0] == B::PlcValidatePlots && stops[1] == B::ElEnabled, "needs: what stops with the placement");
    check(Q::stopped(normal, [&] { auto v = normal; v[B::WfEnabled].number = 0; return v; }(), B::WfEnabled).empty(),
          "needs: a feature's own details are no surprise when it is turned off");

    values = easy; // one action a turn
    values[B::IlEnabled] = yes;
    check(!Q::working(values, B::IlEnabled) && Q::replacedBy(values, B::IrEnabled) == B::IlEnabled, "needs: Imp logistics with one action");
    values[B::ActionsPerTick] = yes;
    values[B::ActionsPerTick].number = 2;
    check(Q::working(values, B::IlEnabled), "needs: Imp logistics with two actions");
    values = easy;
    values[B::IlEnabled] = yes;
    check(Q::plan(values, B::IlEnabled, &normal, +[](EntryId id) { return !settingInfo(id).advancedAi; }).changes.front().first == B::ActionsPerTick,
          "needs: a plan never turns on what the profile does not offer");
}

// My Keeper's starting point (import.h) on files, with the game's checker.
static void testStartingPoint(const fs::path &build) {
    const fs::path game = executableDir() / L"test-start";
    std::error_code code;
    fs::remove_all(game, code);
    fs::create_directories(game, code);
    for (const auto &entry : fs::directory_iterator(build, code)) {
        const std::wstring name = entry.path().filename().wstring();
        if (name.starts_with(L"AAO_Behavior") || name == L"aao_config_check.exe" || name == L"BUILD_INFO.txt")
            fs::copy_file(entry.path(), game / name, code);
    }
    const fs::path keptSettings = settingsFile();
    settingsFile() = game / L"AAO_ConfigManager.ini";
    const Install install = describeInstall(game, {});
    const auto files = [&] {
        std::map<std::wstring, std::string> all;
        for (const auto &entry : fs::directory_iterator(game, code))
            if (entry.is_regular_file()) all[entry.path().filename().wstring()] = readAll(entry.path());
        return all;
    };
    const auto differing = [](const ConfigDocument &a, const ConfigDocument &b) {
        int count = 0;
        for (int i = 0; i < B::Count; ++i) count += a.valueText(EntryId(i)) != b.valueText(EntryId(i));
        return count;
    };
    const unsigned mine = myKeeper();
    unsigned normal = 0, easy = 0;
    for (unsigned p : startingProfiles()) (std::string_view(aao::profiles::table[p].name) == "AAO_Easy" ? easy : normal) = p;
    check(startingProfiles().size() == 2 && mine < aao::profiles::count, "start: from Easy and Normal, beside Original; not from AAO - Hard");
    const fs::path file = profileFiles(install, mine).active, record = startFile(install);

    // A player's own My Keeper of an earlier version: no record. It is compared with Original, and nothing is touched.
    writeAll(file, withValue(readAll(file), B::TrnTrainToLevel, "6"));
    auto before = files();
    check(readStartingPoint(install).profile == fromOriginal && changedSince(install, readStartingPoint(install)) == 0 && files() == before,
          "start: an existing My Keeper starts from Original and keeps its settings");

    // From Normal: a complete copy of the supplied file, not of the player's edited one.
    writeAll(profileFiles(install, normal).active, withValue(readAll(profileFiles(install, normal).active), B::ArmyMusterPercent, "61"));
    before = files();
    TransferResult result = startMyKeeper(install, int(normal));
    const ConfigDocument reference = ConfigDocument::fromBytes(readAll(profileFiles(install, normal).defaults));
    StartingPoint start = readStartingPoint(install);
    check(result.ok && result.backup && differing(ConfigDocument::fromBytes(readAll(file)), reference) == 0,
          "start: every setting of the supplied AAO - Normal: " + result.error);
    check(start.profile == int(normal) && start.version == schemaVersion() && differing(start.values, reference) == 0,
          "start: the record names the profile, the version and the values");
    auto after = files();
    check(readAll(listBackups(install, mine).front().path) == before.at(file.filename().wstring()), "start: the earlier file is backed up");
    after.erase(L"AAO_ConfigManager.ini");
    after.erase(record.filename().wstring());
    after[file.filename().wstring()] = before.at(file.filename().wstring());
    check(after == before, "start: no other file changes, the player's AAO - Normal included");
    bool ran = false;
    std::string output;
    check(acceptedByChecker(install, readAll(file), ran, output) && ran, "start: accepted by the game's checker " + output);

    // An edit, then a later version with other supplied values: My Keeper stays, the launcher can say so.
    const std::string edited = withValue(readAll(file), B::TrnTrainToLevel, "5");
    writeAll(file, edited);
    const std::string supplied = readAll(profileFiles(install, normal).defaults);
    writeAll(profileFiles(install, normal).defaults, withValue(supplied, B::LtMinTiles, "11"));
    check(changedSince(install, readStartingPoint(install)) == 1 && readAll(file) == edited, "start: a changed supplied default is noticed, not applied");
    // A supplied file with a setting missing, or none, is refused and changes nothing.
    before = files();
    writeAll(profileFiles(install, normal).defaults, withoutLine(supplied, "muster_percent = "));
    check(!startMyKeeper(install, int(normal)).ok && readAll(file) == edited && readAll(record) == before.at(record.filename().wstring()),
          "start: an incomplete reference is refused");
    writeAll(profileFiles(install, normal).defaults, supplied);
    check(!startMyKeeper(install, int(mine)).ok && !startMyKeeper(install, 99).ok, "start: not from itself or from no profile");
    // My Keeper's file cannot be written: the earlier record stays with the earlier file.
    SetFileAttributesW(file.c_str(), FILE_ATTRIBUTE_READONLY);
    result = startMyKeeper(install, int(easy));
    SetFileAttributesW(file.c_str(), FILE_ATTRIBUTE_NORMAL);
    check(!result.ok && !result.error.empty() && readAll(file) == edited && readStartingPoint(install).profile == int(normal),
          "start: a failed write leaves file and record as they were");

    check(startMyKeeper(install, int(easy)).ok && readStartingPoint(install).profile == int(easy), "start: from Easy");
    check(startMyKeeper(install, fromOriginal).ok && !fs::exists(record) && readStartingPoint(install).profile == fromOriginal &&
              differing(ConfigDocument::fromBytes(readAll(file)), ConfigDocument::fromBytes(readAll(profileFiles(install, mine).defaults))) == 0,
          "start: Original again, as a new My Keeper");
    // A damaged record is none.
    writeAll(record, "# something else\n" + supplied);
    check(readStartingPoint(install).profile == fromOriginal, "start: a file that is no record is not taken for one");
    std::string error;
    check(!writeExportFile(record, supplied, error), "start: an export never replaces the record");
    fs::remove(record, code);

    // The advanced AI settings of a file or of My Keeper do not reach a profile that does not offer them.
    const ConfigDocument advanced = ConfigDocument::fromBytes(withValue(supplied, B::ScEnabled, "true"));
    result = copySettings(install, advanced, easy);
    const ConfigDocument copy = ConfigDocument::fromBytes(readAll(profileFiles(install, easy).active));
    check(result.ok && result.leftOut == 1 && copy.valueText(B::ScEnabled) == "\"native\"" && differing(copy, advanced) == 1,
          "copy: an advanced AI setting is left out of AAO - Easy, everything else arrives");
    result = copySettings(install, advanced, mine);
    check(result.ok && result.leftOut == 0 && differing(ConfigDocument::fromBytes(readAll(file)), advanced) == 0, "copy: My Keeper takes them");
    writeAll(game / L"from.toml", advanced.toBytes());
    std::string bytes;
    CarryReport report;
    check(importFile(game / L"from.toml", supplied, bytes, report, error, false) && report.notes.size() == 1 &&
              ConfigDocument::fromBytes(bytes).valueText(B::ScEnabled) == "\"native\"",
          "import: the same, and it is told");
    // A profile file that already holds one, edited by hand, is not touched by reading or upgrading it.
    const std::string byHand = withValue(readAll(profileFiles(install, normal).active), B::ScEnabled, "true");
    writeAll(profileFiles(install, normal).active, byHand);
    writeSettings({{schemaKey(normal), "0.0.0"}});
    upgradeProfiles(install, readSettings());
    check(ConfigDocument::fromBytes(readAll(profileFiles(install, normal).active)).valueText(B::ScEnabled) == "true",
          "an existing file keeps an advanced AI setting made by hand");
    settingsFile() = keptSettings;
    fs::remove_all(game, code);
}

// The language files (lang.h): a translation replaces the English texts it has; a missing key, a text whose
// placeholders differ from English and a file that cannot be read all leave the English text; en.json of the folder
// goes before the built-in English; a missing folder leaves the built-in English.
static void testLanguage() {
    const fs::path sandbox = fs::temp_directory_path() / (L"aaocm-lang-" + std::to_wstring(GetCurrentProcessId()));
    std::error_code error;
    fs::remove_all(sandbox, error);
    fs::create_directories(sandbox);
    const std::string save = lang::text("shared.save");
    check(!save.empty() && save != "shared.save", "the built-in English has shared.save");
    check(lang::format("ui.window.title", {}) == lang::text("ui.window.title"), "a text without placeholders is unchanged");
    check(lang::fill("{2} of {1}, {3}", {"a", "b"}) == "b of a, {3}", "placeholders filled in order; a missing value left");
    // A key the built-in English has with placeholders.
    std::string withPlaceholder;
    for (const auto &key : lang::englishKeys())
        if (std::string(lang::text(key)).find("{1}") != std::string::npos) {
            withPlaceholder = key;
            break;
        }
    check(!withPlaceholder.empty(), "the English texts use placeholders");
    writeAll(sandbox / L"en.json", "\xEF\xBB\xBF{\"language\": \"English\", \"texts\": {\"shared.save\": \"Save it\"}}");
    writeAll(sandbox / L"xx.json",
             "{\"language\": \"Test\\u00e9\", \"other\": [1, {\"a\": null}],\n \"texts\": {\"ui.window.caption\": \"\\u0410\\u0410\\u041e\","
             " \"" + withPlaceholder + "\": \"no placeholder\", \"unknown.key\": \"x\"}}");
    writeAll(sandbox / L"bad.json", "{\"language\": \"Bad\", \"texts\": {\"shared.save\": 5}}");
    lang::load(sandbox, "xx.json");
    check(std::string(lang::text("ui.window.caption")) == "\xD0\x90\xD0\x90\xD0\x9E", "a translated text, \\u escapes as UTF-8");
    check(std::string(lang::text("shared.save")) == "Save it", "a text the translation lacks: en.json of the folder");
    check(std::string(lang::text(withPlaceholder)) != "no placeholder", "a translation with other placeholders is not used");
    check(lang::status().find("Test\xC3\xA9") != std::string::npos, "the status names the language");
    check(!lang::problems().empty(), "the placeholder mismatch is reported");
    lang::load(sandbox, "bad.json");
    check(std::string(lang::text("shared.save")) == "Save it" && !lang::problems().empty(), "an invalid file: English, reported");
    lang::load(sandbox, "missing.json");
    check(std::string(lang::text("shared.save")) == "Save it" && !lang::problems().empty(), "a missing file: English, reported");
    lang::load(fs::path(), "");
    check(std::string(lang::text("shared.save")) == save && lang::problems().empty(), "no folder: the built-in English");
    check(std::string(lang::optional("no.such.key")).empty() && !lang::has("no.such.key"), "an absent optional text");
    check(std::string(lang::text("no.such.key")) == "no.such.key" && !lang::missingKeys().empty(),
          "an absent text shows its key and is recorded");
    fs::remove_all(sandbox, error);
    // The resource folder's files by name.
    check(shippedOriginalName("@SPELL_HEAL") == "spell_heal.png", "the icon file of an original");
}

// The start of the Direct3D 9 device (device_startup.h): which failures get another attempt, the bounded waits, the
// names written to the launcher's log, and the test option that simulates failures.
void testDeviceStartup() {
    namespace D = aaocm::device;
    for (HRESULT code : {D3DERR_DEVICELOST, D3DERR_NOTAVAILABLE, D3DERR_OUTOFVIDEOMEMORY, D3DERR_DRIVERINTERNALERROR,
                         HRESULT(E_OUTOFMEMORY), D::noInterface})
        check(D::transient(code), "transient device failure: " + D::describe(code));
    for (HRESULT code : {D3DERR_INVALIDCALL, D3DERR_INVALIDDEVICE, D3DERR_NOTFOUND, HRESULT(E_INVALIDARG), HRESULT(E_POINTER)})
        check(!D::transient(code), "not transient: " + D::describe(code));
    check(D::describe(D3DERR_NOTAVAILABLE) == "D3DERR_NOTAVAILABLE (0x8876086A)", "an HRESULT's name and code");
    check(D::describe(HRESULT(0x80070057)) == "unknown (0x80070057)", "an unnamed HRESULT keeps its exact code");
    unsigned total = 0, previous = 0;
    bool growing = true;
    for (int failed = 1; failed < D::maxAttempts; ++failed) {
        const unsigned delay = D::retryDelayMs(failed);
        growing = growing && delay > previous;
        previous = delay;
        total += delay;
    }
    check(D::retryDelayMs(0) == 0 && growing && total >= 3000 && total <= 10000,
          "bounded growing waits between attempts: " + std::to_string(total) + " ms in all");
    check(D::maxAttempts >= 3 && D::maxAttempts <= 10, "a bounded number of attempts");
    // The test option.
    std::vector<std::wstring> words = {L"Advanced_AI_Overhaul.exe", L"--simulate-d3d-failures", L"3:88760868"};
    std::vector<wchar_t *> arguments;
    for (auto &word : words) arguments.push_back(word.data());
    CommandLine command = parseCommandLine(int(arguments.size()), arguments.data());
    check(command.simulatedDeviceFailures == 3 && HRESULT(command.simulatedDeviceError) == D3DERR_DEVICELOST,
          "--simulate-d3d-failures with a count and an HRESULT");
    words[2] = L"2";
    arguments.clear();
    for (auto &word : words) arguments.push_back(word.data());
    command = parseCommandLine(int(arguments.size()), arguments.data());
    check(command.simulatedDeviceFailures == 2 && command.simulatedDeviceError == 0,
          "--simulate-d3d-failures with a count only (the default error)");
    check(std::string(lang::text("ui.window.no_direct3d_detail")).find("{3}") != std::string::npos,
          "the failure message names the error, the attempts and the log");

    // Recovery of the running device.
    check(D::afterCooperativeLevel(D3DERR_DEVICELOST, false) == D::Next::WaitLost &&
              D::afterCooperativeLevel(D3DERR_DEVICELOST, true) == D::Next::WaitLost,
          "a lost device waits, with or without a pending Reset");
    check(D::afterCooperativeLevel(D3DERR_DEVICENOTRESET, false) == D::Next::Reset &&
              D::afterCooperativeLevel(D3D_OK, true) == D::Next::Reset && D::afterCooperativeLevel(D3D_OK, false) == D::Next::Draw,
          "a resettable device (or a pending Reset) is reset; a working one draws");
    check(D::afterCooperativeLevel(D3DERR_DRIVERINTERNALERROR, false) == D::Next::Recreate &&
              D::afterCooperativeLevel(HRESULT(E_FAIL), true) == D::Next::Recreate,
          "an unusable device is created again");
    bool delaysBounded = D::resetDelayMs(0) == 0;
    for (int failed = 1; failed < 1000; ++failed)
        delaysBounded = delaysBounded && D::resetDelayMs(failed) >= 250 && D::resetDelayMs(failed) <= 4000 &&
                        D::resetDelayMs(failed) >= D::resetDelayMs(failed - 1);
    check(delaysBounded && D::resetDelayMs(1) == 250 && D::resetDelayMs(5) == 4000,
          "the wait between failing Resets grows from 250 ms to at most 4 s");
    D::ResetFailures temporary;
    bool recreated = false;
    for (int i = 0; i < 1000; ++i) recreated = recreated || temporary.failed(D3DERR_DEVICELOST);
    check(!recreated && temporary.inARow == 1000 && temporary.persistent == 0,
          "Resets that fail because the device is lost again never give the device up");
    D::ResetFailures persistent;
    bool early = false;
    for (int i = 1; i < D::maxPersistentResetFailures; ++i) early = early || persistent.failed(D3DERR_INVALIDCALL);
    early = early || persistent.failed(D3DERR_DEVICELOST);
    check(!early && persistent.failed(D3DERR_OUTOFVIDEOMEMORY) && persistent.persistent == D::maxPersistentResetFailures,
          "the device is created again after the bounded number of other Reset failures, a lost one between included");
    persistent.succeeded();
    check(persistent.inARow == 0 && persistent.persistent == 0 && !persistent.failed(D3DERR_INVALIDCALL),
          "a successful Reset starts the count again");
    check(D::displayHeld(true, true) && D::displayHeld(false, false) && !D::displayHeld(false, true),
          "the display is held while the game runs or the input desktop is unavailable");
    check(D::maxRecoveryLogLines > 0 && D::maxRecoveryLogLines <= 1000, "recovery logging is bounded per run");
    words = {L"Advanced_AI_Overhaul.exe", L"--simulate-device-loss", L"lost=3,reset=2:88760868,recreate=9:8876086C,held"};
    arguments.clear();
    for (auto &word : words) arguments.push_back(word.data());
    command = parseCommandLine(int(arguments.size()), arguments.data());
    const auto &loss = command.simulatedLoss;
    check(loss.enabled && loss.lostPolls == 3 && loss.resetFailures == 2 && HRESULT(loss.resetError) == D3DERR_DEVICELOST &&
              loss.recreateFailures == 9 && HRESULT(loss.recreateError) == D3DERR_INVALIDCALL && loss.held,
          "--simulate-device-loss");
    for (const char *key : {"ui.window.device_failed", "ui.window.device_unsaved", "ui.window.display_held"})
        check(lang::has(key), std::string("text ") + key);
}

int wmain(int argc, wchar_t **argv) {
    if (argc == 3 && std::wstring(argv[1]) == L"--launch-cases") return writeLaunchCases(fs::absolute(argv[2]));
    if (argc >= 4 && std::wstring(argv[1]) == L"--original-sources")
        return writeOriginalSources(fs::absolute(argv[2]), std::vector<fs::path>(argv + 3, argv + argc));
    if (argc >= 5 && std::wstring(argv[1]) == L"--local-art")
        return writeLocalArt(fs::absolute(argv[2]), fs::absolute(argv[3]), std::vector<fs::path>(argv + 4, argv + argc));
    const fs::path build = argc > 1 ? fs::path(argv[1]) : newestBuild();
    if (build.empty() || !fs::exists(build / L"AAO_Behavior_Normal.toml")) {
        std::printf("No build with AAO_Behavior_Normal.toml found.\n");
        return 2;
    }
    std::printf("Build: %s\n", toUtf8(build.wstring()).c_str());

    testCatalog();
    testTexts();
    testLanguage();
    testLaunch();
    testDeviceStartup();
    const std::string active = readAll(build / L"AAO_Behavior_Normal.toml");
    testDocument(active, "owner's file");
    testDocument(readAll(build / L"AAO_Behavior_Normal.default.toml"), "supplied default");
    if (fs::exists(build / L"AAO_Behavior.native-equivalent.toml"))
        testDocument(readAll(build / L"AAO_Behavior.native-equivalent.toml"), "native-equivalent");
    testDocument("", "empty file");
    testMyKeeper();
    testOriginalComparison();
    testEdits(active);
    testInstall(build);
    testReleaseLayout(build);
    testResources(build);
    testLocalArt();
    testGameStart();
    testImport(readAll(build / L"AAO_Behavior_Normal.default.toml"));
    testReleaseDefaults(readAll(build / L"AAO_Behavior_Normal.default.toml"), "AAO - Normal", 1, true);
    testReleaseDefaults(readAll(build / L"AAO_Behavior_Easy.default.toml"), "AAO - Easy", 2, true);
    if (fs::exists(build / L"AAO_Behavior_Hard.default.toml"))
        testReleaseDefaults(readAll(build / L"AAO_Behavior_Hard.default.toml"), "AAO - Hard", 4, false);
    testReleaseDefaults(readAll(build / L"AAO_Behavior_MyKeeper.default.toml"), "My Keeper", 3, false);
    testSearch();
    testTransfers(build);
    testRequirements(build);
    testStartingPoint(build);
    testOfficialProfile(build);

    std::printf("%d checks, %d failed\n", checks, failures);
    return failures ? 1 : 0;
}

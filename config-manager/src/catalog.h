// Created and maintained by GeroyAnekdotov.
// Copyright (c) 2026 GeroyAnekdotov.
#pragma once

// The catalogue of the user interface: every entry of the behaviour configuration schema, placed on a page and in a
// group, with a short player-facing description. The texts are written for players; the technical reference stays the
// comments of AAO_Behavior_Normal.toml and docs/AAO_BEHAVIOR_CONFIGURATION.md, which the manager never changes.
//
// The catalogue names schema entries only by their behavior::Id, so it cannot hold a parameter the gameplay module does
// not support; the test suite checks that it places every entry exactly once.

#include "value_codec.h"

#include <string>
#include <vector>

namespace aaocm {
    // The Launch game page first; the diagnostic modes are the launcher's. Cheats & Sandbox (0.9.2) last, below a
    // separator: a player utility of the launcher, not a setting of the keeper profiles.
    enum class Page : int {
        Launch, General, Economy, Rooms, Expansion, Creatures, Training, Military, Defence, Magic, Prisoners, Advanced,
        Cheats, Count
    };
    // Pages of the launcher itself, which hold no setting of the behaviour configuration.
    inline bool launcherPage(Page page) { return page == Page::Launch || page == Page::Cheats; }

    // Everyday settings stand on their page. Advanced ones are listed on the Advanced page under their subject.
    // Developer ones (the choice of native code, the coarse function switches, corrections whose effect is uncertain)
    // are shown only while the user has turned Developer options on, last on the Advanced page; hidden, they keep
    // their values.
    enum class Tier : int { Everyday, Advanced, Developer };

    // How a group draws its settings.
    enum class Layout : int {
        Rows,             // one row per setting
        RoomSizes,        // room cards with the game's room pictures
        BuildOrder,       // the room order to drag, and the room lists of requests
        ObjectiveRanks,   // expansion goals dragged between ranks
        PortalStages,     // room groups before each further Portal
        Requirements,     // the table of requirements per goal
        CreatureRules,    // the table of creature limits
        TempleRecipes,    // the switch of Temple sacrifices and its recipes
        ConversionBoards, // creatures dragged between conversion categories
        Overview,         // the profile overview of the General page
    };

    struct PageInfo {
        Page page;
        const char *title;
        const char *intro;
        const char *icon; // a picture of EngineTextures.WAD, or "@NAME" of the manager's own
    };

    struct GroupInfo {
        std::string key;
        Page page;
        Layout layout;
        std::string title;
        std::string intro;
    };

    struct SettingInfo {
        EntryId id;
        std::string group;
        Tier tier = Tier::Everyday;
        std::string label;
        std::string listLabel;   // the label in search results and lists, with its context ("Portals: ...")
        std::string summary;     // one sentence: what it controls
        std::string details;     // the tooltip: how changing it plays, dependencies, limits
        std::string unit;        // "tiles", "creatures", "ticks", "%", "gold", "level", ...
        int tickScale = 0;       // game ticks per step of the value: 1 ("ticks"), 4 ("x4 ticks"); 0: no time in ticks
        std::string nativeText;  // what "Original" means, when the schema alone cannot say it
        std::vector<std::string> choices; // display names of a number that is a choice (0..n-1), or of a choice entry
        int dependsOn = -1;      // the entry whose "off" makes this one inactive
        int item = 0;            // the creature or goal a table row belongs to
        // One of the advanced AI features built for AAO - Hard (several tasks at once, Imp logistics, rooms one tile wide,
        // the army sized by the defence, and the experiments of the same packages). Only My Keeper offers them for
        // editing (offersAdvancedAi, install.h); in AAO - Easy and AAO - Normal they are not shown.
        bool advancedAi = false;
    };

    const std::vector<PageInfo> &pages();
    // "launch", "general", ...: the page's name on the command line (--page).
    const char *pageKey(Page page);
    // A text of the language file by key ("launcher.seed.display_name", "shared.save"; lang.h).
    const char *copyText(const char *key);
    // The same, "" without recording a problem when there is no such text.
    const char *optionalCopyText(const char *key);
    // Settings without a text of the language file, English texts naming no setting, group or option value: empty when
    // complete.
    const std::vector<std::string> &textProblems();
    const PageInfo &pageInfo(Page page);
    const std::vector<GroupInfo> &groups();
    const GroupInfo *findGroup(const std::string &key);
    const std::vector<SettingInfo> &settings();
    const SettingInfo &settingInfo(EntryId id);

    // Game time: the game runs four ticks per second at normal speed.
    inline constexpr int ticksPerSecond = 4;
    // The seconds of `ticks` game ticks: "25", "7.5", "0.25".
    std::string secondsText(long long ticks);
    // The unit of `number` as the window shows it: "1 tiles" reads "tile", and a value counted in game ticks is followed
    // by its game time, "ticks (25 s)".
    std::string unitText(const SettingInfo &setting, int number);

    // The page a setting is edited on: its group's page for an everyday setting, the Advanced page otherwise.
    Page editingPage(const SettingInfo &setting);
    std::string tierName(Tier tier);
}

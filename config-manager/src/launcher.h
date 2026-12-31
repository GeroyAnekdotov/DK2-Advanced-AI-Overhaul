// Created and maintained by GeroyAnekdotov.
// Copyright (c) 2026 GeroyAnekdotov.
#pragma once

// The Launch game page: the options it offers, how the game is started with them, and their memory in
// AAO_ConfigManager.ini.
//
// The manager starts DKII-DX.exe itself, so a release installation needs no command file: the game's
// arguments and the environment of the AAO module are those Play-DK2-AAO.cmd gives for the same options
// (tools\Prepare-Game.ps1 writes that file into every development build). launchArguments() names those options, and
// tests\test_config_manager.ps1 compares the plan of each case with that file's -ValidateOnly output, so the two cannot
// drift apart unnoticed.
//
// Normal play: a human keeper, a new random state for every new local Skirmish match, no diagnostics, no test feature;
// only the display and sound options. Testing mode adds the test options; it is remembered while off but never
// applied. The Local Keeper profile applies only in Testing mode with AI vs AI. The developer options (the native
// behaviour file, the reconstruction) apply only while both Testing mode and Developer options are on.

#include "install.h"
#include "cheats.h"

#include <map>
#include <string>
#include <utility>
#include <vector>

namespace aaocm {
    struct LaunchOptions {
        // Display and sound, in every mode; each applies to this start only and never changes flame\config.toml.
        std::string display = "GAME";      // GAME (flame\config.toml), WINDOWED, FULLSCREEN
        // The size of the game window (0.9.0): ORIGINAL, 50, 75, FIT, LAST (src/window_size.h). It is passed to the game
        // unless the display is FULLSCREEN, and has an effect only in a window.
        std::string windowSize = "75";
        std::string menuResolution;        // "" (flame\config.toml) or one of verifiedMenuResolutions()
        std::string resolution;            // the gameplay resolution: "" (flame\config.toml) or "WxH"
        bool sound = true;                 // off: native -nosound
        // Testing mode. Its first settings: AI vs AI, Observer Full Map, a new random state, STANDARD diagnostics.
        bool testing = false;
        bool aiVsAi = true;
        // The Local Keeper profile: who plays the local keeper in AI vs AI. NORMAL and EASY: that AAO
        // profile (DK2_AAO_PROFILE); ORIGINAL: the original Master Keeper (the STOCK_LOCAL arrangement, in which the
        // lobby's computer keeper 4 is the launcher's AAO keeper until its personality is changed in the lobby).
        std::string localProfile = "NORMAL"; // NORMAL, EASY, HARD, MYKEEPER, ORIGINAL
        std::string observer = "FULL_MAP"; // OFF, PLAYER, FULL_MAP
        std::string seed = "RANDOM";       // RANDOM, NATIVE
        std::string diagnostics = "STANDARD"; // OFF, STANDARD, FULL
        std::vector<std::string> detail;   // subsystems written in full (diagnosticSubsystems), empty: none
        int detailKeeper = 0;              // 0: every keeper; 3 to 9: that keeper only
        bool background = true;            // a windowed match keeps running while unfocused
        std::string priority = "NORMAL";   // NORMAL, BELOWNORMAL
        // Developer options (Testing mode and Developer options on).
        std::string behavior = "DEFAULT";      // DEFAULT, NATIVE
        std::string reconstruction = "DEFAULT"; // DEFAULT, NATIVE
        // Cheats & Sandbox (0.9.2, src/cheats.h): the original DK2 cheats in single-player games, in normal play and in
        // Testing mode alike, independent of the AAO profiles. Off, with no start cheat and no hotkey, by default.
        // Only cheats.enabled turns the feature on in the game; the start cheats and hotkeys are remembered while off.
        aao::cheats::Config cheats;
    };

    // The record categories the game's -DiagnosticsDetail names (src/diagnostic_scope.h).
    const std::vector<std::string> &diagnosticSubsystems();
    // "military+spells@3": the subsystems, each limited to the keeper when one is chosen. Empty without a subsystem.
    std::string detailSpec(const LaunchOptions &options);
    // The menu resolutions verified to work in the original front end, the menu to a match and back included
    // (docs/CONFIG_MANAGER.md, "Display").
    const std::vector<std::string> &verifiedMenuResolutions();
    // The window size choices, in the order the launcher offers them, and Flame's value of one (-window-size=).
    const std::vector<std::string> &windowSizes();
    std::string flameWindowSize(const std::string &choice);
    // True when the game will start in a window: WINDOWED, or GAME with flame\config.toml's windowed = true.
    bool startsWindowed(const Install &install, const LaunchOptions &options);
    // The gameplay resolutions the GOG patch inside Flame supports in full screen (Flame's own launcher, welcome_window.cpp,
    // gameRes_autoConfigureDk2Options): 640x480, 800x600, 1024x768, 1280x1024, 1600x1200.
    bool gogCompatibleResolution(const std::string &size);
    // 0.9.1: true when this start needs Flame's -gog:enabled=false: full screen at a known gameplay resolution (the
    // option, else flame\config.toml's game-res) that the GOG patch does not support. Flame's own launcher makes the same
    // choice; the AAO start skips it (-skip-launcher), so the argument applies it for this run only. Flame never writes
    // a command-line value back to flame\config.toml.
    bool disablesGogPatch(const Install &install, const LaunchOptions &options);
    // True when Testing mode applies the Local Keeper profile (Testing mode and AI vs AI on).
    bool appliesLocalProfile(const LaunchOptions &options);

    // The options of Play-DK2-AAO.cmd for these settings, the reference of the start below. Normal mode: display and
    // sound only.
    std::vector<std::string> launchArguments(const LaunchOptions &options, bool developer);

    // AAO_ConfigManager.ini (key=value lines): the remembered game folder, Developer options and the launch options.
    std::map<std::string, std::string> readSettings();
    // Changes the named keys and keeps every other line. False when the file cannot be written.
    bool writeSettings(const std::map<std::string, std::string> &changes);
    LaunchOptions launchOptionsFrom(const std::map<std::string, std::string> &settings);
    std::map<std::string, std::string> launchSettings(const LaunchOptions &options);

    // A start of the game: the program, its arguments, its folder and the environment of the AAO module. An empty
    // value removes the variable, so nothing of the manager's own environment leaks into the game.
    struct LaunchPlan {
        fs::path program;                  // <game>\DKII-DX.exe
        fs::path folder;                   // <game>: Flame reads flame\config.toml from there
        std::vector<std::string> arguments;
        std::vector<std::pair<std::string, std::string>> environment;
        std::string testProfile;           // DK2_AAO_TEST_PROFILE, as Play-DK2-AAO.cmd writes it
        std::vector<std::string> summary;  // what the start does, one line each (the Validate button, the tests)
    };
    LaunchPlan launchPlan(const Install &install, const LaunchOptions &options, bool developer);
    // The configuration file the launcher's keeper reads, or "" when the lobby alone gives the profiles.
    fs::path launcherConfiguration(const Install &install, const LaunchOptions &options, bool developer);
    // As a module of the Flame Mod Loader: the test options and cheats for the game, which the Flame Mod Manager starts,
    // not this program. AAO_Start.txt in the settings folder, NAME=value lines the module reads.
    // Written only when it changes; nothing for other installations. False when it cannot be written.
    bool writeModuleStart(const Install &install, const LaunchOptions &options, bool developer);
    // The files the start needs that are missing, one per line ("" when none): the game, Flame, the configuration of the
    // launcher's keeper.
    std::string missingForLaunch(const Install &install, const LaunchOptions &options, bool developer);
    struct LaunchResult {
        bool started = false;
        std::string message;               // why the game was not started, with the checker's report
    };
    // Checks every AAO profile's configuration with the installation's checker (the lobby can give any of them), then
    // starts the game and returns at once. Nothing is started when a file is missing or a configuration is invalid.
    LaunchResult startGame(const Install &install, const LaunchOptions &options, bool developer);

    // Cheats & Sandbox: asks the running game to apply an original cheat now (the game's mailslot, src/cheats.h).
    // NoGame: no game started with cheats enabled is running. Sent says only that the game received the request; it
    // applies it, or refuses it, on screen and in its log (CHEAT).
    enum class CheatDelivery { Sent, NoGame, Failed };
    CheatDelivery sendCheat(aao::cheats::Cheat cheat);

    // The display of a new installation: a release archive holds no flame\config.toml, so that
    // extracting an update keeps the player's display settings; before the first start the launcher writes one with
    // a window, the native 640x480 menu and newInstallationWindow() for a work area of that size. False when the file
    // exists or was not written (Flame then starts with its own defaults).
    std::string newInstallationWindow(int workWidth, int workHeight);
    bool prepareFlameConfig(const Install &install);
    // Makes the file of every keeper profile whose own file is missing from its supplied default (a release
    // installation before the profile was opened), as startGame() does before a start. False, with the reason
    // in `error`, when one cannot be written; a profile without a default is left alone.
    bool makeProfilesFromDefaults(const Install &install, std::string &error);

    // The display modes of the primary monitor ("1920x1080"), at least 640x480, largest first.
    std::vector<std::string> displayModes();
    // What flame\config.toml of the installation sets: "window, 1600x1200" for the game, "640x480" for the menu.
    std::string gameDisplaySetting(const Install &install);
    std::string gameMenuSetting(const Install &install);
}

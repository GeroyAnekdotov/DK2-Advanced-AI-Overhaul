// Created and maintained by GeroyAnekdotov.
// Copyright (c) 2026 GeroyAnekdotov.
#pragma once

// The game installation the manager edits, found from the manager's own location (no absolute path is built in), and
// every file operation it performs there.
//
// Two layouts:
//   release      the AAO archive extracted into a Dungeon Keeper II folder: the launcher (this program) and Flame's files
//                beside the game's executables, every AAO file in its AAO subfolder (the keeper configurations, their
//                supplied defaults, aao_config_check.exe, BUILD_INFO.txt, the logs, the backups, AAO_ConfigManager.ini);
//   development  a prepared build of the project: the AAO files beside DKII-DX.exe.
// The game module looks for the configurations in the same places (src/native_keeper.cpp, configurationPath).
//
// Write scope: the active configuration file of a keeper profile (AAO_Behavior_Normal.toml for AAO - Normal,
// AAO_Behavior_Easy.toml for AAO - Easy, AAO_Behavior_MyKeeper.toml for My Keeper), its temporary file during an atomic replace, the backups folder
// AAO_Config_Backups beside it, and AAO_ConfigManager.ini (the game folder chosen last, Developer options, the launch
// options). Starting the game writes nothing here; the game writes its own files and, with diagnostics, its logs.
// Export settings writes one more file, where the user chose, and only a keeper configuration's (writeExportFile()).
// The record of My Keeper's starting point, AAO_Behavior_MyKeeper.start.toml, is written beside its file.
// Never written: a file of an earlier version's name (AAO_Behavior.toml, read once and left as it is), the supplied
// reference configurations (*.default.toml, AAO_Behavior.native-equivalent.toml),
// SHA256SUMS.txt, BUILD_INFO.txt, TEST_RESULTS.json, the game's executables and data. writeProfileFile() refuses every
// other target, so a mistake elsewhere cannot overwrite them.

#include "aao_profiles.h"

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace aaocm {
    namespace fs = std::filesystem;

    struct Install {
        fs::path dir;          // the folder of the AAO files: <game>\AAO in the release layout, else the game folder
        fs::path game;         // the folder of DKII-DX.exe
        fs::path resources;    // the folder whose Data\EngineTextures.WAD gives the icons (normally game)
        std::string version;   // the AAO version of the installed build (BUILD_INFO.txt), or empty
        bool hasGame = false;  // DKII-DX.exe or DKII.EXE is in game
        bool release() const { return dir != game; }
        // As the configurator of the module "aao" of the Flame Mod Loader: dir is the player's settings folder
        // <game>\flame\settings\aao, and the supplied defaults are in the installed mod, which is only read.
        fs::path defaults;     // empty: the defaults are beside the active files
        bool module() const { return !defaults.empty(); }
        const fs::path &supplied() const { return module() ? defaults : dir; }
    };
    // The installation as the Flame Mod Manager describes it to a configurator (FLAME_MOD_FOLDER, FLAME_MOD_SETTINGS,
    // FLAME_GAME_FOLDER, FLAME_MOD_VERSION), or as this program's own place in the manager's folder of mods shows it.
    // Empty when the program was not installed by the Mod Manager.
    const std::optional<Install> &moduleInstall();
    // The name of the AAO subfolder of the release layout.
    inline constexpr const wchar_t *aaoFolder = L"AAO";
    // A folder that holds a keeper configuration or its supplied default.
    bool holdsConfiguration(const fs::path &dir);

    struct CommandLine {
        fs::path install, resources, screenshot;
        std::string profile, page, search;
        int width = 0, height = 0;
        float scale = 0;
        bool selfCheck = false;
        // Test options: entries to change before the first frame ("section.key=value", the value as TOML text) and
        // whether to save them through the normal save path. Used by the automated checks on a sandbox copy.
        std::vector<std::string> sets;
        bool save = false;
        // AAO_ConfigManager.ini elsewhere than beside the manager (a test's sandbox).
        fs::path settings;
        // --ui-test <report>: drive the controls in a hidden window and write the results (test option).
        fs::path uiTest;
        // --launch-plan <file>: write what Launch game would start, with the remembered options, and start nothing
        // (the release layout's check, tools\Build-Release.ps1).
        fs::path launchPlan;
        // --local-art <folder>, repeatable: folders searched first for the local original pictures (local_art.h), such
        // as the DK2 World Editor's Graphics folder where it is not in or beside the game folder.
        std::vector<fs::path> localArt;
        // --cheat <name>: ask the running game to apply an original cheat (Cheats & Sandbox), as the page's Activate
        // button does, and exit without a window.
        std::string cheat;
        // --simulate-d3d-failures <count>[:<hresult>] (test option): the first <count> attempts to start the Direct3D 9
        // device fail with <hresult> (hexadecimal; default D3DERR_NOTAVAILABLE) without calling Direct3D, to check the
        // retry, the launcher's log and the exit code without a broken computer (device_startup.h).
        int simulatedDeviceFailures = 0;
        long simulatedDeviceError = 0;
        // --simulate-device-loss lost=<n>,reset=<n>[:<hresult>],recreate=<n>[:<hresult>],held (test option): after
        // the second drawn frame the device is treated as lost; TestCooperativeLevel reports D3DERR_DEVICELOST <n>
        // times, then D3DERR_DEVICENOTRESET; the first <n> Resets fail with <hresult> (default D3DERR_INVALIDCALL);
        // the first <n> attempts to create the device again fail with <hresult> (default D3DERR_NOTAVAILABLE); `held`
        // treats the display as held by the game. Nothing of Direct3D is called for a simulated result
        // (device_startup.h, recovery).
        struct DeviceLossSimulation {
            bool enabled = false;
            int lostPolls = 0, resetFailures = 0, recreateFailures = 0;
            long resetError = 0, recreateError = 0;
            bool held = false;
        } simulatedLoss;
    };
    CommandLine parseCommandLine(int argc, wchar_t **argv);
    // AAO_ConfigManager.ini: --settings; else the settings folder of the module (moduleInstall); else in the AAO subfolder beside the manager when it holds a configuration (the
    // release layout); else beside the manager.
    fs::path settingsPath();
    fs::path &settingsFile();

    fs::path executableDir();
    // A folder that holds a keeper configuration, its supplied default or the game, itself or in its AAO subfolder.
    bool looksLikeInstall(const fs::path &dir);
    // The installation: --install, else the manager's folder or its parent, else the folder remembered in
    // AAO_ConfigManager.ini. Empty when none is found: the user chooses one.
    std::optional<Install> findInstall(const CommandLine &command);
    Install describeInstall(const fs::path &dir, const fs::path &resources);
    void rememberInstall(const fs::path &dir);

    // The files of one keeper profile (aao::profiles::table): the active file and its supplied default, named
    // <file stem>.default.toml as tools\Prepare-Game.ps1 names it.
    struct ProfileFiles {
        fs::path active, defaults;
    };
    ProfileFiles profileFiles(const Install &install, unsigned profile);
    // My Keeper's row of aao::profiles::table, the player's own profile.
    unsigned myKeeper();
    // Whether the advanced AI features (SettingInfo::advancedAi) are offered for editing in a profile: My Keeper only.
    bool offersAdvancedAi(unsigned profile);
    // AAO - Hard: its strategy is tuned as a whole. The launcher shows a description in place of its settings, changes none of
    // them by an edit, an import or a copy, and restores the supplied file on the player's word (import.h, restoreOfficial). What
    // is copied from it into another profile comes without the settings that profile does not show.
    bool keepsItsStrategy(unsigned profile);
    // The record of what My Keeper was started from (import.h, StartingPoint), beside its file:
    // AAO_Behavior_MyKeeper.start.toml. The game never reads it. Written and removed by these two only.
    fs::path startFile(const Install &install);
    bool writeStartFile(const Install &install, const std::string &bytes, std::string &error);
    bool removeStartFile(const Install &install, std::string &error);
    // The file of the profile's earlier name in a folder and the default supplied with it (aao::profiles::Profile::
    // legacyFile); empty paths for a profile that never had another name. Only read.
    ProfileFiles legacyFiles(const fs::path &dir, unsigned profile);
    // The profiles the game offers in its lobby, in the table's order.
    std::vector<unsigned> offeredProfiles();
    std::string profileLabel(unsigned profile);
    // The profile's picture: the manager's own artwork, the application icon ("@AAO_APP_SMALL") for
    // AAO - Normal, the older chip ("@AAO_EASY") for AAO - Easy, the chip with crossed swords ("@AAO_HARD") for AAO - Hard, the chip with two gears ("@AAO_MYKEEPER") for My Keeper.
    std::string profileIcon(unsigned profile);

    bool readFile(const fs::path &path, std::string &bytes, std::string &error);

    // Writes a keeper profile's active file: refuses any other path; writes a temporary file beside it, flushes it and
    // replaces the target in one step, then reads it back.
    bool writeProfileFile(const Install &install, unsigned profile, const std::string &bytes, std::string &error);

    // Export settings: writes a configuration to the file the user chose, in the same safe way. Refused: a name that is
    // not *.toml; a profile's own file, a supplied default or the native-equivalent file, in any folder; an existing
    // file that is no keeper configuration (flame\config.toml, a file of another program).
    bool writeExportFile(const fs::path &target, const std::string &bytes, std::string &error);

    struct Backup {
        fs::path path;
        std::string stamp; // "yyyy-mm-dd hh:mm:ss"
        uintmax_t size = 0;
    };
    fs::path backupDir(const Install &install);
    // Copies the active file into AAO_Config_Backups as <stem>.<yyyy-mm-dd_hh-mm-ss>.toml and keeps the newest
    // `keep` backups of the profile. Returns the backup, or nullopt with an error (nothing to back up is no error).
    std::optional<Backup> backupProfileFile(const Install &install, unsigned profile, std::string &error,
                                            unsigned keep = 30);
    std::vector<Backup> listBackups(const Install &install, unsigned profile);

    // The game's configuration checker (aao_config_check.exe beside the game) on the given text.
    struct CheckResult {
        bool ran = false;   // false: the checker is missing or could not be started
        int exitCode = -1;  // 0 valid, 2 invalid
        std::string output;
    };
    fs::path checkerPath(const Install &install);
    CheckResult runChecker(const Install &install, const std::string &bytes);

    // Opens a folder in Explorer.
    void openFolder(const fs::path &dir);
    // The folder picker. Empty when cancelled.
    fs::path chooseFolder(void *owner, const wchar_t *title);
    // The file pickers for keeper settings (*.toml): one to open, and one to save under the suggested name, which asks
    // before a present file is replaced. Empty when cancelled.
    fs::path chooseSettingsFile(void *owner, const wchar_t *title);
    fs::path chooseExportFile(void *owner, const wchar_t *title, const std::wstring &name);

    std::string toUtf8(const std::wstring &text);
    std::wstring toWide(const std::string &text);
}

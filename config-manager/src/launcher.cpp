// Created and maintained by GeroyAnekdotov.
// Copyright (c) 2026 GeroyAnekdotov.
#include "launcher.h"
#include "import.h"
#include "lang.h"

#include <windows.h>

#include <algorithm>
#include <fstream>
#include <set>
#include <sstream>

namespace aaocm {
    const std::vector<std::string> &diagnosticSubsystems() {
        // src/diagnostic_scope.h, diagnostics::subsystems; "all" is every one of them.
        static const std::vector<std::string> names = {"action", "development", "economy", "map", "military",
                                                       "prisoners", "roster", "runtime", "spells", "strategy"};
        return names;
    }

    std::string detailSpec(const LaunchOptions &options) {
        std::string spec;
        for (const auto &name : diagnosticSubsystems()) {
            if (std::find(options.detail.begin(), options.detail.end(), name) == options.detail.end()) continue;
            if (!spec.empty()) spec += '+';
            spec += name;
            if (options.detailKeeper >= 3 && options.detailKeeper <= 9) spec += '@' + std::to_string(options.detailKeeper);
        }
        return spec;
    }

    const std::vector<std::string> &verifiedMenuResolutions() {
        // Verified in play: the main menu, the Skirmish lobby, a match and the return to the menu.
        static const std::vector<std::string> sizes = {"640x480"};
        return sizes;
    }

    bool appliesLocalProfile(const LaunchOptions &options) { return options.testing && options.aiVsAi; }

    const std::vector<std::string> &windowSizes() {
        static const std::vector<std::string> choices = {"ORIGINAL", "50", "75", "FIT", "LAST"};
        return choices;
    }

    std::string flameWindowSize(const std::string &choice) {
        if (choice == "ORIGINAL") return "original";
        if (choice == "FIT") return "fit";
        if (choice == "LAST") return "last";
        return choice; // 50, 75
    }

    std::vector<std::string> launchArguments(const LaunchOptions &options, bool developer) {
        std::vector<std::string> arguments;
        if (options.display == "WINDOWED") arguments.push_back("-Windowed");
        else if (options.display == "FULLSCREEN") arguments.push_back("-Fullscreen");
        if (options.display != "FULLSCREEN") arguments.insert(arguments.end(), {"-WindowSize", options.windowSize});
        if (!options.menuResolution.empty()) arguments.insert(arguments.end(), {"-MenuResolution", options.menuResolution});
        if (!options.resolution.empty()) arguments.insert(arguments.end(), {"-Resolution", options.resolution});
        if (!options.sound) arguments.push_back("-Silent");
        if (options.cheats.enabled) {
            arguments.push_back("-Cheats");
            const std::string start = aao::cheats::startText(options.cheats.atStart);
            const std::string keys = aao::cheats::keysText(options.cheats.key);
            if (!start.empty()) arguments.insert(arguments.end(), {"-CheatStart", start});
            if (!keys.empty()) arguments.insert(arguments.end(), {"-CheatKeys", keys});
        }
        if (!options.testing) return arguments;
        if (options.aiVsAi) {
            arguments.push_back("-AiVsAi");
            if (options.localProfile == "ORIGINAL") arguments.insert(arguments.end(), {"-Arrangement", "STOCK_LOCAL"});
            else if (options.localProfile == "EASY") arguments.insert(arguments.end(), {"-AaoProfile", "EASY"});
            else if (options.localProfile == "MYKEEPER") arguments.insert(arguments.end(), {"-AaoProfile", "MYKEEPER"});
        }
        arguments.insert(arguments.end(), {"-Observer", options.observer, "-Seed", options.seed, "-Diagnostics",
                                           options.diagnostics});
        const std::string spec = detailSpec(options);
        if (options.diagnostics != "OFF" && !spec.empty()) arguments.insert(arguments.end(), {"-DiagnosticsDetail", spec});
        if (options.background) arguments.push_back("-Background");
        if (options.priority == "BELOWNORMAL") arguments.insert(arguments.end(), {"-Priority", "BELOWNORMAL"});
        if (developer) {
            if (options.behavior == "NATIVE") arguments.insert(arguments.end(), {"-Behavior", "NATIVE"});
            if (options.reconstruction == "NATIVE") arguments.insert(arguments.end(), {"-Reconstruction", "NATIVE"});
        }
        return arguments;
    }

    // -------------------------------------------------------------------------------------------------------------
    // The settings file.

    std::map<std::string, std::string> readSettings() {
        std::map<std::string, std::string> settings;
        std::ifstream file(settingsPath(), std::ios::binary);
        for (std::string line; std::getline(file, line);) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            if (line.empty() || line.front() == '#') continue;
            const size_t equals = line.find('=');
            if (equals != std::string::npos) settings[line.substr(0, equals)] = line.substr(equals + 1);
        }
        return settings;
    }

    bool writeSettings(const std::map<std::string, std::string> &changes) {
        std::vector<std::string> lines;
        std::set<std::string> written;
        {
            std::ifstream file(settingsPath(), std::ios::binary);
            for (std::string line; std::getline(file, line);) {
                if (!line.empty() && line.back() == '\r') line.pop_back();
                const size_t equals = line.find('=');
                if (!line.empty() && line.front() != '#' && equals != std::string::npos) {
                    const std::string key = line.substr(0, equals);
                    const auto change = changes.find(key);
                    if (change != changes.end()) {
                        line = key + "=" + change->second;
                        written.insert(key);
                    }
                }
                lines.push_back(line);
            }
        }
        if (lines.empty()) lines.push_back("# AAO Configuration & Launcher: the game folder chosen last, and the launch options.");
        for (const auto &[key, value] : changes)
            if (!written.count(key)) lines.push_back(key + "=" + value);
        std::ofstream file(settingsPath(), std::ios::binary | std::ios::trunc);
        for (const auto &line : lines) file << line << "\r\n";
        return bool(file);
    }

    namespace {
        std::string pick(const std::map<std::string, std::string> &settings, const char *key, const std::string &fallback,
                         std::initializer_list<const char *> allowed) {
            const auto found = settings.find(key);
            if (found == settings.end()) return fallback;
            for (const char *value : allowed)
                if (found->second == value) return value;
            return fallback;
        }

        bool flag(const std::map<std::string, std::string> &settings, const char *key, bool fallback) {
            const auto found = settings.find(key);
            return found == settings.end() ? fallback : found->second == "1";
        }

        bool validResolution(const std::string &text) {
            const size_t x = text.find('x');
            if (x == std::string::npos || x < 3 || x > 4 || text.size() - x - 1 < 3 || text.size() - x - 1 > 4) return false;
            for (size_t i = 0; i < text.size(); ++i)
                if (i != x && (text[i] < '0' || text[i] > '9')) return false;
            return text[0] != '0' && text[x + 1] != '0';
        }
    }

    LaunchOptions launchOptionsFrom(const std::map<std::string, std::string> &settings) {
        LaunchOptions options, defaults;
        options.display = pick(settings, "launch.display", defaults.display, {"GAME", "WINDOWED", "FULLSCREEN"});
        options.windowSize = pick(settings, "launch.window_size", defaults.windowSize, {"ORIGINAL", "50", "75", "FIT", "LAST"});
        const auto resolution = settings.find("launch.resolution");
        if (resolution != settings.end() && validResolution(resolution->second)) options.resolution = resolution->second;
        const auto menu = settings.find("launch.menu_resolution");
        if (menu != settings.end() && std::find(verifiedMenuResolutions().begin(), verifiedMenuResolutions().end(),
                                                menu->second) != verifiedMenuResolutions().end())
            options.menuResolution = menu->second;
        options.sound = flag(settings, "launch.sound", defaults.sound);
        options.testing = flag(settings, "launch.testing", defaults.testing);
        options.aiVsAi = flag(settings, "launch.ai_vs_ai", defaults.aiVsAi);
        // Without launch.local_profile, an older settings file's launch.arrangement is read: its STOCK_LOCAL is the
        // original Master Keeper on the local slot.
        options.localProfile = pick(settings, "launch.local_profile",
                                    pick(settings, "launch.arrangement", "", {"STOCK_LOCAL"}) == "STOCK_LOCAL"
                                        ? std::string("ORIGINAL") : defaults.localProfile,
                                    {"NORMAL", "EASY", "MYKEEPER", "ORIGINAL"});
        options.observer = pick(settings, "launch.observer", defaults.observer, {"OFF", "PLAYER", "FULL_MAP"});
        options.seed = pick(settings, "launch.seed", defaults.seed, {"RANDOM", "NATIVE"});
        options.diagnostics = pick(settings, "launch.diagnostics", defaults.diagnostics, {"OFF", "STANDARD", "FULL"});
        const auto detail = settings.find("launch.detail");
        if (detail != settings.end()) {
            std::stringstream items(detail->second);
            for (std::string item; std::getline(items, item, '+');)
                if (std::find(diagnosticSubsystems().begin(), diagnosticSubsystems().end(), item) !=
                    diagnosticSubsystems().end())
                    options.detail.push_back(item);
        }
        const auto keeper = settings.find("launch.detail_keeper");
        if (keeper != settings.end() && keeper->second.size() == 1 && keeper->second[0] >= '3' && keeper->second[0] <= '9')
            options.detailKeeper = keeper->second[0] - '0';
        options.background = flag(settings, "launch.background", defaults.background);
        options.priority = pick(settings, "launch.priority", defaults.priority, {"NORMAL", "BELOWNORMAL"});
        options.behavior = pick(settings, "launch.behavior", defaults.behavior, {"DEFAULT", "NATIVE"});
        options.reconstruction = pick(settings, "launch.reconstruction", defaults.reconstruction, {"DEFAULT", "NATIVE"});
        // Cheats & Sandbox: read with the game's own reader, so an unknown name is dropped the same way.
        const auto text = [&](const char *key) {
            const auto found = settings.find(key);
            return found == settings.end() ? std::string() : found->second;
        };
        options.cheats = aao::cheats::parseConfig(flag(settings, "launch.cheats", false) ? "ON" : "OFF",
                                                  text("launch.cheat_start"), text("launch.cheat_keys"));
        options.cheats.problem.clear();
        return options;
    }

    std::map<std::string, std::string> launchSettings(const LaunchOptions &options) {
        std::string detail;
        for (const auto &item : options.detail) detail += (detail.empty() ? "" : "+") + item;
        return {{"launch.display", options.display},
                {"launch.window_size", options.windowSize},
                {"launch.menu_resolution", options.menuResolution},
                {"launch.resolution", options.resolution},
                {"launch.sound", options.sound ? "1" : "0"},
                {"launch.testing", options.testing ? "1" : "0"},
                {"launch.ai_vs_ai", options.aiVsAi ? "1" : "0"},
                {"launch.local_profile", options.localProfile},
                {"launch.observer", options.observer},
                {"launch.seed", options.seed},
                {"launch.diagnostics", options.diagnostics},
                {"launch.detail", detail},
                {"launch.detail_keeper", options.detailKeeper ? std::to_string(options.detailKeeper) : ""},
                {"launch.background", options.background ? "1" : "0"},
                {"launch.priority", options.priority},
                {"launch.behavior", options.behavior},
                {"launch.reconstruction", options.reconstruction},
                {"launch.cheats", options.cheats.enabled ? "1" : "0"},
                {"launch.cheat_start", aao::cheats::startText(options.cheats.atStart)},
                {"launch.cheat_keys", aao::cheats::keysText(options.cheats.key)}};
    }

    // -------------------------------------------------------------------------------------------------------------
    // The start: the game started directly, with what Play-DK2-AAO.cmd would give it.

    namespace {
        // The variables the AAO module reads (src/aao_core.h and the launchers), in the order Play-DK2-AAO.cmd sets
        // them. Every one is set or removed, so nothing left in the manager's environment reaches the game.
        const char *const moduleVariables[] = {
            "DK2_AAO_ROOM_MODE", "DK2_AAO_AI_VS_AI", "DK2_AAO_OBSERVER", "DK2_AAO_BACKGROUND", "DK2_AAO_SILENT",
            "DK2_AAO_BEHAVIOR", "DK2_AAO_RECONSTRUCTION", "DK2_AAO_ROOM_KEEPER", "DK2_AAO_PROFILE",
            "DK2_AAO_DIAGNOSTICS_DETAIL", "DK2_AAO_LOG_PATH", "DK2_AAO_LOG_DIR", "DK2_AAO_DIAGNOSTICS_LEVEL",
            "DK2_AAO_SEED", "DK2_AAO_TEST_PROFILE", "DK2_AAO_CHEATS", "DK2_AAO_CHEAT_START", "DK2_AAO_CHEAT_KEYS"};

        // The game's arguments as one text, as Play-DK2-AAO.cmd prints and passes them.
        std::string joined(const std::vector<std::string> &arguments) {
            std::string text;
            for (const auto &argument : arguments) {
                if (!text.empty()) text += ' ';
                text += argument.find(' ') == std::string::npos && argument.find('\\') == std::string::npos
                            ? argument : '"' + argument + '"';
            }
            return text;
        }

        std::string profileFileOf(const LaunchOptions &options) {
            return options.localProfile == "EASY" ? "AAO_Behavior_Easy.toml"
                   : options.localProfile == "MYKEEPER" ? "AAO_Behavior_MyKeeper.toml" : "AAO_Behavior.toml";
        }
        // The Local Keeper profile's AAO profile: its launcher name and its name in the game (DK2_AAO_PROFILE); its
        // label is the profile's (profileLabel).
        struct LocalProfile {
            const char *option, *module;
        };
        LocalProfile localProfileOf(const LaunchOptions &options) {
            if (options.localProfile == "EASY") return {"EASY", "AAO_Easy"};
            if (options.localProfile == "MYKEEPER") return {"MYKEEPER", "AAO_MyKeeper"};
            return {"NORMAL", "AAO_Normal"};
        }
        std::string labelOf(const LocalProfile &local) {
            const int profile = aao::profiles::fromName(local.module);
            return profile == aao::profiles::none ? std::string(local.module) : profileLabel(unsigned(profile));
        }
    }

    fs::path launcherConfiguration(const Install &install, const LaunchOptions &options, bool developer) {
        if (!appliesLocalProfile(options)) return {};
        if (developer && options.behavior == "NATIVE") return install.dir / L"AAO_Behavior.native-equivalent.toml";
        return install.dir / toWide(profileFileOf(options));
    }

    LaunchPlan launchPlan(const Install &install, const LaunchOptions &options, bool developer) {
        LaunchPlan plan;
        plan.program = install.game / L"DKII-DX.exe";
        plan.folder = install.game;
        const bool testing = options.testing;
        const bool aiVsAi = appliesLocalProfile(options);
        const bool native = testing && developer && options.behavior == "NATIVE";
        const bool original = testing && developer && options.reconstruction == "NATIVE";
        const std::string diagnostics = testing ? options.diagnostics : "OFF";
        const std::string seed = testing ? options.seed : "RANDOM";
        const std::string detail = testing && diagnostics != "OFF" ? detailSpec(options) : std::string();
        const bool background = testing && options.background;
        const std::string observer = testing ? options.observer : "OFF";
        const bool below = testing && options.priority == "BELOWNORMAL";
        const std::string arrangement = options.localProfile == "ORIGINAL" ? "STOCK_LOCAL" : "AAO_LOCAL";
        const std::string keeper = arrangement == "STOCK_LOCAL" ? "4" : "3";
        const LocalProfile local = localProfileOf(options);
        const std::string profile = local.option;

        plan.arguments.push_back("-skip-launcher");
        if (options.display == "WINDOWED") plan.arguments.push_back("-windowed");
        else if (options.display == "FULLSCREEN") plan.arguments.push_back("-windowed=false");
        if (options.display != "FULLSCREEN") plan.arguments.push_back("-window-size=" + flameWindowSize(options.windowSize));
        if (!options.menuResolution.empty()) plan.arguments.push_back("-menu-res=" + options.menuResolution);
        if (!options.resolution.empty()) plan.arguments.push_back("-game-res=" + options.resolution);
        if (disablesGogPatch(install, options)) plan.arguments.push_back("-gog:enabled=false");
        plan.arguments.insert(plan.arguments.end(),
                              {"-nomovies", "-software", "-32biteverything", "-disablegamma", "-c", "flame\\config.toml"});
        if (!options.sound) plan.arguments.push_back("-nosound");

        if (testing) {
            const std::string keeperProfile =
                aiVsAi ? "observer;arrangement=" + arrangement + ";aao_keeper=" + keeper + ";aao_profile=" + profile
                       : std::string("human");
            plan.testProfile = "player_test;mode=" + std::string(aiVsAi ? "ACTIVE" : "MENU") + ";keeper=" + keeperProfile +
                               ";aao=lobby;ai_vs_ai=" + (aiVsAi ? "ON" : "OFF") + ";observer=" + observer + ";seed=" + seed +
                               ";diagnostics=" + diagnostics + ";detail=" + detail + ";background=" +
                               (background ? "ON" : "OFF") + ";priority=" + (below ? "BELOWNORMAL" : "NORMAL") +
                               ";behavior=" + (native ? "NATIVE" : "DEFAULT") + ";reconstruction=" +
                               (original ? "NATIVE" : "DEFAULT") + ";speed=game";
        } else {
            plan.testProfile = "player;mode=menu;keeper=human;aao=lobby;seed=RANDOM;diagnostics=OFF;speed=game";
        }
        // Cheats & Sandbox, in normal play and in Testing mode alike; the game itself refuses them outside a
        // single-player game and while a computer plays the local keeper (AI vs AI).
        const bool cheats = options.cheats.enabled;
        const std::string cheatStart = cheats ? aao::cheats::startText(options.cheats.atStart) : std::string();
        const std::string cheatKeys = cheats ? aao::cheats::keysText(options.cheats.key) : std::string();
        if (cheats) plan.testProfile += ";cheats=ON;cheat_start=" + cheatStart + ";cheat_keys=" + cheatKeys;

        const std::map<std::string, std::string> values = {
            {"DK2_AAO_ROOM_MODE", aiVsAi ? "ACTIVE" : "MENU"},
            {"DK2_AAO_AI_VS_AI", aiVsAi ? "ON" : "OFF"},
            {"DK2_AAO_OBSERVER", observer},
            {"DK2_AAO_BACKGROUND", background ? "ON" : "OFF"},
            {"DK2_AAO_SILENT", options.sound ? "0" : "1"},
            {"DK2_AAO_BEHAVIOR", native ? toUtf8((install.dir / L"AAO_Behavior.native-equivalent.toml").wstring()) : ""},
            {"DK2_AAO_RECONSTRUCTION", original ? "NATIVE" : ""},
            {"DK2_AAO_ROOM_KEEPER", aiVsAi ? keeper : ""},
            {"DK2_AAO_PROFILE", aiVsAi ? std::string(local.module) : std::string()},
            {"DK2_AAO_DIAGNOSTICS_DETAIL", detail},
            {"DK2_AAO_LOG_PATH", ""},
            {"DK2_AAO_LOG_DIR", toUtf8((install.dir / L"logs" / L"sessions").wstring())},
            {"DK2_AAO_DIAGNOSTICS_LEVEL", diagnostics == "OFF" ? "" : diagnostics},
            {"DK2_AAO_SEED", seed == "NATIVE" ? "" : seed},
            {"DK2_AAO_TEST_PROFILE", plan.testProfile},
            {"DK2_AAO_CHEATS", cheats ? "ON" : ""},
            {"DK2_AAO_CHEAT_START", cheatStart},
            {"DK2_AAO_CHEAT_KEYS", cheatKeys}};
        for (const char *name : moduleVariables) plan.environment.emplace_back(name, values.at(name));

        // What the start does, one line each, in the launcher's language (message.launch.plan.*). The technical values
        // (paths, arguments, variables, option names) stay as they are: the lines "Game arguments", "Profile" and "AAO
        // profile of the AAO keeper" are compared, in English, with Play-DK2-AAO.cmd -ValidateOnly by the tests.
        auto &s = plan.summary;
        s.push_back(toUtf8(plan.program.wstring()) + " [flame\\config.toml]");
        if (!install.version.empty()) s.push_back(lang::format("message.launch.plan.build_version", {install.version}));
        if (!aiVsAi) s.push_back(lang::text("message.launch.plan.player_human"));
        else if (arrangement == "AAO_LOCAL") s.push_back(lang::text("message.launch.plan.player_observer_aao_local"));
        else s.push_back(lang::text("message.launch.plan.player_observer_stock_local"));
        if (aiVsAi)
            s.push_back(lang::format("message.launch.plan.aao_profile",
                                     {labelOf(local), profileFileOf(options), local.module}));
        s.push_back(aiVsAi ? lang::format("message.launch.plan.computer_keepers_ai_vs_ai", {keeper})
                           : std::string(lang::text("message.launch.plan.computer_keepers_lobby")));
        if (aiVsAi)
            s.push_back(lang::format(native ? "message.launch.plan.behaviour_configuration_native"
                                            : "message.launch.plan.behaviour_configuration",
                                     {toUtf8(launcherConfiguration(install, options, developer).wstring())}));
        if (original) s.push_back(lang::text("message.launch.plan.reconstruction_native"));
        s.push_back(lang::format("message.launch.plan.random_state", {seed}));
        s.push_back(lang::format("message.launch.plan.diagnostics", {diagnostics}));
        if (!detail.empty()) s.push_back(lang::format("message.launch.plan.diagnostics_detail", {detail}));
        if (diagnostics != "OFF")
            s.push_back(lang::format("message.launch.plan.session_logs", {values.at("DK2_AAO_LOG_DIR")}));
        if (observer != "OFF") s.push_back(lang::format("message.launch.plan.observer", {observer}));
        if (background) s.push_back(lang::text("message.launch.plan.background"));
        if (below) s.push_back(lang::text("message.launch.plan.priority_below_normal"));
        if (cheats)
            s.push_back(lang::format("message.launch.plan.cheats",
                                     {cheatStart.empty() ? "-" : cheatStart, cheatKeys.empty() ? "-" : cheatKeys}));
        s.push_back(lang::text(options.display == "WINDOWED"     ? "message.launch.plan.display_window"
                               : options.display == "FULLSCREEN" ? "message.launch.plan.display_full_screen"
                                                                 : "message.launch.plan.display_game"));
        if (options.display != "FULLSCREEN")
            s.push_back(lang::format("message.launch.plan.window_size",
                                     {lang::text("launcher.window_size.options." + options.windowSize)}));
        s.push_back(options.menuResolution.empty()
                        ? std::string(lang::text("message.launch.plan.menu_resolution_game"))
                        : lang::format("message.launch.plan.menu_resolution", {options.menuResolution}));
        s.push_back(options.resolution.empty() ? std::string(lang::text("message.launch.plan.resolution_game"))
                                               : lang::format("message.launch.plan.resolution", {options.resolution}));
        s.push_back(lang::text(options.sound ? "message.launch.plan.sound_on" : "message.launch.plan.sound_off"));
        s.push_back(lang::text("message.launch.plan.game_speed"));
        s.push_back(lang::format("message.launch.plan.game_arguments", {joined(plan.arguments)}));
        s.push_back(lang::format("message.launch.plan.profile", {plan.testProfile}));
        return plan;
    }

    namespace {
        // A release installation holds only the profiles' supplied defaults until a profile is opened
        // in the manager. A profile's file is not missing while its default is there: startGame() makes it from the
        // default first (the game would read the default all the same, BEHAVIOR_CONFIG file=supplied_default).
        bool madeFromDefault(const Install &install, const fs::path &file) {
            std::error_code error;
            for (unsigned profile = 0; profile < aao::profiles::count; ++profile)
                if (const ProfileFiles files = profileFiles(install, profile); files.active == file)
                    return fs::is_regular_file(files.defaults, error);
            return false;
        }
    }

    std::string missingForLaunch(const Install &install, const LaunchOptions &options, bool developer) {
        std::string missing;
        std::error_code error;
        for (const wchar_t *name : {L"DKII-DX.exe", L"PATCH.dll", L"flame\\Flame.dll", L"flame\\DKII.dll", L"Data\\FrontEnd.WAD"})
            if (!fs::is_regular_file(install.game / name, error)) missing += toUtf8((install.game / name).wstring()) + "\n";
        const fs::path configuration = launcherConfiguration(install, options, developer);
        if (!configuration.empty() && !fs::is_regular_file(configuration, error) && !madeFromDefault(install, configuration))
            missing += toUtf8(configuration.wstring()) + "\n";
        if (!missing.empty()) missing.pop_back();
        return missing;
    }

    CheatDelivery sendCheat(aao::cheats::Cheat cheat) {
        if (cheat == aao::cheats::Cheat::Count) return CheatDelivery::Failed;
        const HANDLE slot = CreateFileW(aao::cheats::mailslotName, GENERIC_WRITE, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                                        FILE_ATTRIBUTE_NORMAL, nullptr);
        if (slot == INVALID_HANDLE_VALUE)
            return GetLastError() == ERROR_FILE_NOT_FOUND ? CheatDelivery::NoGame : CheatDelivery::Failed;
        const std::string message = aao::cheats::requestMessage(cheat);
        DWORD written = 0;
        const bool sent = WriteFile(slot, message.data(), DWORD(message.size()), &written, nullptr) &&
                          written == message.size();
        CloseHandle(slot);
        return sent ? CheatDelivery::Sent : CheatDelivery::Failed;
    }

    std::string newInstallationWindow(int workWidth, int workHeight) {
        // The project's default window (AGENTS.md: a 1440x1080 game window, the native 640x480 menu), or the largest
        // 4:3 window below it that fits the work area with its frame and title bar.
        for (const auto &[width, height] : {std::pair{1440, 1080}, {1280, 960}, {1024, 768}, {800, 600}})
            if (width + 16 <= workWidth && height + 40 <= workHeight)
                return std::to_string(width) + "x" + std::to_string(height);
        return "640x480";
    }

    bool makeProfilesFromDefaults(const Install &install, std::string &error) {
        for (unsigned profile = 0; profile < aao::profiles::count; ++profile) {
            const ProfileFiles own = profileFiles(install, profile);
            std::error_code code;
            if (fs::exists(own.active, code) || !fs::is_regular_file(own.defaults, code)) continue;
            std::string bytes, problem;
            if (!readFile(own.defaults, bytes, problem) || !writeProfileFile(install, profile, bytes, problem)) {
                error = lang::format("message.launch.profile_not_made", {profileLabel(profile), problem});
                return false;
            }
        }
        return true;
    }

    bool prepareFlameConfig(const Install &install) {
        const fs::path file = install.game / L"flame" / L"config.toml";
        std::error_code error;
        if (fs::exists(file, error) || !fs::is_directory(file.parent_path(), error)) return false;
        RECT work{};
        SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
        const std::string window = newInstallationWindow(work.right - work.left, work.bottom - work.top);
        std::ofstream out(file, std::ios::binary);
        out << "# Written by the AAO Configuration & Launcher for the first start of this installation; Flame keeps\r\n"
               "# its own settings here from then on.\r\n"
               "[flame]\r\nwindowed = true\r\nmenu-res = \"640x480\"\r\ngame-res = \""
            << window << "\"\r\nno-initial-size = true\r\n";
        return bool(out);
    }

    LaunchResult startGame(const Install &install, const LaunchOptions &options, bool developer) {
        LaunchResult result;
        if (const std::string missing = missingForLaunch(install, options, developer); !missing.empty()) {
            result.message = lang::format("message.launch.files_missing", {missing});
            return result;
        }
        // A profile whose own file is missing gets it from its supplied default, so that the launch reads the file it
        // names.
        upgradeProfiles(install, readSettings()); // an older file is carried to this version first
        if (std::string problem; !makeProfilesFromDefaults(install, problem)) {
            result.message = problem;
            return result;
        }
        // Every AAO profile's configuration, since the lobby can give any of them to a computer keeper, and the file of
        // the launcher's keeper. An invalid file would leave its keepers to play as the original computer player.
        std::vector<fs::path> files;
        for (unsigned profile = 0; profile < aao::profiles::count; ++profile)
            files.push_back(profileFiles(install, profile).active);
        if (const fs::path own = launcherConfiguration(install, options, developer); !own.empty()) files.push_back(own);
        for (const auto &file : files) {
            std::error_code error;
            if (!fs::is_regular_file(file, error)) continue; // neither its file nor a default: the original computer player
            std::string bytes, problem;
            if (!readFile(file, bytes, problem)) {
                result.message = problem;
                return result;
            }
            const CheckResult check = runChecker(install, bytes);
            if (check.ran && check.exitCode != 0) {
                result.message =
                    lang::format("message.launch.configuration_errors", {toUtf8(file.wstring()), check.output});
                return result;
            }
        }

        prepareFlameConfig(install);
        const LaunchPlan plan = launchPlan(install, options, developer);
        // The environment: the manager's own, without any variable of the AAO module, then the plan's values.
        std::vector<std::wstring> variables;
        if (wchar_t *block = GetEnvironmentStringsW()) {
            for (const wchar_t *entry = block; *entry; entry += wcslen(entry) + 1) {
                const std::wstring text = entry;
                const size_t equals = text.find(L'=', 1);
                const std::wstring name = equals == std::wstring::npos ? text : text.substr(0, equals);
                bool module = false;
                for (const char *variable : moduleVariables) module |= _wcsicmp(name.c_str(), toWide(variable).c_str()) == 0;
                if (!module) variables.push_back(text);
            }
            FreeEnvironmentStringsW(block);
        }
        for (const auto &[name, value] : plan.environment)
            if (!value.empty()) variables.push_back(toWide(name) + L"=" + toWide(value));
        // CreateProcess wants the block sorted by name, case-insensitively.
        std::sort(variables.begin(), variables.end(), [](const std::wstring &a, const std::wstring &b) {
            return _wcsicmp(a.substr(0, a.find(L'=', 1)).c_str(), b.substr(0, b.find(L'=', 1)).c_str()) < 0;
        });
        std::wstring block;
        for (const auto &variable : variables) block += variable + L'\0';
        block += L'\0';

        std::wstring commandLine = L"\"" + plan.program.wstring() + L"\"";
        for (const auto &argument : plan.arguments)
            commandLine += argument.find('\\') == std::string::npos ? L" " + toWide(argument) : L" \"" + toWide(argument) + L"\"";
        STARTUPINFOW startup{sizeof(startup)};
        PROCESS_INFORMATION process{};
        const DWORD flags = CREATE_UNICODE_ENVIRONMENT |
                            (options.testing && options.priority == "BELOWNORMAL" ? BELOW_NORMAL_PRIORITY_CLASS : 0);
        if (!CreateProcessW(plan.program.c_str(), commandLine.data(), nullptr, nullptr, FALSE, flags, block.data(),
                            plan.folder.c_str(), &startup, &process)) {
            result.message = lang::format("message.launch.not_started", {std::to_string(GetLastError())});
            return result;
        }
        CloseHandle(process.hThread);
        CloseHandle(process.hProcess);
        result.started = true;
        return result;
    }

    std::vector<std::string> displayModes() {
        std::vector<std::pair<int, int>> sizes;
        DEVMODEW mode{};
        mode.dmSize = sizeof(mode);
        for (DWORD i = 0; EnumDisplaySettingsW(nullptr, i, &mode); ++i) {
            const int width = int(mode.dmPelsWidth), height = int(mode.dmPelsHeight);
            if (mode.dmBitsPerPel >= 16 && width >= 640 && height >= 480 && width <= 9999 && height <= 9999)
                sizes.emplace_back(width, height);
        }
        std::sort(sizes.begin(), sizes.end(), [](auto a, auto b) { return a.first != b.first ? a.first > b.first : a.second > b.second; });
        sizes.erase(std::unique(sizes.begin(), sizes.end()), sizes.end());
        std::vector<std::string> names;
        for (const auto &[width, height] : sizes) names.push_back(std::to_string(width) + "x" + std::to_string(height));
        return names;
    }

    namespace {
        // A value of the [flame] table of the installation's flame\config.toml, "" when it is not set.
        std::string flameSetting(const Install &install, const char *key) {
            std::ifstream file(install.game / L"flame" / L"config.toml", std::ios::binary);
            std::string section;
            const std::string prefix = std::string(key) + " = ";
            for (std::string line; std::getline(file, line);) {
                if (!line.empty() && line.back() == '\r') line.pop_back();
                if (!line.empty() && line.front() == '[') section = line;
                if (section != "[flame]" || line.rfind(prefix, 0) != 0) continue;
                std::string text = line.substr(prefix.size());
                if (text.size() >= 2 && text.front() == '"' && text.back() == '"') text = text.substr(1, text.size() - 2);
                return text;
            }
            return {};
        }
    }

    std::string gameMenuSetting(const Install &install) { return flameSetting(install, "menu-res"); }

    bool startsWindowed(const Install &install, const LaunchOptions &options) {
        if (options.display != "GAME") return options.display == "WINDOWED";
        // The game's own setting: flame\config.toml, [flame] windowed (Flame's default: full screen).
        std::ifstream file(install.game / L"flame" / L"config.toml", std::ios::binary);
        std::string section;
        bool windowed = false;
        for (std::string line; std::getline(file, line);) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            if (!line.empty() && line.front() == '[') section = line;
            if (section != "[flame]") continue;
            if (line.rfind("windowed = ", 0) == 0) windowed = line.substr(11, 4) == "true";
        }
        return windowed;
    }

    bool gogCompatibleResolution(const std::string &size) {
        static const std::vector<std::string> sizes = {"640x480", "800x600", "1024x768", "1280x1024", "1600x1200"};
        return std::find(sizes.begin(), sizes.end(), size) != sizes.end();
    }

    bool disablesGogPatch(const Install &install, const LaunchOptions &options) {
        // In a window Flame turns the GOG patch off itself (flame_main.cpp). Without a known resolution (no option and
        // no game-res: the game's own registry setting, one of its native modes) nothing is added.
        if (startsWindowed(install, options)) return false;
        const std::string size = options.resolution.empty() ? flameSetting(install, "game-res") : options.resolution;
        return !size.empty() && !gogCompatibleResolution(size);
    }

    std::string gameDisplaySetting(const Install &install) {
        std::ifstream file(install.game / L"flame" / L"config.toml", std::ios::binary);
        std::string windowed, size, section;
        for (std::string line; std::getline(file, line);) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            if (!line.empty() && line.front() == '[') section = line;
            if (section != "[flame]") continue;
            const auto value = [&](const char *key) -> std::string {
                const std::string prefix = std::string(key) + " = ";
                if (line.rfind(prefix, 0) != 0) return {};
                std::string text = line.substr(prefix.size());
                if (text.size() >= 2 && text.front() == '"' && text.back() == '"') text = text.substr(1, text.size() - 2);
                return text;
            };
            if (const auto v = value("windowed"); !v.empty()) windowed = v;
            if (const auto v = value("game-res"); !v.empty()) size = v;
        }
        if (windowed.empty() && size.empty()) return {};
        std::string text = windowed == "true"    ? lang::text("message.launch.game_display_window")
                           : windowed == "false" ? lang::text("message.launch.game_display_full_screen")
                                                 : "";
        if (!size.empty()) text += (text.empty() ? "" : ", ") + size;
        return text;
    }
}

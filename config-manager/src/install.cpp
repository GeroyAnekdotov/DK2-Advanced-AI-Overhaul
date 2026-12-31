// Created and maintained by GeroyAnekdotov.
// Copyright (c) 2026 GeroyAnekdotov.
#include "install.h"

#include "app_version.h"
#include "config_document.h"
#include "lang.h"
#include "launcher.h"

#include <windows.h>
#include <shellapi.h>
#include <shobjidl.h>

#include <algorithm>
#include <cctype>
#include <cwchar>
#include <cwctype>
#include <fstream>
#include <string_view>

namespace aaocm {
    namespace {
        const wchar_t *const iniName = L"AAO_ConfigManager.ini";
        const wchar_t *const backupFolder = L"AAO_Config_Backups";

        bool isFile(const fs::path &path) {
            std::error_code error;
            return fs::is_regular_file(path, error);
        }

        std::wstring lower(std::wstring text) {
            for (auto &c : text) c = wchar_t(std::towlower(c));
            return text;
        }

        std::wstring stemOf(unsigned profile) { return fs::path(aao::profiles::table[profile].file).stem().wstring(); }
    }

    std::string toUtf8(const std::wstring &text) {
        if (text.empty()) return {};
        const int size = WideCharToMultiByte(CP_UTF8, 0, text.data(), int(text.size()), nullptr, 0, nullptr, nullptr);
        std::string result(size_t(size), '\0');
        WideCharToMultiByte(CP_UTF8, 0, text.data(), int(text.size()), result.data(), size, nullptr, nullptr);
        return result;
    }

    std::wstring toWide(const std::string &text) {
        if (text.empty()) return {};
        const int size = MultiByteToWideChar(CP_UTF8, 0, text.data(), int(text.size()), nullptr, 0);
        std::wstring result(size_t(size), L'\0');
        MultiByteToWideChar(CP_UTF8, 0, text.data(), int(text.size()), result.data(), size);
        return result;
    }

    CommandLine parseCommandLine(int argc, wchar_t **argv) {
        CommandLine command;
        for (int i = 1; i < argc; ++i) {
            const std::wstring option = lower(argv[i]);
            const bool hasValue = i + 1 < argc;
            if (option == L"--install" && hasValue) command.install = argv[++i];
            else if (option == L"--resources" && hasValue) command.resources = argv[++i];
            else if (option == L"--profile" && hasValue) command.profile = toUtf8(argv[++i]);
            else if (option == L"--screenshot" && hasValue) command.screenshot = argv[++i];
            else if (option == L"--page" && hasValue) command.page = toUtf8(argv[++i]);
            else if (option == L"--search" && hasValue) command.search = toUtf8(argv[++i]);
            else if (option == L"--width" && hasValue) command.width = _wtoi(argv[++i]);
            else if (option == L"--height" && hasValue) command.height = _wtoi(argv[++i]);
            else if (option == L"--scale" && hasValue) command.scale = float(_wtof(argv[++i]));
            else if (option == L"--self-check") command.selfCheck = true;
            else if (option == L"--set" && hasValue) command.sets.push_back(toUtf8(argv[++i]));
            else if (option == L"--save") command.save = true;
            else if (option == L"--settings" && hasValue) command.settings = argv[++i];
            else if (option == L"--ui-test" && hasValue) command.uiTest = argv[++i];
            else if (option == L"--launch-plan" && hasValue) command.launchPlan = argv[++i];
            else if (option == L"--local-art" && hasValue) command.localArt.push_back(argv[++i]);
            else if (option == L"--cheat" && hasValue) command.cheat = toUtf8(argv[++i]);
            else if (option == L"--simulate-d3d-failures" && hasValue) {
                const std::wstring value = argv[++i];
                command.simulatedDeviceFailures = (std::max)(0, _wtoi(value.c_str()));
                const size_t colon = value.find(L':');
                if (colon != std::wstring::npos)
                    command.simulatedDeviceError = long(std::wcstoul(value.c_str() + colon + 1, nullptr, 16));
            } else if (option == L"--simulate-device-loss" && hasValue) {
                auto &loss = command.simulatedLoss;
                loss.enabled = true;
                std::wstring spec = lower(argv[++i]);
                for (size_t start = 0; start <= spec.size();) {
                    size_t end = spec.find(L',', start);
                    if (end == std::wstring::npos) end = spec.size();
                    const std::wstring part = spec.substr(start, end - start);
                    start = end + 1;
                    const size_t equals = part.find(L'=');
                    const std::wstring name = part.substr(0, equals);
                    const std::wstring value = equals == std::wstring::npos ? std::wstring() : part.substr(equals + 1);
                    const int count = (std::max)(0, _wtoi(value.c_str()));
                    const size_t colon = value.find(L':');
                    const long code = colon == std::wstring::npos ? 0 : long(std::wcstoul(value.c_str() + colon + 1, nullptr, 16));
                    if (name == L"lost") loss.lostPolls = count;
                    else if (name == L"reset") loss.resetFailures = count, loss.resetError = code;
                    else if (name == L"recreate") loss.recreateFailures = count, loss.recreateError = code;
                    else if (name == L"held") loss.held = true;
                }
            }
        }
        if (!command.settings.empty()) settingsFile() = fs::absolute(command.settings);
        return command;
    }

    fs::path &settingsFile() {
        static fs::path path;
        return path;
    }

    fs::path settingsPath() {
        if (!settingsFile().empty()) return settingsFile();
        if (moduleInstall()) return moduleInstall()->dir / iniName;
        const fs::path aao = executableDir() / aaoFolder;
        return holdsConfiguration(aao) ? aao / iniName : executableDir() / iniName;
    }

    fs::path executableDir() {
        std::wstring buffer(32768, L'\0');
        const DWORD length = GetModuleFileNameW(nullptr, buffer.data(), DWORD(buffer.size()));
        buffer.resize(length);
        return fs::path(buffer).parent_path();
    }

    bool holdsConfiguration(const fs::path &dir) {
        if (dir.empty()) return false;
        for (unsigned i = 0; i < aao::profiles::count; ++i) {
            const fs::path file = dir / aao::profiles::table[i].file;
            if (isFile(file) || isFile(fs::path(file).replace_extension(L".default.toml"))) return true;
            if (isFile(legacyFiles(dir, i).active)) return true; // an installation of an earlier version
        }
        return false;
    }

    namespace {
        bool holdsGame(const fs::path &dir) { return isFile(dir / L"DKII-DX.exe") || isFile(dir / L"DKII.EXE"); }
    }

    bool looksLikeInstall(const fs::path &dir) {
        if (dir.empty()) return false;
        return holdsConfiguration(dir) || holdsConfiguration(dir / aaoFolder) || holdsGame(dir);
    }

    Install describeInstall(const fs::path &dir, const fs::path &resources) {
        Install install;
        install.dir = install.game = dir;
        // The release layout: the game folder with its AAO subfolder, or that subfolder itself.
        if (holdsConfiguration(dir / aaoFolder)) install.dir = dir / aaoFolder;
        else if (lower(dir.filename().wstring()) == lower(aaoFolder) && holdsGame(dir.parent_path()))
            install.game = dir.parent_path();
        install.resources = resources.empty() ? install.game : resources;
        install.hasGame = holdsGame(install.game);
        std::ifstream info(install.dir / L"BUILD_INFO.txt");
        for (std::string line; std::getline(info, line);) {
            if (line.rfind("version=", 0) == 0) {
                install.version = line.substr(8);
                while (!install.version.empty() && (install.version.back() == '\r' || install.version.back() == ' '))
                    install.version.pop_back();
            }
        }
        return install;
    }

    namespace {
        fs::path environmentPath(const wchar_t *name) {
            std::wstring value(32768, L'\0');
            const DWORD length = GetEnvironmentVariableW(name, value.data(), DWORD(value.size()));
            value.resize(length < value.size() ? length : 0);
            return fs::path(value);
        }
    }

    const std::optional<Install> &moduleInstall() {
        static const std::optional<Install> found = [] {
            std::optional<Install> install;
            fs::path mod = environmentPath(L"FLAME_MOD_FOLDER"), settings = environmentPath(L"FLAME_MOD_SETTINGS"),
                     game = environmentPath(L"FLAME_GAME_FOLDER");
            std::string version = toUtf8(environmentPath(L"FLAME_MOD_VERSION").wstring());
            if (mod.empty() || settings.empty() || game.empty()) {
                // Started by hand from <game>\flame\manager\mods\<mod>\configurator: the same folders.
                const fs::path mods = executableDir().parent_path().parent_path();
                if (lower(executableDir().filename().wstring()) != L"configurator" || lower(mods.filename().wstring()) != L"mods" ||
                    lower(mods.parent_path().filename().wstring()) != L"manager")
                    return install;
                game = mods.parent_path().parent_path().parent_path();
                mod = mods / L"aao";
                settings = game / L"flame" / L"settings" / L"aao";
                version = AAOCM_SCHEMA_VERSION;
            }
            if (!holdsConfiguration(mod / L"game" / aaoFolder)) return install;
            std::error_code error;
            fs::create_directories(settings, error);
            install.emplace();
            install->dir = settings;
            install->game = install->resources = game;
            install->defaults = mod / L"game" / aaoFolder;
            install->version = version;
            install->hasGame = holdsGame(game);
            return install;
        }();
        return found;
    }

    namespace {
        fs::path rememberedInstall() {
            std::ifstream ini(settingsPath());
            for (std::string line; std::getline(ini, line);) {
                if (!line.empty() && line.back() == '\r') line.pop_back();
                if (line.rfind("install=", 0) == 0) return fs::path(toWide(line.substr(8)));
            }
            return {};
        }
    }

    std::optional<Install> findInstall(const CommandLine &command) {
        if (!command.install.empty()) {
            const fs::path dir = fs::absolute(command.install);
            if (!looksLikeInstall(dir)) return std::nullopt;
            return describeInstall(dir, command.resources.empty() ? fs::path() : fs::absolute(command.resources));
        }
        if (moduleInstall()) return moduleInstall();
        const fs::path here = executableDir();
        for (const fs::path &dir : {here, here.parent_path()})
            if (looksLikeInstall(dir)) return describeInstall(dir, command.resources);
        const fs::path remembered = rememberedInstall();
        if (looksLikeInstall(remembered)) return describeInstall(remembered, command.resources);
        return std::nullopt;
    }

    void rememberInstall(const fs::path &dir) {
        // Only a folder the user chose is remembered; the manager inside the game folder never needs it. The other
        // lines of the file (the launch options) are kept.
        writeSettings({{"install", toUtf8(dir.wstring())}});
    }

    ProfileFiles profileFiles(const Install &install, unsigned profile) {
        const fs::path active = install.dir / aao::profiles::table[profile].file;
        return {active, install.supplied() / (stemOf(profile) + L".default.toml")};
    }

    unsigned myKeeper() {
        const int profile = aao::profiles::fromName("AAO_MyKeeper");
        return profile < 0 ? aao::profiles::count : unsigned(profile);
    }
    bool offersAdvancedAi(unsigned profile) { return profile == myKeeper(); }
    bool keepsItsStrategy(unsigned profile) { return profile < aao::profiles::count && int(profile) == aao::profiles::fromName("AAO_Hard"); }

    fs::path startFile(const Install &install) { return install.dir / (stemOf(myKeeper()) + L".start.toml"); }

    ProfileFiles legacyFiles(const fs::path &dir, unsigned profile) {
        const wchar_t *const name = aao::profiles::table[profile].legacyFile;
        if (!name) return {};
        return {dir / name, dir / (fs::path(name).stem().wstring() + L".default.toml")};
    }

    std::vector<unsigned> offeredProfiles() {
        std::vector<unsigned> profiles;
        for (unsigned i = 0; i < aao::profiles::count; ++i)
            if (aao::profiles::table[i].offered) profiles.push_back(i);
        return profiles;
    }

    std::string profileLabel(unsigned profile) {
        // The profile's name in the launcher's language: the text of the Local Keeper profile's option for the same
        // profile (launcher.local_profile.options.<NAME>, NAME the table's name without "AAO_", in capitals: NORMAL,
        // EASY, HARD, MYKEEPER), else the label of the table, which the game's lobby shows.
        std::string option = aao::profiles::table[profile].name;
        if (option.starts_with("AAO_")) option.erase(0, 4);
        for (auto &c : option) c = char(std::toupper(static_cast<unsigned char>(c)));
        const std::string key = "launcher.local_profile.options." + option;
        return lang::has(key) ? std::string(lang::text(key)) : toUtf8(aao::profiles::table[profile].label);
    }

    std::string profileIcon(unsigned profile) {
        const std::string_view name = aao::profiles::table[profile].name;
        return name == "AAO_Easy" ? "@AAO_EASY" : name == "AAO_Hard" ? "@AAO_HARD" : name == "AAO_MyKeeper" ? "@AAO_MYKEEPER" : "@AAO_APP_SMALL";
    }

    bool readFile(const fs::path &path, std::string &bytes, std::string &error) {
        std::ifstream file(path, std::ios::binary);
        if (!file) {
            error = lang::format("message.install.cannot_open", {toUtf8(path.wstring())});
            return false;
        }
        bytes.assign(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
        if (file.bad()) {
            error = lang::format("message.install.cannot_read", {toUtf8(path.wstring())});
            return false;
        }
        if (bytes.size() > 256 * 1024) {
            error = lang::text("message.install.file_too_large");
            return false;
        }
        return true;
    }

    namespace {
        // Writes a temporary file beside the target, flushes it, replaces the target in one step and reads it back.
        bool replaceFile(const fs::path &target, const std::string &bytes, std::string &error) {
            const fs::path temporary = fs::path(target).concat(L".aaocm-new");
            {
                const HANDLE file = CreateFileW(temporary.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                                                FILE_ATTRIBUTE_NORMAL, nullptr);
                if (file == INVALID_HANDLE_VALUE) {
                    const DWORD code = GetLastError(); // before anything else can change it
                    error = lang::format("message.install.cannot_create_file",
                                         {toUtf8(temporary.wstring()), std::to_string(code)});
                    return false;
                }
                DWORD written = 0;
                const bool ok = WriteFile(file, bytes.data(), DWORD(bytes.size()), &written, nullptr) &&
                                written == bytes.size() && FlushFileBuffers(file);
                const DWORD code = GetLastError();
                CloseHandle(file);
                if (!ok) {
                    DeleteFileW(temporary.c_str());
                    error = lang::format("message.install.cannot_write_file",
                                         {toUtf8(temporary.wstring()), std::to_string(code)});
                    return false;
                }
            }
            if (!MoveFileExW(temporary.c_str(), target.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
                const DWORD code = GetLastError();
                DeleteFileW(temporary.c_str());
                error = lang::format("message.install.cannot_replace_file",
                                     {toUtf8(target.wstring()), std::to_string(code)});
                return false;
            }
            std::string check;
            if (!readFile(target, check, error) || check != bytes) {
                if (error.empty()) error = lang::text("message.install.read_back_differs");
                return false;
            }
            return true;
        }
    }

    bool writeProfileFile(const Install &install, unsigned profile, const std::string &bytes, std::string &error) {
        if (profile >= aao::profiles::count) {
            error = lang::text("message.install.unknown_profile");
            return false;
        }
        const fs::path target = profileFiles(install, profile).active;
        const std::wstring name = lower(target.filename().wstring());
        // The guard: only the active file of a profile, never a supplied reference or another file of the build.
        if (name.ends_with(L".default.toml") || name.find(L"native-equivalent") != std::wstring::npos ||
            lower(fs::path(aao::profiles::table[profile].file).filename().wstring()) != name) {
            error = lang::format("message.install.refused_target", {toUtf8(target.wstring())});
            return false;
        }
        return replaceFile(target, bytes, error);
    }

    bool writeStartFile(const Install &install, const std::string &bytes, std::string &error) {
        return replaceFile(startFile(install), bytes, error);
    }
    bool removeStartFile(const Install &install, std::string &error) {
        const fs::path file = startFile(install);
        if (!isFile(file) || DeleteFileW(file.c_str())) return true;
        const DWORD code = GetLastError();
        error = lang::format("message.install.cannot_replace_file", {toUtf8(file.wstring()), std::to_string(code)});
        return false;
    }

    bool writeExportFile(const fs::path &target, const std::string &bytes, std::string &error) {
        const std::wstring name = lower(target.filename().wstring());
        bool own = name.ends_with(L".default.toml") || name.ends_with(L".start.toml") || name.find(L"native-equivalent") != std::wstring::npos;
        for (unsigned i = 0; i < aao::profiles::count; ++i) {
            own |= name == lower(aao::profiles::table[i].file);
            own |= aao::profiles::table[i].legacyFile && name == lower(aao::profiles::table[i].legacyFile);
        }
        if (!name.ends_with(L".toml") || own) {
            error = lang::format("message.export.refused_name", {toUtf8(target.filename().wstring())});
            return false;
        }
        std::error_code code;
        if (fs::exists(target, code)) {
            std::string present;
            bool settings = false;
            if (readFile(target, present, error)) {
                const ConfigDocument document = ConfigDocument::fromBytes(present);
                for (int i = 0; i < behavior::Count && !settings; ++i) settings = document.present(EntryId(i));
            }
            if (!settings) {
                error = lang::format("message.export.refused_file", {toUtf8(target.filename().wstring())});
                return false;
            }
        }
        return replaceFile(target, bytes, error);
    }

    fs::path backupDir(const Install &install) { return install.dir / backupFolder; }

    std::vector<Backup> listBackups(const Install &install, unsigned profile) {
        std::vector<Backup> backups;
        // The backups made under the file's earlier name belong to the profile too.
        std::vector<std::wstring> prefixes = {lower(stemOf(profile)) + L"."};
        if (const wchar_t *const legacy = aao::profiles::table[profile].legacyFile)
            prefixes.push_back(lower(fs::path(legacy).stem().wstring()) + L".");
        std::error_code error;
        for (const auto &entry : fs::directory_iterator(backupDir(install), error)) {
            if (!entry.is_regular_file(error)) continue;
            const std::wstring name = lower(entry.path().filename().wstring());
            std::wstring prefix = prefixes.front();
            for (const auto &one : prefixes)
                if (name.starts_with(one)) prefix = one;
            // <stem>.yyyy-mm-dd_hh-mm-ss[-n].toml
            if (!name.starts_with(prefix) || !name.ends_with(L".toml") || name.size() < prefix.size() + 19 + 5) continue;
            const std::wstring stamp = entry.path().filename().wstring().substr(prefix.size(), 19);
            if (stamp[4] != L'-' || stamp[10] != L'_') continue;
            Backup backup;
            backup.path = entry.path();
            backup.size = entry.file_size(error);
            std::wstring shown = stamp;
            shown[10] = L' ';
            shown[13] = shown[16] = L':';
            backup.stamp = toUtf8(shown);
            backups.push_back(std::move(backup));
        }
        std::sort(backups.begin(), backups.end(), [](const Backup &a, const Backup &b) {
            return a.stamp != b.stamp ? a.stamp > b.stamp : a.path.filename().wstring() > b.path.filename().wstring();
        });
        return backups;
    }

    std::optional<Backup> backupProfileFile(const Install &install, unsigned profile, std::string &error, unsigned keep) {
        const fs::path source = profileFiles(install, profile).active;
        if (!isFile(source)) return std::nullopt;
        std::error_code code;
        fs::create_directories(backupDir(install), code);
        if (code) {
            error = lang::format("message.install.cannot_create_folder",
                                 {toUtf8(backupDir(install).wstring()), code.message()});
            return std::nullopt;
        }
        SYSTEMTIME now{};
        GetLocalTime(&now);
        wchar_t stamp[32];
        swprintf(stamp, 32, L"%04u-%02u-%02u_%02u-%02u-%02u", now.wYear, now.wMonth, now.wDay, now.wHour, now.wMinute,
                 now.wSecond);
        fs::path target = backupDir(install) / (stemOf(profile) + L"." + stamp + L".toml");
        for (int n = 2; fs::exists(target, code); ++n)
            target = backupDir(install) / (stemOf(profile) + L"." + stamp + L"-" + std::to_wstring(n) + L".toml");
        if (!CopyFileW(source.c_str(), target.c_str(), TRUE)) {
            const DWORD failure = GetLastError(); // before anything else can change it
            error = lang::format("message.install.cannot_copy_backup",
                                 {toUtf8(target.wstring()), std::to_string(failure)});
            return std::nullopt;
        }
        // Keep the newest backups of this profile; older ones made by the manager are removed.
        const auto backups = listBackups(install, profile);
        for (size_t i = keep; i < backups.size(); ++i) fs::remove(backups[i].path, code);
        for (const auto &backup : listBackups(install, profile))
            if (backup.path == target) return backup;
        return Backup{target, "", 0};
    }

    fs::path checkerPath(const Install &install) {
        return (install.module() ? executableDir() : install.dir) / L"aao_config_check.exe";
    }

    CheckResult runChecker(const Install &install, const std::string &bytes) {
        CheckResult result;
        const fs::path checker = checkerPath(install);
        if (!isFile(checker)) {
            result.output = lang::text("message.install.checker_missing");
            return result;
        }
        wchar_t tempDir[MAX_PATH + 1];
        GetTempPathW(MAX_PATH + 1, tempDir);
        const fs::path temporary = fs::path(tempDir) /
            (L"aaocm-check-" + std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(GetTickCount64()) + L".toml");
        {
            std::ofstream file(temporary, std::ios::binary | std::ios::trunc);
            file.write(bytes.data(), std::streamsize(bytes.size()));
            if (!file) {
                result.output = lang::text("message.install.checker_no_temporary_copy");
                return result;
            }
        }
        SECURITY_ATTRIBUTES security{sizeof(security), nullptr, TRUE};
        HANDLE readPipe = nullptr, writePipe = nullptr;
        CreatePipe(&readPipe, &writePipe, &security, 0);
        SetHandleInformation(readPipe, HANDLE_FLAG_INHERIT, 0);
        STARTUPINFOW startup{sizeof(startup)};
        startup.dwFlags = STARTF_USESTDHANDLES;
        startup.hStdOutput = startup.hStdError = writePipe;
        startup.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
        std::wstring commandLine = L"\"" + checker.wstring() + L"\" \"" + temporary.wstring() + L"\"";
        PROCESS_INFORMATION process{};
        const BOOL started = CreateProcessW(checker.c_str(), commandLine.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW,
                                            nullptr, install.dir.c_str(), &startup, &process);
        CloseHandle(writePipe);
        if (started) {
            char buffer[4096];
            DWORD read = 0;
            while (ReadFile(readPipe, buffer, sizeof(buffer), &read, nullptr) && read) result.output.append(buffer, read);
            WaitForSingleObject(process.hProcess, 15000);
            DWORD code = DWORD(-1);
            GetExitCodeProcess(process.hProcess, &code);
            result.ran = true;
            result.exitCode = int(code);
            CloseHandle(process.hThread);
            CloseHandle(process.hProcess);
        } else {
            result.output = lang::format("message.install.checker_not_started", {std::to_string(GetLastError())});
        }
        CloseHandle(readPipe);
        std::error_code error;
        fs::remove(temporary, error);
        // The checker names the temporary copy; the user knows the file as the profile's.
        const std::string shown = toUtf8(temporary.wstring());
        const std::string edited = lang::text("message.install.checker_edited_configuration");
        for (size_t at; (at = result.output.find(shown)) != std::string::npos;)
            result.output.replace(at, shown.size(), edited);
        return result;
    }

    void openFolder(const fs::path &dir) { ShellExecuteW(nullptr, L"open", dir.c_str(), nullptr, nullptr, SW_SHOWNORMAL); }

    namespace {
        // What the user chose in an open or save dialog; empty when cancelled.
        fs::path shown(IFileDialog *dialog, void *owner, DWORD extra, const wchar_t *title) {
            fs::path chosen;
            DWORD options = 0;
            dialog->GetOptions(&options);
            dialog->SetOptions(options | FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST | extra);
            dialog->SetTitle(title);
            if (SUCCEEDED(dialog->Show(static_cast<HWND>(owner)))) {
                IShellItem *item = nullptr;
                if (SUCCEEDED(dialog->GetResult(&item))) {
                    PWSTR path = nullptr;
                    if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path))) {
                        chosen = path;
                        CoTaskMemFree(path);
                    }
                    item->Release();
                }
            }
            dialog->Release();
            return chosen;
        }

        void settingsFiles(IFileDialog *dialog) {
            const std::wstring label = toWide(lang::text("ui.file.type"));
            const COMDLG_FILTERSPEC types[] = {{label.c_str(), L"*.toml"}};
            dialog->SetFileTypes(1, types);
            dialog->SetDefaultExtension(L"toml");
        }
    }

    fs::path chooseFolder(void *owner, const wchar_t *title) {
        IFileOpenDialog *dialog = nullptr;
        if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dialog)))) return {};
        return shown(dialog, owner, FOS_PICKFOLDERS, title);
    }

    fs::path chooseSettingsFile(void *owner, const wchar_t *title) {
        IFileOpenDialog *dialog = nullptr;
        if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dialog)))) return {};
        settingsFiles(dialog);
        return shown(dialog, owner, FOS_FILEMUSTEXIST, title);
    }

    fs::path chooseExportFile(void *owner, const wchar_t *title, const std::wstring &name) {
        IFileSaveDialog *dialog = nullptr;
        if (FAILED(CoCreateInstance(CLSID_FileSaveDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dialog)))) return {};
        settingsFiles(dialog);
        dialog->SetFileName(name.c_str());
        return shown(dialog, owner, FOS_OVERWRITEPROMPT, title);
    }
}

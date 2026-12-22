// Created and maintained by GeroyAnekdotov.
// Copyright (c) 2026 GeroyAnekdotov.
#include "game_start.h"
#include "install.h"
#include "lang.h"

#include <windows.h>
#include <shellapi.h>

#include <algorithm>
#include <string_view>

namespace aaocm {
    const std::vector<std::string> &moduleVariables() {
        // src/aao_core.h and the launchers, in the order Play-DK2-AAO.cmd sets them.
        static const std::vector<std::string> names = {
            "DK2_AAO_ROOM_MODE", "DK2_AAO_AI_VS_AI", "DK2_AAO_OBSERVER", "DK2_AAO_BACKGROUND", "DK2_AAO_SILENT",
            "DK2_AAO_BEHAVIOR", "DK2_AAO_RECONSTRUCTION", "DK2_AAO_ROOM_KEEPER", "DK2_AAO_PROFILE",
            "DK2_AAO_DIAGNOSTICS_DETAIL", "DK2_AAO_LOG_PATH", "DK2_AAO_LOG_DIR", "DK2_AAO_DIAGNOSTICS_LEVEL",
            "DK2_AAO_SEED", "DK2_AAO_TEST_PROFILE", "DK2_AAO_CHEATS", "DK2_AAO_CHEAT_START", "DK2_AAO_CHEAT_KEYS"};
        return names;
    }

    namespace {
        constexpr DWORD helperWaitMs = 60000; // the instance ends as soon as the game's process exists
        constexpr const wchar_t *gameProgram = L"DKII-DX.exe";

        // This process's environment without any variable of the AAO module, then the start's values.
        std::wstring environmentBlock(const GameStart &start) {
            std::vector<std::wstring> variables;
            if (wchar_t *block = GetEnvironmentStringsW()) {
                for (const wchar_t *entry = block; *entry; entry += wcslen(entry) + 1) {
                    const std::wstring text = entry;
                    const size_t equals = text.find(L'=', 1);
                    const std::wstring name = equals == std::wstring::npos ? text : text.substr(0, equals);
                    bool module = false;
                    for (const auto &variable : moduleVariables())
                        module |= _wcsicmp(name.c_str(), toWide(variable).c_str()) == 0;
                    if (!module) variables.push_back(text);
                }
                FreeEnvironmentStringsW(block);
            }
            for (const auto &[name, value] : start.environment)
                if (!value.empty()) variables.push_back(toWide(name) + L"=" + toWide(value));
            // CreateProcess wants the block sorted by name, case-insensitively.
            std::sort(variables.begin(), variables.end(), [](const std::wstring &a, const std::wstring &b) {
                return _wcsicmp(a.substr(0, a.find(L'=', 1)).c_str(), b.substr(0, b.find(L'=', 1)).c_str()) < 0;
            });
            std::wstring block;
            for (const auto &variable : variables) block += variable + L'\0';
            return block + L'\0';
        }

        DWORD startDirect(const GameStart &start) {
            std::wstring block = environmentBlock(start), commandLine = start.commandLine;
            STARTUPINFOW startup{sizeof(startup)};
            PROCESS_INFORMATION process{};
            const DWORD flags = CREATE_UNICODE_ENVIRONMENT | (start.belowNormal ? BELOW_NORMAL_PRIORITY_CLASS : 0);
            if (!CreateProcessW(start.program.c_str(), commandLine.data(), nullptr, nullptr, FALSE, flags, block.data(),
                                start.folder.c_str(), &startup, &process)) {
                const DWORD error = GetLastError();
                return error ? error : ERROR_GEN_FAILURE;
            }
            CloseHandle(process.hThread);
            CloseHandle(process.hProcess);
            return 0;
        }

        DWORD startElevated(const GameStart &start) {
            wchar_t self[MAX_PATH * 4]{};
            const DWORD size = GetModuleFileNameW(nullptr, self, DWORD(std::size(self)));
            if (!size || size >= std::size(self)) return ERROR_FILE_NOT_FOUND;
            const std::wstring arguments = elevatedArguments(start);
            SHELLEXECUTEINFOW info{sizeof(info)};
            info.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_NOASYNC | SEE_MASK_FLAG_NO_UI;
            info.hwnd = GetActiveWindow();
            info.lpVerb = L"runas";
            info.lpFile = self;
            info.lpParameters = arguments.c_str();
            info.lpDirectory = start.folder.c_str();
            info.nShow = SW_SHOWNORMAL;
            if (!ShellExecuteExW(&info)) {
                const DWORD error = GetLastError();
                return error ? error : ERROR_GEN_FAILURE;
            }
            if (!info.hProcess) return 0;
            DWORD code = 0;
            if (WaitForSingleObject(info.hProcess, helperWaitMs) == WAIT_OBJECT_0) GetExitCodeProcess(info.hProcess, &code);
            CloseHandle(info.hProcess);
            return code;
        }

        // One argument, quoted so that CommandLineToArgvW reads it back unchanged.
        std::wstring quoted(const std::wstring &text) {
            std::wstring result = L"\"";
            size_t slashes = 0;
            for (const wchar_t c : text) {
                if (c == L'\\') {
                    ++slashes;
                    continue;
                }
                result.append(c == L'"' ? slashes * 2 + 1 : slashes, L'\\');
                slashes = 0;
                result += c;
            }
            result.append(slashes * 2, L'\\');
            return result + L"\"";
        }
    }

    GameStarter windowsStarter() { return {startDirect, startElevated}; }

    unsigned long startProcess(const GameStart &start, const GameStarter &starter) {
        const unsigned long error = starter.direct(start);
        return error == ERROR_ELEVATION_REQUIRED ? starter.elevated(start) : error;
    }

    std::string startFailureMessage(unsigned long error) {
        return error == ERROR_CANCELLED ? std::string(lang::text("message.launch.permission_declined"))
                                        : lang::format("message.launch.not_started", {std::to_string(error)});
    }

    std::wstring elevatedArguments(const GameStart &start) {
        std::wstring text = elevatedOption;
        text += L" --program " + quoted(start.program.wstring()) + L" --folder " + quoted(start.folder.wstring()) +
            L" --command-line " + quoted(start.commandLine);
        if (start.belowNormal) text += L" --below-normal";
        for (const auto &[name, value] : start.environment)
            if (!value.empty()) text += L" --variable " + quoted(toWide(name) + L"=" + toWide(value));
        return text;
    }

    bool parseElevatedArguments(int argc, const wchar_t *const *argv, GameStart &start) {
        start = {};
        if (argc < 2 || std::wstring_view(argv[1]) != elevatedOption) return false;
        for (int i = 2; i < argc; ++i) {
            const std::wstring option = argv[i];
            if (option == L"--below-normal") {
                start.belowNormal = true;
                continue;
            }
            if (i + 1 >= argc) return false;
            const std::wstring value = argv[++i];
            if (option == L"--program") start.program = value;
            else if (option == L"--folder") start.folder = value;
            else if (option == L"--command-line") start.commandLine = value;
            else if (option == L"--variable") {
                const size_t equals = value.find(L'=');
                if (equals == std::wstring::npos) return false;
                const std::string name = toUtf8(value.substr(0, equals));
                const auto &known = moduleVariables();
                if (std::find(known.begin(), known.end(), name) == known.end()) return false;
                start.environment.emplace_back(name, toUtf8(value.substr(equals + 1)));
            } else {
                return false;
            }
        }
        return start.program.is_absolute() && _wcsicmp(start.program.filename().c_str(), gameProgram) == 0 &&
            start.program.parent_path() == start.folder &&
            start.commandLine.starts_with(L"\"" + start.program.wstring() + L"\"");
    }

    unsigned long runElevatedStart(int argc, const wchar_t *const *argv) {
        GameStart start;
        return parseElevatedArguments(argc, argv, start) ? startDirect(start) : ERROR_INVALID_PARAMETER;
    }
}

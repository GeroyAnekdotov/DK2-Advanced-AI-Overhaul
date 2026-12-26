// Created and maintained by GeroyAnekdotov.
// Copyright (c) 2026 GeroyAnekdotov.
//
// How the module "aao" starts when the game is not started by AAO's launcher.
//
// AAO takes its start options from the environment (DK2_AAO_*), which its launcher sets for the game. The Mod Manager's
// "Start game", or a double click on DKII-DX.exe, sets nothing. Then the module takes them from
// <game>\flame\settings\aao\AAO_Start.txt, which the launcher keeps up to date as the configurator of the mod
// (writeModuleStart in launcher.cpp), and without that file it starts normal play, as the launcher would.
//

#include <windows.h>

#include <cstdio>
#include <cwchar>
#include <string>

#include "services.h"

namespace {

    // The options the file may set. Everything else in it is passed over.
    const wchar_t *const kNames[] = {
        L"DK2_AAO_ROOM_MODE", L"DK2_AAO_AI_VS_AI", L"DK2_AAO_OBSERVER", L"DK2_AAO_BACKGROUND", L"DK2_AAO_BEHAVIOR",
        L"DK2_AAO_RECONSTRUCTION", L"DK2_AAO_ROOM_KEEPER", L"DK2_AAO_PROFILE", L"DK2_AAO_DIAGNOSTICS_DETAIL",
        L"DK2_AAO_DIAGNOSTICS_LEVEL", L"DK2_AAO_SEED", L"DK2_AAO_TEST_PROFILE", L"DK2_AAO_CHEATS", L"DK2_AAO_CHEAT_START",
        L"DK2_AAO_CHEAT_KEYS",
    };

    bool present(const wchar_t *name) { return GetEnvironmentVariableW(name, nullptr, 0) != 0; }
    void setIfMissing(const wchar_t *name, const std::wstring &value) {
        if(!value.empty() && !present(name)) SetEnvironmentVariableW(name, value.c_str());
    }

}

void services::startOptions() {
    if(present(L"DK2_AAO_TEST_PROFILE")) return;  // AAO's launcher has started the game and has set everything
    wchar_t path[MAX_PATH * 4];
    const DWORD length = GetModuleFileNameW(nullptr, path, DWORD(std::size(path)));
    if(!length || length >= std::size(path)) return;
    std::wstring game(path, length);
    game.resize(game.find_last_of(L"\\/") + 1);
    const std::wstring settings = game + L"flame\\settings\\aao\\";

    if(FILE *file = _wfopen((settings + L"AAO_Start.txt").c_str(), L"rb")) {
        char bytes[1024];
        while(fgets(bytes, sizeof(bytes), file)) {
            wchar_t line[1024];
            if(!MultiByteToWideChar(CP_UTF8, 0, bytes, -1, line, int(std::size(line)))) continue;
            std::wstring text(line);
            while(!text.empty() && (text.back() == L'\n' || text.back() == L'\r')) text.pop_back();
            const size_t equals = text.find(L'=');
            if(equals == std::wstring::npos) continue;
            const std::wstring name = text.substr(0, equals);
            std::wstring value = text.substr(equals + 1);
            for(const wchar_t *known : kNames) {
                if(name != known) continue;
                if(name == L"DK2_AAO_BEHAVIOR" && !value.empty() && value.find(L':') == std::wstring::npos) value = game + value;
                setIfMissing(known, value);
            }
        }
        fclose(file);
    } else {
        setIfMissing(L"DK2_AAO_SEED", L"RANDOM");  // a new random state for every new Skirmish, as in the launcher's normal play
    }
    setIfMissing(L"DK2_AAO_LOG_DIR", settings + L"logs\\sessions");
}

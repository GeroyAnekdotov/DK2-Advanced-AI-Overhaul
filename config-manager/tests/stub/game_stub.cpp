// Created and maintained by GeroyAnekdotov.
// Copyright (c) 2026 GeroyAnekdotov.
//
// A stand-in for DKII-DX.exe in the launcher's tests: writes how it was started into started.txt beside itself (the
// command line, the working directory, the priority class and every DK2_AAO_ variable, UTF-16) and ends. Built twice; the
// second program (aaocm_game_stub_admin.exe) asks for administrator rights in its manifest, so that Windows answers the
// launcher's CreateProcess with the real error 740. It is never run as administrator.
#include <windows.h>

#include <string>

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    wchar_t path[2048]{}, folder[2048]{};
    GetModuleFileNameW(nullptr, path, 2048);
    GetCurrentDirectoryW(2048, folder);
    std::wstring text = std::wstring(L"command=") + GetCommandLineW() + L"\nfolder=" + folder + L"\npriority=" +
        std::to_wstring(GetPriorityClass(GetCurrentProcess())) + L"\n";
    if (wchar_t *block = GetEnvironmentStringsW()) {
        for (const wchar_t *entry = block; *entry; entry += wcslen(entry) + 1)
            if (_wcsnicmp(entry, L"DK2_AAO_", 8) == 0) text += std::wstring(entry) + L"\n";
        FreeEnvironmentStringsW(block);
    }
    std::wstring file = path;
    file = file.substr(0, file.find_last_of(L'\\') + 1) + L"started";
    const HANDLE out = CreateFileW((file + L".new").c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
    if (out == INVALID_HANDLE_VALUE) return 1;
    DWORD written = 0;
    WriteFile(out, text.data(), DWORD(text.size() * sizeof(wchar_t)), &written, nullptr);
    CloseHandle(out);
    return MoveFileExW((file + L".new").c_str(), (file + L".txt").c_str(), MOVEFILE_REPLACE_EXISTING) ? 0 : 1;
}

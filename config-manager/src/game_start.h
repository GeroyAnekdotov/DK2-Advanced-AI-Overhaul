// Created and maintained by GeroyAnekdotov.
// Copyright (c) 2026 GeroyAnekdotov.
#pragma once

// Starting the game's process.
//
// Normally the launcher starts DKII-DX.exe itself. Where Windows runs the game only as administrator (the "Run this
// program as an administrator" compatibility setting of DKII-DX.exe, or a system policy), CreateProcess answers
// ERROR_ELEVATION_REQUIRED (740). Then, and only then, the start is asked for again through the standard Windows
// permission dialog (UAC). The launcher itself stays without administrator rights.
//
// A program started through UAC does not get the environment of the program that asked for it, and the settings of one
// start travel in the environment (DK2_AAO_*). So the dialog is asked for a second, short-lived instance of this
// program (--start-elevated), which gets the whole start on its command line, sets those variables, starts the game with
// the same command line and working directory, and ends. It has no window, starts no program but DKII-DX.exe and sets no
// variable but the module's own. Nothing passes through a file, which another program could change while the dialog is up.

#include <filesystem>
#include <functional>
#include <string>
#include <utility>
#include <vector>

namespace aaocm {
    namespace fs = std::filesystem;

    struct GameStart {
        fs::path program;          // <game>\DKII-DX.exe
        fs::path folder;           // the working directory
        std::wstring commandLine;  // the whole command line, the quoted program first
        std::vector<std::pair<std::string, std::string>> environment; // the module's variables; an empty value: not set
        bool belowNormal = false;  // the process priority class
        bool operator==(const GameStart &) const = default;
    };

    // The variables the AAO module reads: each is set or removed for the game, never inherited.
    const std::vector<std::string> &moduleVariables();

    // The two ways to start; each returns 0 or the Windows error code. Replaced by the tests.
    struct GameStarter {
        std::function<unsigned long(const GameStart &)> direct;
        std::function<unsigned long(const GameStart &)> elevated;
    };
    GameStarter windowsStarter();

    // direct, and elevated only when direct answers ERROR_ELEVATION_REQUIRED. 0, or the error code of the last way tried;
    // ERROR_CANCELLED: the player declined the permission dialog.
    unsigned long startProcess(const GameStart &start, const GameStarter &starter);
    // What the player reads for an error code of startProcess.
    std::string startFailureMessage(unsigned long error);

    // The command line of the --start-elevated instance (without its program), and what that instance reads from its
    // arguments. False: not a start this program would ask for (another program or folder, a foreign variable).
    std::wstring elevatedArguments(const GameStart &start);
    bool parseElevatedArguments(int argc, const wchar_t *const *argv, GameStart &start);
    inline constexpr const wchar_t *elevatedOption = L"--start-elevated";
    // The whole --start-elevated instance: 0 when the game was started, else the Windows error code.
    unsigned long runElevatedStart(int argc, const wchar_t *const *argv);
}

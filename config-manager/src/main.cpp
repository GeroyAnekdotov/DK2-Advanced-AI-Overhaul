// Created and maintained by GeroyAnekdotov.
// Copyright (c) 2026 GeroyAnekdotov.
// Advanced AI Overhaul - Dungeon Keeper II Configuration & Launcher (the AAO Configuration Manager): the window, the
// Direct3D 9 device and the frame loop.
//
// Command line (all optional):
//   --install <folder>     the game folder whose configuration is edited (default: the manager's folder or its parent,
//                          then the folder chosen last)
//   --resources <folder>   the folder whose Data\EngineTextures.WAD gives the pictures (default: the game folder)
//   --local-art <folder>   (repeatable) a folder searched first for the local original pictures: the DK2 World
//                          Editor's icons and the neutral creatures' level marker (local_art.h)
//   --profile <name>       the keeper profile to open (default: the first one the game offers)
//   --page <name>          the page to open: launch (the default), general, economy, rooms, expansion, creatures,
//                          training, military, defence, magic, prisoners, advanced, cheats
//   --cheat <name>         ask the running game to apply an original cheat (gold, reveal, level, rooms, traps, spells,
//                          win, mana) and exit; the game must have been started with Cheats & Sandbox on
//   --search <text>        open with this search
//   --width <px> --height <px> --scale <factor>   the window's client size and DPI scale
//   --screenshot <file.png> draw a few frames in a hidden window, save the picture and exit (for documentation and
//                          automated checks; nothing is written to the configuration)
//   --self-check           load and check the configuration without a window; exit code 0 valid, 1 invalid, 2 none,
//                          3 a --set option names no entry
//   --set <section.key=value>  (test option, repeatable) change an entry as the controls do; the value is TOML text
//   --save                 (test option, with --self-check) save through the normal path: problems, the game's
//                          checker, the backup, the atomic replace; exit code 0 saved, 1 refused
//   --settings <file>      AAO_ConfigManager.ini elsewhere than beside the manager (the remembered game folder,
//                          Developer options, the launch options)
//   --launch-plan <file>   (test option) write what Launch game would start with the remembered options
//                          and start nothing; exit code 0 nothing missing, 2 a file missing or no game found
//   --ui-test <report>     (test option) drive the controls in a hidden window as a user does, check the results,
//                          write the report; exit code 0 every check passed, 1 not. It saves the configuration and
//                          asks the launcher what a start would do; it never starts the game. For a sandbox copy only.
//   --simulate-d3d-failures <count>[:<hresult>]  (test option) the first <count> attempts to start the Direct3D 9
//                          device fail with <hresult> (hexadecimal, default D3DERR_NOTAVAILABLE) without calling Direct3D
//
// Exit code of --screenshot and --ui-test: 4 when the Direct3D 9 device could not be started (no message is shown).
// Every start of the device, with its parameters and HRESULTs, is written to AAO_Launcher.log beside
// AAO_ConfigManager.ini (device_startup.h).

#include "game_start.h"
#include "app_version.h"
#include "device_startup.h"
#include "install.h"
#include "lang.h"
#include "launcher.h"
#include "resources.h"
#include "textures.h"
#include "theme.h"
#include "ui.h"
#include "widgets.h"

#include "imgui.h"
#include "imgui_impl_dx9.h"
#include "imgui_impl_win32.h"
#include "lodepng.h"

#include <windows.h>
#include <d3d9.h>
#include <dwmapi.h>
#include <objbase.h>
#include <shellapi.h>
#include <tlhelp32.h>

#include <cstdarg>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <functional>
#include <string>
#include <string_view>

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

namespace {
    // A UTF-8 text of the language file as the UTF-16 text Windows wants.
    std::wstring wide(const char *text) {
        const int length = MultiByteToWideChar(CP_UTF8, 0, text, -1, nullptr, 0);
        std::wstring out(length > 0 ? size_t(length - 1) : 0, L'\0');
        if (length > 1) MultiByteToWideChar(CP_UTF8, 0, text, -1, out.data(), length);
        return out;
    }

    IDirect3D9 *direct3d = nullptr;
    IDirect3DDevice9 *device = nullptr;
    D3DPRESENT_PARAMETERS presentation{};
    bool deviceLost = false;    // Present failed or a simulated loss: ask TestCooperativeLevel before drawing
    bool resetPending = false;  // a resize, or the last Reset failed: the device needs a successful Reset
    bool rendererReady = false; // ImGui's Direct3D backend is initialized on the current device
    // Recovery of the running device (device_startup.h): failed Resets, the next allowed Reset, the start of the current
    // loss, the recovery lines written to the log.
    aaocm::device::ResetFailures resetFailures;
    HRESULT lastResetError = D3D_OK;
    ULONGLONG nextResetAt = 0, lostSince = 0;
    int recoveryLogLines = 0;
    // --simulate-device-loss: what is still to be simulated.
    struct {
        bool active = false, triggered = false;
        int lostPolls = 0, resetFailures = 0, recreateFailures = 0;
        HRESULT resetError = D3DERR_INVALIDCALL, recreateError = D3DERR_NOTAVAILABLE;
        bool held = false;
    } simulation;
    UINT resizeWidth = 0, resizeHeight = 0;
    float pendingScale = 0;
    aaocm::App *app = nullptr;
    bool offscreen = false; // --screenshot, --ui-test: a hidden window of any size

    // -------------------------------------------------------------------------------------------------------------
    // The launcher's log, AAO_Launcher.log beside AAO_ConfigManager.ini (the folder the launcher already writes): the
    // start of the Direct3D 9 device with every parameter and HRESULT, and failed device resets. Appended; at 256 KB
    // the file becomes AAO_Launcher.log.old (one generation). A write that fails is ignored: the log never stops the
    // launcher.
    std::filesystem::path launcherLogPath() { return aaocm::settingsPath().parent_path() / L"AAO_Launcher.log"; }

    void writeLauncherLog(const std::string &text) {
        std::error_code error;
        const auto path = launcherLogPath();
        if (std::filesystem::file_size(path, error) > 256 * 1024 && !error) {
            auto old = path;
            old += L".old";
            std::filesystem::rename(path, old, error);
        }
        std::ofstream file(path, std::ios::binary | std::ios::app);
        file << text;
    }

    std::string utcNow() {
        SYSTEMTIME now{};
        GetSystemTime(&now);
        char text[32];
        std::snprintf(text, sizeof(text), "%04u-%02u-%02uT%02u:%02u:%02u.%03uZ", now.wYear, now.wMonth, now.wDay,
                      now.wHour, now.wMinute, now.wSecond, now.wMilliseconds);
        return text;
    }

    std::string printText(const char *pattern, ...) {
        char text[1024];
        va_list arguments;
        va_start(arguments, pattern);
        std::vsnprintf(text, sizeof(text), pattern, arguments);
        va_end(arguments);
        return text;
    }

    const char *formatName(D3DFORMAT value) {
        switch (value) {
        case D3DFMT_UNKNOWN: return "UNKNOWN";
        case D3DFMT_X8R8G8B8: return "X8R8G8B8";
        case D3DFMT_A8R8G8B8: return "A8R8G8B8";
        case D3DFMT_R5G6B5: return "R5G6B5";
        case D3DFMT_X1R5G5B5: return "X1R5G5B5";
        case D3DFMT_A2R10G10B10: return "A2R10G10B10";
        case D3DFMT_D16: return "D16";
        case D3DFMT_D24S8: return "D24S8";
        case D3DFMT_D24X8: return "D24X8";
        default: return "other";
        }
    }

    // A running copy of the game (its exclusive full screen is the most likely holder of the display).
    bool gameRunning() {
        HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
        if (snapshot == INVALID_HANDLE_VALUE) return false;
        PROCESSENTRY32W entry{sizeof(entry)};
        bool found = false;
        for (BOOL more = Process32FirstW(snapshot, &entry); more && !found; more = Process32NextW(snapshot, &entry))
            found = _wcsicmp(entry.szExeFile, L"DKII-DX.exe") == 0 || _wcsicmp(entry.szExeFile, L"DKII.EXE") == 0;
        CloseHandle(snapshot);
        return found;
    }

    // The input desktop cannot be opened while the session is locked or the secure desktop (UAC) is shown.
    bool inputDesktopAvailable() {
        HDESK desktop = OpenInputDesktop(0, FALSE, DESKTOP_READOBJECTS);
        if (!desktop) return false;
        CloseDesktop(desktop);
        return true;
    }

    // Waits `milliseconds`, handling the window's messages meanwhile. A WM_QUIT is posted again for the frame loop.
    void waitHandlingMessages(DWORD milliseconds) {
        const ULONGLONG end = GetTickCount64() + milliseconds;
        for (ULONGLONG now = GetTickCount64(); now < end; now = GetTickCount64()) {
            MsgWaitForMultipleObjects(0, nullptr, FALSE, DWORD(end - now), QS_ALLINPUT);
            MSG message;
            while (PeekMessageW(&message, nullptr, 0U, 0U, PM_REMOVE)) {
                if (message.message == WM_QUIT) {
                    PostQuitMessage(int(message.wParam));
                    return;
                }
                TranslateMessage(&message);
                DispatchMessageW(&message);
            }
        }
    }

    bool displayHeld() { return simulation.held || aaocm::device::displayHeld(gameRunning(), inputDesktopAvailable()); }

    // One line of device recovery in the log, within device::maxRecoveryLogLines per run.
    void recoveryLog(const std::string &text) {
        if (recoveryLogLines > aaocm::device::maxRecoveryLogLines) return;
        ++recoveryLogLines;
        std::string line = utcNow() + " " + text + "\n";
        if (recoveryLogLines > aaocm::device::maxRecoveryLogLines)
            line = utcNow() + " further device recovery messages of this run are not logged\n";
        writeLauncherLog(line);
    }

    struct DeviceStart {
        bool created = false;
        HRESULT result = D3D_OK; // the last failure
        int attempts = 0;
    };

    // One attempt: a new IDirect3D9 and the device, with hardware and then software vertex processing and the same
    // presentation parameters as before the retry was added (2026-12-21). Every call and its HRESULT go to `log`. `simulated`: the device calls
    // are replaced by a failure with `simulatedError` (--simulate-d3d-failures).
    HRESULT createDeviceOnce(HWND window, bool simulated, HRESULT simulatedError, std::string &log, bool &transient) {
        transient = false;
        direct3d = Direct3DCreate9(D3D_SDK_VERSION);
        if (!direct3d) {
            log += printText("    Direct3DCreate9(D3D_SDK_VERSION=%u) returned no interface\n", unsigned(D3D_SDK_VERSION));
            transient = true;
            return aaocm::device::noInterface;
        }
        D3DADAPTER_IDENTIFIER9 adapter{};
        const HRESULT identified = direct3d->GetAdapterIdentifier(D3DADAPTER_DEFAULT, 0, &adapter);
        D3DDISPLAYMODE mode{};
        const HRESULT moded = direct3d->GetAdapterDisplayMode(D3DADAPTER_DEFAULT, &mode);
        log += printText("    Direct3DCreate9(D3D_SDK_VERSION=%u): adapters %u; adapter 0 ", unsigned(D3D_SDK_VERSION),
                      direct3d->GetAdapterCount());
        if (SUCCEEDED(identified))
            log += printText("\"%s\" driver %u.%u.%u.%u vendor 0x%04lX device 0x%04lX", adapter.Description,
                          unsigned(HIWORD(adapter.DriverVersion.HighPart)), unsigned(LOWORD(adapter.DriverVersion.HighPart)),
                          unsigned(HIWORD(adapter.DriverVersion.LowPart)), unsigned(LOWORD(adapter.DriverVersion.LowPart)),
                          adapter.VendorId, adapter.DeviceId);
        else
            log += "identifier " + aaocm::device::describe(identified);
        if (SUCCEEDED(moded))
            log += printText("; display %ux%u %u Hz %s (%d)\n", mode.Width, mode.Height, mode.RefreshRate,
                          formatName(mode.Format), int(mode.Format));
        else
            log += "; display mode " + aaocm::device::describe(moded) + "\n";

        HRESULT result = D3D_OK;
        for (DWORD processing : {DWORD(D3DCREATE_HARDWARE_VERTEXPROCESSING), DWORD(D3DCREATE_SOFTWARE_VERTEXPROCESSING)}) {
            presentation = {};
            presentation.Windowed = TRUE;
            presentation.SwapEffect = D3DSWAPEFFECT_DISCARD;
            presentation.BackBufferFormat = D3DFMT_UNKNOWN;
            presentation.EnableAutoDepthStencil = TRUE;
            presentation.AutoDepthStencilFormat = D3DFMT_D16;
            presentation.PresentationInterval = D3DPRESENT_INTERVAL_ONE;
            log += printText("    CreateDevice(adapter %u, HAL, window 0x%p, %s (0x%lX); BackBuffer %ux%u %s count %u, "
                          "Windowed %d, SwapEffect DISCARD, AutoDepthStencil %d %s, PresentationInterval ONE, Flags 0x%lX)",
                          unsigned(D3DADAPTER_DEFAULT), static_cast<void *>(window),
                          processing == D3DCREATE_HARDWARE_VERTEXPROCESSING ? "HARDWARE_VERTEXPROCESSING"
                                                                            : "SOFTWARE_VERTEXPROCESSING",
                          processing, presentation.BackBufferWidth, presentation.BackBufferHeight,
                          formatName(presentation.BackBufferFormat), presentation.BackBufferCount,
                          int(presentation.Windowed), int(presentation.EnableAutoDepthStencil),
                          formatName(presentation.AutoDepthStencilFormat), presentation.Flags);
            result = simulated ? simulatedError
                               : direct3d->CreateDevice(D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, window, processing,
                                                        &presentation, &device);
            log += " -> " + aaocm::device::describe(result) + (simulated ? " [simulated]" : "") + "\n";
            if (SUCCEEDED(result) && device) {
                log += printText("    device: back buffer %ux%u %s (%d)\n", presentation.BackBufferWidth,
                              presentation.BackBufferHeight, formatName(presentation.BackBufferFormat),
                              int(presentation.BackBufferFormat));
                return result;
            }
            if (SUCCEEDED(result)) result = E_POINTER; // success without a device: never seen, never accepted
            if (aaocm::device::transient(result)) transient = true;
        }
        return result;
    }

    void releaseDevice() {
        if (device) device->Release();
        if (direct3d) direct3d->Release();
        device = nullptr;
        direct3d = nullptr;
    }

    // Up to `attempts` attempts (device::maxAttempts at the start), each from a new IDirect3D9, with growing waits
    // between them, for as long as the failures are transient (device_startup.h). The whole round goes to the
    // launcher's log at once, unless `quiet` (the repeated single attempts while the display is held: their caller logs
    // a change of the HRESULT). `simulate(attempt, error)`: whether the attempt is a simulated failure, and its code.
    DeviceStart createDevice(HWND window, const char *purpose, int round, int attempts, bool quiet,
                             const std::function<bool(int, HRESULT &)> &simulate) {
        DeviceStart start;
        RECT client{};
        GetClientRect(window, &client);
        std::string log = printText("%s Direct3D 9 %s, round %d (AAO Configuration & Launcher %s, process %lu)\n",
                                 utcNow().c_str(), purpose, round, AAOCM_SCHEMA_VERSION, GetCurrentProcessId());
        log += printText("  window: client %ldx%ld, visible %d, DPI scale %.2f, offscreen %d; session: remote %d, input "
                      "desktop available %d; game running %d\n",
                      client.right - client.left, client.bottom - client.top, IsWindowVisible(window) ? 1 : 0,
                      aaocm::ui::scale(), offscreen ? 1 : 0, GetSystemMetrics(SM_REMOTESESSION) ? 1 : 0,
                      inputDesktopAvailable() ? 1 : 0, gameRunning() ? 1 : 0);
        const auto writeLog = [&] {
            if (!quiet) writeLauncherLog(log);
        };
        while (start.attempts < attempts) {
            ++start.attempts;
            log += printText("  attempt %d/%d\n", start.attempts, attempts);
            bool transient = false;
            HRESULT simulatedError = D3DERR_NOTAVAILABLE;
            const bool simulated = simulate && simulate(start.attempts, simulatedError);
            const HRESULT result = createDeviceOnce(window, simulated, simulatedError, log, transient);
            if (SUCCEEDED(result) && device) {
                start.created = true;
                start.result = D3D_OK;
                log += printText("  result: device created on attempt %d\n", start.attempts);
                writeLauncherLog(log);
                return start;
            }
            start.result = result;
            releaseDevice();
            if (!transient) {
                log += "  result: " + aaocm::device::describe(result) + " is not transient; no further attempt\n";
                writeLog();
                return start;
            }
            if (start.attempts < attempts) {
                const unsigned delay = aaocm::device::retryDelayMs(start.attempts);
                log += printText("    transient failure; waiting %u ms\n", delay);
                waitHandlingMessages(delay);
            }
        }
        log += "  result: " + aaocm::device::describe(start.result) + " after " + std::to_string(start.attempts) +
               " attempts; giving up\n";
        writeLog();
        return start;
    }

    // One Reset (a resize, a lost device). ImGui's device objects are released before and made again after a success.
    // With --simulate-device-loss the first Resets fail with the simulated code without calling Direct3D.
    HRESULT resetDevice() {
        ImGui_ImplDX9_InvalidateDeviceObjects();
        HRESULT result;
        if (simulation.resetFailures > 0) {
            --simulation.resetFailures;
            result = simulation.resetError;
        } else {
            result = device->Reset(&presentation);
        }
        if (FAILED(result)) {
            resetPending = true;
            return result;
        }
        resetPending = false;
        simulation.active = false; // a successful Reset ends a simulated loss
        ImGui_ImplDX9_CreateDeviceObjects();
        return result;
    }

    std::string presentationText() {
        return printText("BackBuffer %ux%u %s, Windowed %d", presentation.BackBufferWidth, presentation.BackBufferHeight,
                         formatName(presentation.BackBufferFormat), int(presentation.Windowed));
    }

    // The failure message (the start, and a device that could not be created again); Retry or Cancel. `unsaved`: the
    // configuration has unsaved changes, which closing loses.
    bool askRetry(HWND window, const char *key, const DeviceStart &start, bool unsaved) {
        std::string message = std::string(aaocm::lang::text(key)) + "\n\n" +
                              aaocm::lang::format("ui.window.no_direct3d_detail",
                                                  {aaocm::device::describe(start.result), std::to_string(start.attempts),
                                                   aaocm::toUtf8(launcherLogPath().wstring())});
        if (unsaved) message += "\n\n" + std::string(aaocm::lang::text("ui.window.device_unsaved"));
        const int answer = MessageBoxW(window, wide(message.c_str()).c_str(),
                                       wide(aaocm::lang::text("ui.window.caption")).c_str(),
                                       MB_ICONERROR | MB_RETRYCANCEL);
        writeLauncherLog(utcNow() + (answer == IDRETRY ? " the user chose Retry\n" : " the user closed the launcher\n"));
        return answer == IDRETRY;
    }

    // Gives up the current device and creates a new one, as at the start (device_startup.h, situation 3). Returns 0
    // with a working device and ImGui's backend on it, or the exit code: 4 for a hidden test window, 1 when the user
    // closed the launcher.
    int recreateDevice(HWND window, aaocm::App &manager, const std::string &reason) {
        recoveryLog("the device is given up (" + reason + "); creating it again");
        aaocm::textures().release(); // the pictures belong to the old device; attach() reads them again
        if (rendererReady) ImGui_ImplDX9_Shutdown();
        rendererReady = false;
        releaseDevice();
        resetPending = false;
        const auto simulateRecreate = [](int, HRESULT &error) {
            if (simulation.recreateFailures <= 0) return false;
            --simulation.recreateFailures;
            error = simulation.recreateError;
            return true;
        };
        for (int round = 1;; ++round) {
            DeviceStart start = createDevice(window, "re-creation", round, aaocm::device::maxAttempts, false, simulateRecreate);
            // While the game (or the system) holds the display, a transient failure is a temporary loss: one quiet
            // attempt every heldRetryMs, without limit, logging only a change of the HRESULT.
            if (!start.created && aaocm::device::transient(start.result) && displayHeld()) {
                recoveryLog("the display is held by the game or the system; one attempt every " +
                            std::to_string(aaocm::device::heldRetryMs) + " ms");
                const ULONGLONG since = GetTickCount64();
                HRESULT last = start.result;
                int tries = 0;
                while (!start.created && aaocm::device::transient(start.result) && displayHeld()) {
                    waitHandlingMessages(aaocm::device::heldRetryMs);
                    // Closed meanwhile with nothing unsaved: no device; the frame loop sees quit() and ends normally.
                    if (manager.quit()) return 0;
                    start = createDevice(window, "re-creation (display held)", round, 1, true, simulateRecreate);
                    ++tries;
                    if (!start.created && start.result != last) {
                        recoveryLog("re-creation while the display is held -> " + aaocm::device::describe(start.result));
                        last = start.result;
                    }
                }
                if (start.created)
                    recoveryLog(printText("device created again after %llu s of waiting (%d attempts)",
                                          (GetTickCount64() - since) / 1000, tries));
            }
            if (start.created) break;
            if (offscreen) return 4;
            if (!askRetry(window, "ui.window.device_failed", start, manager.unsavedChanges())) return 1;
        }
        ImGui_ImplDX9_Init(device);
        rendererReady = true;
        manager.attach(window, device);
        resetFailures.succeeded();
        lastResetError = D3D_OK;
        deviceLost = false;
        lostSince = 0;
        nextResetAt = 0;
        simulation.active = false;
        return 0;
    }

    // Before a frame: brings a lost, resized or broken device back (device_startup.h). Returns true when the frame can
    // be drawn; false when it is skipped (the loop handles messages and comes back); `exitCode` is set when the
    // launcher has to close.
    bool deviceReady(HWND window, aaocm::App &manager, int &exitCode) {
        namespace D = aaocm::device;
        if (!deviceLost && !resetPending) return true;
        HRESULT state;
        if (simulation.active && simulation.lostPolls > 0) {
            --simulation.lostPolls;
            state = D3DERR_DEVICELOST;
        } else if (simulation.active) {
            state = D3DERR_DEVICENOTRESET;
        } else {
            state = device->TestCooperativeLevel();
        }
        const ULONGLONG now = GetTickCount64();
        switch (D::afterCooperativeLevel(state, resetPending)) {
        case D::Next::WaitLost:
            // Situation 1: temporary loss (the game in full screen, a locked session). No Reset, nothing counted.
            if (!lostSince) {
                lostSince = now;
                recoveryLog(printText("device lost (game running %d, input desktop available %d); waiting",
                                      gameRunning() ? 1 : 0, inputDesktopAvailable() ? 1 : 0));
            }
            waitHandlingMessages(D::lostPollMs);
            return false;
        case D::Next::Draw:
            break;
        case D::Next::Reset: {
            if (now < nextResetAt) {
                waitHandlingMessages(DWORD((std::min)(nextResetAt - now, ULONGLONG(D::lostPollMs))));
                return false;
            }
            const HRESULT result = resetDevice();
            if (FAILED(result)) {
                // Situation 2: a failing Reset; logged at its first failure and at every change of its code.
                const bool recreate = resetFailures.failed(result);
                if (resetFailures.inARow == 1 || result != lastResetError)
                    recoveryLog("Reset(" + presentationText() + ") -> " + D::describe(result) +
                                printText(" (failed Resets in a row %d, other than D3DERR_DEVICELOST %d of %d)",
                                          resetFailures.inARow, resetFailures.persistent,
                                          D::maxPersistentResetFailures));
                lastResetError = result;
                if (recreate) {
                    exitCode = recreateDevice(window, manager,
                                              printText("%d failed Resets, last ", resetFailures.inARow) +
                                                  D::describe(result));
                    return false;
                }
                nextResetAt = now + D::resetDelayMs(resetFailures.inARow);
                return false;
            }
            break;
        }
        case D::Next::Recreate:
            exitCode = recreateDevice(window, manager, "TestCooperativeLevel -> " + D::describe(state));
            return false;
        }
        // Drawable again.
        if (lostSince || resetFailures.inARow)
            recoveryLog(printText("device restored after %llu ms (failed Resets %d)", now - (lostSince ? lostSince : now),
                                  resetFailures.inARow));
        resetFailures.succeeded();
        lastResetError = D3D_OK;
        lostSince = 0;
        nextResetAt = 0;
        deviceLost = false;
        return true;
    }

    // The back buffer as a PNG file (screenshot mode).
    bool saveBackBuffer(const std::filesystem::path &path) {
        IDirect3DSurface9 *back = nullptr, *copy = nullptr;
        if (FAILED(device->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, &back))) return false;
        D3DSURFACE_DESC desc{};
        back->GetDesc(&desc);
        bool ok = false;
        if (SUCCEEDED(device->CreateOffscreenPlainSurface(desc.Width, desc.Height, desc.Format, D3DPOOL_SYSTEMMEM, &copy,
                                                          nullptr)) &&
            SUCCEEDED(device->GetRenderTargetData(back, copy))) {
            D3DLOCKED_RECT locked{};
            if (SUCCEEDED(copy->LockRect(&locked, nullptr, D3DLOCK_READONLY))) {
                std::vector<unsigned char> rgba(size_t(desc.Width) * desc.Height * 4);
                for (UINT y = 0; y < desc.Height; ++y) {
                    const auto *row = static_cast<const unsigned char *>(locked.pBits) + size_t(y) * locked.Pitch;
                    for (UINT x = 0; x < desc.Width; ++x) {
                        unsigned char *out = &rgba[(size_t(y) * desc.Width + x) * 4];
                        out[0] = row[x * 4 + 2];
                        out[1] = row[x * 4 + 1];
                        out[2] = row[x * 4 + 0];
                        out[3] = 255;
                    }
                }
                copy->UnlockRect();
                ok = lodepng::encode(path.string(), rgba, desc.Width, desc.Height) == 0;
            }
        }
        if (copy) copy->Release();
        back->Release();
        return ok;
    }

    LRESULT WINAPI windowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
        if (ImGui_ImplWin32_WndProcHandler(window, message, wParam, lParam)) return true;
        switch (message) {
        case WM_SIZE:
            if (wParam == SIZE_MINIMIZED) return 0;
            resizeWidth = LOWORD(lParam);
            resizeHeight = HIWORD(lParam);
            return 0;
        case WM_SYSCOMMAND:
            if ((wParam & 0xfff0) == SC_KEYMENU) return 0; // no Alt menu
            break;
        case WM_CLOSE:
            if (app) app->requestClose();
            return 0;
        case WM_DPICHANGED: {
            pendingScale = float(HIWORD(wParam)) / 96.0f;
            const RECT *suggested = reinterpret_cast<const RECT *>(lParam);
            SetWindowPos(window, nullptr, suggested->left, suggested->top, suggested->right - suggested->left,
                         suggested->bottom - suggested->top, SWP_NOZORDER | SWP_NOACTIVATE);
            return 0;
        }
        case WM_GETMINMAXINFO: {
            auto *limits = reinterpret_cast<MINMAXINFO *>(lParam);
            const float scale = aaocm::ui::scale();
            limits->ptMinTrackSize.x = LONG(980 * scale);
            limits->ptMinTrackSize.y = LONG(620 * scale);
            if (offscreen) limits->ptMaxTrackSize = POINT{16384, 16384};
            return 0;
        }
        case WM_DESTROY: PostQuitMessage(0); return 0;
        }
        return DefWindowProcW(window, message, wParam, lParam);
    }
}

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int) {
    int argc = 0;
    wchar_t **argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    // --start-elevated: the instance the launcher asks Windows to run as administrator when the game needs it
    // (game_start.h). It starts the game and ends; its exit code is 0 or the Windows error code.
    if (argc > 1 && std::wstring_view(argv[1]) == aaocm::elevatedOption) {
        const unsigned long error = aaocm::runElevatedStart(argc, argv);
        LocalFree(argv);
        return int(error);
    }
    const aaocm::CommandLine command = aaocm::parseCommandLine(argc, argv);
    LocalFree(argv);
    // --cheat: one request to the running game, nothing else (exit code 0 delivered, 1 no game with cheats enabled,
    // 2 an unknown cheat or a failed delivery). The game applies or refuses it on screen and in its log.
    if (!command.cheat.empty()) {
        const auto cheat = aao::cheats::fromKey(command.cheat);
        if (cheat == aao::cheats::Cheat::Count) return 2;
        const auto delivery = aaocm::sendCheat(cheat);
        return delivery == aaocm::CheatDelivery::Sent ? 0 : delivery == aaocm::CheatDelivery::NoGame ? 1 : 2;
    }
    // The texts, before anything shows one: the language file named in the launcher's settings (language=), else
    // en.json, of the resource folder; the built-in English for anything they lack (lang.h).
    {
        const auto settings = aaocm::readSettings();
        const auto chosen = settings.find("language");
        aaocm::lang::load(aaocm::languageFolder(), chosen == settings.end() ? std::string() : chosen->second);
    }
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);

    aaocm::App manager(command);
    if (!command.launchPlan.empty()) {
        const int result = manager.writeLaunchPlan();
        CoUninitialize();
        return result;
    }
    if (command.selfCheck) {
        const int result = manager.selfCheck();
        CoUninitialize();
        return result;
    }
    const bool screenshot = !command.screenshot.empty();
    const bool uiTest = !command.uiTest.empty();
    offscreen = screenshot || uiTest;

    ImGui_ImplWin32_EnableDpiAwareness();
    float scale = command.scale > 0 ? command.scale
                                    : ImGui_ImplWin32_GetDpiScaleForMonitor(
                                          MonitorFromPoint(POINT{0, 0}, MONITOR_DEFAULTTOPRIMARY));
    aaocm::ui::setScale(scale);

    WNDCLASSEXW windowClass{sizeof(windowClass), CS_CLASSDC, windowProc, 0, 0, instance, nullptr, LoadCursor(nullptr, IDC_ARROW),
                            nullptr, nullptr, L"AAOConfigManager", nullptr};
    // The application icon (app.rc, icon 1): the program's, the window's and the taskbar's.
    windowClass.hIcon = static_cast<HICON>(LoadImageW(instance, MAKEINTRESOURCEW(1), IMAGE_ICON,
                                                      GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON), 0));
    windowClass.hIconSm = static_cast<HICON>(LoadImageW(instance, MAKEINTRESOURCEW(1), IMAGE_ICON,
                                                        GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), 0));
    RegisterClassExW(&windowClass);
    RECT area{0, 0, LONG(command.width > 0 ? command.width : 1400 * scale),
              LONG(command.height > 0 ? command.height : 920 * scale)};
    if (!offscreen) {
        RECT work{};
        SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
        area.right = std::min<LONG>(area.right, LONG((work.right - work.left) * 0.94));
        area.bottom = std::min<LONG>(area.bottom, LONG((work.bottom - work.top) * 0.92));
    }
    AdjustWindowRect(&area, WS_OVERLAPPEDWINDOW, FALSE);
    const std::wstring title = wide(aaocm::lang::text("ui.window.title"));
    HWND window = CreateWindowW(windowClass.lpszClassName, title.c_str(), WS_OVERLAPPEDWINDOW,
                                CW_USEDEFAULT, CW_USEDEFAULT, area.right - area.left, area.bottom - area.top, nullptr,
                                nullptr, instance, nullptr);
    const BOOL dark = TRUE;
    DwmSetWindowAttribute(window, 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &dark, sizeof(dark));

    // The device: bounded automatic attempts (createDevice); when they fail, the message names the error and the log,
    // and Retry starts another bounded round. Hidden test windows get no message: exit code 4.
    for (int round = 1;; ++round) {
        const DeviceStart start =
            createDevice(window, "start", round, aaocm::device::maxAttempts, false, [&](int attempt, HRESULT &error) {
                if (round != 1 || attempt > command.simulatedDeviceFailures) return false;
                if (command.simulatedDeviceError) error = HRESULT(command.simulatedDeviceError);
                return true;
            });
        if (start.created) break;
        releaseDevice();
        if (offscreen) {
            DestroyWindow(window);
            UnregisterClassW(windowClass.lpszClassName, instance);
            CoUninitialize();
            return 4;
        }
        // A transient failure while the game (or the system) holds the display is not a fault of this computer: the
        // message says so (observed 2026-12-21: D3DERR_DEVICELOST on every attempt while the game ran in full screen).
        const bool held = aaocm::device::transient(start.result) && displayHeld();
        if (!askRetry(window, held ? "ui.window.display_held" : "ui.window.no_direct3d", start, false)) {
            DestroyWindow(window);
            UnregisterClassW(windowClass.lpszClassName, instance);
            CoUninitialize();
            return 1;
        }
    }
    if (!offscreen) {
        ShowWindow(window, SW_SHOWDEFAULT);
        UpdateWindow(window);
    }

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO &io = ImGui::GetIO();
    io.IniFilename = nullptr; // nothing is written beside the manager
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    aaocm::theme::loadFonts();
    aaocm::theme::apply(scale);
    ImGui_ImplWin32_Init(window);
    ImGui_ImplDX9_Init(device);
    rendererReady = true;
    manager.attach(window, device);
    app = &manager;
    if (command.simulatedLoss.enabled) {
        const auto &loss = command.simulatedLoss;
        simulation.lostPolls = loss.lostPolls;
        simulation.resetFailures = loss.resetFailures;
        simulation.recreateFailures = loss.recreateFailures;
        if (loss.resetError) simulation.resetError = HRESULT(loss.resetError);
        if (loss.recreateError) simulation.recreateError = HRESULT(loss.recreateError);
        simulation.held = loss.held;
    }

    int frames = 0, exitCode = 0;
    bool done = false;
    while (!done) {
        MSG message;
        while (PeekMessageW(&message, nullptr, 0U, 0U, PM_REMOVE)) {
            TranslateMessage(&message);
            DispatchMessageW(&message);
            if (message.message == WM_QUIT) done = true;
        }
        if (done) break;
        if (manager.quit()) {
            DestroyWindow(window);
            continue;
        }
        // --simulate-device-loss: the device is treated as lost after the second drawn frame.
        if (command.simulatedLoss.enabled && !simulation.triggered && frames >= 2) {
            simulation.triggered = simulation.active = true;
            deviceLost = true;
            recoveryLog("simulated device loss (--simulate-device-loss)");
        }
        if (resizeWidth && resizeHeight) {
            presentation.BackBufferWidth = resizeWidth;
            presentation.BackBufferHeight = resizeHeight;
            resizeWidth = resizeHeight = 0;
            resetPending = true; // the Reset runs through deviceReady, with its limits
        }
        if (!deviceReady(window, manager, exitCode)) {
            if (exitCode) break;
            continue;
        }
        if (pendingScale > 0 && command.scale <= 0) {
            scale = pendingScale;
            pendingScale = 0;
            aaocm::ui::setScale(scale);
            aaocm::theme::apply(scale);
        }
        // A window in the background redraws less often.
        if (!offscreen && GetForegroundWindow() != window)
            MsgWaitForMultipleObjects(0, nullptr, FALSE, 100, QS_ALLINPUT);

        if (uiTest) manager.beforeFrame();
        ImGui_ImplDX9_NewFrame();
        ImGui_ImplWin32_NewFrame();
        ImGui::NewFrame();
        manager.frame();
        ImGui::EndFrame();
        device->SetRenderState(D3DRS_ZENABLE, FALSE);
        device->SetRenderState(D3DRS_ALPHABLENDENABLE, FALSE);
        device->SetRenderState(D3DRS_SCISSORTESTENABLE, FALSE);
        const ImVec4 background = aaocm::theme::rgb(aaocm::theme::background);
        device->Clear(0, nullptr, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER,
                      D3DCOLOR_RGBA(int(background.x * 255), int(background.y * 255), int(background.z * 255), 255), 1.0f, 0);
        if (device->BeginScene() >= 0) {
            ImGui::Render();
            ImGui_ImplDX9_RenderDrawData(ImGui::GetDrawData());
            device->EndScene();
        }
        if (screenshot && ++frames >= 6) {
            exitCode = saveBackBuffer(command.screenshot) ? 0 : 1;
            break;
        }
        if (uiTest)
            if (const auto picture = manager.takeTestPicture(); !picture.empty()) saveBackBuffer(picture);
        if (uiTest && (manager.testFinished() || ++frames > 20000)) {
            exitCode = manager.writeTestReport();
            break;
        }
        // Any failure (a lost device, D3DERR_DRIVERINTERNALERROR) is examined by TestCooperativeLevel before the next
        // frame (deviceReady).
        if (FAILED(device->Present(nullptr, nullptr, nullptr, nullptr))) deviceLost = true;
    }

    app = nullptr;
    aaocm::textures().release();
    if (rendererReady) ImGui_ImplDX9_Shutdown();
    ImGui_ImplWin32_Shutdown();
    ImGui::DestroyContext();
    releaseDevice();
    if (IsWindow(window)) DestroyWindow(window);
    UnregisterClassW(windowClass.lpszClassName, instance);
    CoUninitialize();
    return exitCode;
}

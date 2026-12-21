#pragma once

// Created and maintained by GeroyAnekdotov.
// Copyright (c) 2026 GeroyAnekdotov.
//
// The start of the launcher's Direct3D 9 device (main.cpp): which failures are worth another attempt, how long to wait
// before it, and the names of the HRESULTs written to the launcher's log (AAO_Launcher.log beside AAO_ConfigManager.ini).
//
// Why a retry: CreateDevice can fail for a moment and then succeed without any change on the computer, for example
// while another program (the game itself) holds or gives up an exclusive full screen, while the display mode or the
// driver is being changed, while the session is locked or on the secure desktop (UAC), or while the video memory is
// briefly exhausted. Direct3D reports such states as D3DERR_DEVICELOST, D3DERR_NOTAVAILABLE,
// D3DERR_OUTOFVIDEOMEMORY, E_OUTOFMEMORY or D3DERR_DRIVERINTERNALERROR. D3DERR_INVALIDCALL (wrong parameters) and any
// other code are not transient: another attempt with the same parameters gives the same answer, so the launcher
// stops at once and says why. Each attempt starts from a new IDirect3D9, so a changed adapter or display mode is seen.
// Header only, without Direct3D functions (the constants come from d3d9.h), so the model's tests check it.

#include <windows.h>
#include <d3d9.h>

#include <cstdio>
#include <string>

namespace aaocm::device {
    // Attempts of one start, the first included; the waits before attempts 2.. are retryDelayMs(1..). The total wait
    // (6.2 s) is bounded so that a computer without a usable Direct3D still gets its message quickly.
    inline constexpr int maxAttempts = 7;

    inline unsigned retryDelayMs(int failedAttempts) {
        static constexpr unsigned delays[] = {200, 400, 800, 1200, 1600, 2000};
        if (failedAttempts < 1) return 0;
        const int index = failedAttempts - 1;
        return index < int(sizeof(delays) / sizeof(delays[0])) ? delays[index] : delays[sizeof(delays) / sizeof(delays[0]) - 1];
    }

    // Direct3DCreate9 returns no HRESULT; a null interface is recorded as this code (E_FAIL) and treated as transient:
    // it is seen while the display driver is being installed or restarted.
    inline constexpr HRESULT noInterface = E_FAIL;

    inline bool transient(HRESULT result) {
        switch (result) {
        case D3DERR_DEVICELOST:
        case D3DERR_NOTAVAILABLE:
        case D3DERR_OUTOFVIDEOMEMORY:
        case D3DERR_DRIVERINTERNALERROR:
        case E_OUTOFMEMORY:
        case noInterface: return true;
        default: return false;
        }
    }

    inline const char *errorName(HRESULT result) {
        switch (result) {
        case D3D_OK: return "D3D_OK";
        case D3DERR_DEVICELOST: return "D3DERR_DEVICELOST";
        case D3DERR_DEVICENOTRESET: return "D3DERR_DEVICENOTRESET";
        case D3DERR_NOTAVAILABLE: return "D3DERR_NOTAVAILABLE";
        case D3DERR_OUTOFVIDEOMEMORY: return "D3DERR_OUTOFVIDEOMEMORY";
        case D3DERR_INVALIDCALL: return "D3DERR_INVALIDCALL";
        case D3DERR_INVALIDDEVICE: return "D3DERR_INVALIDDEVICE";
        case D3DERR_DRIVERINTERNALERROR: return "D3DERR_DRIVERINTERNALERROR";
        case D3DERR_NOTFOUND: return "D3DERR_NOTFOUND";
        case E_OUTOFMEMORY: return "E_OUTOFMEMORY";
        case E_FAIL: return "E_FAIL";
        default: return "unknown";
        }
    }

    // "0x88760868", the form Microsoft's documentation and error lookup tools use.
    inline std::string hex(HRESULT result) {
        char text[16];
        std::snprintf(text, sizeof(text), "0x%08lX", static_cast<unsigned long>(result));
        return text;
    }

    // "D3DERR_NOTAVAILABLE (0x8876086A)".
    inline std::string describe(HRESULT result) { return std::string(errorName(result)) + " (" + hex(result) + ")"; }

    // ---------------------------------------------------------------------------------------------------------------
    // Recovery of a running device (main.cpp's frame loop). Three situations are kept apart:
    //
    // 1. Temporary loss. TestCooperativeLevel returns D3DERR_DEVICELOST while another program (the game in exclusive
    //    full screen) owns the display, while the session is locked or the UAC desktop is shown. It can last as long as
    //    a match. It is not a failure: the launcher polls every lostPollMs, makes no Reset, logs the start and the end,
    //    and counts nothing.
    // 2. A failing Reset. When the device can be reset (D3DERR_DEVICENOTRESET, or a resize) and Reset fails, the next
    //    Reset waits resetDelayMs (growing to 4 s), so a failing Reset never runs in a tight loop. Reset failures with
    //    D3DERR_DEVICELOST (lost again) only wait; after maxPersistentResetFailures failures with any other code the
    //    device is given up and created again (a new IDirect3D9 and device, as at the start).
    // 3. A failed re-creation. While the display is held (the game is running, or the input desktop is unavailable)
    //    and the failure is transient, one attempt is made every heldRetryMs, without limit, logging only a change of
    //    the HRESULT: this is still situation 1 seen from a device that had to be created again. Otherwise the start's
    //    bounded attempts (maxAttempts) apply, and then the launcher shows its message (Retry or Cancel).
    //
    // TestCooperativeLevel results other than D3D_OK, D3DERR_DEVICELOST and D3DERR_DEVICENOTRESET (notably
    // D3DERR_DRIVERINTERNALERROR) mean that the device itself is unusable: it is created again at once.
    // Every log line of recovery counts against maxRecoveryLogLines per run; then one line says that the rest is not
    // logged. The start of the device is logged separately (it is bounded by the user's Retry).

    enum class Next { Draw, WaitLost, Reset, Recreate };

    inline Next afterCooperativeLevel(HRESULT state, bool resetPending) {
        if (state == D3DERR_DEVICELOST) return Next::WaitLost;
        if (state == D3DERR_DEVICENOTRESET) return Next::Reset;
        if (state == D3D_OK) return resetPending ? Next::Reset : Next::Draw;
        return Next::Recreate;
    }

    inline constexpr unsigned lostPollMs = 250;
    inline constexpr int maxPersistentResetFailures = 4;
    inline constexpr unsigned heldRetryMs = 2000;
    inline constexpr int maxRecoveryLogLines = 200;

    // The wait before the next Reset after `failedInARow` failed ones: 250, 500, 1000, 2000, then 4000 ms.
    inline unsigned resetDelayMs(int failedInARow) {
        if (failedInARow < 1) return 0;
        return failedInARow >= 5 ? 4000u : 250u << (failedInARow - 1);
    }

    // The failed Resets since the last success.
    struct ResetFailures {
        int inARow = 0;     // every failed Reset
        int persistent = 0; // of them, those with a code other than D3DERR_DEVICELOST

        // After a failed Reset: true when the device is to be created again, else the next Reset waits
        // resetDelayMs(inARow).
        bool failed(HRESULT result) {
            ++inARow;
            if (result != D3DERR_DEVICELOST) ++persistent;
            return persistent >= maxPersistentResetFailures;
        }
        void succeeded() { inARow = persistent = 0; }
    };

    // Whether another program or the system holds the display: the case in which a re-creation keeps waiting.
    inline bool displayHeld(bool gameRunning, bool inputDesktopAvailable) { return gameRunning || !inputDesktopAvailable; }
}

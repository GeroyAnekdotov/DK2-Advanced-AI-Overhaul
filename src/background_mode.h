// Created and maintained by GeroyAnekdotov.
// Copyright (c) 2026 GeroyAnekdotov.
#pragma once

// Developer-only Background Execution (opt-in through DK2_AAO_BACKGROUND). Pure rules, testable without the game. The
// runtime glue is src/background_mode.cpp.
//
// Native background (DKII-DX.exe GOG 1.7, docs/NATIVE_ENGINE_RESEARCH.md, "Focus, minimize and simulation"):
// - AAO runs windowed (Flame windowed=true). The game window is the LibWindow class; its procedure (Flame
//   CWindowTest_proc) sets g_isNeedBlt_fullscr (00756ED8) to `WM_ACTIVATE wParam != 0`. MyWindow::isNeedBlt
//   (00559670) returns that flag in windowed mode (CWindowTest::isNeedBlt 005567F0) and g_isNeedBlt (0079D3DC,
//   005B4330) in fullscreen.
// - CGameComponent::mainGuiLoop (00525370) passes the flag to MyGameSession::tick (00526590). With the flag clear
//   the player interface tick (CDefaultPlayerInterface vtable fun_4039A0) returns at once, and the session asks the
//   communication interface (vtable +0x38) whether to go on: CLocalCommunication answers 0 (00484940), so a local
//   game runs no world tick and draws no 3D frame; CNetworkCommunication answers 1 (004B4C20), so a network game
//   keeps ticking without player input (its 3D engine is still released, see inactiveEngine). The loop presents a
//   frame (MyWindow::prepareScreen 005587F0, surf_Blt 005588A0) only with the flag set.
// - The high word of WM_ACTIVATE wParam is the minimized state, so natively an inactive minimized window
//   (WA_INACTIVE with the minimized flag) counts as active and processes player input.
// - In windowed mode the DirectInput keyboard uses DISCL_BACKGROUND (Flame WinEventHandlers.cpp, event 7 from
//   CWindowTest), so keys typed in other applications reach the game's keyboard queue.
//
// Background mode therefore changes these decisions and nothing else: an inactive local game in a windowed match
// takes the native network-game path (world ticks without player input) and keeps its 3D engine (inactiveEngine); an
// inactive but visible window still presents its frame; and only a real activation (not the minimized flag) counts as
// active, so a minimized or unfocused game never acts on keyboard input meant for another application. Game timing, the
// native pause and menu rules, actions, RNG and saves are untouched.

#include <cstdint>
#include <cwchar>

namespace aao::background {

    // Native gameCfg.useFe_playMode value of a network game (match_log.h networkMode).
    inline constexpr int networkPlayMode = 3;
    // Wall-clock interval of the low-frequency progress record while a match runs in background mode.
    inline constexpr uint64_t heartbeatMs = 30000;

    // DK2_AAO_BACKGROUND: ON (or 1, TRUE) enables the mode for that process; anything else, or nothing, is OFF.
    struct Config {
        bool enabled = false;
    };

    inline Config parseConfig(const wchar_t *value) {
        Config config;
        if (!value) return config;
        config.enabled = _wcsicmp(value, L"ON") == 0 || _wcsicmp(value, L"1") == 0 || _wcsicmp(value, L"TRUE") == 0;
        return config;
    }

    // The LibWindow activation flag (g_isNeedBlt_fullscr) for a WM_ACTIVATE wParam. Native: any nonzero wParam,
    // including WA_INACTIVE with the minimized flag. Background mode: only WA_ACTIVE or WA_CLICKACTIVE.
    constexpr int windowActiveFlag(bool enabled, uint32_t wParam) {
        return enabled ? int((wParam & 0xFFFFu) != 0) : int(wParam != 0);
    }

    // Whether the inactive game keeps its world ticks. Only a windowed, playable, local map load in
    // background mode; a network game already continues natively and keeps its native path.
    constexpr bool continueInactive(bool enabled, bool windowed, bool playable, int playMode) {
        return enabled && windowed && playable && playMode != networkPlayMode;
    }

    // Whether the loop presents the frame although the window is inactive: only while the window is visible.
    constexpr bool presentInactive(bool continues, bool active, bool minimized) {
        return continues && !active && !minimized;
    }

    // Whether the loop presents a frame at all. A minimized window never does, whatever the activation
    // flag says: the native presentation (MyWindow::prepareScreen) first carries out a pending recreation of the window,
    // and Windows activates a window it is about to restore while it is still minimized (WM_ACTIVATE with the minimized
    // flag), so the window would be destroyed and created again in the middle of its own restore. Flame's front-end loop
    // has the same test. The recreation waits for the first frame of the restored window.
    constexpr bool presentFrame(bool active, bool inactiveVisible, bool minimized) {
        return !minimized && (active || inactiveVisible);
    }

    // What the 3D engine does on a session tick while the window is inactive. Native
    // CPCEngineInterface::tryReinit3d (0059D760) releases the engine (vtable +0x8C destroyDdScene 0059DAB0:
    // mydd_scene_destroy, which also frees the texture scaler surfaces) on every tick with MyWindow::isNeedBlt clear.
    // The world of a continued inactive match still creates meshes, and a mesh whose texture is not cached then
    // converts it through the freed scaler (CEngineSurfaceScaler::convertCopyFrom 005914E0 with a NULL surface:
    // a crash of a match continued in the background). So a continued match keeps the engine: it draws the frame
    // while the window is visible and draws nothing while it is minimized. Every other case keeps the native release.
    enum class InactiveEngine : uint8_t { Native, KeepAndDraw, KeepWithoutDraw };

    constexpr InactiveEngine inactiveEngine(bool continues, bool active, bool minimized) {
        if (!continues || active) return InactiveEngine::Native;
        return minimized ? InactiveEngine::KeepWithoutDraw : InactiveEngine::KeepAndDraw;
    }

    // An Observer hotkey counts only while the game window has the keyboard focus in background mode, so a key
    // typed into another application never switches the view. The rule belongs to a game in a window, whose DirectInput
    // keyboard is DISCL_BACKGROUND. In full screen the keyboard is DISCL_FOREGROUND (MyDxInputManagerCb::call, event
    // 7): a key reaches the game only while it is in front, the mode does not run (effect=unsupported_fullscreen) and no
    // window is followed, so every key the game receives counts.
    constexpr bool acceptHotkey(bool enabled, bool windowed, bool foreground) {
        return !enabled || !windowed || foreground;
    }

    enum class WindowState : uint8_t { Unknown, Focused, Unfocused, Minimized };

    constexpr WindowState classify(bool minimized, bool foreground) {
        return minimized ? WindowState::Minimized : foreground ? WindowState::Focused : WindowState::Unfocused;
    }

    constexpr const char *stateName(WindowState state) {
        switch (state) {
            case WindowState::Focused: return "focused";
            case WindowState::Unfocused: return "unfocused";
            case WindowState::Minimized: return "minimized";
            default: return "unknown";
        }
    }

    // Ticks between two readings of the authoritative game tick. A smaller tick (an in-place save load) restarts
    // the count instead of wrapping.
    constexpr unsigned tickDelta(unsigned from, unsigned to) { return to >= from ? to - from : 0; }

    // Game ticks per wall-clock second, in hundredths, without division by zero.
    constexpr uint64_t ticksPerSecondX100(unsigned ticks, uint64_t wallMs) {
        return wallMs ? uint64_t(ticks) * 100000u / wallMs : 0;
    }

    enum class Record : uint8_t { None, StateChange, Heartbeat };

    // One record per change of the window state and a heartbeat every heartbeatMs in the same state. Each record
    // reports the wall time and ticks since the previous record and, on a change, the whole interval of the state
    // that ended, so the tick progress of every focused, unfocused and minimized interval can be compared.
    struct Tracker {
        WindowState state = WindowState::Unknown;
        uint64_t beginMs = 0;           // match start
        uint64_t stateMs = 0;           // start of the current state
        unsigned stateTick = 0;
        uint64_t recordMs = 0;          // previous record
        unsigned recordTick = 0;
        unsigned transitions = 0;

        // Values of the record that observe() returned.
        WindowState previous = WindowState::Unknown;
        uint64_t intervalMs = 0;        // since the previous record
        unsigned intervalTicks = 0;
        uint64_t previousStateMs = 0;   // whole interval of the state that ended (StateChange only)
        unsigned previousStateTicks = 0;

        void begin(WindowState initial, uint64_t nowMs, unsigned tick) {
            *this = {};
            state = previous = initial;
            beginMs = stateMs = recordMs = nowMs;
            stateTick = recordTick = tick;
        }

        Record observe(WindowState current, uint64_t nowMs, unsigned tick) {
            if (tick < stateTick) stateTick = tick;
            if (tick < recordTick) recordTick = tick;
            const bool changed = current != state;
            if (!changed && nowMs - recordMs < heartbeatMs) return Record::None;
            previous = state;
            intervalMs = nowMs - recordMs;
            intervalTicks = tickDelta(recordTick, tick);
            previousStateMs = changed ? nowMs - stateMs : 0;
            previousStateTicks = changed ? tickDelta(stateTick, tick) : 0;
            recordMs = nowMs;
            recordTick = tick;
            if (!changed) return Record::Heartbeat;
            ++transitions;
            state = current;
            stateMs = nowMs;
            stateTick = tick;
            return Record::StateChange;
        }

        // End of the match: the final record reports the interval since the previous record and the whole
        // interval of the state the window ends in.
        void close(uint64_t nowMs, unsigned tick) {
            if (tick < stateTick) stateTick = tick;
            if (tick < recordTick) recordTick = tick;
            previous = state;
            intervalMs = nowMs - recordMs;
            intervalTicks = tickDelta(recordTick, tick);
            previousStateMs = nowMs - stateMs;
            previousStateTicks = tickDelta(stateTick, tick);
            recordMs = nowMs;
            recordTick = tick;
        }
    };
}

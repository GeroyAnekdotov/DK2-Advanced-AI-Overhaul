// Created and maintained by GeroyAnekdotov.
// Copyright (c) 2026 GeroyAnekdotov.
#pragma once

// Flame-facing entry points of the developer-only Background Execution mode (src/background_mode.cpp).
// Only the Flame window procedure, game session tick, game loop and Observer hotkey call these; AAO planners never
// do. With DK2_AAO_BACKGROUND unset or OFF every entry point returns the native value.
#include <cstdint>

namespace aao {
    // "on" or "off": the configured mode, for SESSION_BEGIN.
    const char *backgroundConfigName();
    // 1 when DK2_AAO_SILENT asked the launcher for a silent run (the launcher then passes the native -nosound).
    unsigned backgroundSilentRequested();
    // The LibWindow activation flag (g_isNeedBlt_fullscr) for a WM_ACTIVATE wParam.
    int backgroundWindowActiveFlag(uint32_t wParam);
    // MyGameSession::tick: an inactive local match keeps its world ticks and 3D frame (native network-game path).
    bool backgroundContinueInactive();
    // Game loop: present the frame of an inactive but visible window.
    bool backgroundPresentInactive(bool active);
    // Game loop: whether the loop presents this frame (background::presentFrame); counts the frames a
    // minimized window kept back. In every mode, background execution on or off.
    bool backgroundPresentFrame(bool active);
    // CPCEngineInterface::tryReinit3d with the window inactive: 0 keeps the native engine release, 1 keeps
    // the engine and draws the frame, 2 keeps the engine without drawing (minimized). Counts both for the record.
    int backgroundInactiveEngine();
    // CPCEngineInterface::tryReinit3d: the native engine release ran during a match (counted for the record).
    void backgroundEngineReleased();
    // Observer hotkey: accepted only while the game window has the focus in background mode.
    bool backgroundAcceptsHotkey();
    // Game loop lifecycle of a map load, and one cheap window-state check per loop iteration.
    void beginBackgroundMatch();
    void tickBackground(bool active);
    void endBackgroundMatch();
}

// Created and maintained by GeroyAnekdotov.
// Copyright (c) 2026 GeroyAnekdotov.
#pragma once

// Flame-facing entry points of the developer-only Observer Mode (src/observer_mode.cpp). Only the Flame
// render, keyboard and match lifecycle hooks call these; AAO planners and diagnostics of AI state never do.
#include <cstdint>
#include "observer_mode.h"

namespace dk2 { struct CDefaultPlayerInterface; struct CBridge; }

namespace aao {
    // "off", "player_vision" or "full_map": the configured Observer setting, for SESSION_BEGIN.
    const char *observerConfigName();
    // True when Observer Mode is configured (DK2_AAO_OBSERVER PLAYER or FULL_MAP); the Observer HUD exists only then.
    bool observerEnabled();
    // CBridge virtual +0xDC answer: Full Map reveals every tile to the renderer, otherwise native Sight of Evil.
    int observerRenderRevealed(const observer::RevealCircle &circle, int32_t tick, int32_t x, int32_t y);
    // DirectInput key edge from MyDxKeyboard; only latches a request, consumed by tickObserver.
    void observerKeyboard(unsigned dik, bool pressed);
    void beginObserverMatch();
    void endObserverMatch();
    // After an in-place save load the render caches are rebuilt for the current view.
    void observerWorldReloaded();
    // Local player interface tick: applies latched hotkey requests, refreshes render caches, shows the indicator.
    void tickObserver(dk2::CDefaultPlayerInterface &ui, dk2::CBridge *bridge);
}

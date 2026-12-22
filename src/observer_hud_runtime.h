// Created and maintained by GeroyAnekdotov.
// Copyright (c) 2026 GeroyAnekdotov.
#pragma once

// Flame-facing entry points of the AAO Observer HUD (src/observer_hud.cpp). Only the Flame keyboard and game loop
// hooks call these; AAO planners never do, and the HUD never feeds a decision.
namespace dk2 { struct CDefaultPlayerInterface; }

namespace aao {
    // DirectInput key edge from MyDxKeyboard; only latches an F11 request, consumed by tickObserverHud.
    void observerHudKeyboard(unsigned dik, bool pressed);
    void beginObserverHud();
    void endObserverHud();
    // Game loop, after the frame is drawn and before it is presented: applies latched requests and, when a new scene
    // was drawn, draws the panel over the off-screen frame.
    void tickObserverHud(dk2::CDefaultPlayerInterface &ui, bool inMenu);
}

// Created and maintained by GeroyAnekdotov.
// Copyright (c) 2026 GeroyAnekdotov.
#pragma once

// Flame-facing entry points of Cheats & Sandbox (src/cheats.cpp). Only the Flame keyboard and match lifecycle hooks
// call these; no AI module does.

namespace dk2 { struct CDefaultPlayerInterface; }

namespace aao {
    // A DirectInput key event from MyDxKeyboard, before the game sees it. True when the event is a bound cheat hotkey
    // (Ctrl+Alt+key): the request is latched and the event is kept from the game. Only latches; tickCheats applies.
    bool cheatKeyboard(unsigned dik, bool pressed);
    // A map's game loop begins (loadedFromSave: a saved game, which gets no start cheats) and ends.
    void beginCheatMatch(bool loadedFromSave);
    void endCheatMatch();
    // Once per game loop iteration with the local player interface: reads the launcher's requests, applies one
    // admitted request per game tick through the original applyCheatCode and records its measured outcome.
    void tickCheats(dk2::CDefaultPlayerInterface &ui);
    // A saved game was loaded in place (single player): waiting requests and an unmeasured outcome are dropped, and
    // no start cheats follow.
    void cheatsWorldReloaded();
}

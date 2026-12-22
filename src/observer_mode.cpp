// Created and maintained by GeroyAnekdotov.
// Copyright (c) 2026 GeroyAnekdotov.
// Developer-only Observer Mode (render-only Fog of War reveal for manual testing).
//
// Isolation contract. Nothing here writes map tiles, players, creatures, actions, the RNG or saved data. The view
// is answered to the renderer through the replaced CBridge virtual +0xDC (Flame dk2/CBridge.cpp). A view change
// rebuilds render caches with native bridge command 6 over the whole map, the same command the native reveal
// cheat issues after it writes the tiles; its handler (00447CE0 -> 004484A0) rebuilds the tile meshes and the
// local minimap colour from unchanged tile state. The on-screen indicator is a local chat-history line of the
// player interface, never sent over the network. AAO planners do not include this module.
#include "observer_mode.h"
#include "observer_runtime.h"
#include "ai_diagnostics.h"
#include "background_runtime.h"

#include <cstddef>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <iterator>
#include <Windows.h>
#include <dk2/CBridge.h>
#include <dk2/CBridgeCmd.h>
#include <dk2/CDefaultPlayerInterface.h>
#include <dk2/CWorld.h>
#include <dk2/network/MyChatMessage.h>
#include <dk2/resources/MyResources.h>
#include <dk2_functions.h>
#include <dk2_globals.h>

namespace {
    aao::observer::State state;
    bool configured = false;
    volatile LONG keyRequests = 0;

    void ensureConfigured() {
        if (configured) return;
        configured = true;
        wchar_t value[32]{};
        const auto length = GetEnvironmentVariableW(L"DK2_AAO_OBSERVER", value, DWORD(std::size(value)));
        state.config = aao::observer::parseConfig(length && length < std::size(value) ? value : nullptr);
    }

    unsigned currentTick() { return dk2::CWorld_instance.getGameTick(); }

    // The common record header already carries `scope` (scope=session), and the analyzer refuses duplicate keys, so
    // the presentation scope is `observer_scope`.
    void emitState(const char *reason, aao::observer::View previous, bool refreshIssued) {
        const auto &config = dk2::MyResources_instance.gameCfg;
        char fields[512];
        std::snprintf(fields, sizeof(fields),
            "reason=%s view=%s previous_view=%s enabled=%u allowed=%u configured_view=%s play_mode=%d "
            "fog_of_war=%u hotkey=F9 switches=%u render_refresh=%u observer_scope=render_only map_tiles_written=0 "
            "global_fog_changed=0 ai_knowledge_changed=0",
            reason, aao::observer::viewName(state.view), aao::observer::viewName(previous),
            unsigned(state.config.enabled), unsigned(state.allowed),
            state.config.enabled ? aao::observer::viewName(state.config.initial) : "off",
            int(config.useFe_playMode), unsigned(config.fogOfWar), state.switches, unsigned(refreshIssued));
        aao::emitObserverEvent(currentTick(), fields);
    }

    // Native bridge command 6 over the whole map: CWorld::execCBridgeCmd (00517480) -> CBridge handler 6
    // (00447CE0), which does nothing while the 3D engine is not connected (CBridge +0x12E3 == 0). The refresh
    // therefore waits for a connected bridge so the first Full Map frame of a match is not lost.
    bool renderReady(const dk2::CBridge *bridge) {
        const auto &world = dk2::CWorld_instance;
        const int width = world.cmap.width, height = world.cmap.height;
        return bridge && bridge->f12E3 && width > 0 && height > 0 && width <= 0x7FFF && height <= 0x7FFF;
    }

    void refreshRenderCaches() {
        auto &world = dk2::CWorld_instance;
        const int width = world.cmap.width, height = world.cmap.height;
        dk2::CBridgeCmd command{};
        command.a1 = 0;
        command.a2 = int((uint32_t(height) << 16) | uint32_t(width));
        command.a3 = 0;
        command.cmd = 6;
        world.execCBridgeCmd(&command);
    }

    // Mirrors CDefaultPlayerInterface_chatCallback: shifts the three local history lines and shows this one for
    // 30 seconds. The whole line is a zero-terminated wide string starting at sendTarget.
    void showIndicator(dk2::CDefaultPlayerInterface &ui) {
        wchar_t text[96];
        std::swprintf(text, std::size(text), L"AAO Observer: %ls  (%ls: switch view)",
            state.view == aao::observer::View::FullMap ? L"Full Map" : L"Player Vision",
            aao::observer::cycleKeyName);
        dk2::MyChatMessage *history = ui.chatHistory;
        for (int i = 0; i < 2; ++i) std::memcpy(&history[i], &history[i + 1], sizeof(dk2::MyChatMessage));
        constexpr size_t capacity = (sizeof(dk2::MyChatMessage) - offsetof(dk2::MyChatMessage, sendTarget)) / sizeof(wchar_t);
        auto *line = reinterpret_cast<wchar_t *>(&history[2].sendTarget);
        std::memset(line, 0, capacity * sizeof(wchar_t));
        wcsncpy_s(line, capacity, text, _TRUNCATE);
        history[2].expireTime = int(dk2::getTimeMs() + 30000);
        ui.chatUpdated = 1;
    }
}

const char *aao::observerConfigName() {
    ensureConfigured();
    return state.config.enabled ? aao::observer::viewName(state.config.initial) : "off";
}

bool aao::observerEnabled() {
    ensureConfigured();
    return state.config.enabled;
}

int aao::observerRenderRevealed(const aao::observer::RevealCircle &circle, int32_t tick, int32_t x, int32_t y) {
    return aao::observer::renderRevealed(state, circle, tick, x, y);
}

void aao::observerKeyboard(unsigned dik, bool pressed) {
    if (!pressed || dik != aao::observer::cycleKeyDik || !state.config.enabled || !state.matchActive) return;
    // The windowed DirectInput keyboard is DISCL_BACKGROUND; in Background Execution mode a key typed into
    // another application is not a request. Without that mode the native behaviour is unchanged.
    if (!aao::backgroundAcceptsHotkey()) return;
    InterlockedIncrement(&keyRequests);
}

void aao::beginObserverMatch() {
    ensureConfigured();
    InterlockedExchange(&keyRequests, 0);
    state.beginMatch(int(dk2::MyResources_instance.gameCfg.useFe_playMode));
    if (!state.config.enabled) return;
    emitState(state.allowed ? "MATCH_BEGIN" : "REFUSED_NETWORK_GAME", aao::observer::View::PlayerVision, false);
}

void aao::endObserverMatch() {
    if (!state.matchActive) return;
    const auto previous = state.view;
    state.endMatch();
    InterlockedExchange(&keyRequests, 0);
    if (state.config.enabled) emitState("MATCH_END", previous, false);
}

void aao::observerWorldReloaded() {
    if (state.revealAll()) state.refreshPending = true;
}

void aao::tickObserver(dk2::CDefaultPlayerInterface &ui, dk2::CBridge *bridge) {
    if (!state.matchActive || !state.config.enabled) return;
    // Requests are applied only once the 3D engine can rebuild its caches, so each switch is drawn at once.
    if (!renderReady(bridge)) return;
    const LONG requests = InterlockedExchange(&keyRequests, 0);
    if (requests && !state.allowed) {
        emitState("REFUSED_NETWORK_GAME", state.view, false);
        return;
    }
    // One switch per tick: a burst of key events cannot skip the rebuild of an intermediate view.
    const auto previous = state.view;
    const bool changed = requests && state.cycle();
    if (!state.refreshPending) return;
    state.refreshPending = false;
    refreshRenderCaches();
    showIndicator(ui);
    emitState(changed ? "HOTKEY" : "RENDER_REFRESH", previous, true);
}

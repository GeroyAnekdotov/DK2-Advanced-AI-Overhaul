// Created and maintained by GeroyAnekdotov.
// Copyright (c) 2026 GeroyAnekdotov.
// Developer-only Background Execution mode. See background_mode.h for the native background and the rules.
//
// Isolation contract. This module reads the window state, the game tick and a few per-player totals for its
// records. It writes no map, player, creature, action, RNG, timing or saved state; its only effects on the game are
// the three native decisions it answers to Flame (activation flag, inactive simulation, inactive presentation) and
// the refusal of an Observer hotkey typed into another application. AAO planners do not include it.
#include "background_mode.h"
#include "background_runtime.h"
#include "ai_diagnostics.h"
#include "diagnostic_scene_objects.h"
#include "match_log.h"
#include "instrumentation.h"

#include <cstdio>
#include <iterator>
#include <Windows.h>
#include <dk2/CWorld.h>
#include <dk2/MyWindow.h>
#include <dk2/entities/CPlayer.h>
#include <dk2/resources/MyResources.h>
#include <dk2_globals.h>

namespace {
    aao::background::Config config;
    bool configured = false;
    unsigned silentRequested = 0;

    // Per map load. `continues` is fixed at the start of the game loop: windowed, playable and local.
    bool matchActive = false;
    bool continues = false;
    HWND window = nullptr;
    bool windowedMatch = false; // the map load began in a window (records follow the live handle).
    aao::background::Tracker tracker;
    unsigned inactiveSessionTicks = 0;  // session ticks that ran while inactive, since the previous record
    unsigned inactiveFramesPresented = 0;
    // Since the previous record: session ticks whose native engine release was skipped (drawn, or
    // minimized without a frame), and native releases that still ran during the match.
    unsigned minimizedFramesHeld = 0; // frames the activation flag asked for while minimized
    unsigned engineKeptDrawn = 0, engineKeptMinimized = 0, engineReleases = 0;

    void ensureConfigured() {
        if (configured) return;
        configured = true;
        wchar_t value[32]{};
        auto length = GetEnvironmentVariableW(L"DK2_AAO_BACKGROUND", value, DWORD(std::size(value)));
        config = aao::background::parseConfig(length && length < std::size(value) ? value : nullptr);
        // A development run (instrumentation.h) plays without the keyboard focus by design.
        config.enabled = config.enabled || aao::runnerActive();
        wchar_t silent[32]{};
        length = GetEnvironmentVariableW(L"DK2_AAO_SILENT", silent, DWORD(std::size(silent)));
        silentRequested = length && length < std::size(silent) &&
            (_wcsicmp(silent, L"ON") == 0 || _wcsicmp(silent, L"1") == 0) ? 1u : 0u;
    }

    unsigned currentTick() { return dk2::CWorld_instance.getGameTick(); }

    uint64_t nowMs() { return GetTickCount64(); }

    // The game window is identified again on every observation. A handle captured at match begin is not enough: after
    // the window changes state that handle may no longer be a window, and every later record would read `unknown`
    // although the game keeps running. The native main window object holds the current handle; `unknown` remains only
    // when it holds no live window.
    HWND currentWindow() {
        const auto &mainWindow = dk2::MyWindow_instance;
        const HWND live = mainWindow.isWindowed ? mainWindow.c_window_test.hWnd : nullptr;
        if (live && IsWindow(live)) window = live;
        else if (window && !IsWindow(window)) window = nullptr;
        return window;
    }

    aao::background::WindowState windowState() {
        const HWND current = currentWindow();
        if (!current) return aao::background::WindowState::Unknown;
        return aao::background::classify(IsIconic(current) != 0, GetForegroundWindow() == current);
    }

    const char *priorityName() {
        switch (GetPriorityClass(GetCurrentProcess())) {
            case IDLE_PRIORITY_CLASS: return "idle";
            case BELOW_NORMAL_PRIORITY_CLASS: return "below_normal";
            case NORMAL_PRIORITY_CLASS: return "normal";
            case ABOVE_NORMAL_PRIORITY_CLASS: return "above_normal";
            case HIGH_PRIORITY_CLASS: return "high";
            case REALTIME_PRIORITY_CLASS: return "realtime";
            default: return "unknown";
        }
    }

    // Read-only totals over the keepers of the world, so a record shows simulation state progress next to the tick.
    void appendProgress(char *out, size_t size) {
        auto &world = dk2::CWorld_instance;
        long long gold = 0, area = 0, creatures = 0;
        unsigned keepers = 0;
        aao::SceneTags visited;
        for (unsigned tag = world.playerList.allocatedList; tag;) {
            const auto *player = aao::sceneObject<dk2::CPlayer>(tag, visited);
            if (!player || player->plist != &world.playerList) break;
            tag = player->nextIdx;
            if (player->f0_tagId == dk2::g_goodPlayerId || player->f0_tagId == dk2::g_neutralPlayerId) continue;
            ++keepers;
            gold += player->statictics.goldMined;
            area += player->dungeonArea;
            creatures += player->totalNumberOfOwnedThings[0];
        }
        std::snprintf(out, size, "keepers=%u gold_mined_all=%lld area_all=%lld creatures_all=%lld",
            keepers, gold, area, creatures);
    }

    void emitRecord(const char *reason, bool active) {
        char progress[160];
        appendProgress(progress, sizeof(progress));
        const uint64_t now = nowMs();
        RECT place{};
        const HWND current = currentWindow();
        if (current) GetWindowRect(current, &place);
        const bool onScreen = current && MonitorFromRect(&place, MONITOR_DEFAULTTONULL) != nullptr;
        char fields[1280];
        std::snprintf(fields, sizeof(fields),
            "reason=%s state=%s previous_state=%s interval_wall_ms=%llu interval_ticks=%u interval_tps_x100=%llu "
            "previous_state_wall_ms=%llu previous_state_ticks=%u previous_state_tps_x100=%llu match_wall_ms=%llu "
            "transitions=%u native_active=%u continue_inactive=%u inactive_session_ticks=%u "
            "inactive_frames_presented=%u engine_kept_drawn=%u engine_kept_minimized=%u engine_releases=%u "
            "minimized_frames_held=%u window_x=%ld window_y=%ld window_on_screen=%u %s",
            reason, aao::background::stateName(tracker.state), aao::background::stateName(tracker.previous),
            static_cast<unsigned long long>(tracker.intervalMs), tracker.intervalTicks,
            static_cast<unsigned long long>(aao::background::ticksPerSecondX100(tracker.intervalTicks, tracker.intervalMs)),
            static_cast<unsigned long long>(tracker.previousStateMs), tracker.previousStateTicks,
            static_cast<unsigned long long>(aao::background::ticksPerSecondX100(tracker.previousStateTicks,
                tracker.previousStateMs)),
            static_cast<unsigned long long>(now - tracker.beginMs), tracker.transitions, unsigned(active),
            unsigned(continues), inactiveSessionTicks, inactiveFramesPresented, engineKeptDrawn, engineKeptMinimized,
            engineReleases, minimizedFramesHeld, place.left, place.top, unsigned(onScreen), progress);
        aao::emitBackgroundEvent(currentTick(), fields);
        inactiveSessionTicks = inactiveFramesPresented = minimizedFramesHeld = 0;
        engineKeptDrawn = engineKeptMinimized = engineReleases = 0;
    }
}

const char *aao::backgroundConfigName() {
    ensureConfigured();
    return config.enabled ? "on" : "off";
}

unsigned aao::backgroundSilentRequested() {
    ensureConfigured();
    return silentRequested;
}

int aao::backgroundWindowActiveFlag(uint32_t wParam) {
    ensureConfigured();
    return aao::background::windowActiveFlag(config.enabled, wParam);
}

bool aao::backgroundContinueInactive() {
    if (!matchActive || !continues) return false;
    ++inactiveSessionTicks;
    return true;
}

bool aao::backgroundPresentInactive(bool active) {
    const HWND current = matchActive ? currentWindow() : nullptr;
    if (!matchActive || !aao::background::presentInactive(continues, active, current && IsIconic(current)))
        return false;
    ++inactiveFramesPresented;
    return true;
}

bool aao::backgroundPresentFrame(bool active) {
    // A development run that draws no frame: nothing was drawn, so nothing is presented.
    if (aao::runnerSkipsFrame()) return false;
    const auto &mainWindow = dk2::MyWindow_instance;
    const HWND live = mainWindow.isWindowed ? mainWindow.c_window_test.hWnd : nullptr;
    const bool minimized = live && IsIconic(live);
    const bool inactiveVisible = !active && backgroundPresentInactive(active);
    if (minimized && active) ++minimizedFramesHeld;
    return aao::background::presentFrame(active, inactiveVisible, minimized);
}

int aao::backgroundInactiveEngine() {
    if (!matchActive) return 0;
    const HWND current = currentWindow();
    // A development run that draws no frame keeps the engine and draws nothing, as a minimized window does.
    const auto decision = aao::background::inactiveEngine(continues, false,
        (current && IsIconic(current)) || aao::runnerSkipsFrame());
    if (decision == aao::background::InactiveEngine::KeepAndDraw) ++engineKeptDrawn;
    else if (decision == aao::background::InactiveEngine::KeepWithoutDraw) ++engineKeptMinimized;
    return int(decision);
}

void aao::backgroundEngineReleased() {
    if (matchActive) ++engineReleases;
}

bool aao::backgroundAcceptsHotkey() {
    ensureConfigured();
    // The current game window, not the handle from match begin (currentWindow). In full screen no window is followed
    // and the focus rule does not apply (acceptHotkey).
    const bool windowed = dk2::MyWindow_instance.isWindowed != 0;
    const HWND current = matchActive ? currentWindow() : window;
    return aao::background::acceptHotkey(config.enabled, windowed, current && GetForegroundWindow() == current);
}

void aao::beginBackgroundMatch() {
    ensureConfigured();
    matchActive = false;
    continues = false;
    if (!config.enabled) return;
    const auto &game = dk2::MyResources_instance.gameCfg;
    auto &mainWindow = dk2::MyWindow_instance;
    const bool windowed = mainWindow.isWindowed != 0;
    const bool playable = aao::match::playableMapLoad(game.useFe_playMode, game.useFe3d != 0, game.useFe2d_unk1 != 0);
    if (!playable) return; // the front-end level keeps its native behaviour and writes no record
    window = windowed ? mainWindow.c_window_test.hWnd : nullptr;
    windowedMatch = windowed && window;
    continues = aao::background::continueInactive(true, windowed, playable, game.useFe_playMode);
    matchActive = true;
    inactiveSessionTicks = inactiveFramesPresented = minimizedFramesHeld = 0;
    engineKeptDrawn = engineKeptMinimized = engineReleases = 0;
    tracker.begin(windowState(), nowMs(), currentTick());
    const char *effect = continues ? "continue_inactive" : !windowed ? "unsupported_fullscreen" : "native_network";
    char progress[160];
    appendProgress(progress, sizeof(progress));
    char fields[1024];
    std::snprintf(fields, sizeof(fields),
        "reason=MATCH_BEGIN state=%s background=on effect=%s window_mode=%s play_mode=%d network=%s "
        "native_active=%u audio_output=%s audio_source=native_nosound_flag silent_requested=%u process_priority=%s "
        "hotkey_focus_only=1 heartbeat_ms=%llu simulation_changes=none %s",
        aao::background::stateName(tracker.state), effect, windowed ? "windowed" : "fullscreen",
        int(game.useFe_playMode), aao::match::networkName(game.useFe_playMode),
        unsigned(mainWindow.isNeedBlt() != 0), dk2::cmd_flag_NOSOUND ? "off" : "on", silentRequested,
        priorityName(), static_cast<unsigned long long>(aao::background::heartbeatMs), progress);
    aao::emitBackgroundEvent(currentTick(), fields);
}

void aao::tickBackground(bool active) {
    if (!matchActive || !windowedMatch) return;
    const auto record = tracker.observe(windowState(), nowMs(), currentTick());
    if (record == aao::background::Record::None) return;
    emitRecord(record == aao::background::Record::StateChange ? "STATE_CHANGE" : "HEARTBEAT", active);
}

void aao::endBackgroundMatch() {
    if (!matchActive) return;
    if (windowedMatch) {
        tracker.close(nowMs(), currentTick());
        emitRecord("MATCH_END", dk2::MyWindow_instance.isNeedBlt() != 0);
    }
    matchActive = false;
    continues = false;
    windowedMatch = false;
    window = nullptr;
}

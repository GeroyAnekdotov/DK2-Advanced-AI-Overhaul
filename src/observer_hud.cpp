// Created and maintained by GeroyAnekdotov.
// Copyright (c) 2026 GeroyAnekdotov.
// AAO Observer HUD (Stage 1): live statistics of every keeper over the frame, in Observer Mode only.
//
// Isolation contract. The HUD reads the world through const scene objects and native functions that only read
// (CWorld::fun_50F830, the player colour; MyDdSurfaceEx_resolveDesc and MyDdSurfaceEx_unlock, the frame lock of the
// native screenshot). It writes the pixels of the composed frame and nothing else: no map tile, player, creature,
// room, action, random state, save or network data. Its on-screen indicator is a local chat-history line of the player
// interface, as Observer Mode's. No AAO planner includes this module, and it does not depend on the diagnostic log:
// with diagnostics OFF it draws the same and writes no record.
//
// Sources of the values (docs/NATIVE_ENGINE_RESEARCH.md, "Observer HUD: keeper statistics and the frame"):
// - gold CPlayer +0x7E, mana +0x82, status +0x19A, name +0xEEA, logical number +0x10FC;
// - territory CPlayer::dungeonArea +0xB3F, kept by the tile-owner setter (004559D0 -> addDungeonArea 004BE070);
// - creatures: the player's creature list; Imps are the creatures whose definition has the worker flag (bit 0 of
//   +0x686), every other living creature is counted in the army with its level (+0x403);
// - Heart: the object of type 0x0D in the Heart room's auto-placed object list, health +0x40 against the global
//   maximum Obj6F2550 +0x3FB, as the native Heart routines compute it (004D9A60, 004E9250);
// - colour: the native player colour table through CWorld::fun_50F830 (0050F830), variant 0;
// - profile: the AAO profile the keeper is played with, else the original personality of the lobby
//   (gameCfg.aiType[number - 3]), else "Human".
#include "observer_hud.h"
#include "observer_hud_runtime.h"
#include "observer_runtime.h"
#include "aao_core.h"
#include "ai_diagnostics.h"
#include "background_runtime.h"
#include "diagnostic_scene_objects.h"
#include "match_log.h"
#include "skirmish_setup.h"
#include "strategy_panel.h"

#include <algorithm>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <iterator>
#include <Windows.h>
#include <dk2/CDefaultPlayerInterface.h>
#include <dk2/CWorld.h>
#include <dk2/MyDdSurfaceEx.h>
#include <dk2/MyWindow.h>
#include <dk2/Obj6F2550.h>
#include <dk2/entities/CCreature.h>
#include <dk2/entities/CObject.h>
#include <dk2/entities/CPlayer.h>
#include <dk2/entities/CRoom.h>
#include <dk2/entities/data/MyCreatureDataObj.h>
#include <dk2/network/MyChatMessage.h>
#include <dk2/resources/MyResources.h>
#include <dk2/room_type.h>
#include <dk2_functions.h>
#include <dk2_globals.h>

namespace {
    namespace hud = aao::hud;

    constexpr uint8_t heartObjectType = 0x0D; // the Dungeon Heart object (004D9A60 walks the room's objects for it)
    constexpr unsigned workerFlag = 0x1;      // MyCreatureDataObj +0x686 bit 0 (the native worker test, 004FAB3B)

    hud::State state;
    bool observerConfigured = false; // Observer Mode configured for this match (aao::observerEnabled at its start)
    volatile LONG keyRequests = 0;
    // F11 presses of the match that the Background Execution focus rule refused (the game window was not in front).
    volatile LONG keyRefusals = 0;
    hud::KeyEdge toggleKey; // read and written by the keyboard handler only
    // The Strategy Inspector (strategy_panel.h): F8 selects the next keeper; off at the start of every match.
    volatile LONG inspectRequests = 0;
    hud::KeyEdge inspectKey; // read and written by the keyboard handler only
    hud::Inspection inspection;
    hud::PanelText inspectorPanel;
    bool inspectorValid = false;
    unsigned inspections = 0, inspectorMisfits = 0;

    hud::Snapshot snapshot;
    hud::PanelText panel;
    bool snapshotValid = false;
    int lastDrawCount = 0;

    // Counters of the match, reported at its end.
    unsigned framesDrawn = 0, lockFailures = 0, unsupportedFrames = 0, busyFrames = 0, misfitFrames = 0;
    bool firstFrameReported = false, unsupportedReported = false, lockFailureReported = false, misfitReported = false;
    bool refusalReported = false;

    unsigned currentTick() { return dk2::CWorld_instance.getGameTick(); }

    void emit(const char *reason, const char *extra) {
        if (!observerConfigured) return;
        char fields[640];
        std::snprintf(fields, sizeof(fields),
            "reason=%s visible=%u allowed=%u observer=%s hotkey=%s toggles=%u refused_keys=%u frames_drawn=%u "
            "lock_failures=%u unsupported_frames=%u busy_frames=%u misfit_frames=%u%s%s hud_scope=render_only "
            "game_state_written=0 ai_knowledge_changed=0",
            reason, unsigned(state.visible), unsigned(state.allowed), aao::observerConfigName(), hud::toggleKeyText,
            state.toggles, unsigned(keyRefusals), framesDrawn, lockFailures, unsupportedFrames, busyFrames, misfitFrames,
            extra && *extra ? " " : "", extra ? extra : "");
        aao::emitObserverHudEvent(currentTick(), fields);
    }

    // Mirrors CDefaultPlayerInterface_chatCallback, as the Observer indicator does: a local history line for 10
    // seconds, never sent over the network.
    void showIndicator(dk2::CDefaultPlayerInterface &ui) {
        wchar_t text[96];
        std::swprintf(text, std::size(text), L"AAO Observer HUD: %ls  (%ls: %ls)",
            state.visible ? L"shown" : L"hidden", hud::toggleKeyName, state.visible ? L"hide" : L"show");
        dk2::MyChatMessage *history = ui.chatHistory;
        for (int i = 0; i < 2; ++i) std::memcpy(&history[i], &history[i + 1], sizeof(dk2::MyChatMessage));
        constexpr size_t capacity = (sizeof(dk2::MyChatMessage) - offsetof(dk2::MyChatMessage, sendTarget)) / sizeof(wchar_t);
        auto *line = reinterpret_cast<wchar_t *>(&history[2].sendTarget);
        std::memset(line, 0, capacity * sizeof(wchar_t));
        wcsncpy_s(line, capacity, text, _TRUNCATE);
        history[2].expireTime = int(dk2::getTimeMs() + 10000);
        ui.chatUpdated = 1;
    }

    int heartPercent(const dk2::CPlayer &player) {
        const int maximum = dk2::Obj6F2550_instance.f3FB;
        if (maximum <= 0) return -1;
        aao::SceneTags rooms;
        for (unsigned tag = player.roomList; tag;) {
            const auto *room = aao::sceneObject<dk2::CRoom>(tag, rooms);
            if (!room || room->playerId != player.f0_tagId) return -1;
            tag = room->playerRoomListNodeY;
            if (room->typeId != CRoom_typeId_DungeonHeart) continue;
            aao::SceneTags objects;
            for (unsigned next = room->autoPlacedObjectList; next;) {
                const auto *object = aao::sceneObject<dk2::CObject>(next, objects);
                if (!object) break;
                next = object->autoPlacedObjectNode.y;
                if (object->typeId != heartObjectType) continue;
                const long long percent = (long long)object->f3C_health * 100 / maximum;
                return int(std::clamp(percent, 0ll, 999ll));
            }
        }
        return -1;
    }

    void profileOf(const dk2::CPlayer &player, hud::KeeperRow &row) {
        const unsigned number = player.playerNumber;
        if (const wchar_t *label = aao::keeperProfileLabel(number)) {
            row.controller = hud::Controller::Aao;
            wchar_t copy[24]{};
            wcsncpy_s(copy, label, _TRUNCATE);
            char text[32];
            hud::asciiName(copy, std::size(copy), text);
            std::snprintf(row.profile, sizeof(row.profile), "%s", text);
            return;
        }
        if (!player.computerPlayerOn) {
            row.controller = hud::Controller::Human;
            std::snprintf(row.profile, sizeof(row.profile), "Human");
            return;
        }
        row.controller = hud::Controller::Original;
        const auto &config = dk2::MyResources_instance.gameCfg;
        const unsigned slot = number - 3;
        const char *personality = slot < std::size(config.aiType) ? hud::originalPersonality(unsigned(config.aiType[slot])) : nullptr;
        std::snprintf(row.profile, sizeof(row.profile), "%s", personality ? personality : "Original AI");
    }

    void readKeeper(dk2::CWorld &world, const dk2::CPlayer &player, hud::KeeperRow &row) {
        row.number = player.playerNumber;
        if (const char *rgb = world.v_fun_50F830(uint16_t(player.f0_tagId), 0))
            row.colour = hud::Rgb{uint8_t(rgb[0]), uint8_t(rgb[1]), uint8_t(rgb[2])};
        hud::asciiName(player.playerName, std::size(player.playerName), row.name);
        profileOf(player, row);
        row.gold = player.money;
        row.mana = player.mana;
        row.territory = player.dungeonArea;
        row.status = player.status;
        row.heartPercent = heartPercent(player);
        // The ally table as the native tests read it (004BF3D0: the byte at +0x1AE + number is 1); the other side is
        // asked in assignTeams.
        const auto *allies = reinterpret_cast<const uint8_t *>(&player) + offsetof(dk2::CPlayer, ally);
        for (unsigned other = 3; other < 8; ++other)
            if (other != row.number && allies[other] == 1) row.allies |= uint8_t(1u << other);
        aao::SceneTags visited;
        for (unsigned tag = player.ownedCreature_first; tag;) {
            const auto *creature = aao::sceneObject<dk2::CCreature>(tag, visited);
            if (!creature || creature->f24_playerId != player.f0_tagId) {
                row.listComplete = false;
                break;
            }
            tag = creature->fC_playerNodeY;
            if (!creature->creatureData) continue;
            if (creature->creatureData->flags & workerFlag) {
                ++row.imps;
            } else if (creature->f3C_health > 0) {
                ++row.fighters;
                row.fighterLevels += creature->level;
            }
        }
    }

    // Every keeper of the match: the computer keepers and the local human keeper (logical numbers 3..9).
    void readSnapshot() {
        auto &world = dk2::CWorld_instance;
        snapshot.tick = world.getGameTick();
        snapshot.count = 0;
        const unsigned local = unsigned(world.v_getMEPlayerTagId());
        aao::SceneTags players;
        for (unsigned tag = world.playerList.allocatedList; tag && snapshot.count < hud::maxKeepers;) {
            const auto *player = aao::sceneObject<dk2::CPlayer>(tag, players);
            if (!player || player->plist != &world.playerList) break;
            tag = player->nextIdx;
            const unsigned number = player->playerNumber;
            if (number < 3 || number > 9) continue;
            if (!player->computerPlayerOn && player->f0_tagId != local) continue;
            auto &row = snapshot.rows[snapshot.count++];
            row = hud::KeeperRow{};
            readKeeper(world, *player, row);
        }
        std::sort(snapshot.rows, snapshot.rows + snapshot.count,
            [](const hud::KeeperRow &a, const hud::KeeperRow &b) { return a.number < b.number; });
        hud::assignTeams(snapshot, aao::lobbyTeams()); // a read accessor: the numbers the lobby gave
        hud::buildKeeperTable(snapshot, panel);
        snapshotValid = true;
        // The inspector of the selected keeper: one read of its stored decision state per game tick (aao::strategyView,
        // a read accessor of the keeper module; nothing is computed or decided for the panel).
        inspectorValid = false;
        if (const hud::KeeperRow *row = inspection.row(snapshot)) {
            aao::strategy::View view;
            if (aao::strategyView(row->number, view)) {
                hud::buildInspector(view, *row, inspectorPanel);
                inspectorValid = true;
            }
        } else {
            inspection.number = 0; // the keeper left the table
        }
    }

    // Mirrors showIndicator: which keeper the inspector shows now.
    void showInspection(dk2::CDefaultPlayerInterface &ui) {
        wchar_t text[96];
        if (inspection.number) {
            const char *colour = hud::colourName(inspection.number);
            if (colour) std::swprintf(text, std::size(text), L"AAO Strategy Inspector: %hs keeper  (%ls: next)", colour,
                hud::inspectKeyName);
            else std::swprintf(text, std::size(text), L"AAO Strategy Inspector: keeper %u  (%ls: next)",
                unsigned(inspection.number), hud::inspectKeyName);
        } else {
            std::swprintf(text, std::size(text), L"AAO Strategy Inspector: off  (%ls: show)", hud::inspectKeyName);
        }
        dk2::MyChatMessage *history = ui.chatHistory;
        for (int i = 0; i < 2; ++i) std::memcpy(&history[i], &history[i + 1], sizeof(dk2::MyChatMessage));
        constexpr size_t capacity = (sizeof(dk2::MyChatMessage) - offsetof(dk2::MyChatMessage, sendTarget)) / sizeof(wchar_t);
        auto *line = reinterpret_cast<wchar_t *>(&history[2].sendTarget);
        std::memset(line, 0, capacity * sizeof(wchar_t));
        wcsncpy_s(line, capacity, text, _TRUNCATE);
        history[2].expireTime = int(dk2::getTimeMs() + 10000);
        ui.chatUpdated = 1;
    }

    // Locks the frame the 3D engine has just drawn (MyWindow::getCurOffScreenSurf, the surface the engine renders to:
    // CPCEngineInterface init3d) with the game's own lock, as MyWindow::takeScreenshot does, draws and unlocks.
    void drawFrame() {
        auto &window = dk2::MyWindow_instance;
        dk2::MyDdSurfaceEx *surface = window.getCurOffScreenSurf();
        if (!surface) return;
        if (window.f48) { // the frame is already locked by the game's 2D drawing: never lock it twice
            ++busyFrames;
            return;
        }
        int status = 0;
        void *bits = nullptr;
        // A failed lock holds nothing; from here on every path unlocks (a null picture is an unsupported frame).
        if (*dk2::MyDdSurfaceEx_resolveDesc(&status, surface, &bits) < 0) {
            ++lockFailures;
            if (!lockFailureReported) {
                lockFailureReported = true;
                char extra[48];
                std::snprintf(extra, sizeof(extra), "lock_status=0x%08X", unsigned(status));
                emit("LOCK_FAILED", extra);
            }
            return;
        }
        const dk2::MySurface &described = surface->surf; // filled from the lock (MyDdSurfaceEx::fillDesc 005B80F0)
        hud::Canvas canvas;
        canvas.pixels = static_cast<uint8_t *>(bits);
        canvas.width = described.size.w;
        canvas.height = described.size.h;
        canvas.pitch = described.lPitch;
        canvas.format = hud::PixelFormat::of(described.desc.dwRBitMask, described.desc.dwGBitMask,
            described.desc.dwBBitMask, described.desc.dwRGBBitCount);
        const hud::Layout layout = hud::layoutPanel(panel, canvas.width, canvas.height);
        if (!canvas.valid()) {
            ++unsupportedFrames;
        } else if (!layout.scale) {
            ++misfitFrames;
        } else {
            hud::drawPanel(canvas, panel, layout);
            ++framesDrawn;
            // The inspector below the table, at the table's scale; without room for it the table alone is drawn.
            if (inspectorValid) {
                const hud::Layout below = hud::layoutBelow(inspectorPanel, layout, canvas.width, canvas.height);
                if (below.scale) hud::drawPanel(canvas, inspectorPanel, below);
                else ++inspectorMisfits;
            }
        }
        dk2::MyDdSurfaceEx_unlock(surface);
        if (!canvas.valid() && !unsupportedReported) {
            unsupportedReported = true;
            char extra[160];
            std::snprintf(extra, sizeof(extra), "surface=%dx%d bits=%u pitch=%d r_mask=0x%X g_mask=0x%X b_mask=0x%X",
                canvas.width, canvas.height, unsigned(described.desc.dwRGBBitCount), canvas.pitch,
                unsigned(described.desc.dwRBitMask), unsigned(described.desc.dwGBitMask), unsigned(described.desc.dwBBitMask));
            emit("SURFACE_UNSUPPORTED", extra);
        } else if (canvas.valid() && !layout.scale && !misfitReported) {
            misfitReported = true;
            char extra[64];
            std::snprintf(extra, sizeof(extra), "surface=%dx%d", canvas.width, canvas.height);
            emit("PANEL_DOES_NOT_FIT", extra);
        } else if (layout.scale && canvas.valid() && !firstFrameReported) {
            firstFrameReported = true;
            char extra[200];
            std::snprintf(extra, sizeof(extra),
                "surface=%dx%d bits=%u windowed=%d scale=%d panel=%dx%d panel_x=%d panel_y=%d keepers=%u",
                canvas.width, canvas.height, unsigned(described.desc.dwRGBBitCount), window.isWindowed, layout.scale,
                layout.panel.w, layout.panel.h, layout.panel.x, layout.panel.y, snapshot.count);
            emit("FIRST_FRAME", extra);
        }
    }
}

void aao::observerHudKeyboard(unsigned dik, bool pressed) {
    if (dik == hud::inspectKeyDik) {
        // As F11 below: one request per press, only in a match with the HUD, never for a key typed elsewhere. The
        // inspector needs the HUD shown; the request is applied by the game loop (tickObserverHud).
        if (!inspectKey.press(pressed, GetTickCount64()) || !state.matchActive || !state.allowed) return;
        if (!aao::backgroundAcceptsHotkey()) {
            InterlockedIncrement(&keyRefusals);
            return;
        }
        InterlockedIncrement(&inspectRequests);
        return;
    }
    if (dik != hud::toggleKeyDik) return;
    // One request per press: a held key asks once (hud::KeyEdge).
    if (!toggleKey.press(pressed, GetTickCount64()) || !state.matchActive || !state.allowed) return;
    // As the Observer hotkey: in Background Execution mode a key typed into another application is not a request.
    if (!aao::backgroundAcceptsHotkey()) {
        InterlockedIncrement(&keyRefusals);
        return;
    }
    InterlockedIncrement(&keyRequests);
}

void aao::beginObserverHud() {
    InterlockedExchange(&keyRequests, 0);
    observerConfigured = aao::observerEnabled();
    const auto &config = dk2::MyResources_instance.gameCfg;
    const int playMode = int(config.useFe_playMode);
    state.beginMatch(observerConfigured,
        aao::match::playableMapLoad(playMode, config.useFe3d != 0, config.useFe2d_unk1 != 0), playMode);
    snapshotValid = false;
    InterlockedExchange(&inspectRequests, 0);
    inspection = {};
    inspectorValid = false;
    inspections = inspectorMisfits = 0;
    lastDrawCount = dk2::g_drawSceneCount_76520C;
    framesDrawn = lockFailures = unsupportedFrames = busyFrames = misfitFrames = 0;
    firstFrameReported = unsupportedReported = lockFailureReported = misfitReported = false;
    refusalReported = false;
    InterlockedExchange(&keyRefusals, 0);
    if (!observerConfigured) return;
    char extra[48];
    std::snprintf(extra, sizeof(extra), "play_mode=%d", playMode);
    emit(state.allowed ? "MATCH_BEGIN" : (playMode == hud::networkPlayMode ? "REFUSED_NETWORK_GAME" : "NOT_A_MATCH"), extra);
}

void aao::endObserverHud() {
    if (!state.matchActive) return;
    if (observerConfigured && state.allowed) emit("MATCH_END", nullptr);
    state.endMatch();
    InterlockedExchange(&keyRequests, 0);
    snapshotValid = false;
}

void aao::tickObserverHud(dk2::CDefaultPlayerInterface &ui, bool inMenu) {
    if (!state.matchActive || !state.allowed) return;
    if (InterlockedExchange(&keyRequests, 0) && state.toggle()) {
        showIndicator(ui);
        emit("HOTKEY", nullptr);
    }
    // F8: the next keeper of the inspector. With the HUD hidden the key does nothing (nothing would be seen).
    if (InterlockedExchange(&inspectRequests, 0) && state.visible) {
        if (!snapshotValid) readSnapshot();
        inspection.next(snapshot);
        ++inspections;
        snapshotValid = false; // read again with the new selection before the next drawing
        showInspection(ui);
        char extra[64];
        std::snprintf(extra, sizeof(extra), "inspected_keeper=%u inspections=%u", unsigned(inspection.number), inspections);
        emit("INSPECTOR_KEY", extra);
    }
    // The first press of the match that the focus rule refused, so that a key without effect is seen in the log.
    if (!refusalReported && keyRefusals) {
        refusalReported = true;
        emit("HOTKEY_REFUSED", "cause=game_window_not_in_front");
    }
    // One drawing per scene the engine drew (the native counter engine_drawScene increments): a loop pass without a
    // new frame, or a frame presented twice, is not drawn over again.
    const int drawn = dk2::g_drawSceneCount_76520C;
    const bool newFrame = drawn != lastDrawCount;
    lastDrawCount = drawn;
    if (!newFrame || !state.shouldDraw(inMenu)) return;
    if (!snapshotValid || snapshot.tick != currentTick()) readSnapshot();
    drawFrame();
}

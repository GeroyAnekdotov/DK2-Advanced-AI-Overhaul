// Created and maintained by GeroyAnekdotov.
// Copyright (c) 2026 GeroyAnekdotov.
//
// The module "aao": the complete AAO as one independent DLL on the shared Flame core of the Flame Mod Loader.
//
// AAO's build puts calls of AAO into 19 files of Flame (flame-integration.patch). Here every one of those calls
// stands in a callback of an event of the module interface, in a wrapped or added button of the front end, or in a
// function of the game the module replaces. What has no place here is listed at the end of this file.
//
// AAO's sources are those of the standalone build, compiled with AAO_FLAME_MODULE: the player's behaviour files are
// in the settings folder of the mod (native_keeper.cpp). What they need of Flame itself is in flame_services.cpp, on
// top of the host table; how AAO starts without its launcher is in start_options.cpp.
// tests/test_mod_loader_module.py fails when a call AAO's version of Flame makes has no place here.
//

#include <flame_module.h>

#include <dk2/CWorld.h>
#include <dk2/button/CButton.h>
#include <dk2/button/button_types.h>
#include <dk2/components/CFrontEndComponent.h>
#include <dk2/MyGameSession.h>
#include <dk2/gui/ButtonCfg.h>
#include <dk2/gui/RenderButtonTextInfo.h>
#include <dk2/gui/main/main_layout.h>
#include <dk2/resources/MyResources.h>
#include <dk2/text/render/MyTextRenderer.h>
#include <dk2_functions.h>
#include <dk2_globals.h>

#include "aao_core.h"
#include "aao_version.h"
#include "ai_diagnostics.h"
#include "ai_vs_ai.h"
#include "background_runtime.h"
#include "cheats_runtime.h"
#include "lobby_keepers.h"
#include "match_seed.h"
#include "observer_hud_runtime.h"
#include "observer_runtime.h"
#include "skirmish_setup.h"

#include "services.h"

static void __cdecl init(const FlameHost *host);

// AAO's one option of Flame, "aao:diagnostics" (ai_diagnostics.cpp). A module declares its options, and Flame keeps
// them in [modules.aao] of flame\config.toml.
static const FlameOptionDecl kOptions[] = {
    {"diagnostics", FLAME_OPTION_BOOL, "Record DK2 AAO Skirmish diagnostics", 1, 0.0f, nullptr},
};
FLAME_MODULE_WITH_OPTIONS("aao", AAO_VERSION, init, kOptions, 1);

// The claims. The bodies are unchanged copies (the build script cuts the first four out of AAO's versions of
// Flame's files), so the decorated names are given to the linker directly.
//   00500C20  MyComputerPlayer::tick                  the computer player's tick; Flame implements it
//   00545FC0  Button_addAiPlayer                      a computer keeper is added in the lobby; Flame implements it
//   0053FC40  CFrontEndComponent::lobbyMapWasChanged  the lobby's map was changed; Flame implements it
//   00441B00  CBridge::fun_441B00                     Observer Mode
//   005119C0  GameActionHandler::handle138            human_commands.cpp: observes, and calls the original
//   00508200  MyTaskStack::fun_508200                 engine_guards.cpp: a player without a task list has no task
//   004CD000  MyGlobNav_workWithTriangles1            engine_guards.cpp: the open list of a path search holds every triangle
//   004CD490  MyGlobNav_workWithTriangles2            engine_guards.cpp: the same, the other way round
//   004CFFD0  sub_4CFFD0                              engine_guards.cpp: a quotient that does not fit is no crossing
//   00507A30  resetSceneObjectCount                   engine_guards.cpp: the count of free tags, one too high, corrected
//   0045A000  CState::leavingDungeon_195_45A000       engine_guards.cpp: a leaving creature on a tile without a room
//   0047B590  StateGroup_cpp_47B590                   engine_guards.cpp: a tortured creature that belongs to no room
//   004E5650  CRoom::sub_4E5650                       engine_guards.cpp: the capture of a room ends; its collection takes no foreign thing
//   00507E40  MyTaskStack::getTaskByListHeadIdx       engine_guards.cpp: the same for the first task of a list
//   00507BB0  MyTaskStack::fun_507BB0                 engine_guards.cpp: the same for a new task
//   004539B0  MyMapElement::sub_4539B0                engine_guards.cpp: a tile outside the map's table is no room tile
//   00538AC0  CFrontEndComponent_createScrimishGame   the Skirmish lobby is entered; below in this file
// Not claimed, because the shared core has the correction: 005090C0 (map edge) and 004FE0B0 (the recall's radius).
// Not claimed either: 0059D760 CPCEngineInterface::tryReinit3d (Background Execution).
#pragma comment(linker, "/EXPORT:?tick@MyComputerPlayer@dk2@@QAEHXZ")
#pragma comment(linker, "/EXPORT:?Button_addAiPlayer@dk2@@YAEHHPAUCFrontEndComponent@1@@Z")
#pragma comment(linker, "/EXPORT:?lobbyMapWasChanged@CFrontEndComponent@dk2@@QAEDH@Z")
#pragma comment(linker, "/EXPORT:?fun_441B00@CBridge@dk2@@QAEHHH@Z")
#pragma comment(linker, "/EXPORT:?handle138@GameActionHandler@dk2@@QAEHPAUCWorld@2@IPAUGameAction@2@@Z")
#pragma comment(linker, "/EXPORT:?fun_508200@MyTaskStack@dk2@@QAEHEPAG0@Z")
#pragma comment(linker, "/EXPORT:?sub_4E5650@CRoom@dk2@@QAEDG@Z")
#pragma comment(linker, "/EXPORT:?MyGlobNav_workWithTriangles1@dk2@@YAHHHPAH@Z")
#pragma comment(linker, "/EXPORT:?MyGlobNav_workWithTriangles2@dk2@@YAHHHPAH@Z")
#pragma comment(linker, "/EXPORT:?sub_4CFFD0@dk2@@YAHPAHHHHH@Z")
#pragma comment(linker, "/EXPORT:?resetSceneObjectCount@dk2@@YGHXZ")
#pragma comment(linker, "/EXPORT:?leavingDungeon_195_45A000@CState@dk2@@QAEHXZ")
// AAO's function is named here itself. The name of the game is only an /ALTERNATENAME of it (engine_guards.cpp), and the
// linker finds that name in DKII.lib first: the export would be a jump through the import, which the loader points back
// to the export. The game then hangs as soon as a creature is tortured.
#pragma comment(linker, "/EXPORT:?StateGroup_cpp_47B590@dk2@@YEHPAUCState@1@@Z=?tortureTick@guards@aao@@YIHPAUCState@dk2@@@Z")
#pragma comment(linker, "/EXPORT:?getTaskByListHeadIdx@MyTaskStack@dk2@@QAEHEPAD@Z")
#pragma comment(linker, "/EXPORT:?fun_507BB0@MyTaskStack@dk2@@QAEHDPAG0@Z")
#pragma comment(linker, "/EXPORT:?sub_4539B0@MyMapElement@dk2@@QAEHDGH@Z")

namespace {

    constexpr int32_t kSkirmishWindow = MWID_Scirmish;
    constexpr int kNetworkGame = 3;  // GameCfg::useFe_playMode

    // ---- CGameComponent.cpp: 13 calls before the game loop, 8 after it ----
    void __cdecl onLoop(uint32_t event, void *data, void *) {
        const auto *loop = (const FlameLoopInfo *) data;
        if(event == FLAME_EVENT_BEFORE_GAME_LOOP) {
            const bool loadedFromSave = loop->from_save != 0;
            aao::prepareAiVsAiMatch(loadedFromSave);
            aao::applySkirmishSetup(loadedFromSave);
            aao::designateKeepers(loadedFromSave);
            aao::applyMatchSeed(loadedFromSave);
            aao::beginMapLoad(loadedFromSave);
            aao::beginKeeperMatch();
            aao::beginMatch(loadedFromSave);
            aao::beginAiVsAiMatch();
            aao::beginSkirmishSetup();
            if(loadedFromSave) aao::loadGameResult(true);
            aao::beginObserverMatch();
            aao::beginObserverHud();
            aao::beginBackgroundMatch();
            aao::beginCheatMatch(loadedFromSave);
        } else {
            aao::endAiVsAiMatch();
            aao::endBackgroundMatch();
            aao::endObserverHud();
            aao::endObserverMatch();
            aao::endCheatMatch();
            aao::endKeeperMatch();
            aao::endMatch();
            aao::endMapLoad();
        }
    }

    // ---- CGameComponent.cpp: once a frame, Observer, cheats, Observer panel; and the frame of Background Execution ----
    void __cdecl onFrame(uint32_t, void *data, void *) {
        const auto *frame = (const FlameFrame *) data;
        if(auto *session = (dk2::MyGameSession *) frame->game_session; session && session->pPlayer) {
            aao::tickObserver(*session->pPlayer, session->pBridge);
            aao::tickCheats(*session->pPlayer);
            aao::tickObserverHud(*session->pPlayer, session->inMenu != 0);
        }
        aao::tickBackground(frame->will_present != 0);
    }

    // ---- MyGameSession.cpp: after each tick of the world ----
    void __cdecl onWorldTick(uint32_t, void *data, void *) {
        auto *session = (dk2::MyGameSession *) ((const FlameWorldTick *) data)->game_session;
        if(session && session->pPlayer && session->pWorld) aao::sampleKeepers(*session->pWorld, session->pPlayer->playerTagId);
    }

    // ---- CWorld.cpp: saveToFile. The save is the engine's; AAO writes its memory file beside it ----
    void __cdecl onSave(uint32_t, void *data, void *) {
        const auto *save = (const FlameSaveResult *) data;
        aao::saveGameResult(save->ok != 0);
        if(save->ok) aao::savedGameWritten(save->path);
    }

    // ---- CGameComponent.cpp (a load before the match) and CWorld.cpp (a load inside a level) ----
    void __cdecl onLoad(uint32_t, void *data, void *) {
        const auto *load = (const FlameLoadResult *) data;
        // AAO reads its memory file right before the game's loader runs and holds the lobby's rows while it runs.
        // Holding them is the shared core's work (flame:keep-saved-keepers), so nothing has to happen before the
        // load. The two calls stand here with nothing between them: the file is read, the rows are noted for AAO's
        // record, and AAO's own hold ends before anything can see it.
        aao::savedGameLoadBegins(load->path);
        aao::savedGameLoadEnds();
        const bool network = dk2::MyResources_instance.gameCfg.useFe_playMode == kNetworkGame;
        if(!network && flame_host->flame_switch("keep_saved_keepers") != 1) {
            flame_host->log_at(&flame_module, FLAME_LOG_ERROR,
                               "flame:keep-saved-keepers is off: the game has started the computer keepers of this save anew");
        }
        if(!load->in_place) {
            if(!load->ok) aao::loadGameResult(false);  // a good one is reported at BEFORE_GAME_LOOP, as AAO does
            return;
        }
        if(load->ok && !network) {
            aao::loadKeeperMatch();
            aao::observerWorldReloaded();
            aao::cheatsWorldReloaded();
        }
        aao::inPlaceLoadResult(load->ok != 0, load->game_tick_before);
        if(load->ok && !network) aao::reportSavedSeats();
    }

    // ---- MyDxKeyboard.cpp: a cheat key is kept from the game ----
    void __cdecl onKey(uint32_t, void *data, void *) {
        auto *key = (FlameKey *) data;
        if(aao::cheatKeyboard(key->key, key->pressed != 0)) {
            key->handled = 1;
            return;
        }
        aao::observerKeyboard(key->key, key->pressed != 0);
        aao::observerHudKeyboard(key->key, key->pressed != 0);
    }

    // ---- the Skirmish lobby: win_skirmish.cpp (the window's table) and button_functions.cpp ----
    typedef int (__cdecl *ClickFn)(uint32_t, int, dk2::CFrontEndComponent *);
    void *previousStart = nullptr, *previousMapSelect = nullptr;

    // Button 533 starts the Skirmish (command 90). AAO's call stands in the middle of that command: the rows are
    // written by then, and what follows reads none of the values AAO writes. So it can follow the whole command.
    int __cdecl start(uint32_t idx, int command, dk2::CFrontEndComponent *frontEnd) {
        const int result = ((ClickFn) previousStart)(idx, command, frontEnd);
        dk2::MyResources_instance.gameCfg.useFe_unkTy = int(aao::lobby::matchStarts(*frontEnd));
        return result;
    }

    // Button 454 opens the map list (command 88). The game shows the first map of the multiplayer list there; AAO
    // selects the entry of the lobby's map in the Skirmish list and overwrites that.
    int __cdecl mapSelect(uint32_t idx, int command, dk2::CFrontEndComponent *frontEnd) {
        const int result = ((ClickFn) previousMapSelect)(idx, command, frontEnd);
        aao::lobby::mapSelectOpens(*frontEnd, frontEnd->findBtnBySomeId(477, MWID_Skirmish_MapSelect));
        return result;
    }

    // ---- dkii_exe_functions.cpp: the line "AAO v... Loaded" of the main menu, as a text of its own ----
    constexpr uint32_t kVersionLine = 6817;  // an id the main menu does not have

    int __cdecl renderVersionLine(dk2::CButton *line, dk2::CFrontEndComponent *frontEnd) {
        if(!line || !frontEnd) return 0;
        dk2::AABB scaled, screen = *line->getScreenAABB(&scaled);
        const dk2::AABB area = *frontEnd->cgui_manager.scaleAabb_2560_1920(&scaled, &screen);
        wchar_t text[] = L"AAO v" AAO_VERSION L" Loaded";
        uint8_t converted[64];
        if(!dk2::UniToMb_convert(text, converted, sizeof(converted))) return 0;
        dk2::AABB bounds = area;
        bounds.minX += 4;
        uint8_t storage[sizeof(dk2::MyTextRenderer)];
        auto &renderer = *(dk2::MyTextRenderer *) storage;
        renderer.constructor();
        int status = 0;
        renderer.selectMyCR(&status, 0);
        renderer.selectMyTR(&status, 2);
        renderer.renderText(&status, &bounds, converted, &dk2::g_FontObj2_instance, nullptr);
        renderer.destructor();
        return 0;
    }

    // The buttons AAO adds, with the values of AAO's version of win_skirmish.cpp.
    dk2::ButtonCfg teamHeader() {
        return {BT_CTextBox, aao::lobby::teamHeader, 0, NULL, NULL, 0, 0, 0, 0, 0,
                548, 460, 408, 80, 0, 0, 0, 0, 0, NULL, (void *) aao::lobby::renderTeamHeader, 0, 0, 0, 0, 0};
    }
    dk2::ButtonCfg teamCell(unsigned item) {
        return {BT_CClickButton, aao::lobby::teamCell + item, 0, (void *) aao::lobby::teamCellLeftClick,
                (void *) aao::lobby::teamCellRightClick, 0, 0, item, 0, 0,
                548, int16_t(536 + 75 * item), 408, 75, 0, 0, 408, 75, 0, NULL, (void *) aao::lobby::renderTeamCell, 0, 0, 0, 0, 0};
    }
    dk2::ButtonCfg colourButton() {
        return {BT_CClickButton, aao::lobby::colourButton, 0, (void *) aao::lobby::colourLeftClick,
                (void *) aao::lobby::colourRightClick, 0, 0, 0, 0, 0,
                64, 892, 660, 108, 0, 0, 660, 108, 0, NULL, (void *) dk2::CClickButton_render_532670, 0, 0, 0, 0x00090001, 32};
    }
    dk2::ButtonCfg versionLine() {  // right above the version text of the game (button 689)
        return {BT_CTextBox, kVersionLine, 0, NULL, NULL, 0, 0, 0, 0, 0,
                0, 1690, 900, 50, 0, 0, 0, 0, 0, NULL, (void *) renderVersionLine, 0, 0, 0, 0, 0};
    }

    void __cdecl onLayout(uint32_t, void *, void *) {
        const FlameHost *host = flame_host;
        void *behind = nullptr;
        bool all = true;
        const auto wrap = [&](uint32_t button, uint32_t slot, void *fn, void **previous) {
            all &= host->frontend_wrap(&flame_module, kSkirmishWindow, button, slot, fn, previous) != 0;
        };
        const auto add = [&](int32_t window, uint32_t before, const dk2::ButtonCfg &button) {
            all &= host->frontend_add(&flame_module, window, before, &button) != 0;
        };
        // these four call the game's own functions by name, as they do in AAO's build
        wrap(86, FLAME_BUTTON_ARG2, (void *) aao::lobby::playerRow, &behind);
        wrap(86, FLAME_BUTTON_RENDER, (void *) aao::lobby::renderPlayers, &behind);
        wrap(681, FLAME_BUTTON_LEFT_CLICK, (void *) aao::lobby::leftClick, &behind);
        wrap(681, FLAME_BUTTON_RIGHT_CLICK, (void *) aao::lobby::rightClick, &behind);
        wrap(533, FLAME_BUTTON_LEFT_CLICK, (void *) start, &previousStart);
        wrap(454, FLAME_BUTTON_LEFT_CLICK, (void *) mapSelect, &previousMapSelect);
        // the Team column stands before the list (86): the first button under the cursor takes a click
        add(kSkirmishWindow, 86, teamHeader());
        for(unsigned item = 0; item < aao::lobby::teamCells; ++item) add(kSkirmishWindow, 86, teamCell(item));
        add(kSkirmishWindow, FLAME_BUTTON_AT_END, colourButton());
        add(MWID_Main, FLAME_BUTTON_AT_END, versionLine());
        if(!all) host->log_at(&flame_module, FLAME_LOG_ERROR, "a control of AAO's lobby could not be placed: the lobby is not complete");
    }

    // ---- button_render.cpp: the labels of AAO's profiles and colours ----
    void __cdecl onLabels(uint32_t, void *data, void *) {
        auto *list = (FlameFrontendLabels *) data;
        if(list->window != kSkirmishWindow) return;
        auto *labels = (dk2::RenderButtonTextInfo *) list->labels;
        // AAO takes the place of a label in the list for the number of its picture. That holds while no text box of
        // the window has a picture before the list, as in the original window.
        if(list->first_picture != 0) {
            flame_host->log_at(&flame_module, FLAME_LOG_ERROR, "another module changed the texts of the Skirmish lobby: no labels of AAO there");
            return;
        }
        // The result is a list of AAO's own: the entries that were there, then AAO's.
        const dk2::RenderButtonTextInfo *full = aao::lobby::withLabels(dk2::CFrontEndComponent_instance, list->window, labels);
        if(full == labels) return;  // no room, or not the list AAO knows: nothing is added
        for(uint32_t i = list->count; i < list->capacity && full[i].btnId; ++i) {
            labels[i] = full[i];
            list->count = i + 1;
        }
    }

    // ---- flame_main.cpp: the diagnostics start and stop ----
    void __cdecl onShutdown(uint32_t, void *, void *) { aao::closeDiagnostics(); }

}

// 00538AC0, called when the player opens the Skirmish lobby: it empties the rows (command 21), makes row 0 the human's
// and adds the first computer keeper. AAO's call stands inside command 21; it reads nothing of the lobby.
uint8_t __cdecl dk2::CFrontEndComponent_createScrimishGame(CFrontEndComponent *frontEnd) {
    FLAME_REPLACES;
    static const auto previous = FLAME_PREVIOUS(&dk2::CFrontEndComponent_createScrimishGame);
    aao::lobby::lobbyOpens(*frontEnd);
    return previous(frontEnd);
}

static void __cdecl init(const FlameHost *host) {
    services::startOptions();  // the environment AAO reads, before anything of AAO runs
    services::start(host);  // the option and the two switches of Flame, before AAO's code reads them
    host->on(&flame_module, FLAME_EVENT_BEFORE_GAME_LOOP, onLoop, nullptr);
    host->on(&flame_module, FLAME_EVENT_AFTER_GAME_LOOP, onLoop, nullptr);
    host->on(&flame_module, FLAME_EVENT_FRAME_DRAWN, onFrame, nullptr);
    host->on(&flame_module, FLAME_EVENT_WORLD_TICK, onWorldTick, nullptr);
    host->on(&flame_module, FLAME_EVENT_SAVE_RESULT, onSave, nullptr);
    host->on(&flame_module, FLAME_EVENT_LOAD_RESULT, onLoad, nullptr);
    host->on(&flame_module, FLAME_EVENT_KEYBOARD, onKey, nullptr);
    host->on(&flame_module, FLAME_EVENT_FRONTEND_LAYOUT, onLayout, nullptr);
    host->on(&flame_module, FLAME_EVENT_FRONTEND_LABELS, onLabels, nullptr);
    host->on(&flame_module, FLAME_EVENT_SHUTDOWN, onShutdown, nullptr);
    aao::initDiagnostics();
}

// What of AAO's changes to Flame has no place in this module:
//
//   - Background Execution: aao::backgroundContinueInactive (MyGameSession::tick),
//     aao::backgroundPresentFrame (the game loop), aao::backgroundWindowActiveFlag (CWindowTest.cpp) and the
//     AAO branch of CPCEngineInterface::tryReinit3d change decisions of Flame's own loop. The interface has
//     notifications there, no decisions. The mode's bookkeeping (begin, end, tick) is called above.
//   - The hooks of the development instrumentation (src/instrumentation.h; the calls named runner... in the game
//     loop, the program's start, the display's creation, MyGameSession::tick, CWindowTest.cpp,
//     CPCEngineInterface::tryReinit3d and the front end, and the two
//     counts in CPlayer::dropThingFromHand): they belong to a development build of the standalone game. The module
//     links the empty hooks (src/instrumentation_none.cpp) and never calls those of Flame's own loop.
//   - The format of tables in flame\config.toml: a fix of Flame itself.
//   - The window size choice is part of the shared core now (flame:window-size).
//   - The Game Speed of the Skirmish lobby, the guard at the map's edge and the radius of the recall are corrections of
//     the shared core now (flame:keep-skirmish-speed, map_edge_guard, MyComputerPlayer.cpp).
//   - A network lobby whose only human starts a match calls command 90 without button 533: AAO's lobby choices do
//     not reach such a match. AAO plays in a local Skirmish only.
//

// Created and maintained by GeroyAnekdotov.
// Copyright (c) 2026 GeroyAnekdotov.
#pragma once

// The developer-only AI vs AI test mode (src/ai_vs_ai.cpp). With DK2_AAO_AI_VS_AI=ON a local Skirmish hands the local
// keeper slot (logical keeper 3, otherwise the passive human) to the native computer player with the Master Keeper
// profile once the map has loaded: the same two native calls the slot binder 0050C800 makes for every computer slot
// above 3 (CPlayer::initAsAiPlayer 004BB800, CPlayer::setAiLevel 004BB850 with profile 0). The human only observes: the
// local keeper commands are refused at the queued-action dispatcher. With DK2_AAO_AI_VS_AI unset or OFF every entry
// point returns the native value and nothing is recorded.
//
// DK2_AAO_ROOM_KEEPER (3 to 9) names the keeper AAO plays without a choice in the lobby, so there are two arrangements:
//   aao_local    (the default of the launchers) the designated keeper is the local slot 3: the keeper the observer's
//                own interface belongs to is the AAO keeper, so its dig marks and the other native indicators of the
//                local player are visible; the stock keeper is a computer opponent of the lobby.
//   stock_local  the designated keeper is a computer slot 4 to 9; the local slot is the stock keeper.
// Every further computer keeper is what the lobby says, an original personality or an AAO profile; AAO may play several
// keepers of the match, or all of them. Every other one runs the unchanged native computer player.
#include <cstdint>

namespace dk2 { struct CWorld; struct MyComputerPlayer; }

namespace aao {
    // "on" or "off": the configured mode, for SESSION_BEGIN.
    const char *aiVsAiConfigName();
    bool aiVsAiConfigured();
    // After the level load and CWorld::sub_511280, before the match records begin (Flame CGameComponent).
    void prepareAiVsAiMatch(bool loadedFromSave);
    // The logical number of the local keeper the native computer player took over for this match, 0 without a
    // takeover. Keeper 3 in the original seating; any keeper of the map when the lobby seated the local row elsewhere.
    unsigned aiVsAiLocalKeeper();
    // After beginMatch: the setup record (AI_VS_AI).
    void beginAiVsAiMatch();
    // Every native computer-player tick, before the keeper module: counts the ticks of every computer keeper
    // (runtime evidence that each plays).
    void noteAiVsAiComputerTick(const dk2::MyComputerPlayer &computer);
    // GameActionHandler::handle138: true when a queued keeper command of the local slot must be refused because a
    // computer player controls that slot (the observer has no keeper controls).
    bool aiVsAiRefusesLocalCommand(const dk2::CWorld &world, uint32_t owner, uint32_t kind);
    // Before endMatch: the summary record.
    void endAiVsAiMatch();
}

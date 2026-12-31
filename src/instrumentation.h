// Created and maintained by GeroyAnekdotov.
// Copyright (c) 2026 GeroyAnekdotov.
#pragma once

// The hooks of AAO's internal development instrumentation.
//
// The game's loop, the window, the keeper's tick and the diagnostics call these functions at fixed places. A build for
// players links instrumentation_none.cpp, where every one of them is empty and answers the native value: such a build
// has no instrumentation, and nothing of it is part of its source. A development build links another implementation
// in its place. The callers are the same text and the same object code in both: no hook is asked by a decision of a
// computer keeper, none changes the game's state, draws a random number or gives an order, and the functions that
// return a value return the native one unless a development run asks otherwise.

#include <cstdint>

#include "work_facts.h"

struct IDirectDraw;
struct _GUID;

namespace dk2 {
    struct CFrontEndComponent; struct CPlayer; struct CWorld; struct GameActionCtx; struct MyComputerPlayer;
    struct MyGameSession;
}

namespace aao {
    // --- The program's start (Flame). Native answers: Native, the native value, false, nothing done. ---
    // How the program goes on once everything is initialized: natively; into a match that is set up already; not at all.
    enum class RunStart : uint8_t { Native, SetUp, Refused };
    RunStart runnerStart(dk2::CFrontEndComponent &frontEnd);
    // The name of the game's one-instance rule, and the processors the process keeps to.
    const char *runnerInstance(const char *native);
    unsigned runnerProcessors(unsigned native);
    // The display object and the list of displays: true when they were given here, false when the native ones are to be used.
    bool runnerDisplay(IDirectDraw **display);
    bool runnerDisplays(int (__stdcall *callback)(_GUID *, char *, char *, void *), void *context);
    // A part of the start was reached (`name`: a literal).
    void runnerMoment(const char *name);

    // --- The game's loop and window (Flame). Native answers: false, the native show command, nothing done. ---
    bool runnerActive();
    // True when nothing is to be shown: the window stays hidden and in the back, no picture is loaded for the screen.
    bool runnerUnseen();
    // The command the game window is shown with.
    int runnerShowCommand(int native);
    // Every iteration of a front-end loop.
    void runnerFrontEnd(dk2::CFrontEndComponent &frontEnd);
    // After the level is loaded and the match records have begun.
    void runnerBeginMatch();
    // Every iteration of the game loop, before the session tick: true when the loop must end.
    bool runnerLoop();
    // MyGameSession::tick, when the native pacing has no further tick for this call: true when one more is delivered
    // (`actions` is then filled as the native collectGameActions fills it).
    bool runnerExtraTick(dk2::MyGameSession &session, dk2::GameActionCtx &actions);
    // After every world tick.
    void runnerWorldTick(dk2::CWorld &world);
    // True while the 3D frame is left undrawn and unpresented.
    bool runnerSkipsFrame();
    // After the game loop, before the match records end: true when the process is to end instead of returning to the
    // front end.
    bool runnerEndMatch();

    // --- The hand (Flame's CPlayer::dropThingFromHand): it was called, and it dropped a thing. ---
    void noteHandDropTry(const dk2::CPlayer &player);
    void noteHandDrop(const dk2::CPlayer &player);
}

namespace aao::instrument {
    // A match with diagnostics begins: every count starts again.
    void matchBegins();
    // The boundaries of a computer keeper's tick (ai_diagnostics.h, TickBudget): its begin, the change from the step
    // `current` to the step `next` with `left` units of the action budget left, and its end. They read the keeper.
    void tickBegins(const dk2::MyComputerPlayer &computer, unsigned char left);
    void tickBoundary(const dk2::MyComputerPlayer &computer, unsigned current, unsigned char left, unsigned next);
    void tickEnds(const dk2::MyComputerPlayer &computer, unsigned char left);
    // The counter of the action budget was changed by `change` units that are no step's work (BudgetTick::moved).
    void tickCounterMoved(const dk2::MyComputerPlayer &computer, int change);
    // The readiness test before the training review answered that no training is wanted.
    void armyReadyForTraining(const dk2::MyComputerPlayer &computer);
    // The training review is done with a fighter (recon::Memory::trainingGate).
    void trainingGate(const dk2::MyComputerPlayer &computer, uint16_t creature, uint8_t type, work::Gate gate);
    // The hand is about to put an Imp to work at the tile, or beside the unconscious creature `body` on it
    // (recon::Memory::impSent).
    void impSent(const dk2::MyComputerPlayer &computer, uint16_t imp, uint16_t body, int x, int y);
}

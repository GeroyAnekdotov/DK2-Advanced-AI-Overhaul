// Created and maintained by GeroyAnekdotov.
// Copyright (c) 2026 GeroyAnekdotov.
#pragma once

#include "match_log.h"

#include "action_budget.h"
#include "instrumentation.h"
#include "spell_prisoner_diagnostics.h"

namespace dk2 { struct CPlayer; struct CWorld; struct MyComputerPlayer; }

namespace aao {
    void initDiagnostics();
    void closeDiagnostics();
    // One match log per successful playable map load, in every game mode. beginMapLoad is called after the
    // level or save has loaded and before the game loop; endMapLoad after the game loop. A successful in-place save
    // load (inPlaceLoadResult) ends the current map load and begins the next one.
    void beginMapLoad(bool loadedFromSave);
    void endMapLoad();
    // Runtime evidence of AAO control for the match log: AAO configured this keeper inside its native AI tick
    // (Controller: the configuration is applied; Observe: it is only read and reported).
    void observeAaoEngagement(const dk2::MyComputerPlayer &computer, match::Authority authority);
    void beginMatch(bool loadedFromSave);
    void endMatch();
    void saveGameResult(bool success);
    void loadGameResult(bool success);
    void inPlaceLoadResult(bool success, unsigned tickBefore);
    void observeComputerTick(const dk2::MyComputerPlayer &computer);
    // The ACTION_BUDGET record, for every computer keeper: what the budget of its ticks went to (action_budget.h), once
    // per 600 ticks. Lives on the tick's stack; `left` is the tick's own counter, which it only reads.
    // The step boundaries are also where the keeper's spell records are compared, so a cast is reported
    // with the step that made it and the mana before and after it (spell_prisoner_diagnostics.h). `at` hides
    // BudgetTick::at; the tick calls it on this object.
    // The same boundaries are told to the development instrumentation (instrumentation.h), which a build for players
    // does not have.
    class TickBudget : public BudgetTick {
    public:
        TickBudget(const dk2::MyComputerPlayer &computer, const unsigned char &left)
            : BudgetTick(left), computer_(computer), stepLeft_(left) {
            spellTickBegin(computer);
            instrument::tickBegins(computer, left);
        }
        ~TickBudget();
        void at(unsigned step) {
            endSpellStep();
            instrument::tickBoundary(computer_, BudgetTick::step(), left(), step);
            BudgetTick::at(step);
        }
        // BudgetTick::moved, for every record that follows the counter: the budget, the spell steps, the instrumentation.
        void counterMoved(int change) {
            BudgetTick::moved(change);
            stepLeft_ = static_cast<unsigned char>(int(stepLeft_) + change);
            instrument::tickCounterMoved(computer_, change);
        }
        TickBudget(const TickBudget &) = delete;
        TickBudget &operator=(const TickBudget &) = delete;
    private:
        void endSpellStep() {
            const unsigned current = step();
            const unsigned char now = left();
            spellStepEnd(computer_, current < BudgetStepCount ? budgetStepName(current) : "tick_start",
                stepLeft_ > now ? unsigned(stepLeft_ - now) : 0u, current == BudgetBattleOrImps);
            stepLeft_ = now;
        }
        const dk2::MyComputerPlayer &computer_;
        unsigned char stepLeft_;
    };
    bool roomDiagnosticsEnabled(const dk2::CWorld &world);
    // An error written in every diagnostic mode, OFF included.
    void reportError(const char *text);
    void emitNativeAiDiagnostic(const char *event, const dk2::MyComputerPlayer &computer, const char *fields);
    // Read-only observers of the native readiness and attack planner call sites of the tick. They record what the
    // native routine did (including the creature level advances of the readiness routine 004FAB10) and do nothing for
    // an untraced keeper, so diagnostics cannot change behaviour.
    void watchNativeLevels(const dk2::MyComputerPlayer &computer);
    void observeNativeReadiness(const dk2::MyComputerPlayer &computer, int result, const char *context, bool admitted);
    void watchNativeAttack(const dk2::MyComputerPlayer &computer);
    void observeNativeAttack(const dk2::MyComputerPlayer &computer, int result);
    // AAO configuration evidence: KEEPER_PROFILE, BEHAVIOR_CONFIG, BEHAVIOR_APPLIED and AAO_ROOM_AREA.
    void emitKeeperConfiguration(const char *event, const dk2::MyComputerPlayer &computer, const char *fields);
    // ECONOMY_CORRECTION, an action of an [economy] correction (economic_stability.cpp). Written
    // while a match is active at every detail level and with every category filter, like the configuration evidence.
    void emitEconomyCorrection(const dk2::MyComputerPlayer &computer, const char *fields);
    // The records of the policy branches of the gold economy, the rooms the keeper cannot pay for and the room
    // construction priorities (ECONOMY_CORRECTION, CONSTRUCTION_POLICY, ROOM_REQUEST_POLICY), of the Combat Pit
    // preference (TRAINING_POLICY), of the expansion step (EXPANSION_OBJECTIVE) and of the creature expulsion
    // (CREATURE_POLICY), written under the same conditions as ECONOMY_CORRECTION.
    void emitPolicyBranch(const char *event, const dk2::MyComputerPlayer &computer, const char *fields);
    void sampleKeepers(dk2::CWorld &world, unsigned humanTag);
    bool humanCommandsEnabled(const dk2::CWorld &world);
    void emitHumanCommand(unsigned keeper, unsigned tick, const char *fields);
    // Developer-only Observer Mode state changes (local presentation only, never AI knowledge).
    void emitObserverEvent(unsigned tick, const char *fields);
    // AAO Observer HUD (observer_hud.cpp): its lifecycle, F11 and drawing outcome (local presentation only).
    void emitObserverHudEvent(unsigned tick, const char *fields);
    // Developer-only Background Execution: effective configuration and window state intervals.
    void emitBackgroundEvent(unsigned tick, const char *fields);
    // Cheats & Sandbox: configuration, each original cheat issued or refused, and its observed outcome.
    void emitCheatEvent(unsigned player, unsigned tick, const char *fields);
    // Developer-only AI vs AI mode: setup, the stock keeper's first tick, observer refusals, summary.
    void emitAiVsAiEvent(unsigned keeper, unsigned tick, const char *fields);
    void emitSkirmishSetupEvent(unsigned keeper, unsigned tick, const char *fields);
    // For the development instrumentation (instrumentation.h); a build for players never calls them.
    // keeperTraced: a match with diagnostics runs and this keeper's records are written.
    // emitKeeperRecord: a record of that keeper, written as its other periodic records are.
    // emitRuntimeRecord: a record of the run itself, written at once with the match it belongs to.
    bool keeperTraced(const dk2::MyComputerPlayer &computer);
    void emitKeeperRecord(const char *event, unsigned keeperTag, unsigned tick, const char *fields);
    void emitRuntimeRecord(const char *event, unsigned tick, const char *fields);
    void observeOriginalGoldUntag(const dk2::MyComputerPlayer &computer, unsigned task,
                                  unsigned x, unsigned y, int handlerResult);
    void observeGoldGate(const dk2::MyComputerPlayer &computer, int phase, bool searchAllowed, bool aaoOwnsSearch);
    void goldSearchReturned(const dk2::MyComputerPlayer &computer);
}

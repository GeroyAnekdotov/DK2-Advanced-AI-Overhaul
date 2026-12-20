// Created and maintained by GeroyAnekdotov.
// Copyright (c) 2026 GeroyAnekdotov.
#pragma once

// Read-only records of keeper spellcasting, prisoner custody, torture and conversion, for every keeper (the AAO keeper
// and the original computer player alike).
// Nothing here is read by a decision, draws a random number, calls an engine function or writes engine memory: it reads
// the players' spell records, the spell data, creatures, rooms and shots in place. Event schema:
// docs/DIAGNOSTICS_EVENTS.md ("Spellcasting and prisoners").

namespace dk2 { struct CWorld; struct MyComputerPlayer; }

namespace aao {
    // `keeper` is the player's tag, or -1 for a record of the whole match.
    using SpellPrisonerEmitter = void (*)(const char *event, int keeper, bool computer, unsigned tick, const char *fields);

    // A new observation (match or in-place load): forget every keeper, prisoner and pending heal.
    void resetSpellPrisonerDiagnostics();
    // Whether the records are wanted now (diagnostics Detailed or Full, a match is open, a category is enabled), and
    // where they go. The computer tick's step boundaries ask this flag before they read anything.
    void configureSpellPrisonerDiagnostics(bool enabled, SpellPrisonerEmitter emit);

    // The computer tick (Flame's MyComputerPlayer::tick through aao::TickBudget): its start, and the end of each step
    // the action budget names. A spell whose cast stamp changed during the step is reported with the step as its
    // context and the mana before and after the step. `spent` is the budget the step took; `battleOrImps` marks the
    // step of the battle step 00503060 and the Imp creation, where a spent action without a cast is a cast the engine
    // refused after its check (004BBF90 costs the action whatever it answers).
    void spellTickBegin(const dk2::MyComputerPlayer &computer);
    // Whether the AAO policy [prisoners] heal_tortured acts for this keeper (the selector of HEAL_NEED);
    // told by the keeper's prisoner step every time it runs. Diagnostics only.
    void notePrisonerHealPolicy(const dk2::MyComputerPlayer &computer, bool active);
    void spellStepEnd(const dk2::MyComputerPlayer &computer, const char *context, unsigned spent, bool battleOrImps);

    // The sweep, with the ownership sweep (every 12 ticks): research changes, casts made outside a computer tick, heal
    // outcomes, the heal needs of every computer keeper, captures, custody, torture progress and its outcome.
    void sampleSpellsAndPrisoners(const dk2::CWorld &world, unsigned tick);

    // The match ends: the prisoners still held are reported once more (from the last sample; nothing is read).
    void finishSpellPrisonerDiagnostics(unsigned tick);
}

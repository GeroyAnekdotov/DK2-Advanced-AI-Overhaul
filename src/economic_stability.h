// Created and maintained by GeroyAnekdotov.
// Copyright (c) 2026 GeroyAnekdotov.
#pragma once

// The memory and the records of the policy branches of gold economy stability, of the rooms the keeper cannot pay for
// and of the room construction priorities, and the second expiry of the tick's untag step.
//
// The gold economy rules are made inside the native decision paths (record in docs/AAO_NEXT_ARCHITECTURE.md):
//   - failed routes: the route dig 004FDC50 decides that a gold route failed (native_ai_reconstruction.cpp, routeDig);
//   - seam access: the seam dig 004FD750 marks only gold an Imp can approach (seamDigAtCursor);
//   - failed seams: the deposit scan 00501C10, the gold search 004FD590 and the price branch of room planning 004FC690
//     read the memory of failed seams (goldDepositScan, goldDepositSlot);
//   - stalled marks: giving them up is a rule of the tick's untag step (untagStalledGold below, called in the step).
// The reconstructions decide; this module keeps what they remember (Memory), writes what happened, and owns the stall
// watch. It issues no action: the stall rule calls the native gold untag 004FA7C0 through its dispatcher.

#include <cstdint>

#include "native_ai_reconstruction.h"

namespace dk2 { struct MyComputerPlayer; }

namespace aao::economy {
    // [economy] of AAO_Behavior_Normal.toml as far as this module needs it. The defaults are the native behaviour.
    struct Settings {
        // failed_gold_route_handling (branch of the route dig).
        bool failedGoldRoute = false;
        // gold_seam_access_check (branch of the seam dig).
        bool seamAccessCheck = false;
        // gold_stall_release_ticks (the tick's untag step): dig marks with no gold mined and no task added or finished
        // for this many ticks, while the keeper needs gold, are given up by the tick's untag step. 0: never (native).
        int stallReleaseTicks = 0;
        // failed_deposit_retry_ticks: a seam whose route failed or whose marks stalled twice is ranked last
        // for this many ticks. 0: no memory (native).
        int failedDepositRetryTicks = 0;
        bool any() const {
            return failedGoldRoute || seamAccessCheck || stallReleaseTicks > 0 || failedDepositRetryTicks > 0;
        }
    };

    // Match lifecycle: the per-keeper memory is temporary state, never saved; a load starts it again (the remembered
    // unfinished plot included: accepted technical debt).
    void reset();

    // The memory the policy branches of the reconstructions read and write, for the keeper the configuration is applied
    // to. The settings are kept for the memory's own rules (expiry of failed seams, the stall rule's need signal).
    recon::Memory *memory(const Settings &settings);

    // True while the keeper holds an unfinished plot that room planning resumes before anything new is planned
    // (the room area scope then leaves the selection to the planning).
    bool plotHeld(const dk2::MyComputerPlayer &computer);

    // The untag step's second expiry, called by the tick right after the native untag timer. With the stock
    // settings it returns at once. When the keeper's gold marks made no progress for gold_stall_release_ticks in task
    // phase 0 or 4 while the keeper needs gold, it calls the native gold untag until the list stops shrinking.
    void untagStalledGold(dk2::MyComputerPlayer &computer, const Settings &settings, const recon::Use &use);
}

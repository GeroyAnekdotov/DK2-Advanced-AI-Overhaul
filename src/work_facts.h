// Created and maintained by GeroyAnekdotov.
// Copyright (c) 2026 GeroyAnekdotov.
#pragma once

// Plain facts about a computer keeper's work, for diagnostics: the test that ended the training review for a fighter,
// and what the keeper's one task slot holds and waits for. The decision code tells them (recon::Memory::trainingGate)
// or they are read from the keeper's state (aao::workFacts); no decision reads anything of this file back, and nothing
// here is saved.

#include <cstdint>

namespace dk2 { struct MyComputerPlayer; }

namespace aao::work {
    // The training review (004FF5C0): the test a fighter was stopped at, in the order the code asks them. The review
    // itself names it (recon::Memory::trainingGate); nothing is asked again for it.
    enum class Gate : uint8_t {
        None,         // never reviewed
        Removal,      // an expel or sacrifice rule names it
        Operation,    // a door breach, a device removal or a retreat needs it, or the army has just sent it
        Battle,
        CallToArms,
        Army,         // kept at hand for the army
        Research,     // required research comes first
        Need,         // food, pay or a bed comes first
        NoRoom,       // no Training Room or Combat Pit serves its path
        Health,       // the Combat Pit path asks for more than three quarters of its health
        JustDropped,  // the 300 ticks after a drop of the hand
        Trains,       // it trains or spars already
        HasJob,       // it was dropped to a job
        Retreats,     // a state no pick-up routine touches
        Fights,       // the state group of the fight
        InHand,       // in a hand, or falling from one
        NoPickUp,     // the engine's own test before a pick-up
        LevelCap,     // the Combat Pit takes nobody of its level
        NoPartner,    // combat_pit_pairs: nobody to spar with now
        NoSlab,       // no free place in the room
        Refused,      // the pick-up permission or the hand refused
        SentToPit,
        SentToRoom,
        NotReached,   // the budget was gone before its turn
        Count
    };
    inline constexpr unsigned gates = unsigned(Gate::Count);
    inline const char *gateName(unsigned gate) {
        static const char *const names[] = {"not_reviewed", "removal", "operation", "battle", "call_to_arms", "army",
            "research", "need", "no_room", "health", "just_dropped", "trains", "has_job", "retreats", "fights", "in_hand",
            "no_pick_up", "level_cap", "no_partner", "no_slab", "refused", "sent_to_pit", "sent_to_room", "not_reached"};
        static_assert(sizeof(names) / sizeof(names[0]) == gates);
        return gate < gates ? names[gate] : "unknown";
    }

    // The task slot (MyComputerPlayer flags, bits 22 to 25): the native fields and AAO's own route tags.
    struct SlotFacts {
        unsigned phase = 0, next = 0;       // the task phase and the phase after it
        bool objective = false, attack = false, reconnect = false; // the running route is AAO's
        bool priceBlocked = false;          // room planning found this tick that it cannot pay its room
        bool plotHeld = false;              // an unfinished plot waits for gold
        bool bridgeUnpaid = false;          // the cursor's bridge costs more than the keeper has, and is not free
        bool breaking = false;              // an operation at a door or a device
        bool parkedRoom = false;            // a marked room is built beside the slot ([scheduler] park_rooms)
        bool allBuilt = false;
        bool tileKnown = false, solid = false, liquid = false, own = false; // the cursor's tile
        unsigned freeTasks = 500;           // of the Imps' task list
    };

    // What the keeper's module knows (aao::workFacts), as plain values.
    struct KeeperFacts {
        SlotFacts slot;
        unsigned plotTiles = 0;       // further tiles of the marked plot that could be placed now
        unsigned rooms = 0;           // missing rooms of the order whose starting funds the keeper holds
        bool army = false;            // the army gathers or returns
        bool decisionDue = false;     // a check of the objectives waits for the slot
        unsigned overdue = 0;         // ticks since the check of the objectives was due
        unsigned trainingLevel = 0;   // a fighter under it is wanted in training
    };
}

namespace aao {
    // The slot's facts; with `supply` also what the rest of KeeperFacts holds. False: no keeper of this module.
    // Reads the keeper's state and nothing else.
    bool workFacts(const dk2::MyComputerPlayer &computer, bool supply, work::KeeperFacts &facts);
}

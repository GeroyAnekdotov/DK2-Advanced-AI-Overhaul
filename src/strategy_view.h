// Created and maintained by GeroyAnekdotov.
// Copyright (c) 2026 GeroyAnekdotov.
#pragma once

// What a keeper's decision state looks like from outside: plain values, no game type.
//
// The keeper has no single "current objective" and no stored "next objective". It has one task slot (a room site, a
// plot, room tiles, a gold seam or a route), operations that run beside the slot every tick (the army, a door breach,
// a sacrifice), and, when the slot is idle, a fixed order of checks whose first success takes the slot. So the view
// holds three things and names them as what they are:
//   now        what holds the task slot, and what runs beside it: stored state, true at the moment it is read;
//   lastCheck  the configured ranks with the verdict of the LAST check and its age: a record of a judgment, not a plan
//              (a rank without an eligible target is passed over, never queued);
//   criteria   the values a waiting decision compared when it last ran, each met, not met or not recorded.
// A value that was never recorded is `Mark::Unknown`; nothing here is computed for the view, and reading it calls no
// decision function (those write memory, emit records or draw random numbers).
//
// The view is filled by a read accessor of the keeper module, keyed by the logical player number, from the native
// computer player's fields and AAO's per-keeper memory. The fields marked (probe) are copies a decision's existing
// report makes of the values it has in hand; no decision reads them back.
#include <cstdint>

namespace aao::strategy {
    enum class Source : uint8_t {
        None,        // no keeper of this number
        Human,       // no computer player
        Original,    // the original computer player: the native task only, no AAO decision data
        AaoNative,   // an AAO profile with every policy native: as the original
        Aao,
    };
    // The task slot of the native computer player (MyComputerPlayer flags bits 22..25).
    enum class Task : uint8_t { Deciding, RoomSite, RoomPlot, RoomTiles, GoldSearch, GoldRoute, GoldSeam, Route, Waiting };
    // What a route of the slot is for, as AAO's memory tags it.
    enum class Route : uint8_t { Unknown, Objective, Attack, Passage, Reconnect, Storage };
    enum class Army : uint8_t { Home, Mustering, Fighting, Returning, Retreating, Recovering };
    enum class Mark : uint8_t { Unknown, Met, NotMet };

    // One compared value: "FIGHTERS 4/6". Without numbers only the mark and the label are shown.
    struct Criterion {
        char label[12]{};
        Mark mark = Mark::Unknown;
        bool numbers = false;
        int have = 0;
        int need = 0;
    };
    // One rank of [expansion.priority] (the attack at its rank) with the verdict of the last check (probe).
    struct Rank {
        char name[12]{};      // "PORTAL", "GEMS", "MANA VAULT", "ATTACK", ...: at most 11 characters
        Mark verdict = Mark::Unknown; // Met: it was taken or is held; NotMet: passed over
        char why[24]{};       // "GUARDED, NOT READY", "NO ROUTE", "HELD 2 OF 2"; empty when not recorded
    };

    inline constexpr unsigned maxRanks = 8;
    inline constexpr unsigned maxCriteria = 4;
    inline constexpr unsigned maxBlockers = 2;

    struct View {
        Source source = Source::None;
        uint8_t number = 0;

        // Now: the task slot.
        Task task = Task::Deciding;
        Route route = Route::Unknown;
        char subject[20]{};       // the room being built, the objective kind of a route, the opponent of an attack route
        bool hasTarget = false;
        int16_t targetX = 0, targetY = 0;
        unsigned taskTicks = 0;   // ticks in this task

        // Now: beside the slot.
        bool armyKnown = false;
        Army army = Army::Home;
        uint8_t opponent = 0;     // the primary opponent's logical number, 0 without one
        uint16_t deployed = 0;
        uint16_t losses = 0;
        unsigned holdTicks = 0;   // Recovering: ticks left of the hold
        char operation[24]{};     // "DOOR BREACH 22,31", "OFFERING"; empty without one

        // The last check of the ranks (probe).
        bool checked = false;
        unsigned checkAge = 0;    // ticks since it
        uint8_t rankCount = 0;
        uint8_t ranksConfigured = 0; // may exceed rankCount: the rest is summarised
        Rank ranks[maxRanks];

        // The room order.
        char nextRoom[16]{};      // empty: none selected now
        // The objective the decision state itself names as the next one: an interrupted objective that goes first at
        // the next free turn. Empty: nothing stored names one (the next check decides; not predicted here).
        char next[24]{};
        bool allRoomsBuilt = false;
        bool roomWaitsForGold = false;

        // Criteria of the waiting decision, as it compared them last (probe).
        char criteriaOf[24]{};    // "PORTAL (GUARDED)"; empty without one
        unsigned criteriaAge = 0;
        uint8_t criterionCount = 0;
        Criterion criteria[maxCriteria];
        // Attack readiness, as the planner counted it last (probe).
        bool attackJudged = false;
        unsigned attackAge = 0;
        uint8_t attackCount = 0;
        Criterion attack[maxCriteria];

        // Stored blockers, the most important first.
        uint8_t blockerCount = 0;
        char blockers[maxBlockers][32]{};
    };
}

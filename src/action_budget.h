// Created and maintained by GeroyAnekdotov.
// Copyright (c) 2026 GeroyAnekdotov.
#pragma once

// What the tick's action budget ([profile] actions_per_tick, MyComputerPlayer +0x4C1 as the tick reads it) is spent on.
// Counting only: the tick tells which step it is about to run, and the units that are gone when the next one starts
// belong to it. Nothing here is read by a decision.
//
// A step that gives up its turn answers 0 as well (an event task of another kind, task phase 8, several native
// functions), so a step's units are units it used or gave up; the two cannot be told apart from outside.

#include <cstdio>

namespace aao {
    // The steps of the tick that take from the budget, in its order; task phase n is BudgetTaskPhase + n (0 to 8).
    enum BudgetStep : unsigned {
        BudgetResponse, BudgetAttackManagement, BudgetArmy, BudgetWoundedRetreat, BudgetOperationRetreat, BudgetRescue,
        BudgetWorkforce, BudgetWelfare,
        BudgetExpel, BudgetCapturedRooms, BudgetTraining, BudgetDefence, BudgetBattleOrImps, BudgetJobs, BudgetSlap,
        BudgetPrisoners, BudgetSightOfEvil, BudgetTaskPhase, BudgetStepCount = BudgetTaskPhase + 9
    };

    inline const char *budgetStepName(unsigned step) {
        static const char *const names[] = {"attack_response", "attack_management", "army", "wounded_retreat",
            "operation_retreat", "rescue", "workforce", "welfare", "expel", "captured_rooms", "training", "defence", "battle_or_imps", "jobs",
            "slap", "prisoners", "sight_of_evil", "room_planning_phase_0", "site_search_phase_1", "plot_dig_phase_2",
            "room_tiles_phase_3", "gold_search_phase_4", "gold_route_phase_5", "gold_seam_phase_6", "route_dig_phase_7",
            "waiting_phase_8"};
        static_assert(sizeof(names) / sizeof(names[0]) == BudgetStepCount, "one name per step");
        return step < BudgetStepCount ? names[step] : "unknown";
    }

    // The counts of one keeper since its last record.
    struct BudgetWindow {
        static constexpr unsigned interval = 600; // ticks between two records of a keeper
        unsigned firstTick = 0, lastTick = 0, ticks = 0, budget = 0;
        unsigned granted = 0, left = 0;    // units given to the ticks, units nobody took
        unsigned exhausted = 0;            // ticks that ended with no unit left
        unsigned beforeTasks = 0;          // of these, ticks whose budget was gone before the task phases (construction)
        unsigned spent[BudgetStepCount]{};

        // A tick of the keeper. True when the window before it is complete: the caller writes it and starts a new one.
        bool due(unsigned tick) const { return ticks && (tick < lastTick || tick - firstTick >= interval); }
        void start(unsigned tick) { *this = {}; firstTick = lastTick = tick; }
        void add(unsigned tick, unsigned given, const unsigned (&units)[BudgetStepCount], unsigned remaining, bool tasksReached) {
            if (!ticks) firstTick = tick;
            lastTick = tick;
            ++ticks;
            budget = given;
            granted += given;
            left += remaining;
            exhausted += remaining == 0;
            beforeTasks += remaining == 0 && !tasksReached;
            for (unsigned step = 0; step < BudgetStepCount; ++step) spent[step] += units[step];
        }
        // The record's fields; the steps that took nothing are left out.
        void write(char *out, size_t size) const {
            int used = std::snprintf(out, size,
                "reason=PERIODIC_SAMPLE actions_per_tick=%u ticks=%u granted=%u unused=%u exhausted_ticks=%u "
                "exhausted_before_tasks=%u", budget, ticks, granted, left, exhausted, beforeTasks);
            for (unsigned step = 0; step < BudgetStepCount && used > 0 && size_t(used) < size; ++step)
                if (spent[step]) used += std::snprintf(out + used, size - size_t(used), " %s=%u", budgetStepName(step), spent[step]);
        }
    };

    // One tick: follows the tick's own counter through a reference.
    class BudgetTick {
    public:
        explicit BudgetTick(const unsigned char &left) : left_(left), given_(left), before_(left) {}
        void at(unsigned step) { // the tick is about to run `step`
            settle();
            step_ = step;
            tasks_ = tasks_ || step >= BudgetTaskPhase;
        }
        void settle() {
            if (step_ < BudgetStepCount && left_ < before_) units_[step_] += unsigned(before_ - left_);
            before_ = left_;
        }
        // The counter was changed by `change` units that are no step's work (the share [hard_strategy.scheduler]
        // reserved_actions takes at the tick's begin and gives back before the work beside the task slot). The step running
        // now keeps what it took before and takes what it takes after; the change itself is counted for nobody.
        void moved(int change) { before_ = static_cast<unsigned char>(int(before_) + change); }
        void addTo(BudgetWindow &window, unsigned tick) const { window.add(tick, given_, units_, left_, tasks_); }
        // The step running now (BudgetStepCount before the first) and the counter as it stands.
        unsigned step() const { return step_; }
        unsigned char left() const { return left_; }
    private:
        const unsigned char &left_;
        unsigned char given_, before_;
        unsigned step_ = BudgetStepCount;
        bool tasks_ = false;
        unsigned units_[BudgetStepCount]{};
    };
}

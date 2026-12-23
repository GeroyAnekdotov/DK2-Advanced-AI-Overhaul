// Created and maintained by GeroyAnekdotov.
// Copyright (c) 2026 GeroyAnekdotov.
#pragma once

// Observer HUD, Stage 2: the Strategy Inspector panel. Pure presentation: it turns a strategy::View (strategy_view.h,
// plain values the keeper module copied from stored state) into the panel text the Stage 1 code lays out and draws
// (observer_hud.h). No game type, no decision, no log.
//
// What the panel says, and what it does not:
//   NOW     the task that holds the keeper's one task slot, and what runs beside it: facts of this tick.
//   ARMY    the army operation and the primary opponent: facts of this tick.
//   CHECKED the configured ranks with what the keeper's LAST check said of each, and how long ago. It is a record of a
//           judgment, not a plan: the keeper keeps no "next objective"; a rank without an eligible target is passed over
//           at every check. A rank nobody recorded a verdict for shows "?".
//   ROOMS   the room the native selection has chosen next, when it has chosen one.
//   WHY     the values the last guarded test and the last attack count compared, each "+" met or "-" not met.
//   BLOCKED stored blockers.
// The marks are "+", "-" and "?" because the HUD's font has the characters 32 to 95 only.
#include "observer_hud.h"
#include "strategy_view.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

namespace aao::hud {

    // DIK_F8: the next keeper of the inspector. Not bound by the DK2 default key table (F1 to F6), not F9 (Observer
    // view), F10 (the Windows menu key), F11 (the HUD) or F12 (Flame's wireframe patch).
    inline constexpr unsigned inspectKeyDik = 0x42;
    inline constexpr const wchar_t *inspectKeyName = L"F8";

    // Which keeper the inspector shows: none (the Stage 1 picture, the state of every match's start), then each keeper
    // of the snapshot in the table's order, then none again. The selection is a logical number, so it stays on its
    // keeper when the table changes; a keeper that left the snapshot gives the selection back to none.
    struct Inspection {
        uint8_t number = 0; // 0: off

        void next(const Snapshot &s) {
            unsigned index = s.count;
            for (unsigned i = 0; i < s.count && i < maxKeepers; ++i)
                if (s.rows[i].number == number) index = i;
            // off -> first; last -> off; a keeper no longer listed -> off
            if (!number) number = s.count ? s.rows[0].number : 0;
            else number = index + 1 < s.count && index + 1 < maxKeepers ? s.rows[index + 1].number : 0;
        }
        // The selected keeper's row, or null (off, or it is no longer in the snapshot).
        const KeeperRow *row(const Snapshot &s) const {
            for (unsigned i = 0; number && i < s.count && i < maxKeepers; ++i)
                if (s.rows[i].number == number) return &s.rows[i];
            return nullptr;
        }
    };

    namespace inspector {
        inline constexpr unsigned columns = table::columns;
        inline constexpr unsigned labelColumn = 0, textColumn = 8; // "CHECKED " is the longest label
        inline constexpr unsigned ranksShown = 5;

        inline char markOf(strategy::Mark mark) {
            return mark == strategy::Mark::Met ? '+' : mark == strategy::Mark::NotMet ? '-' : '?';
        }
        inline Rgb markColour(strategy::Mark mark) {
            return mark == strategy::Mark::Met ? palette::heartHigh
                : mark == strategy::Mark::NotMet ? palette::heartLow : palette::inactive;
        }
        // Text of any length, cut at `end` (the panel's right edge unless a right-aligned value follows); a segment
        // holds 31 characters.
        inline void put(Line &line, unsigned column, Rgb colour, const char *text, unsigned end = columns) {
            const size_t length = std::strlen(text);
            for (size_t done = 0; done < length && column < end;) {
                const size_t room = end - column;
                const size_t chunk = std::min<size_t>({length - done, room, size_t(31)});
                char part[32];
                std::snprintf(part, sizeof(part), "%.*s", int(chunk), text + done);
                if (!line.add(SegmentKind::Text, Align::Left, column, unsigned(chunk), colour, part)) return;
                done += chunk;
                column += unsigned(chunk);
            }
        }
        inline Line *labelled(PanelText &panel, const char *label, unsigned gap = 1, bool rule = false) {
            Line *line = panel.addLine(gap, rule);
            if (line) put(*line, labelColumn, palette::header, label);
            return line;
        }
        inline const char *keeperName(unsigned number, char (&out)[12]) {
            if (const char *colour = colourName(number)) std::snprintf(out, sizeof(out), "%s", colour);
            else std::snprintf(out, sizeof(out), "keeper %u", number);
            return out;
        }
        // "ROOMS  + FIGHTERS 4/6": the criteria of one test on one line; returns the column after the last.
        inline void criteria(Line &line, unsigned column, const strategy::Criterion *list, unsigned count,
                             unsigned end = columns) {
            for (unsigned i = 0; i < count && column + 2 < end; ++i) {
                const strategy::Criterion &c = list[i];
                const char mark[2] = {markOf(c.mark), 0};
                line.add(SegmentKind::Text, Align::Left, column, 1, markColour(c.mark), mark);
                char text[40];
                if (c.numbers) std::snprintf(text, sizeof(text), "%s %d/%d", c.label, c.have, c.need);
                else std::snprintf(text, sizeof(text), "%s", c.label);
                put(line, column + 2, palette::value, text, end);
                column += 2 + unsigned(std::strlen(text)) + 2;
            }
        }
        // The task of the slot in words.
        inline void taskText(const strategy::View &v, char (&out)[64]) {
            using strategy::Task;
            using strategy::Route;
            char who[12];
            switch (v.task) {
                case Task::Deciding: std::snprintf(out, sizeof(out), "deciding (slot free)"); return;
                case Task::Waiting: std::snprintf(out, sizeof(out), "waiting"); return;
                case Task::RoomSite: std::snprintf(out, sizeof(out), "room %s: site", v.subject); return;
                case Task::RoomPlot: std::snprintf(out, sizeof(out), "room %s: digging", v.subject); return;
                case Task::RoomTiles: std::snprintf(out, sizeof(out), "room %s: building", v.subject); return;
                case Task::GoldSearch: std::snprintf(out, sizeof(out), "gold: searching"); return;
                case Task::GoldRoute: std::snprintf(out, sizeof(out), "gold: route %d,%d", v.targetX, v.targetY); return;
                case Task::GoldSeam: std::snprintf(out, sizeof(out), "gold: seam %d,%d", v.targetX, v.targetY); return;
                case Task::Route: break;
            }
            switch (v.route) {
                case Route::Objective: std::snprintf(out, sizeof(out), "route to %s %d,%d", v.subject, v.targetX, v.targetY); return;
                case Route::Attack: std::snprintf(out, sizeof(out), "attack route to %s", keeperName(v.opponent, who)); return;
                case Route::Passage: std::snprintf(out, sizeof(out), "passage to a room site"); return;
                case Route::Reconnect: std::snprintf(out, sizeof(out), "reconnecting a room %d,%d", v.targetX, v.targetY); return;
                case Route::Storage: std::snprintf(out, sizeof(out), "treasury for the store"); return;
                case Route::Unknown: break;
            }
            std::snprintf(out, sizeof(out), "route %d,%d", v.targetX, v.targetY);
        }
        inline void armyText(const strategy::View &v, char (&out)[64]) {
            using strategy::Army;
            char who[12];
            const char *against = v.opponent ? keeperName(v.opponent, who) : nullptr;
            static constexpr const char *phases[] = {"home", "mustering", "fighting", "returning", "retreating", "recovering"};
            const char *phase = phases[unsigned(v.army) < 6 ? unsigned(v.army) : 0];
            if (v.army == Army::Recovering) std::snprintf(out, sizeof(out), "recovering %u t", v.holdTicks);
            else if (v.army == Army::Home && against) std::snprintf(out, sizeof(out), "home  opponent %s", against);
            else if (v.army == Army::Home) std::snprintf(out, sizeof(out), "home");
            else std::snprintf(out, sizeof(out), "%s%s%s  %u out  lost %u", phase, against ? " " : "", against ? against : "",
                unsigned(v.deployed), unsigned(v.losses));
        }
    }

    // The inspector of one keeper. `row` is the keeper's row of the same snapshot (its colour, profile and team).
    inline void buildInspector(const strategy::View &v, const KeeperRow &row, PanelText &panel) {
        using namespace inspector;
        panel = PanelText{};
        panel.kind = PanelKind::StrategyInspector;
        panel.columns = uint8_t(columns);
        char text[64];

        Line *title = panel.addLine();
        title->add(SegmentKind::Text, Align::Left, 0, 9, palette::title, "STRATEGY");
        title->add(SegmentKind::Swatch, Align::Left, 10, 1, row.colour, nullptr);
        char who[12];
        std::snprintf(text, sizeof(text), "%s%s%c", keeperName(row.number, who), row.team ? " T" : "", row.team ? row.team : ' ');
        put(*title, 12, palette::name, text);
        title->add(SegmentKind::Text, Align::Right, columns, table::profileChars,
            row.controller == Controller::Aao ? palette::aaoProfile
            : row.controller == Controller::Human ? palette::humanProfile : palette::originalProfile, row.profile);

        if (v.source == strategy::Source::None || v.source == strategy::Source::Human) {
            Line *line = panel.addLine(3, true);
            put(*line, 0, palette::inactive, v.source == strategy::Source::Human ? "HUMAN KEEPER - NO AI DECISIONS"
                                                                                  : "NO DATA FOR THIS KEEPER");
            return;
        }
        const bool aao = v.source == strategy::Source::Aao;

        taskText(v, text);
        if (Line *now = labelled(panel, "NOW", 3, true)) {
            char since[16] = "";
            if (v.taskTicks) std::snprintf(since, sizeof(since), "T+%u", v.taskTicks);
            const unsigned reserved = *since ? unsigned(std::strlen(since)) + 1 : 0;
            put(*now, textColumn, palette::value, text, columns - reserved);
            if (*since) now->add(SegmentKind::Text, Align::Right, columns, 15, palette::header, since);
        }
        if (!aao) {
            // An original keeper (or an AAO profile with every policy native) has no AAO memory: only the native task
            // and room order are facts. Nothing is derived for it.
            if (*v.nextRoom || v.allRoomsBuilt)
                if (Line *rooms = labelled(panel, "ROOMS"))
                    put(*rooms, textColumn, palette::value, v.allRoomsBuilt ? "all rooms built" : v.nextRoom);
            if (Line *line = panel.addLine(3))
                put(*line, 0, palette::inactive, v.source == strategy::Source::Original
                    ? "ORIGINAL AI - NO AAO DECISION DATA" : "NATIVE PROFILE - NO AAO DECISION DATA");
            return;
        }
        if (v.armyKnown) {
            armyText(v, text);
            if (Line *army = labelled(panel, "ARMY")) put(*army, textColumn, palette::value, text);
        }
        if (*v.operation)
            if (Line *also = labelled(panel, "ALSO")) put(*also, textColumn, palette::value, v.operation);

        // The ranks and the last check's verdicts.
        if (v.rankCount) {
            if (v.checked) std::snprintf(text, sizeof(text), "last judged %u t ago", v.checkAge);
            else std::snprintf(text, sizeof(text), "not judged yet");
            if (Line *head = labelled(panel, "CHECKED", 3)) put(*head, textColumn, palette::header, text);
            for (unsigned i = 0; i < v.rankCount && i < ranksShown; ++i) {
                const strategy::Rank &rank = v.ranks[i];
                Line *line = panel.addLine(1);
                if (!line) break;
                char index[4];
                std::snprintf(index, sizeof(index), "%u", i + 1);
                line->add(SegmentKind::Text, Align::Left, 1, 1, palette::header, index);
                put(*line, 3, palette::name, rank.name);
                const char mark[2] = {markOf(rank.verdict), 0};
                line->add(SegmentKind::Text, Align::Left, 17, 1, markColour(rank.verdict), mark);
                put(*line, 19, palette::value, *rank.why ? rank.why : "not recorded");
            }
            if (v.ranksConfigured > ranksShown || v.rankCount > ranksShown) {
                const unsigned more = (v.ranksConfigured > v.rankCount ? v.ranksConfigured : v.rankCount) - ranksShown;
                std::snprintf(text, sizeof(text), "+%u more", more);
                if (Line *line = panel.addLine(1)) put(*line, 3, palette::inactive, text);
            }
        }
        // The next objective: only what the stored state names. Otherwise it is said to be undecided, never guessed.
        if (v.rankCount)
            if (Line *next = labelled(panel, "NEXT", 1))
                put(*next, textColumn, *v.next ? palette::value : palette::inactive,
                    *v.next ? v.next : "? decided at the next check");
        if (*v.nextRoom || v.allRoomsBuilt) {
            if (v.allRoomsBuilt) std::snprintf(text, sizeof(text), "all rooms built");
            else std::snprintf(text, sizeof(text), "next %s%s", v.nextRoom, v.roomWaitsForGold ? "  waits for gold" : "");
            if (Line *rooms = labelled(panel, "ROOMS", 3)) put(*rooms, textColumn, palette::value, text);
        }

        // The compared values.
        if (v.criterionCount) {
            std::snprintf(text, sizeof(text), "%s  %u t ago", v.criteriaOf, v.criteriaAge);
            if (Line *head = labelled(panel, "WHY", 3)) put(*head, textColumn, palette::header, text);
            if (Line *line = panel.addLine(1)) criteria(*line, 1, v.criteria, v.criterionCount);
        }
        if (v.attackJudged) {
            if (Line *line = labelled(panel, "ATTACK", v.criterionCount ? 1 : 3)) {
                char since[20];
                std::snprintf(since, sizeof(since), "%u t ago", v.attackAge);
                criteria(*line, textColumn, v.attack, v.attackCount, columns - unsigned(std::strlen(since)) - 1);
                line->add(SegmentKind::Text, Align::Right, columns, 19, palette::header, since);
            }
        }
        for (unsigned i = 0; i < v.blockerCount && i < strategy::maxBlockers; ++i)
            if (Line *line = labelled(panel, i ? "" : "BLOCKED", i ? 1 : 3)) put(*line, textColumn, palette::heartMid, v.blockers[i]);
    }

    // The inspector stands below the keeper table, at the table's scale and right edge. Scale 0: it does not fit the
    // frame below the table and is not drawn (the table still is).
    inline Layout layoutBelow(const PanelText &p, const Layout &above, int frameWidth, int frameHeight) {
        Layout l;
        if (!above.scale || !p.columns) return l;
        const int scale = above.scale;
        const int w = panelWidth(p, scale), h = panelHeight(p, scale);
        const int y = above.panel.y + above.panel.h + (margin / 2) * scale;
        if (w + 2 * margin * scale > frameWidth || y + h + margin * scale > frameHeight) return l;
        l.scale = scale;
        l.panel = Rect{frameWidth - margin * scale - w, y, w, h};
        return l;
    }
}

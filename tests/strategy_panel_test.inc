// Created and maintained by GeroyAnekdotov.
// Copyright (c) 2026 GeroyAnekdotov.
// Test of the Strategy Inspector's presentation model (src/strategy_panel.h), of the team marks of the keeper table
// and of the inspector's keeper selection, included by tests/session_log_driver.cpp as the group "Strategy Inspector".
// No game header is needed; alone it builds as a program: cl /std:c++20 /EHsc /W4 /I src /Tp tests\strategy_panel_test.inc
#include "strategy_panel.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <initializer_list>
#include <string>

namespace strategypaneltest {
namespace {
    using namespace aao;
    int failures = 0;

    void check(bool condition, const char *what) {
        if (condition) return;
        ++failures;
        std::printf("FAILED: %s\n", what);
    }

    // The text of a line as the panel shows it: every text segment at its cells, a swatch as '#'.
    std::string shown(const hud::PanelText &panel, unsigned index) {
        std::string cells(panel.columns, ' ');
        if (index >= panel.lineCount) return cells;
        const hud::Line &line = panel.lines[index];
        for (unsigned i = 0; i < line.count; ++i) {
            const hud::Segment &s = line.segments[i];
            if (s.kind == hud::SegmentKind::Swatch) {
                if (s.column < cells.size()) cells[s.column] = '#';
                continue;
            }
            const int length = int(std::min<size_t>(std::strlen(s.text), s.maxChars));
            const int start = s.align == hud::Align::Left ? s.column : int(s.column) - length;
            for (int k = 0; k < length; ++k)
                if (start + k >= 0 && start + k < int(cells.size())) cells[size_t(start + k)] = s.text[k];
        }
        while (!cells.empty() && cells.back() == ' ') cells.pop_back();
        return cells;
    }
    bool has(const hud::PanelText &panel, const char *text) {
        for (unsigned i = 0; i < panel.lineCount; ++i)
            if (shown(panel, i).find(text) != std::string::npos) return true;
        return false;
    }
    // Every segment stays inside the panel's columns, and no two text segments of a line share a cell.
    bool wellFormed(const hud::PanelText &panel) {
        for (unsigned i = 0; i < panel.lineCount; ++i) {
            std::string cells(panel.columns, ' ');
            const hud::Line &line = panel.lines[i];
            for (unsigned k = 0; k < line.count; ++k) {
                const hud::Segment &s = line.segments[k];
                const int length = s.kind == hud::SegmentKind::Swatch ? 1
                    : int(std::min<size_t>(std::strlen(s.text), s.maxChars));
                const int start = s.align == hud::Align::Left ? s.column : int(s.column) - length;
                if (start < 0 || start + length > int(panel.columns)) return false;
                for (int c = 0; c < length; ++c) {
                    if (cells[size_t(start + c)] != ' ') return false;
                    cells[size_t(start + c)] = 'x';
                }
            }
        }
        return true;
    }

    hud::KeeperRow keeper(unsigned number, hud::Controller controller, const char *profile, uint8_t allies = 0) {
        hud::KeeperRow row;
        row.number = uint8_t(number);
        row.controller = controller;
        std::snprintf(row.profile, sizeof(row.profile), "%s", profile);
        row.allies = allies;
        row.heartPercent = 100;
        return row;
    }
    hud::Snapshot snapshotOf(std::initializer_list<hud::KeeperRow> rows) {
        hud::Snapshot s;
        for (const auto &row : rows) s.rows[s.count++] = row;
        return s;
    }
    constexpr uint8_t bit(unsigned number) { return uint8_t(1u << number); }

    void teamsTest() {
        // 2 v 2: red with green, blue with yellow.
        auto s = snapshotOf({keeper(3, hud::Controller::Human, "Human", bit(5)),
                             keeper(4, hud::Controller::Aao, "AAO - Normal", bit(6)),
                             keeper(5, hud::Controller::Original, "Master Keeper", bit(3)),
                             keeper(6, hud::Controller::Aao, "AAO - Easy", bit(4))});
        hud::assignTeams(s);
        check(s.rows[0].team == '1' && s.rows[2].team == '1' && s.rows[1].team == '2' && s.rows[3].team == '2',
            "two teams of two are numbered by their first keeper");
        // The numbers the lobby gave them: red and green were its team 2, blue and yellow its team 1.
        hud::assignTeams(s, aao::teams::Numbers{0, 0, 0, 2, 1, 2, 1, 0});
        check(s.rows[0].team == '2' && s.rows[2].team == '2' && s.rows[1].team == '1' && s.rows[3].team == '1',
            "the teams of the lobby keep the lobby's numbers");
        // 1 v 3, the three allied in a chain (4-5, 5-6): one team by connection.
        s = snapshotOf({keeper(3, hud::Controller::Human, "Human"), keeper(4, hud::Controller::Aao, "AAO - Normal", bit(5)),
                        keeper(5, hud::Controller::Aao, "AAO - Normal", uint8_t(bit(4) | bit(6))),
                        keeper(6, hud::Controller::Aao, "AAO - Normal", bit(5))});
        hud::assignTeams(s);
        check(!s.rows[0].team && s.rows[1].team == '1' && s.rows[2].team == '1' && s.rows[3].team == '1',
            "a lone keeper has no team; a chain of allies is one team");
        // A one-sided entry is no alliance (the native test asks one side; a team needs both).
        s = snapshotOf({keeper(3, hud::Controller::Human, "Human", bit(4)), keeper(4, hud::Controller::Aao, "AAO - Normal")});
        hud::assignTeams(s);
        check(!s.rows[0].team && !s.rows[1].team, "a one-sided ally entry makes no team");
        // An ally that is not in the table (defeated and gone, or number 8 and above) makes no team.
        s = snapshotOf({keeper(3, hud::Controller::Human, "Human", bit(7)), keeper(4, hud::Controller::Aao, "AAO - Normal")});
        hud::assignTeams(s);
        check(!s.rows[0].team, "an ally outside the table makes no team");
        // Free for all: the table is the Stage 1 table, cell for cell.
        s = snapshotOf({keeper(3, hud::Controller::Human, "Human"), keeper(4, hud::Controller::Aao, "AAO - Normal")});
        hud::PanelText plain, teamed;
        hud::assignTeams(s);
        hud::buildKeeperTable(s, plain);
        check(shown(plain, 2).rfind("# Red keeper", 0) == 0, "without teams the identity line starts as in Stage 1");
        s.rows[0].allies = bit(4);
        s.rows[1].allies = bit(3);
        hud::assignTeams(s);
        hud::buildKeeperTable(s, teamed);
        check(shown(teamed, 2).rfind("# T1 Red keeper", 0) == 0 && shown(teamed, 4).rfind("# T1 Blue keeper", 0) == 0,
            "the team mark stands before the keeper's name");
        check(wellFormed(plain) && wellFormed(teamed), "the keeper table stays inside its columns with and without teams");
    }

    void selectionTest() {
        const auto s = snapshotOf({keeper(3, hud::Controller::Human, "Human"), keeper(4, hud::Controller::Aao, "AAO - Normal"),
                                   keeper(6, hud::Controller::Original, "Conqueror")});
        hud::Inspection inspection;
        check(!inspection.row(s), "the inspector is off at the start");
        unsigned seen[5]{};
        for (auto &number : seen) { inspection.next(s); number = inspection.number; }
        check(seen[0] == 3 && seen[1] == 4 && seen[2] == 6 && seen[3] == 0 && seen[4] == 3,
            "the key goes through the keepers of the table and back to off");
        inspection.number = 5; // a keeper that is not listed (any more)
        check(!inspection.row(s), "a keeper outside the table has no row");
        inspection.next(s);
        check(inspection.number == 0, "from a keeper that left the table the key turns the inspector off");
        hud::Inspection empty;
        empty.next(hud::Snapshot{});
        check(empty.number == 0, "without keepers the inspector stays off");
    }

    strategy::View waitingKeeper() {
        strategy::View v;
        v.source = strategy::Source::Aao;
        v.number = 4;
        v.task = strategy::Task::Route;
        v.route = strategy::Route::Objective;
        std::snprintf(v.subject, sizeof(v.subject), "portal");
        v.hasTarget = true;
        v.targetX = 40;
        v.targetY = 55;
        v.taskTicks = 312;
        v.armyKnown = true;
        v.army = strategy::Army::Home;
        v.opponent = 3;
        v.checked = true;
        v.checkAge = 140;
        const struct { const char *name; strategy::Mark verdict; const char *why; } ranks[] = {
            {"portal", strategy::Mark::Met, "route under way"},
            {"gems", strategy::Mark::NotMet, "GUARDED_NOT_READY"},
            {"attack", strategy::Mark::NotMet, "army not ready"},
            {"mana vault", strategy::Mark::Unknown, ""},
        };
        for (const auto &r : ranks) {
            strategy::Rank &rank = v.ranks[v.rankCount++];
            std::snprintf(rank.name, sizeof(rank.name), "%s", r.name);
            rank.verdict = r.verdict;
            std::snprintf(rank.why, sizeof(rank.why), "%s", r.why);
        }
        v.ranksConfigured = v.rankCount;
        std::snprintf(v.nextRoom, sizeof(v.nextRoom), "temple");
        v.roomWaitsForGold = true;
        std::snprintf(v.criteriaOf, sizeof(v.criteriaOf), "gems (guarded)");
        v.criteriaAge = 140;
        const struct { const char *label; strategy::Mark mark; bool numbers; int have, need; } criteria[] = {
            {"rooms", strategy::Mark::Met, false, 0, 0},
            {"fighters", strategy::Mark::NotMet, true, 4, 6},
            {"levels", strategy::Mark::NotMet, true, 9, 18},
        };
        for (const auto &c : criteria) {
            strategy::Criterion &out = v.criteria[v.criterionCount++];
            std::snprintf(out.label, sizeof(out.label), "%s", c.label);
            out.mark = c.mark;
            out.numbers = c.numbers;
            out.have = c.have;
            out.need = c.need;
        }
        v.attackJudged = true;
        v.attackAge = 60;
        std::snprintf(v.attack[0].label, sizeof(v.attack[0].label), "ready");
        v.attack[0].mark = strategy::Mark::NotMet;
        v.attack[0].numbers = true;
        v.attack[0].have = 4;
        v.attack[0].need = 6;
        v.attackCount = 1;
        std::snprintf(v.blockers[v.blockerCount++], sizeof(v.blockers[0]), "temple waits for gold");
        return v;
    }

    void inspectorTest() {
        auto row = keeper(4, hud::Controller::Aao, "AAO - Normal");
        row.team = '2';
        hud::PanelText panel;
        const strategy::View v = waitingKeeper();
        hud::buildInspector(v, row, panel);
        check(panel.kind == hud::PanelKind::StrategyInspector && panel.columns == hud::table::columns,
            "the inspector is a panel of the table's width");
        check(wellFormed(panel), "every inspector line stays inside the columns without overlap");
        check(shown(panel, 0).rfind("STRATEGY  # Blue T2", 0) == 0 && has(panel, "AAO - Normal"),
            "the title names the keeper, its team and its profile");
        check(has(panel, "NOW     route to portal 40,55") && has(panel, "T+312"), "NOW is the task of the slot");
        check(has(panel, "ARMY    home  opponent Red"), "ARMY names the phase and the primary opponent");
        check(has(panel, "CHECKED last judged 140 t ago"), "the ranks are headed by the age of the check");
        check(has(panel, " 1 portal        + route under way") && has(panel, " 2 gems          - GUARDED_NOT_READY") &&
              has(panel, " 3 attack        - army not ready"), "each rank shows its mark and the recorded reason");
        check(has(panel, " 4 mana vault    ? not recorded"), "a rank without a recorded verdict says so and invents nothing");
        check(has(panel, "ROOMS   next temple  waits for gold"), "ROOMS is the native selection's next room");
        check(has(panel, "NEXT    ? decided at the next check"),
            "without a stored next objective the panel says that none is decided and predicts nothing");
        {
            strategy::View resumed = waitingKeeper();
            std::snprintf(resumed.next, sizeof(resumed.next), "resume gems 12,30");
            hud::PanelText named;
            hud::buildInspector(resumed, row, named);
            check(has(named, "NEXT    resume gems 12,30") && !has(named, "decided at the next check"),
                "a stored interrupted objective is named as the next one");
        }
        check(has(panel, "WHY     gems (guarded)  140 t ago") && has(panel, "+ rooms  - fighters 4/6  - levels 9/18"),
            "the guarded test shows the compared values with their marks");
        check(has(panel, "ATTACK  - ready 4/6") && has(panel, "60 t ago"), "the attack count shows have and need");
        check(has(panel, "BLOCKED temple waits for gold"), "stored blockers are listed");
        check(panel.lineCount <= hud::maxLines, "the inspector fits the panel model");

        // An original keeper: the native task and the room order only, and a line that says why there is no more.
        strategy::View original;
        original.source = strategy::Source::Original;
        original.task = strategy::Task::RoomPlot;
        std::snprintf(original.subject, sizeof(original.subject), "lair");
        std::snprintf(original.nextRoom, sizeof(original.nextRoom), "hatchery");
        original.rankCount = 1; // must be ignored for a keeper without AAO memory
        std::snprintf(original.ranks[0].name, sizeof(original.ranks[0].name), "portal");
        hud::buildInspector(original, keeper(5, hud::Controller::Original, "Master Keeper"), panel);
        check(has(panel, "NOW     room lair: digging") && has(panel, "ROOMS   hatchery") &&
              has(panel, "ORIGINAL AI - NO AAO DECISION DATA"), "an original keeper shows its native task and nothing derived");
        check(!has(panel, "CHECKED") && !has(panel, "WHY") && !has(panel, "ARMY") && !has(panel, "NEXT"),
            "no AAO line is shown for an original keeper");
        check(wellFormed(panel), "the original keeper's panel is well formed");

        strategy::View human;
        human.source = strategy::Source::Human;
        hud::buildInspector(human, keeper(3, hud::Controller::Human, "Human"), panel);
        check(panel.lineCount == 2 && has(panel, "HUMAN KEEPER - NO AI DECISIONS"), "a human keeper has no decisions to show");

        // The fullest panel: every line present, more ranks than are shown, two blockers.
        strategy::View full = waitingKeeper();
        std::snprintf(full.operation, sizeof(full.operation), "door breach 22,31");
        while (full.rankCount < strategy::maxRanks) {
            strategy::Rank &rank = full.ranks[full.rankCount++];
            std::snprintf(rank.name, sizeof(rank.name), "magic item");
        }
        full.ranksConfigured = full.rankCount;
        full.army = strategy::Army::Fighting;
        full.deployed = 9;
        full.losses = 2;
        std::snprintf(full.blockers[full.blockerCount++], sizeof(full.blockers[0]), "army recovers 1180 t");
        hud::buildInspector(full, row, panel);
        check(panel.lineCount <= hud::maxLines && wellFormed(panel), "the fullest inspector fits and is well formed");
        check(has(panel, "ALSO    door breach 22,31") && has(panel, "ARMY    fighting Red  9 out  lost 2") &&
              has(panel, "+3 more") && has(panel, "        army recovers 1180 t"),
            "the fullest inspector keeps its last lines (operations, further ranks, both blockers)");

        // Long texts are cut at the panel's edge, never wrapped into another line's cells.
        strategy::View wide = waitingKeeper();
        std::snprintf(wide.subject, sizeof(wide.subject), "neutral_creature");
        wide.targetX = 123;
        wide.targetY = 104;
        std::snprintf(wide.ranks[1].why, sizeof(wide.ranks[1].why), "BRIDGE_NOT_RESEARCHED_X");
        hud::buildInspector(wide, row, panel);
        check(wellFormed(panel), "long subjects and reasons stay inside the columns");
    }

    void layoutTest() {
        const auto s = snapshotOf({keeper(3, hud::Controller::Human, "Human"), keeper(4, hud::Controller::Aao, "AAO - Normal"),
                                   keeper(5, hud::Controller::Aao, "AAO - Easy"), keeper(6, hud::Controller::Original, "Conqueror")});
        hud::PanelText table, inspector;
        hud::buildKeeperTable(s, table);
        hud::buildInspector(waitingKeeper(), s.rows[1], inspector);
        const struct { int w, h; bool fits; } frames[] = {
            {640, 480, true}, {800, 600, true}, {1024, 768, true}, {1280, 960, true}, {1600, 1200, true},
            {1920, 1440, true}, {2048, 1536, true}, {3840, 2160, true}, {320, 200, false},
        };
        for (const auto &frame : frames) {
            const hud::Layout above = hud::layoutPanel(table, frame.w, frame.h);
            const hud::Layout below = hud::layoutBelow(inspector, above, frame.w, frame.h);
            char what[96];
            std::snprintf(what, sizeof(what), "%dx%d: the inspector %s below the table", frame.w, frame.h,
                frame.fits ? "fits" : "is left out");
            check((below.scale != 0) == frame.fits, what);
            if (!below.scale) continue;
            const bool inside = below.panel.x >= 0 && below.panel.y >= above.panel.y + above.panel.h &&
                below.panel.x + below.panel.w <= frame.w && below.panel.y + below.panel.h <= frame.h;
            const bool aligned = below.scale == above.scale &&
                below.panel.x + below.panel.w == above.panel.x + above.panel.w;
            std::snprintf(what, sizeof(what), "%dx%d: the inspector is inside the frame, under the table, at its scale and edge",
                frame.w, frame.h);
            check(inside && aligned, what);
        }
        check(hud::layoutBelow(inspector, hud::Layout{}, 1920, 1440).scale == 0, "without a drawn table there is no inspector");
    }
}

int run() {
    teamsTest();
    selectionTest();
    inspectorTest();
    layoutTest();
#ifdef AAO_TEST_GROUP
    if (failures) std::printf("strategy panel: %d FAILED\n", failures);
#else
    std::printf(failures ? "strategy panel: %d FAILED\n" : "strategy panel: passed\n", failures);
#endif
    return failures ? 1 : 0;
}
} // namespace strategypaneltest

#ifndef AAO_TEST_GROUP
int main() { return strategypaneltest::run(); }
#endif

// Created and maintained by GeroyAnekdotov.
// Copyright (c) 2026 GeroyAnekdotov.
// Test of src/lobby_teams.h (keeper colours and teams of the Skirmish lobby) and of src/team_numbers.h (the one name
// of a team in the lobby, the Observer HUD and the log), included by tests/session_log_driver.cpp
// as the group "lobby colours and teams". No engine is needed; alone it builds as a program:
// cl /std:c++20 /EHsc /I src /Tp tests\lobby_teams_test.inc

#include <cstdio>

#include "lobby_teams.h"
#include "saved_seats.h"
#include "team_numbers.h"

namespace lobbyteamstest {
    namespace lobby = aao::lobby;
namespace {
    int failures = 0;
    void check(bool ok, const char *what) {
        if (ok) return;
        ++failures;
        std::printf("lobby teams: %s\n", what);
    }

    constexpr std::array<int, lobby::slotCount> types(std::initializer_list<int> rows) {
        std::array<int, lobby::slotCount> result{};
        for (auto &type : result) type = lobby::noPlayer;
        unsigned row = 0;
        for (int type : rows) result[row++] = type;
        return result;
    }
    constexpr std::array<int, lobby::slotCount> choices(std::initializer_list<int> rows) {
        std::array<int, lobby::slotCount> result{};
        for (auto &choice : result) choice = lobby::unset;
        unsigned row = 0;
        for (int choice : rows) result[row++] = choice;
        return result;
    }
    constexpr lobby::RowSeats seats(std::initializer_list<int> rows) {
        lobby::RowSeats result = lobby::noSeats();
        unsigned row = 0;
        for (int seat : rows) result[row++] = seat < 0 ? lobby::noSeat : uint8_t(seat);
        return result;
    }
    constexpr lobby::RowTeams teams(std::initializer_list<int> rows) {
        lobby::RowTeams result{};
        unsigned row = 0;
        for (int team : rows) result[row++] = uint8_t(team);
        return result;
    }
    constexpr int human = lobby::humanPlayer;

    // Compile-time: the original seating is the identity, whatever the map.
    constexpr auto original = lobby::seating(types({human, 0, 4, 8}), choices({}), lobby::noSeats(), teams({}), 0, 4);
    static_assert(!original.moved && original.localKeeper == 3);
    static_assert(original.aiType[0] == human && original.aiType[1] == 0 && original.aiType[2] == 4 &&
        original.aiType[3] == 8 && original.aiType[4] == lobby::noPlayer);
    static_assert(lobby::firstSeat(original) == lobby::FirstSeat::Native);
}

int run() {
    // 1. Without a choice every row keeps the seat of its index (the original Skirmish).
    for (unsigned keepers = 2; keepers <= 7; ++keepers)
        for (unsigned rows = 1; rows <= keepers && rows <= lobby::slotCount; ++rows) {
            const unsigned occupied = (1u << rows) - 1;
            const auto seated = lobby::seated(lobby::noSeats(), occupied, keepers);
            for (unsigned row = 0; row < lobby::slotCount; ++row) {
                const bool sits = row < rows && row < lobby::seatLimit(keepers);
                check(seated[row] == (sits ? row : lobby::noSeat), "the original seating is the identity");
            }
        }

    // 2. The seats of the occupied rows are always different and inside the map, whatever was chosen.
    for (unsigned code = 0; code < 6 * 6 * 6 * 6; ++code) {
        const auto choice = seats({int(code % 6) - 1, int(code / 6 % 6) - 1, int(code / 36 % 6) - 1,
            int(code / 216 % 6) - 1});
        for (unsigned keepers = 2; keepers <= 5; ++keepers)
            for (unsigned occupied = 1; occupied < 16; ++occupied) {
                unsigned rows = 0;
                for (unsigned row = 0; row < 4; ++row) rows += occupied >> row & 1;
                if (rows > keepers) continue;
                const auto seated = lobby::seated(choice, occupied, keepers);
                unsigned taken = 0;
                for (unsigned row = 0; row < lobby::slotCount; ++row) {
                    if (!(occupied >> row & 1)) {
                        check(seated[row] == lobby::noSeat, "an empty row has no seat");
                        continue;
                    }
                    check(seated[row] < keepers, "every occupied row sits inside the map");
                    check(!(taken >> seated[row] & 1), "no seat is given twice");
                    taken |= 1u << seated[row];
                    if (choice[row] < keepers) {
                        bool lower = false;
                        for (unsigned other = 0; other < row; ++other)
                            lower |= (occupied >> other & 1) && choice[other] == choice[row];
                        check(lower || seated[row] == choice[row], "a valid choice nobody lower made is kept");
                    }
                }
            }
    }

    // 3. The colour button: as many clicks as the map has keepers go round, a right click undoes a left one, and a
    //    click exchanges the seats of two rows and never touches a third.
    for (unsigned keepers = 2; keepers <= 5; ++keepers)
        for (unsigned rows = 1; rows <= keepers && rows <= 4; ++rows) {
            const unsigned occupied = (1u << rows) - 1;
            for (unsigned row = 0; row < rows; ++row) {
                auto choice = lobby::noSeats();
                unsigned seen = 0;
                for (unsigned click = 0; click < keepers; ++click) {
                    const auto before = lobby::seated(choice, occupied, keepers);
                    seen |= 1u << before[row];
                    choice = lobby::seatClick(choice, row, true, occupied, keepers);
                    const auto after = lobby::seated(choice, occupied, keepers);
                    check(after[row] == (before[row] + 1) % keepers, "a left click takes the next seat");
                    unsigned changed = 0;
                    for (unsigned other = 0; other < rows; ++other) changed += after[other] != before[other];
                    check(changed <= 2, "a click moves at most two rows");
                    const auto back = lobby::seated(lobby::seatClick(choice, row, false, occupied, keepers), occupied,
                        keepers);
                    check(back[row] == before[row], "a right click undoes a left click");
                }
                check(seen == (1u << keepers) - 1, "the clicks offer every seat of the map");
                check(lobby::seated(choice, occupied, keepers)[row] == row, "the round closes");
            }
        }
    {   // a map of one keeper, an empty row and a row out of range: nothing changes
        const auto choice = seats({0, 1});
        check(lobby::seatClick(choice, 0, true, 3, 1)[0] == 0, "one keeper: no other seat");
        check(lobby::seatClick(choice, 5, true, 3, 4) == lobby::seated(choice, 3, 4), "an empty row is not moved");
        check(lobby::seatClick(choice, 99, true, 3, 4) == lobby::seated(choice, 3, 4), "a row out of range");
    }

    // 4. The team button goes round 0..teamCount both ways.
    {
        uint8_t team = 0;
        for (unsigned i = 0; i <= lobby::teamCount; ++i) {
            check(team == i, "a left click takes the next team");
            check(lobby::teamClick(lobby::teamClick(team, true), false) == team, "a right click undoes it");
            team = lobby::teamClick(team, true);
        }
        check(team == 0, "the team round closes");
        check(lobby::teamClick(200, true) == 1, "a value out of range counts as no team");
    }

    // 5. The human takes blue on a four-keeper map with two computer keepers: the keeper that sat on blue takes red.
    {
        const auto choice = lobby::seatClick(lobby::noSeats(), 0, true, 0b111, 4);
        const auto result = lobby::seating(types({human, 0, 6}), choices({lobby::unset, 1, lobby::original}), choice,
            teams({}), 0, 4);
        check(result.localKeeper == 4 && result.moved, "the human plays keeper 4");
        check(result.aiType[1] == human && result.aiType[0] == 0 && result.aiType[2] == 6 &&
            result.aiType[3] == lobby::noPlayer, "the personalities follow the seats");
        check(result.choice[0] == 1 && result.choice[2] == lobby::original && result.choice[1] == lobby::unset,
            "the AAO profile choices follow the seats");
        check(lobby::firstSeat(result) == lobby::FirstSeat::Computer, "red is a computer keeper the binder skips");
        check(result.row[0] == 1 && result.row[1] == 0 && result.row[2] == 2 && result.row[3] == lobby::noSeat,
            "every seat names its row");
    }
    // 6. The human takes green with one computer keeper on blue: nobody sits on red.
    {
        const auto result = lobby::seating(types({human, 3}), choices({}), seats({2, 1}), teams({}), 0, 4);
        check(result.localKeeper == 5, "the human plays keeper 5");
        check(result.aiType[0] == lobby::noPlayer && result.aiType[1] == 3 && result.aiType[2] == human,
            "red is empty");
        check(lobby::firstSeat(result) == lobby::FirstSeat::Nobody, "the empty red keeper is removed as natively");
    }

    // 7. Teams: 2v2, 1v3, 3v1, a human with a computer ally, free for all, and teams nobody can play.
    const auto four = types({human, 0, 0, 0});
    {
        const auto ffa = lobby::seating(four, choices({}), lobby::noSeats(), teams({}), 0, 4);
        for (unsigned a = 0; a < 7; ++a)
            for (unsigned b = 0; b < 7; ++b) check(!lobby::allied(ffa, a, b), "free for all: nobody is allied");
        check(!lobby::teamsUsed(teams({}), 0b1111), "free for all uses no team");

        const auto twoTwo = lobby::seating(four, choices({}), lobby::noSeats(), teams({1, 1, 2, 2}), 0, 4);
        check(lobby::allied(twoTwo, 0, 1) && lobby::allied(twoTwo, 2, 3) && !lobby::allied(twoTwo, 0, 2) &&
            !lobby::allied(twoTwo, 1, 3) && !lobby::allied(twoTwo, 0, 0), "2v2");

        const auto oneThree = lobby::seating(four, choices({}), lobby::noSeats(), teams({0, 1, 1, 1}), 0, 4);
        check(!lobby::allied(oneThree, 0, 1) && lobby::allied(oneThree, 1, 2) && lobby::allied(oneThree, 1, 3) &&
            lobby::allied(oneThree, 2, 3), "1v3: three computer keepers against the human");

        const auto threeOne = lobby::seating(four, choices({}), lobby::noSeats(), teams({2, 2, 2, 0}), 0, 4);
        check(lobby::allied(threeOne, 0, 1) && lobby::allied(threeOne, 0, 2) && !lobby::allied(threeOne, 0, 3), "3v1");

        const auto everybody = teams({3, 3, 3, 3});
        check(!lobby::teamsPlayable(everybody, 0b1111) && lobby::teamsUsed(everybody, 0b1111),
            "one team of everybody cannot be played");
        const auto ignored = lobby::seating(four, choices({}), lobby::noSeats(), everybody, 0, 4);
        check(!lobby::allied(ignored, 0, 1) && !ignored.team[0], "unplayable teams are not applied");
        check(lobby::teamsPlayable(teams({1, 1, 1, 0}), 0b1111) && lobby::teamsPlayable(teams({1, 2}), 0b11) &&
            !lobby::teamsPlayable(teams({1, 1}), 0b11) && lobby::teamsPlayable(teams({1, 1, 9}), 0b111),
            "a keeper without a team, or of another team, makes a second side");

        // The matrix is symmetric, has no diagonal, and names keepers by seat when the seats were exchanged.
        const auto moved = lobby::seating(four, choices({}), seats({3, 1, 2, 0}), teams({1, 1, 2, 2}), 0, 4);
        const auto matrix = lobby::allyMatrix(moved);
        check(moved.localKeeper == 6, "the human on yellow");
        check(matrix[3][1] == 1 && matrix[1][3] == 1 && matrix[2][0] == 1 && matrix[0][2] == 1 &&
            matrix[3][0] == 0 && matrix[1][2] == 0, "the matrix follows the seats, not the rows");
        for (unsigned a = 0; a < 8; ++a) {
            check(matrix[a][a] == 0, "nobody is its own ally in the matrix");
            for (unsigned b = 0; b < 8; ++b) check(matrix[a][b] == matrix[b][a], "the matrix is symmetric");
        }
        // An empty seat is nobody's ally even if a stale team value names it.
        const auto stale = lobby::seating(types({human, 0}), choices({}), lobby::noSeats(), teams({1, 1, 1, 1}), 0, 4);
        check(!lobby::allied(stale, 0, 2) && !stale.team[2], "an empty row has no team");
    }

    // 8. AI vs AI through the lobby: the local row is a human row for the engine, wherever it sits.
    {
        const auto result = lobby::seating(types({human, 0, 0, 0}), choices({lobby::unset, 0, lobby::original, 2}),
            seats({1, 0, 2, 3}), teams({1, 2, 1, 2}), 0, 4);
        check(result.localKeeper == 4 && result.aiType[1] == human && result.team[1] == 1 && result.team[0] == 2,
            "the observer's keeper on blue, allied with green");
        check(lobby::allied(result, 1, 2) && lobby::allied(result, 0, 3) && !lobby::allied(result, 0, 1), "AI teams");
    }

    // 9. The Team cells: the list shows the occupied rows in their order, and a kicked keeper leaves a hole.
    check(lobby::rowOfItem(0b0111, 0) == 0 && lobby::rowOfItem(0b0111, 2) == 2 &&
        lobby::rowOfItem(0b0111, 3) == lobby::noSeat, "a full lobby: the item is the row");
    check(lobby::rowOfItem(0b1101, 1) == 2 && lobby::rowOfItem(0b1101, 2) == 3 &&
        lobby::rowOfItem(0b1101, 3) == lobby::noSeat && lobby::rowOfItem(0, 0) == lobby::noSeat,
        "after a kick the items skip the empty row");

    // 10. The lobby after a match: the rows the original lobby can hold again.
    {
        lobby::LobbyMemory played{};
        played[0] = {human, lobby::unset, 1, 1};     // the human on blue, team 1
        played[1] = {0, 0, 0, 2};                    // AAO profile 0 on red, team 2
        played[2] = {4, lobby::original, 2, 1};      // a personality on green
        played[3] = {0, lobby::original, 3, 2};
        auto rows = lobby::restoredRows(played, 0, 4);
        check(rows[0] == 0 && rows[1] == 1 && rows[2] == 2 && rows[3] == 3 && rows[4] == lobby::noSeat,
            "every row of the match comes back in its place");
        // A smaller map keeps the human and the first computer keepers.
        rows = lobby::restoredRows(played, 0, 3);
        check(rows[0] == 0 && rows[1] == 1 && rows[2] == 2 && rows[3] == lobby::noSeat,
            "a map with three keepers takes three rows");
        rows = lobby::restoredRows(played, 0, 1);
        check(rows[0] == 0 && rows[1] == lobby::noSeat, "a map for one keeper takes the human alone");
        // A hole a kicked keeper left is closed: the original adds a computer keeper at the lowest empty row.
        lobby::LobbyMemory holed{};
        holed[0] = {human, lobby::unset, 0, 0};
        holed[2] = {7, lobby::original, 1, 3};
        holed[3] = {0, 1, 2, 3};
        rows = lobby::restoredRows(holed, 0, 4);
        check(rows[0] == 0 && rows[1] == 2 && rows[2] == 3 && rows[3] == lobby::noSeat,
            "the computer keepers come back without the hole");
        // The human's row is the one the original gives it, wherever the match had it.
        rows = lobby::restoredRows(holed, 1, 4);
        check(rows[1] == 0 && rows[0] == 2 && rows[2] == 3, "the computer rows go round the human's row");
        check(lobby::restoredRows(lobby::LobbyMemory{}, 0, 4)[0] == lobby::noSeat, "nothing remembered: nothing restored");
    }

    // 11. One number for a team in every place (team_numbers.h).
    {
        namespace numbering = aao::teams;
        constexpr auto bit = [](unsigned number) { return uint8_t(1u << number); };
        // 2 v 2 as the game has it: 3 with 5, 4 with 6.
        constexpr numbering::Numbers twoTwo{0, 0, 0, bit(5), bit(6), bit(3), bit(4), 0};
        constexpr auto plain = numbering::numbers(twoTwo, numbering::Numbers{});
        static_assert(plain[3] == 1 && plain[5] == 1 && plain[4] == 2 && plain[6] == 2 && !plain[7]);
        // The lobby called them 2 and 1: so does every other place.
        constexpr auto named = numbering::numbers(twoTwo, numbering::Numbers{0, 0, 0, 2, 1, 2, 1, 0});
        static_assert(named[3] == 2 && named[5] == 2 && named[4] == 1 && named[6] == 1);
        // The lobby's teams 3 and 2.
        constexpr auto high = numbering::numbers(twoTwo, numbering::Numbers{0, 0, 0, 3, 2, 3, 2, 0});
        static_assert(high[3] == 3 && high[4] == 2);
        // An alliance the lobby did not make (a map's script, an offer during the match): the group has no single
        // lobby number, so it takes the lowest free one, after the groups that have theirs.
        constexpr numbering::Numbers three{0, 0, 0, uint8_t(bit(4) | bit(5)), uint8_t(bit(3) | bit(5)), uint8_t(bit(3) | bit(4)), 0, 0};
        constexpr auto grown = numbering::numbers(three, numbering::Numbers{0, 0, 0, 2, 2, 0, 0, 0});
        static_assert(grown[3] == 1 && grown[4] == 1 && grown[5] == 1 && !grown[6]);
        constexpr numbering::Numbers pairs{0, 0, 0, bit(4), bit(3), bit(6), bit(5), 0};
        constexpr auto mixed = numbering::numbers(pairs, numbering::Numbers{0, 0, 0, 0, 0, 1, 1, 0});
        static_assert(mixed[5] == 1 && mixed[6] == 1 && mixed[3] == 2 && mixed[4] == 2);
        // One side alone is no alliance: two keepers the lobby put in one team that are not allied have no team.
        constexpr auto oneSided = numbering::numbers(numbering::Numbers{0, 0, 0, bit(4), 0, 0, 0, 0}, numbering::Numbers{0, 0, 0, 1, 1, 0, 0, 0});
        static_assert(!oneSided[3] && !oneSided[4]);
        // Nobody allied and no lobby: no team. The lobby's teams of one keep their numbers.
        constexpr auto nobody = numbering::numbers(numbering::Numbers{}, numbering::Numbers{});
        static_assert(!nobody[3] && !nobody[4] && !nobody[5]);
        constexpr auto singles = numbering::numbers(numbering::Numbers{}, numbering::Numbers{0, 0, 0, 1, 2, 3, 0, 0});
        static_assert(singles[3] == 1 && singles[4] == 2 && singles[5] == 3 && !singles[6]);
        // 1 against 2: the keeper alone in the lobby's team 2 is shown as team 2, its opponents as team 1.
        constexpr numbering::Numbers pair{0, 0, 0, 0, bit(5), bit(4), 0, 0};
        constexpr auto oneTwo = numbering::numbers(pair, numbering::Numbers{0, 0, 0, 2, 1, 1, 0, 0});
        static_assert(oneTwo[3] == 2 && oneTwo[4] == 1 && oneTwo[5] == 1);
        // A group without a lobby number takes a number the teams of one left free.
        constexpr auto beside = numbering::numbers(pair, numbering::Numbers{0, 0, 0, 1, 0, 0, 0, 0});
        static_assert(beside[3] == 1 && beside[4] == 2 && beside[5] == 2);
        // A team of one never takes the number a group has.
        constexpr auto taken = numbering::numbers(pair, numbering::Numbers{0, 0, 0, 1, 1, 1, 0, 0});
        static_assert(!taken[3] && taken[4] == 1 && taken[5] == 1);
        static_assert(numbering::mark(0) == 0 && numbering::mark(1) == '1' && numbering::mark(3) == '3' && numbering::mark(8) == 0);
        // The same at run time, for the compiler that folds nothing away.
        const auto again = numbering::numbers(twoTwo, numbering::Numbers{0, 0, 0, 2, 1, 2, 1, 0});
        check(again[3] == 2 && again[5] == 2 && again[4] == 1 && again[6] == 1, "the lobby's team numbers are kept");
    }

    // The seats of a saved game while it is loaded (saved_seats.h): every row is one the binder leaves alone, and the
    // lobby's rows come back afterwards.
    {
        namespace seats = aao::seats;
        static_assert(seats::holdsIn(1) && seats::holdsIn(2) && seats::holdsIn(4) && !seats::holdsIn(3));
        int rows[seats::rows] = {0xFF, 0, 9, 9, 5, 0, 0}; // a human, a Master Keeper, two empty rows, a Guardian
        const int lobby[seats::rows] = {0xFF, 0, 9, 9, 5, 0, 0};
        seats::Hold hold;
        seats::release(rows, hold); // nothing without a hold
        bool same = true;
        for (unsigned seat = 0; seat < seats::rows; ++seat) same &= rows[seat] == lobby[seat];
        check(same && !hold.held, "a release without a hold changes no row");
        seats::hold(rows, hold);
        bool left = true;
        for (const int row : rows) left &= row == seats::savedSeat;
        check(left && hold.held, "every row of a load is one the binder leaves alone");
        rows[1] = 3; // what a load may write is not what a second hold remembers
        seats::hold(rows, hold);
        check(hold.lobby[1] == 0 && rows[1] == 3, "a second hold keeps the lobby's rows");
        seats::release(rows, hold);
        same = true;
        for (unsigned seat = 0; seat < seats::rows; ++seat) same &= rows[seat] == lobby[seat];
        check(same && !hold.held, "the lobby's rows are back after the load");
        seats::release(rows, hold);
        same = true;
        for (unsigned seat = 0; seat < seats::rows; ++seat) same &= rows[seat] == lobby[seat];
        check(same, "a second release changes no row");
    }

    {   // the player list on the screen
        for (unsigned keepers = 0; keepers <= 4; ++keepers) {
            const auto layout = lobby::playerListLayout(keepers);
            check(layout.extraRows == 0 && layout.listHeight == 300 && layout.colourTop == 892,
                "a map of at most four keepers keeps the window as it is");
        }
        constexpr int listTop = 536, nextButtons = 1044, colourHeight = 108; // win_skirmish.cpp
        static_assert(lobby::listTop * lobby::unitsPerPixel == listTop);
        for (unsigned keepers = 5; keepers <= 8; ++keepers) {
            const auto layout = lobby::playerListLayout(keepers);
            const int end = lobby::listTop + 5 * lobby::listRowPixels;
            check(layout.extraRows == 1, "a map of five keepers has one row below the picture");
            check((listTop + layout.listHeight) / lobby::unitsPerPixel >= end, "a click reaches the whole fifth row");
            check(layout.colourTop >= listTop + layout.listHeight, "the colour button does not cover the list");
            check(layout.colourTop + colourHeight <= nextButtons, "the colour button does not cover the buttons below");
        }
    }

    if (failures) std::printf("lobby teams: %d check(s) failed\n", failures);
#ifndef AAO_TEST_GROUP
    else std::printf("lobby teams: passed\n");
#endif
    return failures ? 1 : 0;
}
} // namespace lobbyteamstest

#ifndef AAO_TEST_GROUP
int main() { return lobbyteamstest::run(); }
#endif

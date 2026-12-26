// Created and maintained by GeroyAnekdotov.
// Copyright (c) 2026 GeroyAnekdotov.
#pragma once

// Keeper colours and teams of the Skirmish lobby, without engine types
// (src/lobby_keepers.cpp applies them in the lobby, src/skirmish_setup.cpp in the match, aao_log_test checks them).
//
// The engine ties three things to a keeper's logical number (3 to 7): its colour (the table 006E5058 read by
// 0050F830: 3 red, 4 blue, 5 green, 6 yellow, 7 pink), its start on the map (the map's player record of that number)
// and its column in every player's ally table (CPlayer +0x1AE, eight bytes). So choosing a colour is choosing a seat:
// the keeper of that number, with its start. The lobby itself keeps its rows as the original does (the human in row
// 0, the computer keepers after it); a row's seat is a choice of this module, and at the start of the Skirmish the
// personalities (gameCfg.aiType), the AAO profiles and the local player number are written by seat.
//
// The choice of the seat follows justMORTISS's Flame fork (github.com/justMORTISS/Flame,
// src/patches/skirmish_player_color.cpp): there the human's row and the chosen one are exchanged when the Skirmish
// starts and the local player number becomes 3 + seat. Here every row has a seat, and the rows stay where they are.
//
// A team is a number 1 to teamCount; 0 is no team. Two keepers of one team are allies from the first tick: both
// sides of the native ally table, written by the native handler of a map's alliance record (0051DC90).
#include <array>
#include <cstdint>

#include "lobby_rules.h"

namespace aao::lobby {
    constexpr unsigned seatCount = 5;   // the keepers 3 to 7: the colour table and the ally table end at player 7
    constexpr unsigned teamCount = 3;   // 0: no team
    constexpr uint8_t noSeat = 0xFF;

    // The native values of gameCfg.aiType (0050CBA4..0050CBB6): a personality 0 to 8, or one of these two.
    constexpr int noPlayer = 9;
    constexpr int humanPlayer = 255;

    using RowSeats = std::array<uint8_t, slotCount>; // by lobby row; noSeat: no choice
    using RowTeams = std::array<uint8_t, slotCount>; // by lobby row; 0: no team

    constexpr RowSeats noSeats() {
        RowSeats seats{};
        for (auto &seat : seats) seat = noSeat;
        return seats;
    }

    constexpr unsigned seatLimit(unsigned mapKeepers) { return mapKeepers < seatCount ? mapKeepers : seatCount; }

    // The seat every occupied row plays: a valid choice stays (the lower row wins a seat two rows name), every other
    // occupied row gets the seat of its own index when that is free, as in the original, else the lowest free one.
    // `occupied`: bit n for row n. A row without a seat (more rows than the map has keepers; the lobby does not allow
    // it) keeps noSeat, and so does every empty row.
    constexpr RowSeats seated(const RowSeats &choice, unsigned occupied, unsigned mapKeepers) {
        const unsigned limit = seatLimit(mapKeepers);
        RowSeats seats = noSeats();
        unsigned taken = 0;
        for (unsigned row = 0; row < slotCount; ++row) {
            if (!(occupied >> row & 1) || choice[row] >= limit || (taken >> choice[row] & 1)) continue;
            seats[row] = choice[row];
            taken |= 1u << choice[row];
        }
        for (unsigned row = 0; row < slotCount; ++row) {
            if (!(occupied >> row & 1) || seats[row] != noSeat) continue;
            unsigned seat = row < limit && !(taken >> row & 1) ? row : 0;
            while (seat < limit && (taken >> seat & 1)) ++seat;
            if (seat >= limit) continue;
            seats[row] = uint8_t(seat);
            taken |= 1u << seat;
        }
        return seats;
    }

    // A click on the colour button for `row`: the next seat of the map (the previous one for a right click). A row
    // that holds it takes the seat `row` leaves, so two clicks never lose a keeper. Returns the choices to keep.
    constexpr RowSeats seatClick(const RowSeats &choice, unsigned row, bool forward, unsigned occupied,
        unsigned mapKeepers) {
        const unsigned limit = seatLimit(mapKeepers);
        RowSeats seats = seated(choice, occupied, mapKeepers);
        if (row >= slotCount || seats[row] == noSeat || limit < 2) return seats;
        const uint8_t from = seats[row];
        const uint8_t to = uint8_t((from + (forward ? 1u : limit - 1)) % limit);
        for (unsigned other = 0; other < slotCount; ++other)
            if (seats[other] == to) seats[other] = from;
        seats[row] = to;
        return seats;
    }

    // A click on the team button: no team, 1, ..., teamCount and round again.
    constexpr uint8_t teamClick(uint8_t team, bool forward) {
        const unsigned count = teamCount + 1;
        return uint8_t(((team < count ? team : 0u) + (forward ? 1u : count - 1)) % count);
    }

    // The teams a match can be played with: at least two sides. With every keeper of the match in one team nobody has
    // an enemy and the native victory test (004BE630) would end the match at once, so such teams are not applied.
    constexpr bool teamsPlayable(const RowTeams &teams, unsigned occupied) {
        int first = -1;
        for (unsigned row = 0; row < slotCount; ++row) {
            if (!(occupied >> row & 1)) continue;
            const uint8_t team = teams[row] <= teamCount ? teams[row] : uint8_t(0);
            if (!team) return true;                     // a keeper on its own is a side
            if (first < 0) first = team;
            else if (first != team) return true;
        }
        return first < 0;                               // no keeper at all: nothing to refuse
    }
    constexpr bool teamsUsed(const RowTeams &teams, unsigned occupied) {
        for (unsigned row = 0; row < slotCount; ++row)
            if ((occupied >> row & 1) && teams[row] && teams[row] <= teamCount) return true;
        return false;
    }

    // What the start of a Skirmish writes, by seat (index 0 is keeper 3).
    struct Seating {
        std::array<int, slotCount> aiType{};      // gameCfg.aiType: a personality, humanPlayer or noPlayer
        std::array<int, slotCount> choice{};      // the AAO profile choice of the row that sits there, or `unset`
        std::array<uint8_t, slotCount> team{};    // the team of the keeper, 0 without one or with unplayable teams
        std::array<uint8_t, slotCount> row{};     // the lobby row that sits there, or noSeat
        unsigned localKeeper = firstKeeper;       // the logical number of the human's keeper
        bool moved = false;                       // a row sits elsewhere than the original would seat it
    };
    // `rowType`: what the original loop of the start wrote for every row (the personality of a computer row,
    // humanPlayer, or noPlayer for an empty one). `humanRow`: the row of the local human (comp->playerIdx11).
    constexpr Seating seating(const std::array<int, slotCount> &rowType, const std::array<int, slotCount> &rowChoice,
        const RowSeats &seatChoice, const RowTeams &teams, unsigned humanRow, unsigned mapKeepers) {
        unsigned occupied = 0;
        for (unsigned row = 0; row < slotCount; ++row)
            if (rowType[row] != noPlayer) occupied |= 1u << row;
        const RowSeats seats = seated(seatChoice, occupied, mapKeepers);
        const bool playable = teamsPlayable(teams, occupied);
        Seating result;
        for (unsigned seat = 0; seat < slotCount; ++seat) {
            result.aiType[seat] = noPlayer;
            result.choice[seat] = unset;
            result.row[seat] = noSeat;
        }
        for (unsigned row = 0; row < slotCount; ++row) {
            if (!(occupied >> row & 1)) continue;
            // A row the map has no keeper for stays where the original put it: the engine ignores it as before.
            const unsigned seat = seats[row] != noSeat ? seats[row] : row;
            if (result.row[seat] != noSeat) continue;
            result.aiType[seat] = rowType[row];
            result.choice[seat] = rowChoice[row];
            result.team[seat] = playable && teams[row] <= teamCount ? teams[row] : uint8_t(0);
            result.row[seat] = uint8_t(row);
            result.moved |= seat != row;
            if (row == humanRow && rowType[row] == humanPlayer) result.localKeeper = firstKeeper + seat;
        }
        return result;
    }

    // Allies by seat: the same team, two different keepers.
    constexpr bool allied(const Seating &seating, unsigned a, unsigned b) {
        return a != b && a < slotCount && b < slotCount && seating.team[a] && seating.team[a] == seating.team[b] &&
            seating.row[a] != noSeat && seating.row[b] != noSeat;
    }
    // The lobby's alliance matrix (GameCfg +0x1A0, read by 0055DD40 as matrix[a][b] == 1), eight rows of eight bytes.
    using AllyMatrix = std::array<std::array<uint8_t, 8>, 8>;
    constexpr AllyMatrix allyMatrix(const Seating &seating) {
        AllyMatrix matrix{};
        for (unsigned a = 0; a < slotCount; ++a)
            for (unsigned b = 0; b < slotCount; ++b) matrix[a][b] = allied(seating, a, b);
        return matrix;
    }

    // The player list shows the occupied rows in their order (005445F0 fills CFrontEndComponent +0x477 that way); a
    // kicked computer keeper leaves its row empty (00545610). The row of the list's item, or noSeat.
    constexpr uint8_t rowOfItem(unsigned occupied, unsigned item) {
        for (unsigned row = 0; row < slotCount; ++row) {
            if (!(occupied >> row & 1)) continue;
            if (!item--) return uint8_t(row);
        }
        return noSeat;
    }

    // What the lobby keeps of the Skirmish it started, for the return to it: per row the kind of player (a
    // personality, humanPlayer or noPlayer), the AAO profile choice, the seat it played and its team.
    struct RowMemory {
        int type = noPlayer;
        int choice = unset;
        uint8_t seat = noSeat;
        uint8_t team = 0;
    };
    using LobbyMemory = std::array<RowMemory, slotCount>;
    // The rows after the return. The original has emptied every row but the human's (`humanRow`), and a computer
    // keeper added then takes the lowest empty row (00545FC0). For every row of the lobby: the remembered row it
    // gets, or noSeat. At most as many rows as the map has keepers; the human's row first, then the computer keepers
    // in their order.
    constexpr std::array<uint8_t, slotCount> restoredRows(const LobbyMemory &memory, unsigned humanRow,
        unsigned mapKeepers) {
        std::array<uint8_t, slotCount> rows{};
        for (auto &row : rows) row = noSeat;
        unsigned placed = 0;
        const unsigned limit = mapKeepers < slotCount ? mapKeepers : slotCount;
        if (humanRow < slotCount && limit) {
            for (unsigned old = 0; old < slotCount; ++old)
                if (memory[old].type == humanPlayer) {
                    rows[humanRow] = uint8_t(old);
                    break;
                }
            placed = 1; // the human sits there whether or not a row is remembered for it
        }
        unsigned next = 0;
        for (unsigned old = 0; old < slotCount && placed < limit; ++old) {
            if (memory[old].type < 0 || memory[old].type >= noPlayer) continue; // not a computer keeper
            while (next < slotCount && next == humanRow) ++next;
            if (next >= slotCount) break;
            rows[next++] = uint8_t(old);
            ++placed;
        }
        return rows;
    }

    // The player list on the screen. The original's table (the picture BG-Skirmish-00, 332 x 135, drawn at 16, 75 of the
    // 640 x 480 the front end is laid out in) has a heading and four rows, 19 pixels apart; the list draws a row every
    // 19 pixels from 134 on, however many there are. Positions and sizes of buttons are in units of a quarter pixel.
    constexpr int listLeft = 16, listTop = 134, listRowPixels = 19, listWidth = 332, unitsPerPixel = 4;
    constexpr int drawnRows = 4;             // the rows of the picture
    constexpr int lastDrawnRow = 116;        // where the last of them begins in the picture: a gap of one pixel, then 18
    constexpr int listHeightOfPicture = 300, colourButtonTop = 892; // the window's own values (win_skirmish.cpp)
    constexpr int colourButtonHeight = 108, buttonsBelowTop = 1044; // the same
    struct PlayerListLayout {
        int extraRows;       // rows below the picture: each is a further copy of its last row
        int listHeight;      // the area of the list that takes clicks
        int colourTop;       // the colour button, which stands right below the list
    };
    // With at most four keepers on the map everything is where it was. The fifth row (210 to 228) would lie half under
    // the colour button (223 to 250), so the button moves down as far as the buttons below it allow: to 234.
    constexpr PlayerListLayout playerListLayout(unsigned mapKeepers) {
        const int rows = int(seatLimit(mapKeepers));
        if (rows <= drawnRows) return {0, listHeightOfPicture, colourButtonTop};
        return {rows - drawnRows, (rows * listRowPixels + 1) * unitsPerPixel, buttonsBelowTop - colourButtonHeight};
    }

    // The keeper the engine's slot binder leaves alone: 0050CB97..0050CB9B skips every player number up to 3, because
    // the original Skirmish always seats the human there. What the keeper of seat 0 needs after the level set-up:
    enum class FirstSeat {
        Native,     // the human sits there (or the mode is not ours): nothing to do
        Computer,   // a computer keeper: the binder's own calls (004BB800, 004BB850, 004BB880)
        Nobody,     // no keeper: what the binder does for an empty seat (004DA200, the Heart is destroyed)
    };
    constexpr FirstSeat firstSeat(const Seating &seating) {
        if (seating.aiType[0] == humanPlayer) return FirstSeat::Native;
        return seating.aiType[0] == noPlayer ? FirstSeat::Nobody : FirstSeat::Computer;
    }
}

// Created and maintained by GeroyAnekdotov.
// Copyright (c) 2026 GeroyAnekdotov.
#pragma once

// The seats of a saved game while it is loaded.
//
// The save loader 0050E920 reads the players, each with its computer player's state (004B96B2, 004F86B0), and then
// runs the level set-up 0050B5B0, whose slot binder 0050C800 binds every seat above the first again from the lobby's
// rows in memory (GameCfg::aiType, read at 0050CBA4), without a test for a saved game:
//   - a computer row gets initAsAiPlayer and setAiLevel (0050CBB8..0050CBC2): 004F8360 clears the task and planning
//     state the load has just restored, 004F8C60 loads the row's preset again and gives the keeper 100 mana through
//     addMana (004F933C), which cuts the mana to the maximum (CPlayer +0x10EA) of that moment;
//   - an empty row (9) destroys the keeper's Heart (0050CBD1), though the save has the keeper alive;
//   - a human row (0xFF) is left alone (0050CBB0).
// The rows are those of the last Skirmish the lobby started in this run of the game: the match that is running when a
// save is loaded from the options menu, all 0 (preset 0 for every keeper) after a new start of the game. No row is
// read from the save.
//
// For the time of the load every row is given the value of a row the binder leaves alone, so the save decides who
// plays each seat: a computer keeper keeps its saved computer player (state, preset, mana), a seat without a
// computer player stays without one, and no keeper is destroyed. The rows are put back afterwards. No byte of the
// engine changes; the binder runs, and its test at 0050CBB0 skips every seat.
//
// Network play keeps the original binding: the rows are held in every play mode but 3.

namespace aao::seats {
    inline constexpr unsigned rows = 7;     // GameCfg::aiType: one row per seat, the first seat's included
    inline constexpr int savedSeat = 0xFF;  // the row value of a seat the binder leaves alone
    inline constexpr int networkPlayMode = 3;

    struct Hold {
        bool held = false;
        int lobby[rows] = {};
    };

    constexpr bool holdsIn(int playMode) { return playMode != networkPlayMode; }

    // Remembers the lobby's rows and marks every seat as one the binder leaves alone. A second call while the rows are
    // held changes nothing: the rows remembered stay the lobby's.
    template <typename Row>
    void hold(Row *row, Hold &hold) {
        if (hold.held) return;
        for (unsigned seat = 0; seat < rows; ++seat) {
            hold.lobby[seat] = int(row[seat]);
            row[seat] = Row(savedSeat);
        }
        hold.held = true;
    }

    // Puts the lobby's rows back. Nothing without a hold.
    template <typename Row>
    void release(Row *row, Hold &hold) {
        if (!hold.held) return;
        for (unsigned seat = 0; seat < rows; ++seat) row[seat] = Row(hold.lobby[seat]);
        hold.held = false;
    }
}

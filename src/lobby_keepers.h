// Created and maintained by GeroyAnekdotov.
// Copyright (c) 2026 GeroyAnekdotov.
#pragma once

// The AAO profiles (aao_profiles.h), the keeper colours and the teams (lobby_teams.h) in the native Skirmish lobby
// (lobby_keepers.cpp).
//
// Nothing of the EXE is changed. Flame builds the lobby window from its own layout (win_skirmish.cpp); function
// pointers of that layout lead here, and each of these functions calls the original one:
//   leftClick, rightClick   Button_changeAiType (005475A0, 00547720)
//   renderPlayers           Button_playersRenderTick (005445F0): the labels of the buttons for the selected row, and
//                           every name in the colour of the keeper the row plays; on a map of five keepers the
//                           table gets a fifth row, and the colour button moves below it
//   playerRow               Button_getPlayerDesc (005445D0): the name in the player list
// AAO's own controls of the layout:
//   colourLeftClick, colourRightClick   a button beside the personality button: the keeper (colour and start) of
//                                       the selected row
//   teamCellLeftClick, teamCellRightClick, renderTeamCell, renderTeamHeader
//                                       the column "Team" of the player list: one cell per row, in the column the
//                                       multiplayer lobby draws its alliance marks in and a Skirmish leaves empty
// The label of a button is one of the 30 pictures a window has, drawn when the front end starts; the original uses 15
// (00546F00). withLabels appends one for every offered profile and every colour. The Team column is drawn as text.
// The front end calls in as well (Flame button_functions.cpp): lobbyOpens, when the Skirmish lobby is entered,
// lobbyFilled, when a computer keeper was added, mapChanged, when the lobby's map was changed, and mapSelectOpens,
// when the map list is opened.
// The multiplayer lobby keeps the original handlers: AAO plays in a Skirmish only.
//
// The lobby's rules (lobby_rules.h, lobby_teams.h) are not included here: they have functions of the same names as the
// handlers below (leftClick, rightClick), and the window layout takes the handlers' addresses.

namespace dk2 { struct CButton; struct CFrontEndComponent; struct PlayerDesc; struct RenderButtonTextInfo; }

namespace aao::lobby {
    struct Seating; // lobby_teams.h
    struct RowMemory;

    constexpr int colourButton = 6810; // IDs of the Skirmish window (9) the original does not use
    constexpr int teamHeader = 6811;
    constexpr int teamCell = 6812;     // and the four after it: the cell of the list's item 0 to 4
    constexpr unsigned teamCells = 5;  // lobby_teams.h seatCount: a map has at most that many keepers

    int __cdecl leftClick(int a, int b, dk2::CFrontEndComponent *component);
    int __cdecl rightClick(int a, int b, dk2::CFrontEndComponent *component);
    int __cdecl colourLeftClick(int a, int b, dk2::CFrontEndComponent *component);
    int __cdecl colourRightClick(int a, int b, dk2::CFrontEndComponent *component);
    // `item`: the item of the player list the cell belongs to (the button's first click argument).
    int __cdecl teamCellLeftClick(int item, int b, dk2::CFrontEndComponent *component);
    int __cdecl teamCellRightClick(int item, int b, dk2::CFrontEndComponent *component);
    int __cdecl renderTeamCell(dk2::CButton *cell, dk2::CFrontEndComponent *component);
    int __cdecl renderTeamHeader(dk2::CButton *header, dk2::CFrontEndComponent *component);
    int __cdecl renderPlayers(dk2::CButton *list, dk2::CFrontEndComponent *component);
    dk2::PlayerDesc *__cdecl playerRow(int slot);

    // CFrontEndComponent::renderButtonsText_5329A0, before it draws the labels of the window `window`: the list to draw.
    dk2::RenderButtonTextInfo *withLabels(dk2::CFrontEndComponent &component, int window,
        dk2::RenderButtonTextInfo *labels);
    // Button_addAiPlayer: a computer keeper was added at this slot.
    void slotFilled(unsigned slot);
    // The lobby starts the Skirmish (button action 90, after gameCfg.aiType is filled by row): the personalities, the
    // AAO profiles and the alliance matrix are written by seat. Returns the logical number of the local keeper
    // (gameCfg.useFe_unkTy; 3 in the original).
    unsigned matchStarts(dk2::CFrontEndComponent &component);
    // The Skirmish lobby is entered (button action 21, after the original emptied the rows and chose a map at
    // random): no colour, team or AAO choice of an earlier visit is left.
    void lobbyOpens(dk2::CFrontEndComponent &component);
    // Button_addAiPlayer has added a computer keeper. The first one after lobbyOpens is the original's own
    // (00538AC0), which completes the lobby: the Skirmish started last is then set up again, map, computer
    // keepers, personalities, AAO profiles, colours and teams.
    void lobbyFilled(dk2::CFrontEndComponent &component);
    // The Skirmish lobby's map was changed (0053FC40, after the original removed the computer keepers the map has
    // no seat for): the keepers its count missed are removed as well.
    void mapChanged(dk2::CFrontEndComponent &component);
    // The map list of the Skirmish is opened (button action 88): the entry of the lobby's map is selected, its
    // preview loaded and the list scrolled to it. (The original calls the multiplayer list's handler here, 005415D0
    // at 005310AC, which shows the preview of that list's first map beside the Skirmish list's last selection.)
    void mapSelectOpens(dk2::CFrontEndComponent &component, dk2::CButton *list);

    // The profile (index of profiles::table) the lobby gave the logical keeper for the Skirmish it started last, or
    // profiles::none.
    int chosenProfile(unsigned keeper);
    // The seats and teams of the Skirmish the lobby started last (skirmish_setup.cpp applies them to the loaded
    // level), and whether the lobby started one since the game began.
    const Seating &startedSeating();
    bool skirmishStarted();
    // For a development run (instrumentation.h): a Skirmish given to the lobby as the one it remembers, so that
    // the lobby entered next sets it up as it sets up the Skirmish started last (lobbyFilled): the map, the computer
    // keepers with their personalities and AAO profiles, the seats and the teams. `rows`: `count` rows, at most the
    // lobby's seven; the local player's row has the type lobby::humanPlayer.
    void presetSkirmish(const wchar_t *map, const RowMemory *rows, unsigned count);
    // An AAO profile by the name the table gives it ("AAO_Normal"), for the runner's specification: its number, as
    // chosenProfile answers it, and its place among the lobby's choices, as RowMemory::choice holds it. -1: the
    // table has no profile of that name, or the lobby does not offer it.
    int profileNamed(const char *name);
    int profileChoiceNamed(const char *name);
}

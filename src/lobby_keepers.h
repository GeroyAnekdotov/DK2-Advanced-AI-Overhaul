// Created and maintained by GeroyAnekdotov.
// Copyright (c) 2026 GeroyAnekdotov.
#pragma once

// The AAO profiles (aao_profiles.h) in the personality button of the native Skirmish lobby (lobby_keepers.cpp).
//
// Nothing of the EXE is changed. Flame builds the lobby window from its own layout (win_skirmish.cpp); four function
// pointers of that layout lead here, and each of these functions calls the original one:
//   leftClick, rightClick   Button_changeAiType (005475A0, 00547720)
//   renderPlayers           Button_playersRenderTick (005445F0): the label of the button for the selected row
//   playerRow               Button_getPlayerDesc (005445D0): the name in the player list
// The label of the button is one of the 30 pictures a window has, drawn when the front end starts; the original uses 15
// (00546F00). withProfileLabels appends one for every offered profile, so a further profile needs nothing here.
// The multiplayer lobby keeps the original handlers: AAO plays in a Skirmish only.
namespace dk2 { struct CButton; struct CFrontEndComponent; struct PlayerDesc; struct RenderButtonTextInfo; }

namespace aao::lobby {
    int __cdecl leftClick(int a, int b, dk2::CFrontEndComponent *component);
    int __cdecl rightClick(int a, int b, dk2::CFrontEndComponent *component);
    int __cdecl renderPlayers(dk2::CButton *list, dk2::CFrontEndComponent *component);
    dk2::PlayerDesc *__cdecl playerRow(int slot);

    // CFrontEndComponent::renderButtonsText_5329A0, before it draws the labels of the window `window`: the list to draw.
    dk2::RenderButtonTextInfo *withProfileLabels(int window, dk2::RenderButtonTextInfo *labels);
    // Button_addAiPlayer: a computer keeper was added at this slot.
    void slotFilled(unsigned slot);
    // The lobby starts the Skirmish (button action 90, after gameCfg.aiType is filled).
    void matchStarts();

    // The profile (index of profiles::table) the lobby gave the logical keeper for the Skirmish it started last, or
    // profiles::none.
    int chosenProfile(unsigned keeper);
}

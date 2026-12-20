// Created and maintained by GeroyAnekdotov.
// Copyright (c) 2026 GeroyAnekdotov.
// The AAO profiles in the Skirmish lobby; see lobby_keepers.h.

#include "lobby_keepers.h"
#include "aao_core.h"
#include "aao_profiles.h"
#include "lobby_rules.h"

#include <array>
#include <cstring>
#include <cwchar>
#include <Windows.h>
#include <dk2/MyPlayerConfig.h>
#include <dk2/PlayerDesc.h>
#include <dk2/button/CButton.h>
#include <dk2/components/CFrontEndComponent.h>
#include <dk2/gui/RenderButtonTextInfo.h>
#include <dk2/resources/MyResources.h>
#include <dk2_functions.h>
#include <dk2_globals.h>

namespace {
    namespace profiles = aao::profiles;

    constexpr int skirmishWindow = 9;          // the window the button is looked up in (005445F0, 00544ADE)
    constexpr int personalityButton = 681;     // its ID
    constexpr unsigned pictureLimit = 30;      // the labels of a window (CFrontEndComponent::surf64_x16x30x6)
    constexpr unsigned computerSlot = 1;       // MyPlayerConfig::flags bits 0 to 2: a computer keeper
    constexpr uint32_t labelPrefix = 0x849;    // the text the original puts before every personality name
    constexpr wchar_t fieldEnd = L'\x01';      // ends a column of the player list

    using Slots = std::array<int, aao::lobby::slotCount>;
    constexpr Slots filled(int value) {
        Slots slots{};
        for (int &slot : slots) slot = value;
        return slots;
    }
    Slots choices = filled(aao::lobby::unset); // lobby_rules.h
    Slots chosen = filled(profiles::none);     // the profiles of the Skirmish started last
    unsigned firstLabel = 0;                   // the picture of the first offered profile; 0: not drawn

    dk2::MyPlayerConfig *computerConfig(unsigned slot) {
        if (slot >= choices.size()) return nullptr;
        auto &config = dk2::g_MyPlayerConfig_instance_arr[slot];
        return (config.flags & 7) == computerSlot ? &config : nullptr;
    }
    int &personalityOf(dk2::MyPlayerConfig &config) { return *reinterpret_cast<int *>(config.name_or_aiId); }

    unsigned offeredCount() { return aao::aaoOffered() ? profiles::offeredCount() : 0; }

    // The position of the AAO profile the slot plays with, or lobby::original.
    int positionOf(unsigned slot) {
        auto *config = computerConfig(slot);
        if (!config || personalityOf(*config) != aao::lobby::masterKeeper) return aao::lobby::original;
        return aao::lobby::played(choices[slot], slot, aao::designatedKeeper(), offeredCount(),
            profiles::positionOf(aao::launcherProfile()));
    }

    // The slot of the selected row of the player list, as the original handlers find it.
    unsigned selectedSlot(const dk2::CFrontEndComponent &component) {
        const size_t row = dk2::g_listItemNum;
        return row < std::size(component.listItemToPlayerIdx) ? component.listItemToPlayerIdx[row] : 0xFFu;
    }

    void showLabel(dk2::CFrontEndComponent &component, int position) {
        if (position < 0 || !firstLabel) return;
        if (auto *button = component.findBtnBySomeId(personalityButton, skirmishWindow))
            button->f30_arg = reinterpret_cast<uint32_t *>(uintptr_t(firstLabel + unsigned(position)));
    }
}

int __cdecl aao::lobby::leftClick(int a, int b, dk2::CFrontEndComponent *component) {
    const unsigned slot = selectedSlot(*component);
    auto *config = computerConfig(slot);
    if (!config) return dk2::Button_changeAiType_leftClick(a, b, component);
    const Click click = lobby::leftClick(positionOf(slot), personalityOf(*config), offeredCount());
    choices[slot] = click.choice;
    if (click.native) return dk2::Button_changeAiType_leftClick(a, b, component);
    showLabel(*component, click.choice);
    return 0;
}

int __cdecl aao::lobby::rightClick(int a, int b, dk2::CFrontEndComponent *component) {
    const unsigned slot = selectedSlot(*component);
    auto *config = computerConfig(slot);
    if (!config) return dk2::Button_changeAiType_rightClick(a, b, component);
    const Click click = lobby::rightClick(positionOf(slot));
    choices[slot] = click.choice;
    if (!click.native) { // the ID 0 stays; for Master Keeper itself the next renderPlayers shows the label
        showLabel(*component, click.choice);
        return 0;
    }
    const int before = personalityOf(*config);
    const int result = dk2::Button_changeAiType_rightClick(a, b, component);
    choices[slot] = afterRightClick(before, personalityOf(*config), offeredCount());
    showLabel(*component, choices[slot]);
    return result;
}

int __cdecl aao::lobby::renderPlayers(dk2::CButton *list, dk2::CFrontEndComponent *component) {
    const int result = dk2::Button_playersRenderTick(list, component);
    // The original has just shown the label of the slot's personality ID.
    showLabel(*component, positionOf(selectedSlot(*component)));
    return result;
}

// The original writes "<name>\1<...>\1<...>\1" for the row right before it asks for it.
dk2::PlayerDesc *__cdecl aao::lobby::playerRow(int slot) {
    dk2::PlayerDesc *const row = dk2::Button_getPlayerDesc(slot);
    if (!row || slot < 0) return row;
    const int position = positionOf(unsigned(slot));
    if (position < 0) return row;
    constexpr size_t size = sizeof(dk2::PlayerDesc) / sizeof(wchar_t);
    wchar_t rest[size];
    const wchar_t *const end = std::wmemchr(row->playerDesc, fieldEnd, size);
    if (!end) return row;
    std::wcsncpy(rest, end, size - 1);
    rest[size - 1] = 0;
    std::wcsncpy(row->playerDesc, profiles::table[profiles::offeredAt(unsigned(position))].label, size - 1);
    row->playerDesc[size - 1] = 0;
    std::wcsncat(row->playerDesc, rest, size - 1 - std::wcslen(row->playerDesc));
    return row;
}

dk2::RenderButtonTextInfo *aao::lobby::withProfileLabels(int window, dk2::RenderButtonTextInfo *labels) {
    if (window != skirmishWindow || !labels) return labels;
    static std::array<dk2::RenderButtonTextInfo, pictureLimit + 1> list; // and the empty entry that ends it
    list = {};
    firstLabel = 0;
    unsigned used = 0;
    bool personalities = false;
    for (; labels[used].btnId; ++used) {
        if (used == pictureLimit) return labels;
        list[used] = labels[used];
        personalities |= labels[used].btnId == personalityButton;
    }
    // Not the list of 00546F00, or no room: the labels stay the original's, the player list still names the profile.
    if (!personalities || used + profiles::offeredCount() > pictureLimit) return labels;
    firstLabel = used;
    wchar_t separator[] = L": "; // 006B43D8
    for (unsigned position = 0; position < profiles::offeredCount(); ++position) {
        auto &label = list[used + position];
        label.btnId = personalityButton;
        // As every other label of the button: "<prefix><separator><name>" in the game's own character set.
        const auto append = [&](const uint8_t *part) {
            const size_t length = std::strlen(label.mbstr);
            std::strncat(label.mbstr, reinterpret_cast<const char *>(part), std::size(label.mbstr) - 1 - length);
        };
        uint8_t text[64];
        wchar_t name[32]{};
        std::wcsncpy(name, profiles::table[profiles::offeredAt(position)].label, std::size(name) - 1);
        if (const auto *prefix = dk2::MyMbStringList_idx1091_getMbString(labelPrefix)) append(prefix);
        if (dk2::UniToMb_convert(separator, text, int(std::size(text)))) append(text);
        if (dk2::UniToMb_convert(name, text, int(std::size(text)))) append(text);
    }
    return list.data();
}

void aao::lobby::slotFilled(unsigned slot) {
    if (slot < choices.size()) choices[slot] = unset;
}

void aao::lobby::matchStarts() {
    for (unsigned slot = 0; slot < choices.size(); ++slot) {
        const int position = positionOf(slot);
        chosen[slot] = position >= 0 && dk2::MyResources_instance.gameCfg.aiType[slot] == masterKeeper
            ? profiles::offeredAt(unsigned(position)) : profiles::none;
    }
}

int aao::lobby::chosenProfile(unsigned keeper) {
    return keeper >= firstKeeper && keeper - firstKeeper < slotCount ? chosen[keeper - firstKeeper] : profiles::none;
}

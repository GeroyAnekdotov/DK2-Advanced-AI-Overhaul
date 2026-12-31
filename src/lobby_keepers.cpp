// Created and maintained by GeroyAnekdotov.
// Copyright (c) 2026 GeroyAnekdotov.
// The AAO profiles, the keeper colours and the teams in the Skirmish lobby; see lobby_keepers.h.

#include "lobby_keepers.h"
#include "aao_core.h"
#include "aao_profiles.h"
#include "lobby_rules.h"
#include "lobby_teams.h"

#include <array>
#include <cstring>
#include <cwchar>
#include <Windows.h>
#include <dk2/MyMapInfo.h>
#include <dk2/MyPlayerConfig.h>
#include <dk2/PlayerDesc.h>
#include <dk2/button/CButton.h>
#include <dk2/button/CListBox.h>
#include <dk2/button/CVerticalSlider.h>
#include <dk2/components/CFrontEndComponent.h>
#include <dk2/gui/RenderButtonTextInfo.h>
#include <dk2/resources/MyResources.h>
#include <dk2/text/render/MyTextRenderer.h>
#include <dk2_functions.h>
#include <dk2_globals.h>

namespace {
    namespace profiles = aao::profiles;
    namespace lobby = aao::lobby;

    constexpr int skirmishWindow = 9;          // the window the button is looked up in (005445F0, 00544ADE)
    constexpr int personalityButton = 681;     // its ID
    constexpr int playerList = 86;             // the list of the players
    constexpr unsigned pictureLimit = 30;      // the labels of a window (CFrontEndComponent::surf64_x16x30x6)
    constexpr unsigned computerSlot = 1;       // MyPlayerConfig::flags bits 0 to 2: a computer keeper
    constexpr uint32_t labelPrefix = 0x849;    // the text the original puts before every personality name
    constexpr wchar_t fieldEnd = L'\x01';      // ends a column of the player list
    constexpr int personalities = 9;           // the original IDs 0 to 8 (the table 0066F168)

    // The labels of the colour button, in the game's own English: the colours of the keepers 3 to 7 as the table
    // 006E5058 has them (004C04C0; the names the Observer HUD uses). The cells of the Team column: no team, 1 to 3.
    constexpr const wchar_t *colourLabels[lobby::seatCount] = {
        L"Colour: Red", L"Colour: Blue", L"Colour: Green", L"Colour: Yellow", L"Colour: Purple"};
    constexpr const wchar_t *teamTexts[lobby::teamCount + 1] = {L"-", L"1", L"2", L"3"};
    constexpr const wchar_t *teamHeading = L"Team";

    using Slots = std::array<int, lobby::slotCount>;
    constexpr Slots filled(int value) {
        Slots slots{};
        for (int &slot : slots) slot = value;
        return slots;
    }
    Slots choices = filled(lobby::unset);      // lobby_rules.h, by lobby row
    Slots chosen = filled(profiles::none);     // the profiles of the Skirmish started last, by seat
    lobby::RowSeats seatChoices = lobby::noSeats(); // lobby_teams.h, by lobby row
    lobby::RowTeams teamChoices{};
    lobby::Seating started{};                  // the seats and teams of the Skirmish started last
    bool startedOnce = false;
    unsigned firstLabel = 0;                   // the picture of the first offered profile; 0: not drawn
    unsigned firstColourLabel = 0;             // of the first colour; 0: not drawn, and the colour button does nothing
    bool seatsGiven = false;                   // presetSkirmish gave the seats: they count without the button

    // The lobby of the Skirmish started last, for the return to it (lobbyOpens).
    struct Memory {
        bool pending = false;                  // a Skirmish was started and the lobby not entered since
        bool armed = false;                    // the lobby was entered; its first computer keeper is not added yet
        wchar_t map[64]{};
        lobby::LobbyMemory rows{};
    } memory;

    dk2::MyPlayerConfig *computerConfig(unsigned slot) {
        if (slot >= choices.size()) return nullptr;
        auto &config = dk2::g_MyPlayerConfig_instance_arr[slot];
        return (config.flags & 7) == computerSlot ? &config : nullptr;
    }
    int &personalityOf(dk2::MyPlayerConfig &config) { return *reinterpret_cast<int *>(config.name_or_aiId); }

    unsigned offeredCount() { return aao::aaoOffered() ? profiles::offeredCount() : 0; }

    // The rows of the lobby that hold a keeper, bit n for row n, and the keepers of the selected map.
    unsigned occupiedRows() {
        unsigned occupied = 0;
        for (unsigned row = 0; row < lobby::slotCount; ++row)
            if ((dk2::g_MyPlayerConfig_instance_arr[row].flags & 7) != 0) occupied |= 1u << row;
        return occupied;
    }
    unsigned mapKeepers(const dk2::CFrontEndComponent &component) {
        return unsigned(component.b4_mapPlayersCount_goldDencity_loseHeartType >> 4) & 0xFu;
    }
    // The seats the players may choose, in every launch: the launcher names its keeper by the row of the lobby
    // (positionOf), and the AI vs AI mode takes the local keeper over on whichever seat it has (ai_vs_ai.cpp).
    const lobby::RowSeats &seatChoice() {
        static const lobby::RowSeats none = lobby::noSeats();
        return firstColourLabel || seatsGiven ? seatChoices : none;
    }
    lobby::RowSeats seats(const dk2::CFrontEndComponent &component) {
        return lobby::seated(seatChoice(), occupiedRows(), mapKeepers(component));
    }

    // The position of the AAO profile the row plays with, or lobby::original. The launcher's keeper is a row of the
    // lobby (its number less 3: the local row, the first computer row, ...), so a row keeps the launcher's profile
    // on whichever seat it sits.
    int positionOf(unsigned slot) {
        auto *config = computerConfig(slot);
        if (!config || personalityOf(*config) != lobby::masterKeeper) return lobby::original;
        return lobby::played(choices[slot], slot, aao::designatedKeeper(), offeredCount(),
            profiles::positionOf(aao::launcherProfile()));
    }

    // The slot of the selected row of the player list, as the original handlers find it.
    unsigned selectedSlot(const dk2::CFrontEndComponent &component) {
        const size_t row = dk2::g_listItemNum;
        return row < std::size(component.listItemToPlayerIdx) ? component.listItemToPlayerIdx[row] : 0xFFu;
    }

    void showPicture(dk2::CFrontEndComponent &component, int button, unsigned picture) {
        if (auto *found = component.findBtnBySomeId(button, skirmishWindow))
            found->f30_arg = reinterpret_cast<uint32_t *>(uintptr_t(picture));
    }
    void showLabel(dk2::CFrontEndComponent &component, int position) {
        if (position < 0 || !firstLabel) return;
        showPicture(component, personalityButton, firstLabel + unsigned(position));
    }
    // The colour of the selected row; of the first seat for a row without a keeper.
    void showSetup(dk2::CFrontEndComponent &component) {
        if (!firstColourLabel) return;
        const unsigned slot = selectedSlot(component);
        const bool keeper = slot < lobby::slotCount && (occupiedRows() >> slot & 1);
        const uint8_t seat = keeper ? seats(component)[slot] : lobby::noSeat;
        showPicture(component, lobby::colourButton, firstColourLabel + (seat < lobby::seatCount ? seat : 0u));
    }

    int clickColour(dk2::CFrontEndComponent &component, bool forward) {
        const unsigned slot = selectedSlot(component);
        if (!firstColourLabel || slot >= lobby::slotCount || !(occupiedRows() >> slot & 1)) return 0;
        seatChoices = lobby::seatClick(seatChoices, slot, forward, occupiedRows(), mapKeepers(component));
        showSetup(component);
        return 0;
    }
    int clickTeam(int item, bool forward) {
        const uint8_t row = item < 0 ? lobby::noSeat : lobby::rowOfItem(occupiedRows(), unsigned(item));
        if (row == lobby::noSeat) return 0;
        teamChoices[row] = lobby::teamClick(teamChoices[row], forward);
        dk2::g_listItemNum = size_t(item); // the clicked row is the selected one, as a click on its name makes it
        return 0;
    }

    // The keeper colours 006E5058: twelve bytes per player 0 to 7, red, green and blue first (0050F830 returns the
    // entry; the Observer HUD reads it through that function). The table has no name of its own in the symbol map;
    // it follows the pointer 006E5054.
    constexpr size_t colourEntry = 12;
    uint8_t *colourOf(unsigned player) {
        return reinterpret_cast<uint8_t *>(&dk2::g_pCWorld) + sizeof(void *) + colourEntry * player;
    }

    // 005445F0 writes the name of row n in the colour of player n + 3 (00544BD0..00544C19): the original seats row n
    // on keeper n + 3. While it draws, the entries of the rows that sit elsewhere hold the colours of their keepers;
    // afterwards the table is the original's again. Nothing else reads it in between: the call draws and returns.
    class NameColours {
    public:
        explicit NameColours(const lobby::RowSeats &rowSeats) {
            for (unsigned seat = 0; seat < lobby::seatCount; ++seat)
                std::memcpy(original[seat].data(), colourOf(lobby::firstKeeper + seat), 3);
            for (unsigned row = 0; row < lobby::seatCount; ++row) {
                const uint8_t seat = rowSeats[row];
                if (seat >= lobby::seatCount || seat == row) continue;
                std::memcpy(colourOf(lobby::firstKeeper + row), original[seat].data(), 3);
                changed = true;
            }
        }
        ~NameColours() {
            if (!changed) return;
            for (unsigned seat = 0; seat < lobby::seatCount; ++seat)
                std::memcpy(colourOf(lobby::firstKeeper + seat), original[seat].data(), 3);
        }
        NameColours(const NameColours &) = delete;
        NameColours &operator=(const NameColours &) = delete;

    private:
        std::array<std::array<uint8_t, 3>, lobby::seatCount> original{};
        bool changed = false;
    };

    // A button's place on the screen, as the original renderers find it (00544684..005446BB).
    dk2::AABB placeOf(dk2::CButton &button, dk2::CFrontEndComponent &component) {
        dk2::AABB scaled, screen = *button.getScreenAABB(&scaled);
        return *component.cgui_manager.scaleAabb_2560_1920(&scaled, &screen);
    }

    // One text, centred in `area`, in the font of the player list and as that list draws a column
    // (00544C2F..00544CCD): the area is the clip, the colour is the font's for this text only.
    void drawText(dk2::CFrontEndComponent &component, dk2::AABB area, const wchar_t *text, dk2::Bgraf colour) {
        wchar_t copy[16]{};
        std::wcsncpy(copy, text, std::size(copy) - 1);
        uint8_t converted[64];
        if (!dk2::UniToMb_convert(copy, converted, int(std::size(converted)))) return;
        uint8_t storage[sizeof(dk2::MyTextRenderer)];
        auto &renderer = *reinterpret_cast<dk2::MyTextRenderer *>(storage);
        renderer.constructor();
        int status = 0;
        renderer.selectMyCR(&status, 2);
        renderer.selectMyTR(&status, 2);
        dk2::setDrawSurface(&component.surf65_btnRenderOut);
        dk2::g_FontObj2_instance.setColor(&status, &colour);
        dk2::MySurface_AABB_calc(&area);
        renderer.renderText(&status, &area, converted, &dk2::g_FontObj2_instance, nullptr);
        dk2::static_g_myRenderSurface_calcAabb();
        dk2::g_FontObj2_instance.setColor(&status, &component.color5FF4); // the list's own colour (00544D1C)
        renderer.destructor();
    }
    constexpr dk2::Bgraf rgb(uint8_t red, uint8_t green, uint8_t blue) {
        dk2::Bgraf colour{};
        colour.blue = blue;
        colour.green = green;
        colour.red = red;
        colour.alpha = 0xFF;
        return colour;
    }

    // The entry of the Skirmish map list (the strings at 00740354, four per entry, the name first: 005416E0) that
    // names `map`, or -1.
    int mapListEntry(const wchar_t *map) {
        const unsigned count = dk2::CListBox__540B20();
        for (unsigned entry = 0; entry < count; ++entry) {
            const wchar_t *name = dk2::CListBox__540A30(int(entry * 4));
            if (name && _wcsicmp(name, map) == 0) return int(entry);
        }
        return -1;
    }

    void remember(const dk2::CFrontEndComponent &component, const Slots &rowType) {
        memory = {};
        memory.pending = true;
        std::wcsncpy(memory.map, component.mapName, std::size(memory.map) - 1);
        const lobby::RowSeats rowSeats = seats(component);
        for (unsigned row = 0; row < lobby::slotCount; ++row)
            memory.rows[row] = {rowType[row], choices[row], rowSeats[row], teamChoices[row]};
    }

    // The Team column: for every item of the list the team of its row, in the column of its cell and on the line of
    // the item. The line is the list's (its top and its item height, as 005445F0 steps them).
    void drawTeamCells(dk2::CButton &list, dk2::CFrontEndComponent &component) {
        const int top = placeOf(list, component).minY;
        const int height = reinterpret_cast<dk2::CListBox &>(list).itemHeight;
        const unsigned occupied = occupiedRows();
        for (unsigned item = 0; item < lobby::teamCells; ++item) {
            const uint8_t row = lobby::rowOfItem(occupied, item);
            auto *cell = component.findBtnBySomeId(lobby::teamCell + int(item), skirmishWindow);
            if (row == lobby::noSeat || !cell || cell->f5D_isVisible != 1) continue;
            dk2::AABB area = placeOf(*cell, component);
            if (height > 0) {
                area.minY = top + height * int(item);
                area.maxY = area.minY + height;
            }
            const uint8_t team = teamChoices[row] <= lobby::teamCount ? teamChoices[row] : uint8_t(0);
            const dk2::Bgraf colour = cell->f45_containsCursor ? rgb(0xFF, 0xD8, 0x60)
                : team ? rgb(0xFF, 0xFF, 0xFF) : rgb(0xA0, 0xA0, 0xA0);
            drawText(component, area, teamTexts[team], colour);
        }
    }

    // The table's picture for the Skirmish (00740308, where 00545C80 takes it from). It has no name of its own in the
    // symbol map; it ends where the pointer 00740330 begins.
    dk2::MySurface &tablePicture() {
        static_assert(sizeof(dk2::MySurface) == 0x28);
        return reinterpret_cast<dk2::MySurface *>(&dk2::g_CFrontEndComponent_ptr)[-1];
    }

    // Room for the rows of the map's keepers (playerListLayout). The original draws a fifth row, but below its table and
    // under the colour button, and a click there does not select it. Called before the list is drawn.
    void fitPlayerList(dk2::CButton &list, dk2::CFrontEndComponent &component) {
        const lobby::PlayerListLayout layout = lobby::playerListLayout(mapKeepers(component));
        list.height = layout.listHeight;
        list.pos.h = layout.listHeight;
        if (auto *button = component.findBtnBySomeId(lobby::colourButton, skirmishWindow)) button->pos.y = layout.colourTop;
        dk2::AABB lastRow{0, lobby::lastDrawnRow, lobby::listWidth, lobby::lastDrawnRow + lobby::listRowPixels};
        for (int row = 0; row < layout.extraRows; ++row) {
            int status = 0;
            dk2::MySurface_static_copy(&status, &component.surf65_btnRenderOut, lobby::listLeft,
                lobby::listTop + (lobby::drawnRows + row) * lobby::listRowPixels, &tablePicture(), &lastRow, 0);
        }
    }

    // The remembered personality for a computer row the original has just added as Master Keeper: the original
    // handler of the personality button for that row (005475A0 goes round the nine personalities), so the row's name
    // in the list is the original's own.
    void restorePersonality(dk2::CFrontEndComponent &component, unsigned row, int wanted) {
        auto *config = computerConfig(row);
        if (!config || wanted < 0 || wanted >= personalities) return;
        unsigned item = 0;
        for (unsigned before = 0; before < row; ++before) item += occupiedRows() >> before & 1;
        if (item >= std::size(component.listItemToPlayerIdx)) return;
        const size_t selected = dk2::g_listItemNum;
        component.listItemToPlayerIdx[item] = uint8_t(row); // what the next drawing of the list writes there
        dk2::g_listItemNum = item;
        for (int clicks = 0; clicks < personalities && personalityOf(*config) != wanted; ++clicks)
            dk2::Button_changeAiType_leftClick(0, 0, &component);
        dk2::g_listItemNum = selected;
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

int __cdecl aao::lobby::colourLeftClick(int, int, dk2::CFrontEndComponent *component) {
    return clickColour(*component, true);
}
int __cdecl aao::lobby::colourRightClick(int, int, dk2::CFrontEndComponent *component) {
    return clickColour(*component, false);
}
int __cdecl aao::lobby::teamCellLeftClick(int item, int, dk2::CFrontEndComponent *) { return clickTeam(item, true); }
int __cdecl aao::lobby::teamCellRightClick(int item, int, dk2::CFrontEndComponent *) { return clickTeam(item, false); }

// A cell draws nothing by itself: the cells stand before the player list in the window, so that a click reaches them
// first (0052BC50 gives a click to the first button under the cursor), and renderPlayers draws their texts after the
// list has drawn its rows and the bar of the selected one.
int __cdecl aao::lobby::renderTeamCell(dk2::CButton *, dk2::CFrontEndComponent *) { return 0; }

int __cdecl aao::lobby::renderTeamHeader(dk2::CButton *header, dk2::CFrontEndComponent *component) {
    if (!header || !component || header->f5D_isVisible != 1) return 0;
    drawText(*component, placeOf(*header, *component), teamHeading, rgb(0xFF, 0xFF, 0xFF));
    return 0;
}

int __cdecl aao::lobby::renderPlayers(dk2::CButton *list, dk2::CFrontEndComponent *component) {
    int result;
    if (list && list->f5D_isVisible == 1) fitPlayerList(*list, *component);
    {
        const NameColours colours(seats(*component));
        result = dk2::Button_playersRenderTick(list, component);
    }
    if (list && list->f5D_isVisible == 1) drawTeamCells(*list, *component);
    // The original has just shown the label of the slot's personality ID.
    showLabel(*component, positionOf(selectedSlot(*component)));
    showSetup(*component);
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

dk2::RenderButtonTextInfo *aao::lobby::withLabels(dk2::CFrontEndComponent &component, int window,
    dk2::RenderButtonTextInfo *labels) {
    if (window != skirmishWindow || !labels) return labels;
    static std::array<dk2::RenderButtonTextInfo, pictureLimit + 1> list; // and the empty entry that ends it
    list = {};
    firstLabel = firstColourLabel = 0;
    unsigned used = 0;
    bool personalityLabels = false;
    for (; labels[used].btnId; ++used) {
        if (used == pictureLimit) return labels;
        list[used] = labels[used];
        personalityLabels |= labels[used].btnId == personalityButton;
    }
    // Not the list of 00546F00, or no room: the labels stay the original's, the player list still names the profile.
    if (!personalityLabels || used + profiles::offeredCount() > pictureLimit) return labels;
    wchar_t separator[] = L": "; // 006B43D8
    const auto addLabel = [&](int button, const uint8_t *prefix, const wchar_t *text) {
        auto &label = list[used++];
        label.btnId = button;
        const auto append = [&](const uint8_t *part) {
            const size_t length = std::strlen(label.mbstr);
            std::strncat(label.mbstr, reinterpret_cast<const char *>(part), std::size(label.mbstr) - 1 - length);
        };
        uint8_t converted[64];
        wchar_t copy[32]{};
        std::wcsncpy(copy, text, std::size(copy) - 1);
        if (prefix) {
            // As every other label of the personality button: "<prefix><separator><name>" in the game's character set.
            append(prefix);
            if (dk2::UniToMb_convert(separator, converted, int(std::size(converted)))) append(converted);
        }
        if (dk2::UniToMb_convert(copy, converted, int(std::size(converted)))) append(converted);
    };
    firstLabel = used;
    const auto *prefix = dk2::MyMbStringList_idx1091_getMbString(labelPrefix);
    for (unsigned position = 0; position < profiles::offeredCount(); ++position)
        addLabel(personalityButton, prefix, profiles::table[profiles::offeredAt(position)].label);
    // The colours, when the window has the button and the pictures left: the drawing of a label looks for its button
    // and does not go on without it (005329A0).
    if (used + seatCount <= pictureLimit && component.findBtnBySomeId(colourButton, skirmishWindow)) {
        firstColourLabel = used;
        for (const wchar_t *text : colourLabels) addLabel(colourButton, nullptr, text);
    }
    return list.data();
}

void aao::lobby::slotFilled(unsigned slot) {
    if (slot >= choices.size()) return;
    choices[slot] = unset;
    seatChoices[slot] = noSeat;
    teamChoices[slot] = 0;
}

unsigned aao::lobby::matchStarts(dk2::CFrontEndComponent &component) {
    auto &config = dk2::MyResources_instance.gameCfg;
    // The original loop has just written the personalities by row.
    Slots rowType{}, rowChoice{};
    for (unsigned row = 0; row < slotCount; ++row) {
        rowType[row] = config.aiType[row];
        rowChoice[row] = choices[row];
    }
    remember(component, rowType);
    const unsigned humanRow = unsigned(component.playerIdx11);
    started = seating(rowType, rowChoice, seatChoice(), teamChoices, humanRow, mapKeepers(component));
    startedOnce = true;
    for (unsigned seat = 0; seat < slotCount; ++seat) {
        config.aiType[seat] = started.aiType[seat];
        const unsigned row = started.row[seat];
        const int position = row != noSeat ? positionOf(row) : original;
        chosen[seat] = position >= 0 && started.aiType[seat] == masterKeeper
            ? profiles::offeredAt(unsigned(position)) : profiles::none;
    }
    // The lobby's alliance matrix, which the start rules 0050C800 read for every pair of keepers no computer player
    // controls yet. The original Skirmish never writes it (a multiplayer session before it may have); with a keeper
    // on seat 0 that the binder leaves alone, a stale entry would ally it with the human.
    const AllyMatrix matrix = allyMatrix(started);
    static_assert(sizeof(config.arr_2_8) == sizeof(matrix));
    std::memcpy(config.arr_2_8, matrix.data(), sizeof(matrix));
    return started.localKeeper;
}

void aao::lobby::lobbyOpens(dk2::CFrontEndComponent &) {
    // A lobby entered anew starts as the original's: no colour, team or AAO choice of an earlier visit.
    choices = filled(unset);
    seatChoices = noSeats();
    teamChoices = {};
    // The rows are not there yet: after this action 00538AC0 makes row 0 the human's, sets the player counts and
    // adds the first computer keeper (lobbyFilled).
    memory.armed = memory.pending;
}

void aao::lobby::lobbyFilled(dk2::CFrontEndComponent &component) {
    if (!memory.armed) return;
    memory.armed = false;       // the keepers added below come through here too
    memory.pending = false;
    // The map: the original has chosen one at random (0053EF60) and loaded its preview.
    if (_wcsicmp(component.mapName, memory.map) != 0)
        for (uint32_t index = 0; index < component.mapsCount; ++index) {
            if (_wcsicmp(component.mapInfoArr[index].name, memory.map) != 0) continue;
            component.lobbySelectedMapIdx = index;
            component.lobbyMapWasChanged(int(index));
            component.loadMapThumbnail(component.mapName);
            break;
        }
    // The rows: the human's and the first computer keeper are there; every further computer keeper is added as the
    // button "Add Computer Player" adds it, into the lowest empty row.
    const unsigned humanRow = unsigned(component.playerIdx11);
    const auto rows = restoredRows(memory.rows, humanRow, mapKeepers(component));
    for (unsigned row = 0; row < slotCount; ++row) {
        if (rows[row] == noSeat) continue;
        const RowMemory &old = memory.rows[rows[row]];
        if (row != humanRow) {
            if (!(occupiedRows() >> row & 1)) dk2::Button_addAiPlayer(0, 0, &component);
            if (!computerConfig(row)) break;                // the original refused it (the map is full)
            restorePersonality(component, row, old.type);
        }
        choices[row] = old.choice;
        seatChoices[row] = old.seat;
        teamChoices[row] = old.team <= teamCount ? old.team : uint8_t(0);
    }
}

void aao::lobby::mapChanged(dk2::CFrontEndComponent &component) {
    // 0053FC40 has just removed the computer keepers a smaller map has no seat for. It counts the human's row, and
    // every empty row before a computer keeper, as one removed, so with a gap in the rows (a keeper kicked earlier:
    // the rows do not close up) too many keepers stay. The same handler removes the rest, lowest row first as it does.
    const unsigned keepers = mapKeepers(component);
    for (unsigned row = 0; row < slotCount; ++row) {
        unsigned occupied = 0;
        for (unsigned rows = occupiedRows(); rows; rows &= rows - 1) ++occupied;
        if (occupied <= keepers) break;
        if (computerConfig(row)) dk2::Button_kickPlayer(-1, row, &component);
    }
}

void aao::lobby::mapSelectOpens(dk2::CFrontEndComponent &component, dk2::CButton *list) {
    const int entry = mapListEntry(component.mapName);
    const int selected = entry < 0 ? 0 : entry;
    // The original handler of a click on that entry: it becomes the selected one and its preview is loaded.
    dk2::CButton_handleLeftClick_5416E0(selected, 0, &component);
    // The list scrolled so that the entry shows, three entries above it where there are as many.
    if (!list || !list->f78_next) return;
    auto &slider = *reinterpret_cast<dk2::CVerticalSlider *>(list->f78_next);
    const int itemHeight = reinterpret_cast<dk2::CListBox &>(*list).itemHeight;    // 0 until the list is drawn
    const dk2::AABB place = placeOf(*list, component);
    const int shown = itemHeight > 0 ? (place.maxY - place.minY) / itemHeight : 0;
    const int count = dk2::CListBox__540B20();
    int first = selected > 3 ? selected - 3 : 0;
    if (shown > 0 && first > count - shown) first = count > shown ? count - shown : 0;
    // The slider clamps to the range of the list's last drawing (00529000), and a GUI made anew, as after a match,
    // has none yet; the list's next drawing sets its range again.
    if (slider.f88 < first) slider.f88 = first;
    slider.v_fun_529000(first);
}

int aao::lobby::chosenProfile(unsigned keeper) {
    return keeper >= firstKeeper && keeper - firstKeeper < slotCount ? chosen[keeper - firstKeeper] : profiles::none;
}

void aao::lobby::presetSkirmish(const wchar_t *map, const RowMemory *rows, unsigned count) {
    memory = {};
    memory.pending = true;
    seatsGiven = true;
    std::wcsncpy(memory.map, map, std::size(memory.map) - 1);
    for (unsigned row = 0; row < slotCount && row < count; ++row) memory.rows[row] = rows[row];
}

int aao::lobby::profileNamed(const char *name) { return profiles::fromName(name); }

int aao::lobby::profileChoiceNamed(const char *name) {
    const int profile = profiles::fromName(name);
    return profile == profiles::none ? profiles::none : profiles::positionOf(unsigned(profile));
}

const aao::lobby::Seating &aao::lobby::startedSeating() { return started; }
bool aao::lobby::skirmishStarted() { return startedOnce; }

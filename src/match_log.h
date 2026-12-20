// Created and maintained by GeroyAnekdotov.
// Copyright (c) 2026 GeroyAnekdotov.
#pragma once

#include <cstddef>
#include <cstdio>

// Match logs: pure helpers for the per map load records (MATCH_LOG_BEGIN, MATCH_SLOT, AAO_CONTROL, MATCH_LOG_END).
// They take plain values read from the engine, so the transport driver can test them without the game. The writer
// lives in ai_diagnostics.cpp. Schema: docs/DIAGNOSTICS_EVENTS.md, "Match logs".
namespace aao::match {
    // Native gameCfg.useFe_playMode values, verified in the pinned DKII-DX.exe 1.7
    // (docs/NATIVE_ENGINE_RESEARCH.md, "Game mode, players and alliances"):
    // 1 campaign: 0053A010 (campaign level table); the command-line handlers 004015A0 and 00401660 also write 1;
    // 2 Skirmish: 005306F0 (Skirmish start button);
    // 3 network multiplayer: 00528120 and 00542F40 (network start); 00525370 (CGameComponent::mainGuiLoop)
    //   attaches CNetworkCommunication only for 3 and CLocalCommunication otherwise;
    // 4 My Pet Dungeon: 0053A010 ("mpd%u" levels or a custom My Pet Dungeon level); 004015D0 also writes 4;
    // 5 front-end 3D level (FrontEnd3DLevel). The front-end level can also run as mode 1 with gameCfg.useFe3d set
    //   (-fe3d), so a playable load also requires useFe3d clear.
    inline constexpr int campaignMode = 1;
    inline constexpr int skirmishMode = 2;
    inline constexpr int networkMode = 3;
    inline constexpr int myPetDungeonMode = 4;
    inline constexpr int frontEndMode = 5;

    // Logical player numbers index the native ally table (CPlayer+0x1AE). 004BF3D0 (CPlayer::isAlly) reads
    // ally[target->playerNumber] without a bound; the six named bytes and the two bytes after them (f1B4) cover
    // logical numbers 0..7. A larger number has no verified ally entry.
    inline constexpr unsigned allyTableEntries = 8;
    // AAO keeper contexts use logical player numbers below 10 (keeper_context.h).
    inline constexpr unsigned logicalPlayers = 10;

    constexpr const char *gameModeName(int playMode) {
        switch (playMode) {
            case campaignMode: return "campaign";
            case skirmishMode: return "skirmish";
            case networkMode: return "multiplayer";
            case myPetDungeonMode: return "my_pet_dungeon";
            default: return "unknown";
        }
    }

    // Local or networked as the engine itself decides it: only mode 3 attaches network communication.
    constexpr const char *networkName(int playMode) {
        if (playMode == networkMode) return "network";
        return playMode == campaignMode || playMode == skirmishMode || playMode == myPetDungeonMode ?
            "local" : "unknown";
    }

    // A successful load of a playable map: a world exists (useFe2d_unk1 clear) and it is not the front-end level.
    constexpr bool playableMapLoad(int playMode, bool frontEnd3d, bool noWorld) {
        return !frontEnd3d && !noWorld && playMode != frontEndMode;
    }

    enum class Role { Keeper, Heroes, Neutral };
    // AAO construction authority observed when the AAO controller first ran inside the keeper's native AI tick.
    enum class Authority { None, Native, Observe, Controller };

    struct SlotFacts {
        Role role = Role::Keeper;
        bool computerPlayerOn = false; // CPlayer::computerPlayerOn
        bool local = false;            // the keeper is the local player (CWorld vtable +0x264)
        bool network = false;          // play mode 3
        bool aaoEngaged = false;       // runtime evidence: the AAO controller ran for this keeper
        Authority authority = Authority::None;
        bool final = false;            // the whole map load was observed (end of load)
    };

    constexpr const char *roleName(Role role) {
        return role == Role::Heroes ? "heroes" : role == Role::Neutral ? "neutral" : "keeper";
    }

    // human, stock_ai or aao for keepers; native_world for heroes and neutral. A computer keeper stays unknown until
    // the map load ends without AAO engagement or AAO engages it: configuration alone never decides.
    constexpr const char *controlName(const SlotFacts &slot) {
        if (slot.role != Role::Keeper) return "native_world";
        if (slot.computerPlayerOn) {
            if (slot.aaoEngaged && slot.authority == Authority::Controller) return "aao";
            if (slot.aaoEngaged || slot.final) return "stock_ai";
            return "unknown";
        }
        // A keeper without the computer player: the local human, or in a network game another peer's human.
        return slot.local || slot.network ? "human" : "unknown";
    }

    constexpr const char *seatName(const SlotFacts &slot) {
        if (slot.role != Role::Keeper) return "none";
        if (slot.local) return "local";
        if (slot.computerPlayerOn) return "none";
        return slot.network ? "remote" : "unknown";
    }

    constexpr const char *aaoControlName(const SlotFacts &slot) {
        if (slot.role != Role::Keeper || !slot.computerPlayerOn) return "not_applicable";
        if (slot.aaoEngaged) {
            switch (slot.authority) {
                case Authority::Controller: return "active";
                case Authority::Observe: return "shadow";
                default: return "off";
            }
        }
        return slot.final ? "not_engaged" : "not_observed";
    }

    // The end of a keeper, from its status (CPlayer +0x19A). 004BE630 sets it once, only while it is 0
    // (004BE650..004BE667): 1 when a keeper destroyed the Heart (004BB325), 3 when heroes or neutral did
    // (004BB30E..004BB363), by the lose action (GameActionHandler_N55, 00506106) or by the level script (004C8675);
    // 2 for the last keeper still in play after a defeat (004BB3A7..004BB409), by the win action (N54, 005060E6) or by
    // the level script (004C8662). The player tick passes over 1 and 3 (004B9EC0).
    constexpr const char *resultName(int status) {
        switch (status) {
            case 0: return "in_play";
            case 1: case 3: return "defeated";
            case 2: return "won";
            default: return "unknown";
        }
    }

    // The outcome of a match from its keepers' results: `won` when a keeper won; otherwise `undecided` when the match
    // ended with keepers in play (the player left it) and every keeper was seen; `unknown` otherwise.
    constexpr const char *outcomeName(unsigned won, unsigned inPlay, bool complete) {
        if (won) return "won";
        return complete && inPlay ? "undecided" : "unknown";
    }

    struct PlayerRef {
        unsigned tag = 0;
        unsigned logical = 0;
    };

    // Writes the native scene tags of the players the subject treats as allies ("-" for none), as the native
    // isAlly does: ally[other.logical] != 0, self excluded. `allyBytes` is the subject's ally table (allyTableEntries
    // bytes). Returns false when an entry has no verified ally byte; that player is then left out.
    inline bool formatAllies(char *out, size_t size, const unsigned char *allyBytes, unsigned selfTag,
                             const PlayerRef *players, size_t count) {
        if (!size) return false;
        out[0] = 0;
        size_t used = 0;
        bool complete = true;
        for (size_t i = 0; i < count; ++i) {
            if (players[i].tag == selfTag) continue;
            if (players[i].logical >= allyTableEntries) {
                complete = false;
                continue;
            }
            if (!allyBytes[players[i].logical]) continue;
            const int length = std::snprintf(out + used, size - used, "%s%u", used ? "," : "", players[i].tag);
            if (length < 0 || size_t(length) >= size - used) {
                out[used] = 0;
                return false;
            }
            used += size_t(length);
        }
        if (!used) std::snprintf(out, size, "-");
        return complete;
    }
}

// Created and maintained by GeroyAnekdotov.
// Copyright (c) 2026 GeroyAnekdotov.
#pragma once

// Cheats & Sandbox (0.9.2): the original DK2 cheats, started from the launcher, from hotkeys or at the start of a match.
// Pure rules shared by the game module (src/cheats.cpp) and the Configuration & Launcher (config-manager); no game type.
//
// Native evidence (pinned GOG 1.7 DKII-DX.exe, Capstone and headless Ghidra; docs/NATIVE_ENGINE_RESEARCH.md,
// "Original cheats"):
// - The original cheat entry is CDefaultPlayerInterface::fun_40A600: Ctrl+Alt+C (DIK_C = 0x2E with both modifier
//   bits) opens the cheat input, except in a network game (gameCfg.useFe_playMode == 3). onWmChar (0040A680) compares
//   the typed text with the eight codes of the table at 0068F550, plays sound 0x133 and calls
//   CDefaultPlayerInterface::applyCheatCode (0040A760) with the code's index.
// - applyCheatCode submits one synchronized player action through CDefaultPlayerInterface::pushAction (004346E0),
//   the path of every keeper command; the world's action handlers apply it on a later tick:
//     0 "show me the money"            action 0x43, 100000: gold into the player's Treasuries (and Heart) with room
//                                      (GameActionHandler_N43, 00505A10); limited by free storage
//     1 "now the rain has gone"        action 0x4B: every tile revealed, only for the local player (00505D70)
//     2 "feel the power"               action 0x4E: every creature of the player raised to level 10 (00505E20)
//     3 "this is my church"            action 0x45: every room type made available (state 3, 00505AD0)
//     4 "fit the best"                 actions 0x46 and 0x47: every trap type (but those with flag 0x8000) and every
//                                      door type made available (00505B30, 00505BB0)
//     5 "i believe its magic"          action 0x48: every keeper spell made available (00505C30)
//     6 "do not fear the reaper"       action 0x54: the level won (CPlayer::fun_4BE630(2), 005060E0); refused by the
//                                      original itself in a network game
//     7 "ha ha thisaway ha ha thataway" action 0x44, 100000: mana (CPlayer::addMana, 004C19C0), up to the maximum
// - The original has no separate "unlock all traps" cheat: "fit the best" opens traps and doors together. It has no
//   cheat for creatures, research or the hand; nothing else is offered here.
//
// AAO calls applyCheatCode itself (src/cheats.cpp), so every effect, limit and refusal is the original's. AAO adds only
// when it calls: the hotkeys, the launcher's requests and the start of a match, each admitted by admit() below.

#include <array>
#include <cstdint>
#include <string>
#include <string_view>

namespace aao::cheats {
    // Who may write to the game's mailslot: the user at this computer, also when the game runs as administrator and the
    // launcher does not. The default would then admit administrators only.
    inline constexpr const wchar_t *mailslotSecurity =
        L"D:(A;;GA;;;SY)(A;;GA;;;BA)(A;;GRGW;;;IU)S:(ML;;NW;;;ME)";

    // In the order of the original table: the value is the index applyCheatCode takes.
    enum class Cheat : unsigned { Gold, Reveal, Level, Rooms, TrapsDoors, Spells, Win, Mana, Count };
    inline constexpr unsigned count = unsigned(Cheat::Count);

    struct Info {
        const char *key;      // the name in the launcher, the environment and the log
        const char *code;     // the text typed in the original game
        unsigned actions[2];  // the native action kinds it submits (0: none)
        bool atStart;         // whether it may be applied automatically at the start of a match
    };
    inline constexpr Info table[count] = {
        {"gold", "show me the money", {0x43, 0}, true},
        {"reveal", "now the rain has gone", {0x4B, 0}, true},
        {"level", "feel the power", {0x4E, 0}, true},
        {"rooms", "this is my church", {0x45, 0}, true},
        {"traps", "fit the best", {0x46, 0x47}, true},
        {"spells", "i believe its magic", {0x48, 0}, true},
        // Winning at the start would end the match before it begins: from the launcher or a hotkey only.
        {"win", "do not fear the reaper", {0x54, 0}, false},
        {"mana", "ha ha thisaway ha ha thataway", {0x44, 0}, true},
    };

    inline bool sameText(std::string_view a, std::string_view b) {
        if (a.size() != b.size()) return false;
        for (size_t i = 0; i < a.size(); ++i) {
            char x = a[i], y = b[i];
            if (x >= 'A' && x <= 'Z') x = char(x - 'A' + 'a');
            if (y >= 'A' && y <= 'Z') y = char(y - 'A' + 'a');
            if (x != y) return false;
        }
        return true;
    }

    // Count when the name is no cheat.
    inline Cheat fromKey(std::string_view key) {
        for (unsigned i = 0; i < count; ++i)
            if (sameText(key, table[i].key)) return Cheat(i);
        return Cheat::Count;
    }

    // -------------------------------------------------------------------------------------------------------------
    // Hotkeys: Ctrl+Alt and one key, the modifiers of the original cheat entry (Ctrl+Alt+C). Ctrl+Alt+C itself is
    // the original's and cannot be bound. The keys offered: F1 to F12 and 0 to 9 of the main keyboard.

    inline constexpr const char *modifierName = "Ctrl+Alt";

    struct Key {
        const char *name;
        uint8_t dik; // DirectInput scan code
    };
    inline constexpr Key keys[] = {
        {"F1", 0x3B}, {"F2", 0x3C}, {"F3", 0x3D}, {"F4", 0x3E}, {"F5", 0x3F},  {"F6", 0x40},  {"F7", 0x41},
        {"F8", 0x42}, {"F9", 0x43}, {"F10", 0x44}, {"F11", 0x57}, {"F12", 0x58}, {"1", 0x02}, {"2", 0x03},
        {"3", 0x04},  {"4", 0x05},  {"5", 0x06},  {"6", 0x07},   {"7", 0x08},   {"8", 0x09},   {"9", 0x0A},
        {"0", 0x0B}};

    // 0 when the name is no offered key.
    inline uint8_t keyDik(std::string_view name) {
        for (const auto &key : keys)
            if (sameText(name, key.name)) return key.dik;
        return 0;
    }
    inline const char *keyName(uint8_t dik) {
        for (const auto &key : keys)
            if (key.dik == dik) return key.name;
        return "";
    }

    // DirectInput scan codes of the modifiers.
    inline constexpr uint8_t dikLeftControl = 0x1D, dikRightControl = 0x9D, dikLeftAlt = 0x38, dikRightAlt = 0xB8;

    // -------------------------------------------------------------------------------------------------------------
    // The configuration of one game session. The launcher passes it in the environment:
    //   DK2_AAO_CHEATS       ON or OFF (absent: OFF). Without ON nothing of this feature runs: no hotkey, no launcher
    //                        request, nothing at the start of a match. The original Ctrl+Alt+C entry stays as it is.
    //   DK2_AAO_CHEAT_START  the cheats applied at the start of every new match, joined by '+': "rooms+gold".
    //   DK2_AAO_CHEAT_KEYS   the hotkeys, cheat:key joined by '+': "gold:F5+mana:F6".
    // Every cheat is off by default.

    struct Config {
        bool enabled = false;
        std::array<bool, count> atStart{};
        std::array<uint8_t, count> key{}; // DIK, 0: none
        std::string problem;              // the first item refused, "" when every item was read
    };

    namespace detail {
        template <class Item>
        bool eachItem(std::string_view text, Item item) {
            while (!text.empty()) {
                const size_t end = text.find('+');
                const std::string_view part = text.substr(0, end);
                text = end == std::string_view::npos ? std::string_view() : text.substr(end + 1);
                if (part.empty()) continue;
                if (!item(part)) return false;
            }
            return true;
        }
    }

    // Reads the three values. An unknown or duplicate item is left out and named in `problem`; the rest is kept.
    inline Config parseConfig(std::string_view enabled, std::string_view atStart, std::string_view keysText) {
        Config config;
        config.enabled = sameText(enabled, "ON");
        detail::eachItem(atStart, [&](std::string_view part) {
            const Cheat cheat = fromKey(part);
            if (cheat == Cheat::Count || !table[unsigned(cheat)].atStart) {
                if (config.problem.empty()) config.problem = "start:" + std::string(part);
            } else {
                config.atStart[unsigned(cheat)] = true;
            }
            return true;
        });
        detail::eachItem(keysText, [&](std::string_view part) {
            const size_t colon = part.find(':');
            const Cheat cheat = colon == std::string_view::npos ? Cheat::Count : fromKey(part.substr(0, colon));
            const uint8_t dik = colon == std::string_view::npos ? 0 : keyDik(part.substr(colon + 1));
            bool taken = false;
            for (const uint8_t used : config.key) taken |= dik && used == dik;
            if (cheat == Cheat::Count || !dik || taken || config.key[unsigned(cheat)]) {
                if (config.problem.empty()) config.problem = "keys:" + std::string(part);
            } else {
                config.key[unsigned(cheat)] = dik;
            }
            return true;
        });
        return config;
    }

    inline std::string startText(const std::array<bool, count> &atStart) {
        std::string text;
        for (unsigned i = 0; i < count; ++i)
            if (atStart[i] && table[i].atStart) text += (text.empty() ? "" : "+") + std::string(table[i].key);
        return text;
    }
    inline std::string keysText(const std::array<uint8_t, count> &key) {
        std::string text;
        for (unsigned i = 0; i < count; ++i)
            if (key[i] && *keyName(key[i]))
                text += (text.empty() ? "" : "+") + std::string(table[i].key) + ":" + keyName(key[i]);
        return text;
    }

    // -------------------------------------------------------------------------------------------------------------
    // Requests from the launcher while the game runs: a Windows mailslot the game creates when cheats are enabled.
    // One message is one request, "CHEAT <key>" in ASCII. The launcher cannot learn the outcome: the game shows it
    // on screen and writes it to its log (CHEAT).

    inline constexpr const wchar_t *mailslotName = L"\\\\.\\mailslot\\AAO_DK2_Cheats";
    inline constexpr size_t messageLimit = 64;

    inline std::string requestMessage(Cheat cheat) { return std::string("CHEAT ") + table[unsigned(cheat)].key; }
    inline Cheat parseMessage(std::string_view message) {
        while (!message.empty() && (message.back() == '\n' || message.back() == '\r' || message.back() == '\0'))
            message.remove_suffix(1);
        if (message.size() > messageLimit || message.substr(0, 6) != "CHEAT ") return Cheat::Count;
        return fromKey(message.substr(6));
    }

    // -------------------------------------------------------------------------------------------------------------
    // When a cheat may be applied. Single-player sessions only, with a human on the local keeper; never on behalf of a
    // computer player, so the AAO keepers, their configuration and the difficulty are not involved.

    enum class Refusal { None, Disabled, NoMatch, NotSinglePlayer, NoLocalPlayer, ComputerPlayer, Replay };

    inline const char *refusalName(Refusal refusal) {
        switch (refusal) {
            case Refusal::None: return "none";
            case Refusal::Disabled: return "cheats_disabled";
            case Refusal::NoMatch: return "no_match";
            case Refusal::NotSinglePlayer: return "not_single_player";
            case Refusal::NoLocalPlayer: return "no_local_player";
            case Refusal::ComputerPlayer: return "local_keeper_is_computer";
            case Refusal::Replay: return "replay";
        }
        return "unknown";
    }

    // Native gameCfg.useFe_playMode: 1 campaign, 2 skirmish, 3 network multiplayer, 4 My Pet Dungeon (the same values
    // the Observer Mode reads; docs/NATIVE_ENGINE_RESEARCH.md, "The original cheat codes").
    inline bool singlePlayerMode(int playMode) { return playMode == 1 || playMode == 2 || playMode == 4; }

    struct Situation {
        bool enabled = false;      // DK2_AAO_CHEATS=ON
        bool match = false;        // a map is loaded and its game loop runs
        int playMode = 0;
        bool localPlayer = false;  // the local player's CPlayer exists
        bool localComputer = false; // ... and a computer player controls it (AI vs AI)
        bool replay = false;       // a recorded game is played back
    };

    inline Refusal admit(const Situation &s) {
        if (!s.enabled) return Refusal::Disabled;
        if (!s.match) return Refusal::NoMatch;
        if (!singlePlayerMode(s.playMode)) return Refusal::NotSinglePlayer;
        if (s.replay) return Refusal::Replay;
        if (!s.localPlayer) return Refusal::NoLocalPlayer;
        if (s.localComputer) return Refusal::ComputerPlayer;
        return Refusal::None;
    }

    // -------------------------------------------------------------------------------------------------------------
    // Hotkey state: the modifiers held, and the bound key pressed with them. Each press is one request; its release
    // is swallowed with it, so the game never sees half of a bound combination.

    class Keyboard {
    public:
        // Returns the cheat a key event asks for (Count: none) and whether the event is the hotkey's own, which the
        // game then does not receive. Modifier events always reach the game.
        struct Result {
            Cheat cheat = Cheat::Count;
            bool swallow = false;
        };
        // accept: false while the game window is not in front (the windowed DirectInput keyboard also reports keys
        // typed into other programs); such a press is left to the game and requests nothing.
        Result event(const Config &config, uint8_t dik, bool pressed, bool accept = true) {
            Result result;
            if (dik == dikLeftControl || dik == dikRightControl) control_ = pressed ? control_ | bit(dik) : control_ & ~bit(dik);
            if (dik == dikLeftAlt || dik == dikRightAlt) alt_ = pressed ? alt_ | bit(dik) : alt_ & ~bit(dik);
            if (!config.enabled) return result;
            unsigned bound = count;
            for (unsigned i = 0; i < count; ++i)
                if (config.key[i] && config.key[i] == dik) bound = i;
            if (bound == count) return result;
            if (pressed) {
                if (!control_ || !alt_ || !accept) return result;
                held_[dik] = true;
                result.cheat = Cheat(bound);
                result.swallow = true;
            } else if (held_[dik]) {
                held_[dik] = false;
                result.swallow = true;
            }
            return result;
        }
        void reset() {
            control_ = alt_ = 0;
            held_ = {};
        }

    private:
        static unsigned bit(uint8_t dik) { return dik & 0x80 ? 2u : 1u; }
        unsigned control_ = 0, alt_ = 0;
        std::array<bool, 256> held_{};
    };
}

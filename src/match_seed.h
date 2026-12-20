// Created and maintained by GeroyAnekdotov.
// Copyright (c) 2026 GeroyAnekdotov.
#pragma once

// Optional seed control for the test launchers (src/match_seed.cpp).
//
// Native random state, verified in DKII-DX.exe 1.7 (docs/NATIVE_ENGINE_RESEARCH.md, "Random state of a match"):
// - Every random draw of the game simulation is randomInt 005558D0 (cdecl: bound, state pointer, source file, line) on
//   the world's state CWorld::gameSeed (+0x15A0, 006F3FA8): state = state * 0x19660D + 0x3C6EF35F, result =
//   rotate_right(state, 13) mod bound. Creature recruitment, combat and the computer players' random choices all draw
//   from it.
// - CWorld::create_objects 005099A0 sets the state to 1 (00509AA9) for every new level; the level handler 00513800
//   (GameActionHandler_N5D) does the same (005139A8). The level load and set-up then draw a fixed number of values for
//   each map (Small 22, Furnace 40, Alcatraz 144, Caverns 212), so every new match of a map starts from the same state
//   (Alcatraz 2510327057) and, with no human input, plays the same sequence.
// - The visual effects use a separate state (006D6450, set to 1 by CBridge::connectEngine 0043AAD0) and the C runtime
//   rand() is called only from engine code; neither feeds the simulation.
//
// DK2_AAO_SEED, set by tools\Run-Game.cmd -Seed for that run only:
//   unset or NATIVE  the native state; nothing is written to the world;
//   RANDOM           a new state for every new match, from the system's random source;
//   a decimal number 0..4294967295, the state given, for reproducible tests.
// Any other text is refused: the match keeps the native state and the log names the refusal.
// The state is applied once per new local Skirmish match, after the level load, the level set-up and the AI vs AI
// takeover and before the first game tick, so every random draw of play comes from it and the map's initial state is
// the native one. A loaded save (it carries its own state), a network game, a campaign or My Pet Dungeon level and a
// recorded or replayed packet stream keep the native state.
#include <cstdint>

namespace aao::seed {
    enum class Mode { Native, Random, Fixed, Invalid };

    struct Request {
        Mode mode = Mode::Native;
        uint32_t value = 0;
    };

    constexpr char upper(char c) { return c >= 'a' && c <= 'z' ? char(c - 'a' + 'A') : c; }

    constexpr bool sameWord(const char *text, const char *word) {
        for (; *text && *word; ++text, ++word)
            if (upper(*text) != *word) return false;
        return !*text && !*word;
    }

    // The launcher's request. Empty and NATIVE are the native state; a number has 1 to 10 decimal digits and is at
    // most 4294967295 (leading zeros allowed).
    constexpr Request parse(const char *text) {
        if (!text || !*text || sameWord(text, "NATIVE")) return {};
        if (sameWord(text, "RANDOM")) return {Mode::Random, 0};
        uint64_t value = 0;
        unsigned digits = 0;
        for (const char *p = text; *p; ++p) {
            if (*p < '0' || *p > '9' || ++digits > 10) return {Mode::Invalid, 0};
            value = value * 10 + uint64_t(*p - '0');
        }
        if (value > 0xFFFFFFFFull) return {Mode::Invalid, 0};
        return {Mode::Fixed, uint32_t(value)};
    }

    constexpr const char *modeName(Mode mode) {
        switch (mode) {
            case Mode::Native: return "native";
            case Mode::Random: return "random";
            case Mode::Fixed: return "fixed";
            default: return "invalid";
        }
    }

    // randomInt 005558D0: the next state and the value a draw below `bound` returns from it.
    constexpr uint32_t nextState(uint32_t state) { return state * 0x19660Du + 0x3C6EF35Fu; }
    constexpr uint32_t drawFrom(uint32_t state, uint32_t bound) {
        return ((state >> 13) | (state << 19)) % bound;
    }
}

namespace aao {
    // Flame CGameComponent, after prepareAiVsAiMatch and designateKeepers, before the match records begin.
    void applyMatchSeed(bool loadedFromSave);
    // MATCH_BEGIN: "seed_mode=... seed_requested=... seed_native=... seed_effective=... seed_result=...". An in-place
    // load (inPlaceLoad) keeps the state of its save.
    const char *matchSeedFields(bool inPlaceLoad);
    // SESSION_BEGIN: the launcher's request ("native", "random", "fixed:<n>" or "invalid").
    const char *seedConfigName();
}

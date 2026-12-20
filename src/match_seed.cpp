// Created and maintained by GeroyAnekdotov.
// Copyright (c) 2026 GeroyAnekdotov.
// Optional seed control for the test launchers. The native facts, the request and the stage at which
// the state is applied are described in match_seed.h.
#include "match_seed.h"
#include "match_log.h"

#include <cstdio>
#include <random>
#include <Windows.h>
#include <dk2/CWorld.h>
#include <dk2/resources/MyResources.h>
#include <dk2_globals.h>

namespace {
    using aao::seed::Mode;

    aao::seed::Request readRequest() {
        char value[32]{};
        const auto length = GetEnvironmentVariableA("DK2_AAO_SEED", value, DWORD(sizeof(value)));
        if (!length) return {};
        if (length >= sizeof(value)) return {Mode::Invalid, 0};
        return aao::seed::parse(value);
    }

    const aao::seed::Request &request() {
        static const aao::seed::Request value = readRequest();
        return value;
    }

    // A different state for every new match: the system's random source mixed with the performance counter, the
    // process and a per-process count, through the SplitMix64 finaliser. Only for RANDOM; never read by the game.
    uint32_t freshState() {
        static uint64_t count = 0;
        uint64_t mixed = ++count * 0x9E3779B97F4A7C15ull;
        LARGE_INTEGER counter{};
        QueryPerformanceCounter(&counter);
        mixed ^= uint64_t(counter.QuadPart) ^ (uint64_t(GetCurrentProcessId()) << 32);
        try {
            std::random_device device;
            mixed ^= (uint64_t(device()) << 32) | device();
        } catch (...) {
            // The counter and the process alone still differ between matches.
        }
        mixed = (mixed ^ (mixed >> 30)) * 0xBF58476D1CE4E5B9ull;
        mixed = (mixed ^ (mixed >> 27)) * 0x94D049BB133111EBull;
        return uint32_t((mixed ^ (mixed >> 31)) >> 32);
    }

    struct State {
        Mode mode = Mode::Native;
        bool requested = false;      // a state was chosen for the world (fixed or random)
        uint32_t requestedValue = 0;
        uint32_t native = 0;         // CWorld::gameSeed before the request
        uint32_t effective = 0;      // after it
        const char *result = "NOT_APPLIED";
        char fields[224] = "seed_mode=native seed_requested=none seed_result=NOT_APPLIED";
    } state;

    void writeFields() {
        char requested[16] = "none";
        if (state.requested) std::snprintf(requested, sizeof(requested), "%u", state.requestedValue);
        std::snprintf(state.fields, sizeof(state.fields),
            "seed_mode=%s seed_requested=%s seed_native=%u seed_effective=%u seed_result=%s",
            aao::seed::modeName(state.mode), requested, state.native, state.effective, state.result);
    }
}

void aao::applyMatchSeed(bool loadedFromSave) {
    const auto &wanted = request();
    auto &world = dk2::CWorld_instance;
    const auto &config = dk2::MyResources_instance.gameCfg;
    state = {};
    state.mode = wanted.mode;
    state.native = world.gameSeed;
    state.effective = world.gameSeed;
    if (wanted.mode == Mode::Native) state.result = "NATIVE";
    else if (wanted.mode == Mode::Invalid) state.result = "REFUSED_INVALID_REQUEST";
    else if (loadedFromSave) state.result = "KEPT_SAVED_STATE";
    // The same local Skirmish test as the AI vs AI takeover: no network game, no front-end level, no packet stream.
    else if (config.useFe_playMode != aao::match::skirmishMode || config.useFe3d || config.useFe2d_unk1 ||
             dk2::MyResources_instance.packetRecord.state != 0)
        state.result = "REFUSED_NOT_LOCAL_SKIRMISH";
    else {
        state.requested = true;
        state.requestedValue = wanted.mode == Mode::Fixed ? wanted.value : freshState();
        world.gameSeed = state.requestedValue;
        state.effective = world.gameSeed;
        state.result = "APPLIED";
    }
    writeFields();
}

const char *aao::matchSeedFields(bool inPlaceLoad) {
    if (inPlaceLoad) {
        const uint32_t current = dk2::CWorld_instance.gameSeed;
        state = {};
        state.mode = request().mode;
        state.native = current;
        state.effective = current;
        state.result = "KEPT_SAVED_STATE";
        writeFields();
    }
    return state.fields;
}

const char *aao::seedConfigName() {
    static char name[24] = "";
    if (!name[0]) {
        const auto &wanted = request();
        if (wanted.mode == Mode::Fixed) std::snprintf(name, sizeof(name), "fixed:%u", wanted.value);
        else std::snprintf(name, sizeof(name), "%s", aao::seed::modeName(wanted.mode));
    }
    return name;
}

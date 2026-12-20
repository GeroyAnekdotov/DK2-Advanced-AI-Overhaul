// Created and maintained by GeroyAnekdotov.
// Copyright (c) 2026 GeroyAnekdotov.
#pragma once

// Developer-only Observer Mode for manual Fog of War testing. Pure policy, testable without the game.
//
// Native background (DKII-DX.exe GOG 1.7, recorded in docs/NATIVE_ENGINE_RESEARCH.md, "Fog of war and Observer Mode"):
// - Fog of war is one bit per map tile, bit 0x2000 of MyMapElement::_playerIdFFF ("revealed"). It belongs to the
//   local (rendering) player only: the fog-on initialisation 00451FD0, the reveal object (004A3FC0 case 0x76) and
//   the reveal cheat action 0x4B (00505D70 -> 00451EF0) all set it only when the actor is the local player.
//   Computer keepers keep no visibility state of their own.
// - The simulation also reads the bit (CCreature::tick 0048A18D sets a one-shot "seen" flag and player records;
//   creature and room sounds; drop and hand checks). Writing it, as the cheat does, is therefore not isolated.
// - The renderer (CBridge) treats a tile as revealed when the bit is set OR the CBridge virtual at vtable +0xDC
//   (00441B00, the native timed reveal circle used by Sight of Evil) returns nonzero OR the camera is in mode
//   2, 10 or 11. Every call through vtable slot +0xDC in the executable is inside a CBridge render function.
// Observer Full Map therefore answers "revealed" from that render-only virtual and never touches map tiles.

#include <cstdint>
#include <cwchar>

namespace aao::observer {

    enum class View : uint8_t { PlayerVision, FullMap };

    // DK2_AAO_OBSERVER: OFF (default, feature disabled), PLAYER or FULL_MAP (enabled, initial view).
    struct Config {
        bool enabled = false;
        View initial = View::PlayerVision;
    };

    inline Config parseConfig(const wchar_t *value) {
        Config config;
        if (!value) return config;
        if (_wcsicmp(value, L"FULL_MAP") == 0 || _wcsicmp(value, L"FULLMAP") == 0) {
            config.enabled = true;
            config.initial = View::FullMap;
        } else if (_wcsicmp(value, L"PLAYER") == 0 || _wcsicmp(value, L"PLAYER_VISION") == 0) {
            config.enabled = true;
            config.initial = View::PlayerVision;
        }
        return config;
    }

    inline const char *viewName(View view) { return view == View::FullMap ? "full_map" : "player_vision"; }

    // Native gameCfg.useFe_playMode values: 1 campaign, 2 skirmish, 3 network multiplayer, 4 My Pet Dungeon.
    inline constexpr int networkPlayMode = 3;

    // Observer state for one process. It is presentation state only: it is never saved, never sent over the
    // network and never read by any AAO planner or native simulation code.
    struct State {
        Config config;
        bool matchActive = false;
        bool allowed = false;        // enabled and not a network game
        View view = View::PlayerVision;
        bool refreshPending = false; // render caches must be rebuilt for the current view
        unsigned switches = 0;

        // Called at every match start, also after loading a save: the view always restarts from the configured
        // initial view, so nothing from an earlier match or a save carries over.
        void beginMatch(int playMode) {
            matchActive = true;
            allowed = config.enabled && playMode != networkPlayMode;
            view = allowed ? config.initial : View::PlayerVision;
            refreshPending = allowed && view != View::PlayerVision;
            switches = 0;
        }

        // Returns true when a render refresh is needed (the previous view revealed more than Player Vision).
        bool endMatch() {
            const bool restore = matchActive && view != View::PlayerVision;
            matchActive = false;
            allowed = false;
            view = View::PlayerVision;
            refreshPending = false;
            return restore;
        }

        // Hotkey: cycles the available views. Returns false when the request is refused.
        bool cycle() {
            if (!matchActive || !allowed) return false;
            view = view == View::FullMap ? View::PlayerVision : View::FullMap;
            refreshPending = true;
            ++switches;
            return true;
        }

        bool revealAll() const { return matchActive && allowed && view == View::FullMap; }
    };

    // Reconstruction of CBridge::v_fDC (00441B00, 363 bytes) from its disassembly, so the replacement keeps the
    // native Sight of Evil behaviour exactly when Observer Mode does not apply. Fields: start = +0x139F (0 means
    // inactive), end = +0x13A3, rectangle = +0x13A7/+0x13AB/+0x13AF/+0x13B3, tick = MyGameSession::gameTick.
    struct RevealCircle {
        int32_t start = 0, end = 0;
        int32_t minX = 0, minY = 0, maxX = 0, maxY = 0;
    };

    // 0065FAE0 asm_fast_sqrt: unsigned Newton iteration seeded from a table indexed by the highest set bit. The
    // loop exit compares signed values (jge), reproduced here.
    inline uint32_t nativeFastSqrt(uint32_t value) {
        static constexpr uint16_t seeds[32] = {1, 2, 2, 4, 5, 8, 11, 16, 22, 32, 45, 64, 90, 128, 181, 256, 362, 512,
            724, 1024, 1448, 2048, 2896, 4096, 5792, 8192, 11585, 16384, 23170, 32768, 46340, 65535};
        if (value == 0) return 0;
        unsigned bit = 31;
        while (!(value >> bit)) --bit;
        uint32_t guess = seeds[bit];
        for (unsigned guard = 0; guard < 64; ++guard) {
            const uint32_t quotient = value / guess;
            if (int32_t(quotient) >= int32_t(guess)) return guess;
            guess = (guess + quotient) >> 1;
            if (guess == 0) return 0; // unreachable for nonzero input; avoids a division by zero
        }
        return guess;
    }

    // Arithmetic follows the x86 code: 32-bit wrap-around products, truncating signed division, x87 values that
    // are exact in double, clamps to [0, 255] and __ftol truncation. A tile is revealed while the fade byte is
    // below 255. The original divides by (duration - 16) / 2 without a check; that zero divisor (a 16-tick circle)
    // returns 0 here instead of faulting.
    inline int nativeRevealCircle(const RevealCircle &c, int32_t tick, int32_t x, int32_t y) {
        if (c.start == 0) return 0;
        if (x < c.minX || x >= c.maxX || y < c.minY || y >= c.maxY) return 0;
        const int32_t centerX = int32_t(uint32_t(c.maxX) + uint32_t(c.minX)) / 2;
        const int32_t centerY = int32_t(uint32_t(c.maxY) + uint32_t(c.minY)) / 2;
        const int32_t dx = int32_t(uint32_t(x) - uint32_t(centerX));
        const int32_t dy = int32_t(uint32_t(y) - uint32_t(centerY));
        const int32_t duration = int32_t(uint32_t(c.end) - uint32_t(c.start));
        int32_t elapsed = int32_t(uint32_t(tick) - uint32_t(c.start));
        const int32_t half = int32_t(uint32_t(duration) - 16u) / 2;
        if (elapsed > duration / 2) elapsed = int32_t(uint32_t(duration) - uint32_t(elapsed));
        if (elapsed > half) elapsed = half;
        if (half == 0) return 0;
        const int32_t scaled = int32_t(uint32_t(elapsed) * 1280u);
        const int32_t radius = int32_t(int64_t(scaled) / half);
        double fade;
        if (radius != 0) {
            const uint32_t sx = uint32_t(dx) << 8, sy = uint32_t(dy) << 8;
            const uint32_t distance = nativeFastSqrt(sx * sx + sy * sy);
            fade = double(distance) - double(int32_t(uint32_t(radius) - 512u));
            if (fade < 0.0) fade = 0.0;
            fade *= 0.001953125;
        } else {
            fade = 1.0;
        }
        fade *= 256.0;
        if (fade > 255.0) fade = 255.0;
        const auto byte = uint8_t(int64_t(fade));
        return byte == 0xFF ? 0 : 1;
    }

    // The CBridge +0xDC answer with Observer Mode applied. Full Map reveals every tile to the renderer only.
    inline int renderRevealed(const State &state, const RevealCircle &circle, int32_t tick, int32_t x, int32_t y) {
        if (state.revealAll()) return 1;
        return nativeRevealCircle(circle, tick, x, y);
    }

    inline constexpr unsigned cycleKeyDik = 0x43; // DIK_F9: not bound by the DK2 default key table
    inline constexpr const wchar_t *cycleKeyName = L"F9";
}

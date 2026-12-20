// Created and maintained by GeroyAnekdotov.
// Copyright (c) 2026 GeroyAnekdotov.
#pragma once

// Guards of original engine code that faults on input the game itself produces. Pure rules, tested against the machine
// code by tests/native_ai_equivalence.cpp; the replacements that use them are in the Flame tree.

#include <cstdint>

namespace aao::guards {

    // 005090C0 (CWorld::fun_5090C0, vtable +0x20C): does the tile under a position carry the solid bit (0x08) of the
    // map's navigation byte. The original reads the byte without testing the position: an effect whose child is spawned
    // beyond the map's edge (CEffect::fun_434E80 at 004352A6) reads outside the array and faults when that memory is not
    // there (seen on Bottleneck, row -1: access violation at 005090E4). A position outside the map is solid here,
    // like the map's own border; inside the map the answer is the original one.
    struct NavigationBytes {
        const uint8_t *bytes;
        int32_t stride;        // bytes of one row
        uint32_t width, height; // the map's size in tiles
    };

    inline uint32_t tileSolid(const NavigationBytes &map, int32_t positionX, int32_t positionY) {
        const int32_t x = positionX >> 12, y = positionY >> 12;
        if (uint32_t(x) >= map.width || uint32_t(y) >= map.height || x >= map.stride || !map.bytes) return 1;
        return (uint32_t(map.bytes[y * map.stride + x]) >> 3) & 1;
    }
}

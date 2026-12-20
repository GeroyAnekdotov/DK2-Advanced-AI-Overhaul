// Created and maintained by GeroyAnekdotov.
// Copyright (c) 2026 GeroyAnekdotov.
#pragma once

#include <cstdint>
#include <vector>

namespace aao {
    // Four-connected flood fill over a width x height tile grid from `seed`. Diagnostics use it for the MAP_LAYOUT
    // reach mask; it takes no part in any decision.
    template <class Passable>
    void connectedTiles(unsigned width, unsigned height, unsigned seed, Passable passable,
                        std::vector<uint8_t> &visited) {
        visited.assign(size_t(width) * height, 0);
        if (seed >= visited.size() || !passable(seed)) return;
        std::vector<unsigned> pending{seed};
        visited[seed] = 1;
        const auto enqueue = [&](unsigned index) {
            if (visited[index] || !passable(index)) return;
            visited[index] = 1;
            pending.push_back(index);
        };
        for (size_t read = 0; read < pending.size(); ++read) {
            const unsigned i = pending[read];
            const unsigned x = i % width;
            if (x) enqueue(i - 1);
            if (x + 1 < width) enqueue(i + 1);
            if (i >= width) enqueue(i - width);
            if (i + width < visited.size()) enqueue(i + width);
        }
    }
}

// Created and maintained by GeroyAnekdotov.
// Copyright (c) 2026 GeroyAnekdotov.
#pragma once

namespace aao {
    // A generation identifies a continuous observation, not a native allocation.
    struct CreatureObservationId {
        unsigned generation = 0;
        unsigned type = 0;
        unsigned createdX = 0;
        unsigned createdY = 0;

        bool matches(unsigned observedType, unsigned x, unsigned y) const {
            return generation && type == observedType && createdX == x && createdY == y;
        }

        static CreatureObservationId observe(const CreatureObservationId &previous, unsigned &next,
                                             unsigned type, unsigned x, unsigned y) {
            if (previous.matches(type, x, y)) return previous;
            return {++next, type, x, y};
        }
    };
}

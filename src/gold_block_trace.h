// Created and maintained by GeroyAnekdotov.
// Copyright (c) 2026 GeroyAnekdotov.
#pragma once

#include <cstdint>

namespace aao {
    struct GoldBlockTrace {
        void observe(uint32_t tick, bool lowGold, unsigned count, unsigned head) {
            if (lowGold && count) {
                if (!active || head != lastHead || tick < lastTick || tick - lastTick > 1)
                    startTick = tick;
                active = true;
            } else {
                active = false;
            }
            lastHead = head;
            lastTick = tick;
        }

        unsigned elapsed() const { return active ? lastTick - startTick : 0; }

    private:
        uint32_t lastTick = 0;
        uint32_t startTick = 0;
        unsigned lastHead = 0;
        bool active = false;
    };
}

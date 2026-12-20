// Created and maintained by GeroyAnekdotov.
// Copyright (c) 2026 GeroyAnekdotov.
#pragma once

namespace dk2 { struct CPlayer; }

namespace aao {
    using ActivityEmitter = void (*)(const char *event, unsigned keeper, bool computer,
                                     unsigned tick, const char *fields);
    void resetPlayerActivity();
    void beginActivitySweep();
    bool samplePlayerActivity(const dk2::CPlayer &player, bool computer, unsigned tick, bool full,
                              ActivityEmitter emit);
    void endActivitySweep(bool complete, unsigned tick, ActivityEmitter emit);
}

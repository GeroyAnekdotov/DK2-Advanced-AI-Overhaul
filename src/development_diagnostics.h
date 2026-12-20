// Created and maintained by GeroyAnekdotov.
// Copyright (c) 2026 GeroyAnekdotov.
#pragma once

namespace dk2 { struct CPlayer; struct CWorld; struct MyComputerPlayer; }

namespace aao {
    // Capture one keeper's development on the simulation thread. The emitter
    // consumes each record synchronously and adds the session and match context.
    void sampleDevelopment(const dk2::CPlayer &player, const dk2::CWorld &world,
        const dk2::MyComputerPlayer *computer,
        void (*emit)(const char *event, const char *fields));
    void sampleWorldDevelopment(const dk2::CWorld &world,
        void (*emit)(const char *event, const char *fields));
}

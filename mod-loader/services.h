// Created and maintained by GeroyAnekdotov.
// Copyright (c) 2026 GeroyAnekdotov.
//
// The module "aao": what AAO's sources use of Flame itself, on top of the host table.
//
#ifndef AAO_FULL_SERVICES_H
#define AAO_FULL_SERVICES_H

#include <flame_module.h>

namespace services {
    // The environment AAO reads its start options from (start_options.cpp). Called before everything else in init.
    void startOptions();
    // Reads the module's options. Called first in init.
    void start(const FlameHost *host);
}

#endif  // AAO_FULL_SERVICES_H

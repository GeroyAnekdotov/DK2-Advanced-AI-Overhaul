// Created and maintained by GeroyAnekdotov.
// Copyright (c) 2026 GeroyAnekdotov.
#pragma once

// The names a player knows for the items of the configuration (rooms, creatures, heroes, keeper spells, expansion
// objectives), and the game's own interface picture of each, as an entry of Data\EngineTextures.WAD.

#include "value_codec.h"

#include <string>

namespace aaocm {
    // The item's name in the launcher's language (lang.h, name.*), or its configuration name when it has none.
    std::string itemDisplayName(ItemSpace space, int item);
    // The picture's entry in EngineTextures.WAD, or an "@" name where the archive has none: the manager's own picture
    // (gems, Mana Vaults, magic items, neutral creatures, the Maiden Of The Nest) or a local original only (the keeper
    // spells, local_art.h).
    std::string itemIconName(ItemSpace space, int item);
    bool isEliteCreature(int type);
    bool isHero(int type);
    // The ordinary creature an elite variant belongs to (its picture), or the type itself.
    int baseCreature(int type);
}

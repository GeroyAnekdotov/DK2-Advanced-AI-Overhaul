// Created and maintained by GeroyAnekdotov.
// Copyright (c) 2026 GeroyAnekdotov.
#pragma once

// Which settings another setting needs before it does anything.
//
// The game turns a capability off without a word when a setting it is built on is off (src/native_keeper.cpp,
// readConfiguration, and a few conditions of the steps themselves). src/setting_requirements.h holds those as one table, so
// that the launcher can say "not working" instead of showing a switch that is on and does nothing, name what is missing,
// and offer to turn it on. It changes no value by itself and never prevents saving.
//
// The table is kept true by tests/test_setting_requirements.py: it evaluates the conditions of the game's own source for
// random configurations and requires the same answer, in both directions (a rule too many and a rule missing).
//
// A setting is
//   asked for   its value makes the keeper do something: a switch that is on, a number that is not 0, a list with items;
//   working     asked for, and everything it needs is working too.
// The switch a detail belongs to (SettingInfo::dependsOn) counts as something it needs.

#include "consistency.h"
#include "setting_requirements.h"

#include <string>
#include <utility>
#include <vector>

namespace aaocm::requirements {
    using consistency::Values;

    // The shared tables of src/setting_requirements.h.
    using behavior::Way;
    using behavior::Rule;
    using behavior::Replacement;
    const std::vector<Rule> &rules();
    const std::vector<Replacement> &replacements();

    bool askedFor(const Values &values, EntryId id);
    bool working(const Values &values, EntryId id);
    // On, and only the player's own choice is missing: nothing is wrong, nothing is selected yet (the elite creatures).
    bool nothingChosen(const Values &values, EntryId id);
    // The unmet needs of a setting, followed to their end: the settings that have to be changed, not those between.
    std::vector<Rule> missing(const Values &values, EntryId id);
    // The setting that takes the place of this one now, or behavior::Count.
    EntryId replacedBy(const Values &values, EntryId id);
    // Whether the switch this detail belongs to is off: it rests with its feature, which is no mistake.
    bool featureOff(const Values &values, EntryId id);

    // Settings that are asked for and do nothing although their own feature is on, in the catalogue's order; without those
    // that only wait for the player's choice (nothingChosen).
    std::vector<EntryId> notWorking(const Values &values);
    // Settings that work with `before` and are still asked for but no longer work with `after`; not `changed` itself nor
    // the details that belong to it.
    std::vector<EntryId> stopped(const Values &before, const Values &after, EntryId changed);

    // What to change so that `id` works: switches go on, a list or number takes the value of `reference` (the values
    // AAO - Normal is supplied with) or the least that is enough. `open` keeps the needs only the player can answer (which
    // elite creature to recruit). Settings refused by `allowed` are never changed. Nothing is applied here.
    struct Plan {
        std::vector<std::pair<EntryId, Value>> changes;
        std::vector<Rule> open;
    };
    Plan plan(const Values &values, EntryId id, const Values *reference, bool (*allowed)(EntryId) = nullptr);

    // One of the elite creatures ([creatures.elite.priority]): a switch for the player, a number in the file, the order of
    // recruitment, the lowest first ("native": not recruited).
    bool eliteCreature(EntryId id);
    // The number a creature gets when it is switched on: each has its own place in one fixed order (the Warlock and the Black
    // Knight first, as in AAO - Hard, then the game's order), so that the order of the clicks does not matter. A number the
    // file already gives another creature is not used twice.
    int eliteNumber(const Values &values, EntryId id);

    // "the setting “A”", "“A” or “B”", in the launcher's language.
    std::string describe(const Rule &rule);
}

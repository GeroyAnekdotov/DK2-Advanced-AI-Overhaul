// Created and maintained by GeroyAnekdotov.
// Copyright (c) 2026 GeroyAnekdotov.
//
// Tests of the logical checks between settings (src/consistency.h): targeted cases of every check, the supplied
// profiles, and configuration fuzzing.
//
// Usage: aaocm_consistency_tests <folder of the supplied configurations> [cases] [seed] [part]
//        part: "cases" (everything but the fuzzing) or the name of one configuration file (its fuzzing alone); without it all
//   The folder is the project's `config` (AAO_Behavior_Normal.toml, AAO_Behavior_Easy.toml, AAO_Behavior_MyKeeper.toml,
//   AAO_Behavior.native-equivalent.toml). The files are only read; every configuration under test exists in memory, and
//   the test ends by comparing the files' bytes with those it read.
//
// The fuzzing does not try every value. It fills every setting a player can reach (Everyday and Advanced; the Developer
// settings keep the supplied values) with boundary and random values, each accepted by the game's own reader, and then:
//   - plants known contradictions, one to four at a time from different families, over that random background, and
//     requires each to be reported (interactions of two and more settings, whatever the other settings say);
//   - removes the trigger of a family and requires that its finding is gone (no false report);
//   - requires of every result: the same findings when asked twice, a known code, a group of the catalogue, a text
//     without an open placeholder, only settings a player can reach, and a configuration the game's reader still accepts;
//   - compares the building-order verdict with a second, separately written calculation of the gold store.
// Exit code: 0 passed, 1 a check failed, 2 the files could not be read.

#include "catalog.h"
#include "config_document.h"
#include "consistency.h"
#include "lang.h"
#include "names.h"
#include "value_codec.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <functional>
#include <set>
#include <sstream>
#include <string>
#include <vector>

using namespace aaocm;
namespace B = aao::behavior;
using consistency::Finding;
using consistency::Severity;
using consistency::Values;

namespace {
    int failures = 0, checks = 0;
    void check(bool ok, const std::string &what) {
        ++checks;
        if (ok) return;
        ++failures;
        if (failures <= 40) std::printf("FAILED: %s\n", what.c_str());
    }

    struct Rng {
        uint64_t state;
        uint64_t next() {
            uint64_t z = (state += 0x9E3779B97F4A7C15ull);
            z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
            z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
            return z ^ (z >> 31);
        }
        uint32_t below(uint32_t bound) { return bound ? uint32_t(next() >> 16) % bound : 0; }
        bool chance(uint32_t percent) { return below(100) < percent; }
    };

    std::string readFile(const std::string &path, bool &ok) {
        std::ifstream in(path, std::ios::binary);
        ok = bool(in);
        std::ostringstream bytes;
        bytes << in.rdbuf();
        return bytes.str();
    }

    Values valuesOf(const ConfigDocument &document) {
        Values values;
        for (int i = 0; i < B::Count; ++i) values[size_t(i)] = decode(EntryId(i), document.valueText(EntryId(i)));
        return values;
    }

    // A configuration under test. It exists in memory only: the values, as the launcher holds them while a profile is
    // edited, and the supplied file they started from.
    struct Config {
        const std::string *base;
        Values values;

        explicit Config(const std::string &bytes) : base(&bytes), values(valuesOf(ConfigDocument::fromBytes(bytes))) {}
        bool set(EntryId id, const Value &value) {
            const Value read = decode(id, encode(id, value)); // what the file would give back
            if (!read.valid) return false;
            values[size_t(id)] = read;
            return true;
        }
        // The configuration as a file of its own, every entry written out, for the game's reader.
        std::string text() const {
            std::vector<std::pair<std::string, std::string>> sections;
            for (int i = 0; i < B::Count; ++i) {
                const auto &d = B::descriptors[i];
                auto at = std::find_if(sections.begin(), sections.end(), [&](const auto &s) { return s.first == d.section; });
                if (at == sections.end()) at = sections.insert(sections.end(), {d.section, ""});
                at->second += std::string(d.key) + " = " + encode(EntryId(i), values[size_t(i)]) + "\n";
            }
            std::string out;
            for (const auto &[section, lines] : sections) out += "[" + section + "]\n" + lines + "\n";
            return out;
        }
        // The same values saved into the supplied file, as the launcher saves them (comments and order kept).
        ConfigDocument saved() const {
            ConfigDocument document = ConfigDocument::fromBytes(*base);
            for (int i = 0; i < B::Count; ++i) {
                const std::string wanted = encode(EntryId(i), values[size_t(i)]);
                if (document.valueText(EntryId(i)) != wanted) document.setValueText(EntryId(i), wanted);
            }
            return document;
        }
        bool number(EntryId id, int n) {
            Value value;
            value.native = false;
            value.number = n;
            return set(id, value);
        }
        bool items(EntryId id, std::vector<int> list) {
            Value value;
            value.native = false;
            value.items = std::move(list);
            return set(id, value);
        }
        bool native(EntryId id) { return set(id, Value{}); }
        std::vector<Finding> findings() const { return consistency::check(values); }
    };

    bool has(const std::vector<Finding> &findings, const char *code) {
        return std::any_of(findings.begin(), findings.end(), [&](const Finding &f) { return f.code == code; });
    }
    const Finding *find(const std::vector<Finding> &findings, const char *code) {
        for (const auto &f : findings)
            if (f.code == code) return &f;
        return nullptr;
    }
    // The warnings of a result: its conflicts and possible problems. The Temple's own warnings only with `temple`, the
    // notes (what the keeper will do, no warning) only with `notes`.
    std::string codes(const std::vector<Finding> &findings, bool temple = false, bool notes = false) {
        std::string out;
        for (const auto &f : findings)
            if ((temple || !consistency::templeFinding(f)) && (notes || f.severity != Severity::Note)) out += f.code + " ";
        return out;
    }
    int room(const char *name) { return int(B::roomByName(name)); }
    int creature(const char *name) { return int(B::creatureByName(name)); }
    EntryId entry(const char *section, const char *key) {
        const int id = findEntry(section, key);
        if (id < 0) {
            std::printf("no entry %s.%s\n", section, key);
            std::exit(2);
        }
        return EntryId(id);
    }

    const std::set<std::string> knownCodes = {
        "order.treasury_smaller", "order.treasury_blocked", "order.blocked", "order.treasury_first", "order.treasury_grows",
        "order.passed_over", "order.treasury_not_first", "attack.waits_for_blocked_room", "portals.stage_room_blocked",
        "attack.level_above_training", "army.level_above_training", "creatures.all_removed",
        "creatures.researchers_removed", "call_to_arms.removed_at_once", "call_to_arms.no_range",
        "army.hand_attack_ends_at_once", "imps.never_created", "temple.off", "temple.never_surplus",
        "temple.reward_surplus", "temple.hero_reward", "temple.spell_remove", "temple.exchange_unused"};

    // What every result must satisfy, whatever the configuration.
    void invariants(const Config &config, const std::string &where, bool saveToo = false) {
        const std::vector<Finding> first = config.findings(), second = config.findings();
        check(first.size() == second.size(), where + ": the same number of findings when asked twice");
        for (size_t i = 0; i < first.size() && i < second.size(); ++i)
            check(first[i].code == second[i].code && first[i].text == second[i].text && first[i].group == second[i].group,
                  where + ": the same findings when asked twice");
        for (const auto &f : first) {
            check(knownCodes.count(f.code) == 1, where + ": a known code (" + f.code + ")");
            // What the recovery resolves is a note; everything else that is reported is a warning.
            const bool resolved = f.code == "order.treasury_first" || f.code == "order.treasury_grows" || f.code == "order.treasury_smaller";
            check((f.severity == Severity::Note) == resolved, where + ": " + f.code + " has its kind");
            check(findGroup(f.group) != nullptr, where + ": " + f.code + " names a group of the catalogue");
            check(!f.text.empty(), where + ": " + f.code + " has a text");
            bool open = false;
            for (size_t i = 0; i + 2 < f.text.size(); ++i)
                open |= f.text[i] == '{' && f.text[i + 1] >= '0' && f.text[i + 1] <= '9' && f.text[i + 2] == '}';
            check(!open, where + ": " + f.code + " has no open placeholder: " + f.text);
            check(f.text.find("ui.check.") == std::string::npos && f.text.find("ui.temple.") == std::string::npos,
                  where + ": " + f.code + " shows a text, not its key");
            check(!f.entries.empty(), where + ": " + f.code + " names its settings");
            for (const EntryId id : f.entries)
                check(settingInfo(id).tier != Tier::Developer, where + ": " + f.code + " names only settings a player reaches");
        }
        const auto parsed = B::parse(config.text());
        check(parsed.problems.empty() && parsed.rejections == 0, where + ": the game's reader accepts the configuration");
        if (saveToo) { // the launcher's own save: valid, and the same values and findings when read again
            const ConfigDocument document = config.saved();
            check(document.validate().empty(), where + ": the saved file is accepted by the game's reader");
            const std::vector<Finding> again = consistency::check(valuesOf(document));
            check(codes(again, true) == codes(first, true), where + ": the same findings after saving and reading again");
        }
    }

    // -----------------------------------------------------------------------------------------------------------------
    // A second calculation of the building order's verdict, written apart from the module: does the keeper's order stop
    // (original selection), and which rooms can it never start (with the recovery)?
    unsigned price(int type) {
        static const unsigned prices[18] = {0, 200, 300, 0, 300, 0, 600, 500, 200, 600, 600, 750, 1500, 3000, 2000, 750, 750, 500};
        return type >= 0 && type < 18 ? prices[type] : 0;
    }
    unsigned funds(const Values &values, int type, unsigned area) {
        const Value percent = consistency::effective(values, B::ConInitialTilesPercent);
        unsigned tiles = area;
        if (percent.valid && percent.number < 100) tiles = std::max(1u, (area * unsigned(percent.number) + 99) / 100);
        return price(type) * tiles;
    }
    struct Verdict {
        bool stops = false;
        std::set<int> never;
    };
    Verdict oracle(const Values &values) {
        Verdict verdict;
        const auto on = [&](EntryId id) {
            const Value v = consistency::effective(values, id);
            return v.valid && v.number != 0;
        };
        const bool recovery = on(B::ConStorageRecovery);
        const std::vector<int> rooms = consistency::effectiveRoomOrder(values);
        const bool ordered = std::find(rooms.begin(), rooms.end(), 1) != rooms.end();
        const unsigned treasuryArea = consistency::roomArea(values, 1);
        long long store = 16000;
        bool treasury = false;
        // The largest Treasury of 9 tiles or more (or its whole area when smaller) the store pays for.
        const auto fitted = [&](long long capacity) {
            for (unsigned area = treasuryArea; area >= std::min(treasuryArea, 9u) && area > 0; --area)
                if (funds(values, 1, area) <= capacity) return area;
            return 0u;
        };
        for (const int type : rooms) {
            const unsigned need = funds(values, type, consistency::roomArea(values, type));
            if (!recovery) {
                if (need > store) {
                    verdict.stops = true;
                    verdict.never.insert(type);
                    return verdict;
                }
                if (type == 1) store += 3000ll * treasuryArea;
                continue;
            }
            if (type == 1) {
                if (treasury) continue; // built before its turn, for another room
                const unsigned area = need <= store ? treasuryArea : fitted(store);
                if (area) {
                    treasury = true;
                    store += 3000ll * area;
                } else {
                    verdict.never.insert(type);
                }
                continue;
            }
            if (need > store && !treasury && ordered) {
                if (const unsigned area = fitted(store)) {
                    treasury = true;
                    store += 3000ll * area;
                }
            }
            if (need > store) {
                // A Treasury that stands is enlarged by the tiles the room lacks, whatever the creatures may request.
                if (treasury) store = std::max<long long>(store, ((need - store + 2999) / 3000) * 3000 + store);
                else verdict.never.insert(type);
            }
        }
        return verdict;
    }
    void compareWithOracle(const Config &config, const std::string &where) {
        const Verdict verdict = oracle(config.values);
        const std::vector<Finding> findings = config.findings();
        const bool recovery = consistency::effective(config.values, B::ConStorageRecovery).number != 0;
        unsigned conflicts = 0;
        for (const auto &f : findings)
            conflicts += f.code == "order.blocked" || f.code == "order.treasury_blocked" || f.code == "order.passed_over";
        check((conflicts != 0) == !verdict.never.empty(), where + ": a conflict of the building order exactly when a room can never be started");
        if (recovery) check(conflicts == verdict.never.size(), where + ": one conflict for each room that is passed over");
        else check(conflicts == (verdict.stops ? 1u : 0u), where + ": one conflict where the original order stops");
        const Value attack = consistency::effective(config.values, B::AttackAfterAllRooms);
        check(has(findings, "attack.waits_for_blocked_room") == (!verdict.never.empty() && attack.valid && attack.number != 0),
              where + ": attacks that wait for all rooms are named exactly when a room never comes");
        const std::vector<int> order = consistency::effectiveRoomOrder(config.values);
        const auto isOn = [&](EntryId id) {
            const Value value = consistency::effective(config.values, id);
            return value.valid && value.number != 0;
        };
        const bool ownRooms = isOn(B::HsEnabled) && isOn(B::HsRooms); // AAO - Hard's strategy decides when each room comes
        check(has(findings, "order.treasury_not_first") == (!ownRooms && !order.empty() && order.front() != 1),
              where + ": the Treasury reminder exactly when it is not the first room of an order that is used");
    }

    // -----------------------------------------------------------------------------------------------------------------
    // The Temple recipe warnings as the launcher computed them inside its window until 0.9.7 (ui.cpp, the Temple layout),
    // kept here word for word as the reference: the shared checks must give the same warnings, in the same order.
    std::vector<std::vector<std::string>> templeReference(const Values &values, bool &off) {
        const auto effective = [&](EntryId id) { return consistency::effective(values, id); };
        const auto on = [&](EntryId id) {
            const Value v = effective(id);
            return v.valid && v.number != 0;
        };
        const auto contains = [](const std::vector<int> &items, int item) {
            return std::find(items.begin(), items.end(), item) != items.end();
        };
        off = !on(B::SacEnabled);
        const Value always = effective(B::SacAlways), exchange = effective(B::SacExchangeOnly);
        const auto unwantedRule = [&](int type) { // anything but Keep without a maximum
            if (contains(always.items, type) || contains(exchange.items, type)) return true;
            for (const auto &d : B::descriptors)
                if (d.room == type && std::string_view(d.section) == "creatures.sacrifice.maximum") {
                    const Value value = effective(d.id);
                    return !value.native && value.number > 0;
                }
            return false;
        };
        const auto isHero = [](int type) {
            for (const auto &hero : B::heroNames)
                if (hero.type == type) return true;
            return false;
        };
        const auto creatureName = [&](int type) { return itemDisplayName(ItemSpace::CreaturesAndHeroes, type); };
        std::vector<std::vector<std::string>> all;
        for (const auto &recipe : B::sacrificeRecipes) {
            std::vector<std::string> warnings;
            const int own = findEntry("creatures.sacrifice.recipes", recipe.key);
            const bool active = own >= 0 && on(EntryId(own));
            for (unsigned k = 0; k < recipe.count; ++k)
                if (recipe.kinds[k] == 1) {
                    const std::string name = creatureName(recipe.ids[k]);
                    if (const std::string warning = lang::format("ui.temple.warning.never_surplus", {name});
                        active && !unwantedRule(recipe.ids[k]) &&
                        std::find(warnings.begin(), warnings.end(), warning) == warnings.end())
                        warnings.push_back(warning);
                }
            // 0.9.8: a creature that is removed (not Exchange only) is offered whether or not the spell can be.
            for (unsigned s = 0; active && s < recipe.count; ++s)
                for (unsigned k = 0; recipe.kinds[s] != 1 && k < recipe.count; ++k) {
                    if (recipe.kinds[k] != 1 || contains(exchange.items, recipe.ids[k]) || !unwantedRule(recipe.ids[k])) continue;
                    const std::string warning = lang::format("ui.temple.warning.spell_remove",
                        {creatureName(recipe.ids[k]), itemDisplayName(ItemSpace::Spells, recipe.ids[s])});
                    if (std::find(warnings.begin(), warnings.end(), warning) == warnings.end()) warnings.push_back(warning);
                }
            const std::string reward = creatureName(recipe.reward);
            const bool goesOn = std::any_of(std::begin(B::sacrificeRecipes), std::end(B::sacrificeRecipes), [&](const auto &other) {
                const int id = findEntry("creatures.sacrifice.recipes", other.key);
                if (id < 0 || !on(EntryId(id))) return false;
                for (unsigned k = 0; k < other.count; ++k)
                    if (other.kinds[k] == 1 && other.ids[k] == recipe.reward) return true;
                return false;
            });
            if (active && !goesOn && contains(always.items, recipe.reward) && !contains(exchange.items, recipe.reward))
                warnings.push_back(lang::format("ui.temple.warning.reward_surplus", {reward}));
            if (active && isHero(recipe.reward)) warnings.push_back(lang::format("ui.temple.warning.hero_reward", {reward}));
            all.push_back(std::move(warnings));
        }
        return all;
    }
    void compareTemple(const Config &config, const std::string &where) {
        bool off = false;
        const auto reference = templeReference(config.values, off);
        const std::vector<Finding> findings = config.findings();
        check(has(findings, "temple.off") == off, where + ": the note that sacrifices are off, as before");
        for (size_t recipe = 0; recipe < reference.size(); ++recipe) {
            std::vector<std::string> now;
            for (const auto &f : findings)
                if (consistency::templeFinding(f) && f.item == int(recipe)) now.push_back(f.text);
            check(now == reference[recipe], where + ": the warnings of Temple recipe " + std::to_string(recipe) + " are those of 0.9.7");
        }
        for (const auto &f : findings)
            if (consistency::templeFinding(f)) check(f.severity == Severity::Advisory, where + ": a Temple warning stays a note");
    }

    // -----------------------------------------------------------------------------------------------------------------
    // Random values for every setting a player can reach.
    bool playerSetting(EntryId id) { return settingInfo(id).tier != Tier::Developer; }

    void randomValue(Config &config, EntryId id, Rng &rng) {
        if (rng.chance(18)) {
            config.native(id);
            return;
        }
        const auto &d = B::descriptors[id];
        Value value;
        value.native = false;
        switch (shapeOf(id)) {
        case Shape::Switch: value.number = int(rng.below(2)); break;
        case Shape::Choice: value.number = int(rng.below(uint32_t(std::max<size_t>(1, choiceValues(id).size())))); break;
        case Shape::Count:
        case Shape::Number: {
            const int span = d.maximum - d.minimum;
            switch (rng.below(6)) {
            case 0: value.number = d.minimum; break;
            case 1: value.number = d.maximum; break;
            case 2: value.number = d.minimum + std::min(span, 1); break;
            case 3: value.number = d.maximum - std::min(span, 1); break;
            default: value.number = d.minimum + int(rng.below(uint32_t(span + 1))); break;
            }
            break;
        }
        case Shape::Set:
        case Shape::OrderedList: {
            std::vector<int> pool = allowedItems(id);
            for (size_t i = pool.size(); i > 1; --i) std::swap(pool[i - 1], pool[rng.below(uint32_t(i))]);
            size_t count = pool.empty() ? 0 : rng.below(uint32_t(pool.size() + 1));
            if (rng.chance(15)) count = pool.size();
            count = std::min<size_t>(count, listCapacity(id));
            if (count == 0 && !listMayBeEmpty(id) && !pool.empty()) count = 1;
            value.items.assign(pool.begin(), pool.begin() + ptrdiff_t(count));
            break;
        }
        }
        if (!config.set(id, value)) config.native(id); // a value the game's reader refuses is not a configuration
    }

    void randomConfiguration(Config &config, Rng &rng) {
        for (int i = 0; i < B::Count; ++i)
            if (playerSetting(EntryId(i))) randomValue(config, EntryId(i), rng);
    }

    std::vector<int> baseCreatures() {
        std::vector<int> types;
        for (const auto &c : B::creatureNames)
            if (c.type < 32 || c.type > 44) types.push_back(c.type); // every type but the elite forms
        return types;
    }

    // Known contradictions to plant over a random background. One plant of a family at a time; `expected` must be
    // reported whatever the other settings say, `absentAfter` removes the trigger again.
    struct Plant {
        const char *family;
        const char *expected;
        std::function<void(Config &)> apply, remove;
    };

    std::vector<Plant> plants() {
        const EntryId temple = entry("rooms.size", "temple"), treasury = entry("rooms.size", "treasury");
        const auto blockedOrder = [=](Config &c, bool recovery) {
            c.number(B::ConStorageRecovery, recovery ? 1 : 0);
            c.number(B::ConInitialTilesPercent, 100);
            c.number(temple, 25);
            c.number(treasury, 16);
            c.items(B::PriOrder, {room("temple"), room("treasury"), room("lair")});
        };
        return {
            {"call_after", "call_to_arms.removed_at_once", [](Config &c) { c.number(B::RemoveCallToArmsAfter, 0); },
             [](Config &c) { c.number(B::RemoveCallToArmsAfter, 240); }},
            {"call_range", "call_to_arms.no_range",
             [](Config &c) { c.number(B::RemoveCallToArmsRange, 0); c.number(B::RemoveCallToArmsEnemy, 1); },
             [](Config &c) { c.number(B::RemoveCallToArmsRange, 5); }},
            {"hand", "army.hand_attack_ends_at_once",
             [](Config &c) { c.number(B::ArmyEnabled, 1); c.number(B::ArmyWithoutCall, 1); c.number(B::ArmyCallHoldTicks, 0); },
             [](Config &c) { c.number(B::ArmyCallHoldTicks, 2400); }},
            {"levels", "attack.level_above_training",
             [](Config &c) { c.number(B::AttackMinimumCreatureLevel, 7); c.number(B::TrnTrainToLevel, 5); },
             [](Config &c) { c.number(B::AttackMinimumCreatureLevel, 3); c.number(B::TrnTrainToLevel, 8); c.native(B::ArmyMinimumLevel); }},
            {"levels", "attack.level_above_training",
             [](Config &c) { c.number(B::AttackMinimumCreatureLevel, 10); c.native(B::TrnTrainToLevel); },
             [](Config &c) { c.number(B::AttackMinimumCreatureLevel, 8); c.native(B::TrnTrainToLevel); c.native(B::ArmyMinimumLevel); }},
            {"creatures", "creatures.all_removed", [](Config &c) { c.items(B::ExpelAlways, baseCreatures()); },
             [](Config &c) { c.items(B::ExpelAlways, {creature("firefly")}); c.native(entry("creatures.expel.maximum", "warlock")); }},
            {"creatures", "creatures.researchers_removed",
             [](Config &c) {
                 c.items(B::ExpelAlways, {creature("warlock"), creature("vampire"), creature("dark_angel"),
                                          creature("elite_warlock"), creature("elite_vampire"), creature("elite_dark_angel")});
                 c.number(entry("creatures.expel.maximum", "maiden_of_the_nest"), 1);
             },
             [](Config &c) { c.items(B::ExpelAlways, {creature("firefly")}); c.native(entry("creatures.expel.maximum", "warlock")); }},
            {"imps", "imps.never_created", [](Config &c) { c.number(B::MaxImps, 0); }, [](Config &c) { c.number(B::MaxImps, 15); }},
            {"order", "order.blocked", [=](Config &c) { blockedOrder(c, false); },
             [=](Config &c) { c.number(B::ConInitialTilesPercent, 1); c.items(B::PriOrder, {room("treasury")}); }},
            {"order", "order.treasury_first", [=](Config &c) { blockedOrder(c, true); },
             [=](Config &c) { c.number(B::ConInitialTilesPercent, 1); c.items(B::PriOrder, {room("treasury")}); }},
            {"order", "attack.waits_for_blocked_room",
             [=](Config &c) { blockedOrder(c, false); c.number(B::AttackAfterAllRooms, 1); },
             [=](Config &c) { c.number(B::AttackAfterAllRooms, 0); }},
            {"order", "order.treasury_not_first",
             [](Config &c) { c.number(B::HsRooms, 0); c.items(B::PriOrder, {room("lair"), room("treasury")}); },
             [](Config &c) { c.items(B::PriOrder, {room("treasury"), room("lair")}); }},
            {"order", "portals.stage_room_blocked",
             [=](Config &c) {
                 blockedOrder(c, false);
                 c.items(B::PriOrder, {room("treasury"), room("lair")});
                 c.number(B::ExpStagedPortals, 1);
                 c.items(B::ExpObjectives, {1});
                 c.items(B::ExpStage1All, {room("lair"), room("temple")});
             },
             [](Config &c) { c.number(B::ExpStagedPortals, 0); }},
        };
    }

    // -----------------------------------------------------------------------------------------------------------------
    void targetedCases(const std::string &normal, const std::string &myKeeper) {
        // Pure arithmetic.
        check(consistency::startFunds(13, 25, 100) == 75000 && consistency::startFunds(13, 25, 50) == 39000 &&
              consistency::startFunds(1, 16, 100) == 3200 && consistency::startFunds(1, 25, 1) == 200 &&
              consistency::startFunds(3, 25, 100) == 0, "the starting funds are the price test's (whole room, share, one tile at least)");
        check(consistency::heartStore == 16000, "the Heart stores 16,000 gold");

        // The original keeper with every setting native: no finding but the Temple switch.
        {
            Config c(myKeeper);
            const auto findings = c.findings();
            check(codes(findings).empty(), "My Keeper, all original: no finding (" + codes(findings) + ")");
            check(has(findings, "temple.off"), "My Keeper: the Temple's own note that sacrifices are off stays");
            const auto order = consistency::effectiveRoomOrder(c.values);
            check(!order.empty() && order.front() == 1 && std::find(order.begin(), order.end(), 9) == order.end(),
                  "the original order begins with the Treasury and has no Guard Room");
        }
        // The plain case: a Temple before the Treasury, the original selection.
        {
            Config c(myKeeper);
            c.items(B::PriOrder, {room("temple"), room("treasury")});
            auto findings = c.findings();
            const Finding *blocked = find(findings, "order.blocked");
            check(blocked && blocked->severity == Severity::Contradiction && blocked->group == settingInfo(B::PriOrder).group &&
                  blocked->text.find("75,000") != std::string::npos && blocked->text.find("16,000") != std::string::npos,
                  "a Temple before the Treasury stops the original order: 75,000 against the Heart's 16,000");
            check(has(findings, "order.treasury_not_first"), "and the Treasury reminder is shown");
            check(find(findings, "order.treasury_not_first")->text.rfind("The Treasury is not first in the building order.", 0) == 0,
                  "the reminder has its text");
            {
                Config own = c; // both switches are needed for a strategy of its own
                own.number(B::HsRooms, 1);
                own.number(B::HsEnabled, 0);
                check(has(own.findings(), "order.treasury_not_first"), "the reminder stays while Hard's strategy is off");
                own.number(B::HsEnabled, 1);
                check(!has(own.findings(), "order.treasury_not_first"), "no reminder where Hard's strategy orders the rooms");
            }
            // The corrections the warning names remove it.
            Config smaller = c;
            smaller.number(B::ConInitialTilesPercent, 20); // 5 tiles: 15,000
            check(!has(smaller.findings(), "order.blocked"), "a lower share of the price removes the conflict");
            Config sized = c;
            sized.number(entry("rooms.size", "temple"), 9);
            sized.number(B::ConInitialTilesPercent, 50); // 5 tiles: 15,000
            check(!has(sized.findings(), "order.blocked"), "a smaller Temple removes the conflict");
            Config moved = c;
            moved.items(B::PriOrder, {room("treasury"), room("temple")});
            check(codes(moved.findings()).empty(), "the Treasury first removes conflict and reminder (25 tiles store 91,000)");
            // The recovery: the Treasury first, and a note instead of a conflict.
            Config recovered = c;
            recovered.number(B::ConStorageRecovery, 1);
            findings = recovered.findings();
            check(!has(findings, "order.blocked") && has(findings, "order.treasury_first") &&
                  find(findings, "order.treasury_first")->severity == Severity::Note,
                  "with the recovery the keeper builds the Treasury first: a note, no conflict");
            // An order that leaves the Treasury out is completed with the remaining rooms of the original order (the
            // game does the same), so the Treasury is still there for the recovery to build first.
            Config none = recovered;
            none.items(B::PriOrder, {room("temple"), room("lair")});
            findings = none.findings();
            check(has(findings, "order.treasury_first") && !has(findings, "order.passed_over") && !has(findings, "order.blocked"),
                  "an order that does not name the Treasury: it is still built first (" + codes(findings, false, true) + ")");
        }
        // A room the keeper can store the funds of but cannot pay yet is no finding: 3,200 for a Treasury, 3,000 at the start.
        {
            Config c(myKeeper);
            c.number(entry("rooms.size", "treasury"), 16);
            c.number(entry("rooms.size", "temple"), 16); // 48,000 of the 64,000 the Heart and this Treasury store
            check(codes(c.findings()).empty(), "a Treasury above the starting gold but below the Heart's store: no finding (" +
                                                   codes(c.findings()) + ")");
            c.number(entry("rooms.size", "treasury"), 25); // 5,000 against 3,000 at the start
            check(codes(c.findings()).empty(), "nor a 25-tile Treasury");
        }
        // The store after the Treasury: 16 tiles store 64,000, a 25-tile Temple needs 75,000.
        {
            Config c(myKeeper);
            c.number(entry("rooms.size", "treasury"), 16);
            c.number(entry("rooms.size", "temple"), 25);
            check(has(c.findings(), "order.blocked"), "the original selection stops at a Temple above the Heart and the Treasury");
            c.number(B::ConStorageRecovery, 1);
            auto findings = c.findings();
            check(has(findings, "order.treasury_grows") && !has(findings, "order.passed_over") &&
                  find(findings, "order.treasury_grows")->severity == Severity::Note &&
                  find(findings, "order.treasury_grows")->text.find("4 tiles") != std::string::npos && codes(findings).empty(),
                  "with the recovery: four more Treasury tiles, a note and no warning");
            // The creatures' expansion requests are another mechanism: they change nothing here.
            c.items(B::PriAllowedExpansionRequests, {room("lair")});
            findings = c.findings();
            check(has(findings, "order.treasury_grows") && codes(findings).empty(),
                  "the Treasury is enlarged whatever the expansion requests list");
            c.number(B::AttackAfterAllRooms, 1);
            check(!has(c.findings(), "attack.waits_for_blocked_room"), "attacks that wait for all rooms are not held by it");
            c.number(B::ConStorageRecovery, 0);
            check(has(c.findings(), "attack.waits_for_blocked_room"), "without the recovery they never come");
            c.number(B::ConStorageRecovery, 1);
            c.number(entry("rooms.size", "treasury"), 20); // 16,000 + 60,000
            check(codes(c.findings(), false, true).empty(), "a Treasury of 20 tiles stores the Temple's funds: not even a note");
        }
        // A Treasury above the Heart's store.
        {
            Config c(myKeeper);
            c.number(entry("rooms.size", "treasury"), 100); // 20,000
            check(has(c.findings(), "order.treasury_blocked"), "a 100-tile Treasury at the whole price is above the Heart's store");
            c.number(B::ConStorageRecovery, 1);
            const auto findings = c.findings();
            check(has(findings, "order.treasury_smaller") && !has(findings, "order.treasury_blocked") &&
                  find(findings, "order.treasury_smaller")->severity == Severity::Note &&
                      find(findings, "order.treasury_smaller")->text.find("80-tile Treasury") != std::string::npos,
                  "with the recovery it is started with the 80 tiles the Heart pays for");
        }
        // Levels.
        {
            Config c(myKeeper);
            check(!has(c.findings(), "attack.level_above_training"), "the original attack level is the training level");
            c.number(B::AttackMinimumCreatureLevel, 6);
            c.number(B::TrnTrainToLevel, 4);
            check(has(c.findings(), "attack.level_above_training"), "attack level 6 with training to 4");
            c.number(B::TrnTrainToLevel, 6);
            check(!has(c.findings(), "attack.level_above_training"), "training to the attack level");
            c.number(B::AttackMinimumCreatureLevel, 4);
            c.number(B::TrnTrainToLevel, 1);
            check(!has(c.findings(), "attack.level_above_training"), "level 4 is reached in the Training Room whatever the target");
            c.number(B::AttackMinimumCreatureLevel, 9);
            c.native(B::TrnTrainToLevel);
            check(has(c.findings(), "attack.level_above_training"), "no room trains to level 9");
            c.number(B::AttackMinimumCreatureLevel, 3);
            c.number(B::TrnTrainToLevel, 5);
            c.number(B::ArmyEnabled, 1);
            c.number(B::ArmyMinimumLevel, 7);
            check(has(c.findings(), "army.level_above_training"), "an army level above the training level");
            c.number(B::ArmyEnabled, 0);
            check(!has(c.findings(), "army.level_above_training"), "not while the army by hand is off");
        }
        // Creatures.
        {
            Config c(myKeeper);
            c.items(B::ExpelAlways, {creature("firefly"), creature("goblin")});
            check(codes(c.findings()).empty(), "two unwanted types: a choice, no finding");
            c.items(B::ExpelAlways, {creature("warlock"), creature("vampire"), creature("dark_angel"), creature("elite_warlock"),
                                     creature("elite_vampire"), creature("elite_dark_angel"), creature("maiden_of_the_nest")});
            check(has(c.findings(), "creatures.researchers_removed"), "every researcher always removed");
            c.items(B::ExpelAlways, {creature("vampire"), creature("dark_angel"), creature("elite_warlock"),
                                     creature("elite_vampire"), creature("elite_dark_angel"), creature("maiden_of_the_nest")});
            check(!has(c.findings(), "creatures.researchers_removed"), "Warlocks stay: no finding");
            c.number(entry("creatures.expel.maximum", "warlock"), 1);
            check(has(c.findings(), "creatures.researchers_removed"), "at most one Warlock and no other researcher");
            c.number(entry("creatures.expel.maximum", "warlock"), 2);
            check(!has(c.findings(), "creatures.researchers_removed"), "two Warlocks are enough");
            c.items(B::ExpelAlways, baseCreatures());
            const auto findings = c.findings();
            check(has(findings, "creatures.all_removed") && !has(findings, "creatures.researchers_removed"),
                  "every creature type removed: one finding");
        }
        // Call to Arms, the army by hand, Imps.
        {
            Config c(myKeeper);
            c.number(B::RemoveCallToArmsAfter, 0);
            check(has(c.findings(), "call_to_arms.removed_at_once"), "a Call to Arms removed at once");
            c.number(B::RemoveCallToArmsAfter, 1);
            check(!has(c.findings(), "call_to_arms.removed_at_once"), "any time above 0 is the player's choice");
            c.number(B::RemoveCallToArmsRange, 0);
            check(has(c.findings(), "call_to_arms.no_range"), "range 0 with the original enemy count");
            c.number(B::RemoveCallToArmsEnemy, 0);
            check(!has(c.findings(), "call_to_arms.no_range"), "range 0 without an enemy count removes nothing");
            c.number(B::ArmyCallHoldTicks, 0);
            check(!has(c.findings(), "army.hand_attack_ends_at_once"), "the hold time matters only for the army by hand");
            c.number(B::ArmyEnabled, 0);
            c.number(B::ArmyWithoutCall, 1);
            check(!has(c.findings(), "army.hand_attack_ends_at_once"), "nor while the army by hand is switched off");
            c.number(B::ArmyEnabled, 1);
            check(has(c.findings(), "army.hand_attack_ends_at_once"), "an attack by hand that ends at once");
            c.number(B::ArmyWithoutCall, 0);
            check(!has(c.findings(), "army.hand_attack_ends_at_once"), "not when the army always waits for the spell");
            c.number(B::ArmyWithoutCall, 1);
            c.number(B::MaxImps, 0);
            const Finding *imps = find(c.findings(), "imps.never_created");
            check(imps && imps->severity == Severity::Advisory, "no Imps are created: a possible problem");
            c.number(B::MaxImps, 1);
            check(!has(c.findings(), "imps.never_created"), "one Imp is a choice");
        }
        // Staged Portals.
        {
            Config c(normal);
            c.number(B::ConStorageRecovery, 0);
            // A 16-tile Treasury (64,000 with the Heart) and a 25-tile Temple at its whole price (75,000).
            c.number(entry("rooms.size", "treasury"), 16);
            c.number(entry("rooms.size", "temple"), 25);
            c.number(B::ConInitialTilesPercent, 100);
            c.items(B::ExpStage1All, {room("lair"), room("temple")});
            if (consistency::effective(c.values, B::ExpStagedPortals).number != 0 &&
                consistency::effective(c.values, B::ExpObjectives).valid) {
                check(has(c.findings(), "portals.stage_room_blocked"), "a stage that needs a room above the store");
                c.number(B::ExpStagedPortals, 0);
                check(!has(c.findings(), "portals.stage_room_blocked"), "not without staged Portals");
            }
        }
        // The Temple warnings, as the launcher has always shown them.
        {
            Config c(myKeeper);
            c.number(B::SacEnabled, 1);
            check(!has(c.findings(), "temple.off"), "sacrifices on: no note");
            const EntryId warlock = entry("creatures.sacrifice.recipes", "warlock"); // two Trolls give a Warlock
            c.number(warlock, 1);
            auto findings = c.findings();
            unsigned never = 0;
            for (const auto &f : findings) never += f.code == "temple.never_surplus";
            check(never == 1 && find(findings, "temple.never_surplus")->item >= 0, "an ingredient that is never unwanted: once per type");
            c.items(B::SacAlways, {creature("troll"), creature("warlock")});
            findings = c.findings();
            check(!has(findings, "temple.never_surplus") && has(findings, "temple.reward_surplus"),
                  "an unwanted ingredient completes it; an unwanted reward is named");
            c.items(B::SacAlways, {creature("troll")});
            check(codes(c.findings(), true).empty(), "a wanted reward: no warning");
            // 0.9.8, the modes. Exchange only: an ingredient that completes its recipe, never unwanted.
            c.items(B::SacAlways, {});
            c.items(B::SacExchangeOnly, {creature("troll")});
            check(codes(c.findings(), true).empty(), "an Exchange only ingredient: the recipe can be completed");
            c.items(B::SacExchangeOnly, {creature("troll"), creature("vampire")});
            findings = c.findings();
            check(has(findings, "temple.exchange_unused") && find(findings, "temple.exchange_unused")->item < 0 &&
                      !has(findings, "temple.never_surplus"),
                  "an Exchange only type no enabled recipe uses is named: it is simply kept");
            c.number(B::SacEnabled, 0);
            check(!has(c.findings(), "temple.exchange_unused"), "not while sacrifices are off");
            c.number(B::SacEnabled, 1);
            // A recipe with a spell: a removed ingredient is offered whether or not the spell can be.
            c.items(B::SacExchangeOnly, {creature("troll")});
            const EntryId knight = entry("creatures.sacrifice.recipes", "knight"); // Black Knight + Turncoat
            c.number(knight, 1);
            check(has(c.findings(), "temple.never_surplus") && !has(c.findings(), "temple.spell_remove"),
                  "a kept Black Knight: the recipe cannot be completed, and nothing is lost");
            c.items(B::SacAlways, {creature("black_knight")});
            findings = c.findings();
            check(has(findings, "temple.spell_remove") && !has(findings, "temple.never_surplus"),
                  "a removed Black Knight is offered without the spell: named");
            c.number(entry("creatures.sacrifice.maximum", "black_knight"), 3);
            c.items(B::SacAlways, {});
            check(has(c.findings(), "temple.spell_remove"), "so are the Black Knights above a maximum");
            c.items(B::SacExchangeOnly, {creature("troll"), creature("black_knight")});
            check(codes(c.findings(), true) == "temple.hero_reward ",
                  "Exchange only waits for the spell: only the hero note is left");
            // The exchange list wins over the always list.
            c.items(B::SacAlways, {creature("black_knight")});
            check(!has(c.findings(), "temple.spell_remove") && !has(c.findings(), "temple.reward_surplus"),
                  "a type in both lists is Exchange only");
        }
    }

    // Unusual, slow or weak keepers that still work: none of these is a broken configuration, and none is reported.
    // The checks warn about a keeper that stops, never about one that plays badly.
    void unconventionalCases(const std::string &normal, const std::string &easy, const std::string &myKeeper) {
        struct Case {
            const char *what;
            std::function<void(Config &)> apply;
        };
        const Case cases[] = {
            {"the smallest rooms everywhere", [](Config &c) {
                 for (const char *name : {"treasury", "lair", "hatchery", "library", "training_room", "workshop", "prison",
                                          "torture_chamber", "temple", "graveyard", "casino", "combat_pit"})
                     c.number(entry("rooms.size", name), 9);
             }},
            {"a dungeon of three rooms", [](Config &c) { c.items(B::PriOrder, {room("treasury"), room("lair"), room("hatchery")}); }},
            {"no training at all", [](Config &c) { c.number(B::TrnTrainToLevel, 1); c.number(B::AttackMinimumCreatureLevel, 1); }},
            {"an attack with one creature of level 1", [](Config &c) {
                 c.number(B::AttackMinimumCreatures, 0);
                 c.number(B::AttackMinimumCreatureLevel, 1);
             }},
            {"an attack only with a large, fully trained army", [](Config &c) {
                 c.number(B::AttackMinimumCreatureLevel, 8);
                 c.number(B::TrnTrainToLevel, 8);
             }},
            {"one Imp", [](Config &c) { c.number(B::MaxImps, 1); }},
            {"most creature types sent away", [](Config &c) {
                 c.items(B::ExpelAlways, {creature("firefly"), creature("goblin"), creature("troll"), creature("skeleton"),
                                          creature("salamander"), creature("rogue"), creature("bile_demon"), creature("dark_elf")});
             }},
            {"one of each researcher", [](Config &c) {
                 c.number(entry("creatures.expel.maximum", "warlock"), 1);
                 c.number(entry("creatures.expel.maximum", "vampire"), 1);
             }},
            {"a short Call to Arms", [](Config &c) { c.number(B::RemoveCallToArmsAfter, 1); c.number(B::RemoveCallToArmsRange, 1); }},
            {"the smallest share of a room's price", [](Config &c) { c.number(B::ConInitialTilesPercent, 1); }},
            {"rooms of 100 tiles started with a tenth of their price", [](Config &c) {
                 c.number(B::ConInitialTilesPercent, 10);
                 for (const char *name : {"treasury", "lair", "hatchery", "library", "training_room", "temple"})
                     c.number(entry("rooms.size", name), 100);
             }},
            {"the Treasury first, the most expensive rooms next", [](Config &c) {
                 c.items(B::PriOrder, {room("treasury"), room("temple"), room("graveyard"), room("torture_chamber")});
             }},
            {"no automatic recovery, the original order", [](Config &c) { c.number(B::ConStorageRecovery, 0); c.native(B::PriOrder);
                 c.native(entry("rooms.size", "treasury")); c.native(entry("rooms.size", "temple")); }},
        };
        const std::pair<const char *, const std::string *> bases[] = {{"My Keeper", &myKeeper}, {"AAO - Easy", &easy}};
        for (const auto &[profile, bytes] : bases)
            for (const auto &item : cases) {
                Config c(*bytes);
                item.apply(c);
                const auto findings = c.findings();
                check(codes(findings).empty(), std::string(profile) + ", " + item.what + ": no warning (" + codes(findings) + ")");
                invariants(c, std::string(profile) + ", " + item.what, true);
            }
        (void)normal;
    }

    void suppliedProfiles(const std::string &folder, const std::vector<std::pair<std::string, std::string>> &files) {
        for (const auto &[name, bytes] : files) {
            Config c(bytes);
            invariants(c, name, true);
            compareWithOracle(c, name);
            compareTemple(c, name);
            const auto findings = c.findings();
            std::printf("%s: %s\n", name.c_str(), codes(findings).empty() ? "no warning" : codes(findings).c_str());
            for (const auto &f : findings)
                if (!consistency::templeFinding(f))
                    std::printf("    [%s] %s\n", f.severity == Severity::Contradiction ? "conflict"
                                                    : f.severity == Severity::Note ? "note" : "possible", f.text.c_str());
            // No supplied profile shows a warning.
            check(codes(findings).empty(), name + ": no warning (" + codes(findings) + ")");
            // No supplied profile shows a note either. 0.9.8: the supplied AAO - Normal builds a 25-tile Treasury
            // (91,000 with the Heart) and pays 80 percent of a 25-tile Temple at its start (60,000), so the storage
            // recovery has nothing to do (0.9.7.1: a 16-tile Treasury and the whole price, told as a note).
            check(codes(findings, false, true).empty(), name + ": no note (" + codes(findings, false, true) + ")");
        }
        (void)folder;
    }

    void fuzz(const std::string &base, unsigned cases, uint64_t seed) {
        const std::vector<Plant> all = plants();
        Rng rng{seed};
        unsigned planted = 0, removed = 0, quiet = 0, conflicts = 0;
        for (unsigned index = 0; index < cases; ++index) {
            Config c(base);
            randomConfiguration(c, rng);
            const std::string where = "fuzz case " + std::to_string(index);
            invariants(c, where);
            compareWithOracle(c, where);
            compareTemple(c, where);
            quiet += codes(c.findings()).empty();
            // One to four contradictions of different families over this background.
            std::vector<const Plant *> chosen;
            std::set<std::string> families;
            const unsigned wanted = 1 + rng.below(4);
            for (unsigned tries = 0; tries < 12 && chosen.size() < wanted; ++tries) {
                const Plant &plant = all[rng.below(uint32_t(all.size()))];
                if (!families.insert(plant.family).second) continue;
                chosen.push_back(&plant);
            }
            Config with = c;
            for (const Plant *plant : chosen) plant->apply(with);
            auto findings = with.findings();
            for (const Plant *plant : chosen) {
                ++planted;
                check(has(findings, plant->expected), where + ": planted " + plant->expected + " is reported among " + codes(findings));
            }
            invariants(with, where + " with plants", index % 16 == 0);
            compareWithOracle(with, where + " with plants");
            for (const auto &f : findings) conflicts += f.severity == Severity::Contradiction;
            // The triggers removed again: the findings are gone.
            for (const Plant *plant : chosen) {
                Config without = with;
                plant->remove(without);
                ++removed;
                check(!has(without.findings(), plant->expected), where + ": " + plant->expected + " is gone when its trigger is removed");
            }
        }
        std::printf("fuzz: %u random configurations (%u without any finding), %u planted contradictions, %u removals, %u conflicts reported\n",
                    cases, quiet, planted, removed, conflicts);
    }
}

int main(int argc, char **argv) {
    if (argc < 2) {
        std::printf("usage: aaocm_consistency_tests <config folder> [cases] [seed] [part]\n");
        return 2;
    }
    const std::string folder = argv[1];
    const unsigned cases = argc > 2 ? unsigned(std::strtoul(argv[2], nullptr, 10)) : 400;
    const uint64_t seed = argc > 3 ? std::strtoull(argv[3], nullptr, 10) : 20261222;
    const std::string part = argc > 4 ? argv[4] : "";
    const char *names[] = {"AAO_Behavior_Normal.toml", "AAO_Behavior_Easy.toml", "AAO_Behavior_MyKeeper.toml", "AAO_Behavior_Hard.toml",
                           "AAO_Behavior.native-equivalent.toml"};
    std::vector<std::pair<std::string, std::string>> files;
    for (const char *name : names) {
        bool ok = false;
        std::string bytes = readFile(folder + "\\" + name, ok);
        if (!ok || bytes.empty()) {
            std::printf("cannot read %s\\%s\n", folder.c_str(), name);
            return 2;
        }
        files.emplace_back(name, std::move(bytes));
    }
    if (!part.empty() && part != "cases" && std::find(std::begin(names), std::end(names), part) == std::end(names)) {
        std::printf("no such part: %s\n", part.c_str());
        return 2;
    }
    if (part.empty() || part == "cases") {
        targetedCases(files[0].second, files[2].second);
        unconventionalCases(files[0].second, files[1].second, files[2].second);
        suppliedProfiles(folder, files);
    }
    for (const auto &[name, bytes] : files)
        if (part.empty() || part == name) fuzz(bytes, cases, seed + std::hash<std::string>{}(name) % 1000);
    // The texts: every key the checks ask for exists.
    for (const auto &key : lang::missingKeys()) check(false, "a text is missing: " + key);
    // The supplied files were only read.
    for (const auto &[name, bytes] : files) {
        bool ok = false;
        check(readFile(folder + "\\" + name, ok) == bytes && ok, std::string(name) + " is unchanged on disk");
    }
    std::printf("%d checks, %d failed\n", checks, failures);
    return failures ? 1 : 0;
}

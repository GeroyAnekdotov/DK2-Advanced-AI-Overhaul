// Created and maintained by GeroyAnekdotov.
// Copyright (c) 2026 GeroyAnekdotov.
#pragma once

// The catalogue of the settings for programs: every entry of the schema (behavior_config.h) with its type, the values it
// takes, what "native" stands for, what it needs (setting_requirements.h) and whether it is a strategic choice or a
// protected one. aao_config_check.exe --catalogue prints it as JSON; nothing in the game reads this header.
//
// Nothing here repeats the schema: a new entry is in the catalogue as soon as it is in the table. Only what the schema does
// not say is written down here: which entries are protected and why, and which are still experimental.

#include "setting_requirements.h"

#include <string>
#include <string_view>

namespace aao::behavior::catalogue {
    inline std::string keyOf(Id id) { return std::string(descriptors[id].section) + "." + descriptors[id].key; }

    enum class Class : uint8_t { Strategy, Tuning, Advantage, Reconstruction, FunctionSwitch };
    constexpr const char *classNames[] = {"strategy", "tuning", "advantage", "reconstruction", "function_switch"};

    // Entries that correct a defect or keep the keeper from a standstill. Turning one off brings the defect back; it
    // is no other strategy.
    constexpr Id safetyEntries[] = {EcoCapacityRequestGoldUntag, EcoRemarkInfiniteGold, AtkFailedRouteRefund,
        AtkResumeFirstTunnel, DefCallToArmsConfirmTicks, DefResponseFix, DefBlockingResponseFix, DevPlannedGround,
        DevWorkingPositions, DevDropInSight, ArmyDropInSight, PlcHeartCentred, PlcValidatePlots, PlcClearOwnDevices,
        ConStorageRecovery, RtPlanner, UpRestoreAccess, UpRebuildIsolated, TickSparringIsNoFight};
    // Parts the strategies of today are tried with, whose effect in matches is not established.
    constexpr std::string_view experimentalSections[] = {"scheduler", "creatures.imp_logistics", "attack.force", "rooms.narrow",
        "creatures.elite", "hard_strategy"};
    constexpr Id experimentalEntries[] = {ConStartTiles, EcoRouteWidth, TrReturnHealthPercent, TrRedropTicks};

    inline bool within(std::string_view section, std::string_view parent) {
        return section.substr(0, parent.size()) == parent && (section.size() == parent.size() || section[parent.size()] == '.');
    }
    inline bool ends(std::string_view text, std::string_view tail) {
        return text.size() >= tail.size() && text.substr(text.size() - tail.size()) == tail;
    }

    inline Class classOf(const Descriptor &entry) {
        const std::string_view section = entry.section, key = entry.key;
        if (entry.kind == Kind::Reconstruction) return Class::Reconstruction;
        if (section == "advantages" || entry.id == ConFreeRoomTiles) return Class::Advantage;
        if (section == "functions") return Class::FunctionSwitch;
        if (entry.kind == Kind::Correction || entry.kind == Kind::CorrectionTicks || entry.kind == Kind::Tick) return Class::Tuning;
        for (const Id id : safetyEntries)
            if (id == entry.id) return Class::Tuning;
        return ends(key, "check_interval_ticks") ? Class::Tuning : Class::Strategy;
    }
    // Why an entry is not one to vary for a stronger keeper; null for one that is.
    inline const char *protectedBecause(const Descriptor &entry) {
        switch (classOf(entry)) {
            case Class::Reconstruction: return "engine: which implementation of the original function runs; most rules need the reconstruction";
            case Class::Advantage: return "fairness: an advantage no human keeper has";
            case Class::FunctionSwitch:
                return entry.id == FnSightOfEvil ? nullptr : "engine: turns a part of the original computer player off";
            default: break;
        }
        if (entry.kind == Kind::Correction || entry.kind == Kind::CorrectionTicks) return "safety: the correction of a defect of the original";
        if (entry.id == TaskTimeoutTicks) return "engine: the original's own limit of a task";
        for (const Id id : safetyEntries)
            if (id == entry.id) return "safety: corrects a defect or prevents a standstill";
        return nullptr;
    }
    inline bool experimental(const Descriptor &entry) {
        for (const auto &section : experimentalSections)
            if (within(entry.section, section)) return true;
        for (const Id id : experimentalEntries)
            if (id == entry.id) return true;
        return false;
    }

    // What no setting expresses yet; for the reader of the catalogue, so that it is not looked for.
    struct Missing {
        const char *what, *why;
    };
    constexpr Missing missingControls[] = {
        {"the numbers wanted of each creature type", "only most of a type can be set (creatures.expel.maximum, creatures.sacrifice.maximum); "
            "what arrives follows the rooms (hard_strategy.rooms.recruits, recruit_places)"},
        {"removing or exchanging creatures only while the Portal's limit is reached", "the rules look at the types and their numbers alone"},
        {"the order in which the parts of a tick take their actions", "it is that of the original computer player with the added steps between; "
            "hard_strategy.hand.reserve_percent, scheduler.tiles_per_tick and creatures.imp_logistics.moves_per_tick set the shares"},
        {"the order of the research", "it is the level's own; only which spells come before training and exchanges can be set"},
        {"which tile of a room is paid first and what it leaves in the store", "fixed: the core of the first room and the beds a shut "
            "Portal waits for leave nothing; the primary rooms leave the bridges of the running route and the wages owed; the growth "
            "also leaves what hard_strategy.gold keeps"},
        {"what the strategy knows of the rooms", "fixed rules: the Casino is the Rogues' room, and no Training Room "
            "is built where a Combat Pit can be"},
        {"the times and distances of the army's steps", "shared by every profile and not searched: a retry after 30 ticks, 480 ticks "
            "of patience for a cast, the battle radius of 12 tiles (the engine's), a threat within 8 tiles of the Heart"},
        {"the fixed numbers of the Imp logistics and of prepared ground", "about twenty times and counts beside creatures.imp_logistics "
            "and scheduler.prepare_*: pacing of the work, not strategy"},
        {"the hand's bookkeeping", "an errand is judged 40 ticks after its drop and summed up every 600: records only"},
        {"the patterns of the elite creatures and the price, capacity and furniture of rooms", "the engine's data and rules; no setting "
            "may change them"},
        {"the strength an attack asks for by the kind of its target", "attack.force has one share for every attack; guarded objectives have "
            "their own (hard_strategy.expansion)"},
    };

    // Settings that share one effect, or have a second one: for whoever varies them, so that two values that are one
    // configuration are not played twice and a result is not read as the effect of one setting alone.
    struct Coupled {
        const char *settings, *how;
    };
    constexpr Coupled coupledSettings[] = {
        {"hard_strategy.hand.moves_per_tick, hard_strategy.hand.reserve_percent, profile.actions_per_tick",
            "the hand moves at most moves_per_tick creatures and never uses the actions the reserve keeps "
            "(actions_per_tick * reserve_percent / 100, rounded down): values of moves_per_tick above what is left are one configuration"},
        {"hard_strategy.hand.again_after_ticks, hard_strategy.hand.imp_again_after_ticks, hard_strategy.hand.pause_ticks",
            "again_after_ticks (creatures) and imp_again_after_ticks (Imps) hold the hand's own errands; pause_ticks holds every "
            "other step of the keeper after a drop"},
        {"hard_strategy.hand.pause_ticks, training.return_health_percent, training.redrop_ticks",
            "the sooner return to training acts only while redrop_ticks is shorter than the pause after a drop (pause_ticks, "
            "natively 300): with a pause no longer than redrop_ticks it changes nothing"},
        {"profile.max_imps", "limited to the map's own number; the record BEHAVIOR_IDLE gives the number in force (max_imps)"},
        {"creatures.expel.replenish_ticks", "three effects: the pace of removals; with any value but 0 a creature to be removed "
            "stays a member of the army until its turn; the hold of an exchange under way. With hard_strategy.exchanges.before_training "
            "the pace of exchanges is hard_strategy.exchanges.interval_ticks instead"},
        {"economy.local_treasury.near_heart_distance", "also the longest haul from a gem seam to its Treasury, and the distance "
            "within which a captured Treasury is kept"},
        {"training.combat_pit_first", "also carries two shared corrections: an action is spent only for a fighter that was moved, "
            "and captives are no fighters"},
        {"rooms.priority.order, rooms.size", "under hard_strategy.rooms.enabled the places and first sizes of the strategy's own "
            "rooms, of the Training Room and of the Casino do nothing; the order among the other rooms acts"},
        {"construction.start_tiles, construction.initial_tiles_percent, scheduler.park_rooms, scheduler.tiles_per_tick",
            "under hard_strategy.rooms.enabled they act for the other rooms only: the strategy pays its own rooms tile by tile"},
        {"hard_strategy.gold.devices_level, hard_strategy.gold.danger_percent, hard_strategy.expansion.strength_only",
            "with strength_only the two change no verdict (replaced_by says so); urgent_percent stands alone for infinite gold "
            "of a keeper without other gold"},
        {"attack.army.call_removal_after, attack.army.call_removal_enemy, attack.army.call_removal_range, attack.army.call_removal_own",
            "the removal conditions of the army's own call in an offensive; left native, each is the value of its [defence] "
            "remove_call_to_arms_* entry, which every other call (the defence's, a stand at home) keeps in any case. "
            "defence.call_to_arms_removal_confirm_ticks is shared by all calls: it repeats a removal that was lost and is no condition"},
        {"attack.army.banner_place_limit_ticks, attack.army.recast_delay_ticks, attack.army.offensive_limit_ticks, "
            "attack.army.call_to_arms_hold_ticks, attack.army.hold_from_progress",
            "four clocks, none of which restarts another: the stay of a banner at one place, the time without a banner after a "
            "move, the whole offensive from the start of its fight, and the hold of the call (from the cast, or from the last "
            "gain with hold_from_progress). While the army has no banner it goes by hand, so an offensive can end during a "
            "recast delay: by call_to_arms_hold_ticks (unless hard_strategy.offence.hand_goes_on) or by contact_limit_ticks"},
        {"attack.army.advance_superiority_percent, attack.army.banner_place_limit_ticks",
            "superiority moves a banner only where no door, trap or Heart of the attacked keeper stands at it; the place "
            "limit moves it whatever stands there, and casts it again at the same place when the frontline has not moved"},
        {"attack.army.banner_place_limit_ticks, attack.army.recast_delay_ticks, attack.army.call_to_arms_hold_ticks",
            "a move by the place limit is no gain and restarts no hold: N moves without a gain need a hold longer than "
            "N x (banner_place_limit_ticks + recast_delay_ticks), or the offensive ends by its hold while it goes by hand"},
        {"expansion.gold_route_yields, economy.failed_gold_route_handling",
            "a route to gold gives its turn away only with the corrected handling of failed gold routes; without it the "
            "switch does nothing"},
        {"hard_strategy.imps.route_takes_miners, hard_strategy.imps.route_imps, hard_strategy.imps.portal_route_imps",
            "route_takes_miners says where a route's crew may be taken from; without a crew (both numbers native) it does nothing"},
        {"attack.army.banner_place_limit_ticks, attack.army.banner_move_wait_ticks, attack.army.recast_delay_ticks, "
            "attack.army.advance_superiority_percent, attack.army.call_removal_enemy, attack.army.call_removal_range, "
            "attack.army.call_removal_own, reconstruction.attack_management",
            "all are read by the reconstructed attack management: with reconstruction.attack_management native they do nothing"},
        {"defence.heart_defence_percent, defence.heart_threat_percent, defence.heart_health_percent, attack.army.recast_delay_ticks",
            "while defenders are brought home for the Heart no Call to Arms is cast, the army's, a door breach's or the "
            "defence's; after the enemy is gone the next cast waits recast_delay_ticks. heart_threat_percent and "
            "heart_health_percent only say when the offensive itself ends"},
        {"hard_strategy.offence.recovery_mode, hard_strategy.offence.recovery_limit_ticks, operations.retreat.retreat_hold_ticks",
            "retreat_hold_ticks is the hold after a retreat; recovery_limit_ticks ends the wait for strength after it; "
            "recovery_mode ends the hold itself sooner (dynamic, hybrid). The hold of a door or device that cost a retreat "
            "is not touched by any of the three"},
    };

    class Writer {
    public:
        std::string text;
        void raw(std::string_view piece) { text += piece; }
        void quoted(std::string_view value) {
            text += '"';
            for (const char c : value) {
                if (c == '"' || c == '\\') text += '\\';
                text += c;
            }
            text += '"';
        }
        void number(int value) { text += std::to_string(value); }
        void name(std::string_view key, bool first = false) {
            if (!first) text += ", ";
            quoted(key);
            text += ": ";
        }
    };

    inline bool isList(Kind kind) {
        return kind == Kind::RoomOrder || kind == Kind::ObjectiveList || kind == Kind::RoomSequence || kind == Kind::CreatureList;
    }
    inline bool isSet(Kind kind) { return kind == Kind::RoomList || kind == Kind::SpellList; }
    inline bool isSwitch(Kind kind) {
        return kind == Kind::Switch || kind == Kind::Reconstruction || kind == Kind::Correction || kind == Kind::PolicySwitch ||
            kind == Kind::ProfileSwitch;
    }

    // The names a list or set may hold, in the order of the game's tables.
    inline std::vector<std::string> namesOf(const Descriptor &entry) {
        std::vector<std::string> names;
        if (entry.kind == Kind::CreatureList) {
            const auto add = [&names](const auto &table) {
                for (const auto &creature : table) names.emplace_back(creature.name);
            };
            if (entry.room == 2) add(researcherNames);
            else if (entry.room == 3) add(recruitNames);
            else add(creatureNames);
            if (entry.room == 1) add(heroNames);
            return names;
        }
        const auto add = [&](const auto &table) {
            for (unsigned i = 1; i < std::size(table); ++i)
                if (table[i] && (entry.maximum >> i & 1)) names.emplace_back(table[i]);
        };
        if (entry.kind == Kind::SpellList) add(spellNames);
        else if (entry.kind == Kind::ObjectiveList) add(objectiveNames);
        else add(roomNames);
        return names;
    }

    inline void nameList(Writer &out, const std::vector<std::string> &names) {
        out.raw("[");
        for (size_t i = 0; i < names.size(); ++i) {
            if (i) out.raw(", ");
            out.quoted(names[i]);
        }
        out.raw("]");
    }

    // A value as the file writes it.
    inline void valueOf(Writer &out, const Descriptor &entry, const Setting &setting) {
        std::vector<std::string> names;
        if (isSwitch(entry.kind)) out.raw(setting.value ? "true" : "false");
        else if (entry.kind == Kind::PolicyChoice) out.quoted(choiceNames(choiceTable(entry)).names[setting.value]);
        else if (entry.kind == Kind::PolicyCount && !setting.value) out.quoted("all");
        else if (isSet(entry.kind)) {
            const bool spells = entry.kind == Kind::SpellList;
            for (unsigned i = 1; i < (spells ? std::size(spellNames) : std::size(roomNames)); ++i)
                if (setting.value >> i & 1) names.emplace_back(spells ? spellNames[i] : roomNames[i]);
            nameList(out, names);
        } else if (isList(entry.kind)) {
            for (int i = 0; i < setting.value; ++i) {
                const unsigned item = setting.rooms[size_t(i)];
                const char *const name = entry.kind == Kind::CreatureList ? creatureName(item)
                    : entry.kind == Kind::ObjectiveList ? objectiveNames[item] : roomNames[item];
                if (name) names.emplace_back(name);
            }
            nameList(out, names);
        } else out.number(setting.value);
    }

    // The list the game uses where one of [hard_strategy] is left out (hardTargetOrder, hardRecruits, keepManaFor); null: none.
    // tests/test_setting_catalogue.py compares them with those sources.
    inline const char *usualList(Id id) {
        return id == HsTargetOrder ? R"(["temple", "library", "combat_pit"])"
            : id == HsRecruits ? R"(["black_knight", "warlock", "mistress", "bile_demon", "dark_angel"])"
            : id == HsKeepManaFor ? R"(["knight"])" : nullptr;
    }

    // What "native" stands for: the value, null where the original keeper or the level decides, and native_off where the
    // rule is off.
    inline void nativeOf(Writer &out, const Descriptor &entry) {
        out.name("native");
        bool off = false;
        if (isSwitch(entry.kind)) {
            out.raw(entry.stock ? "true" : "false");
            off = !entry.stock;
        } else if (entry.kind == Kind::PolicyChoice) out.quoted(choiceNames(choiceTable(entry)).names[0]);
        else if (entry.kind == Kind::PolicyCount && !entry.stock) out.quoted("all");
        else if (entry.kind == Kind::RoomList && entry.stock == -1) nameList(out, namesOf(entry));
        else if (const char *const usual = usualList(entry.id)) out.raw(usual);
        else if (isSet(entry.kind) || entry.kind == Kind::RoomSequence || entry.kind == Kind::CreatureList) out.raw("[]");
        else if (isList(entry.kind) || entry.kind == Kind::RoomArea || (entry.kind == Kind::Profile && entry.stock < 0)) out.raw("null");
        else if (entry.stock < entry.minimum) {
            out.raw("null");
            off = true;
        } else out.number(entry.stock);
        if (off) out.raw(", \"native_off\": true");
    }

    inline void wayOf(Writer &out, Id id, int atLeast) {
        const Descriptor &entry = descriptors[id];
        out.raw("{");
        out.name("key", true);
        out.quoted(keyOf(id));
        if (isSwitch(entry.kind)) {
            out.name("value");
            out.raw(atLeast ? "true" : "false");
        } else if (isList(entry.kind) || isSet(entry.kind)) out.raw(", \"not_empty\": true");
        else {
            out.name("above");
            out.number(atLeast - 1);
        }
        out.raw("}");
    }

    inline void needsOf(Writer &out, Id id) {
        out.name("needs");
        out.raw("[");
        bool first = true;
        const Id owner = detailOwner(id);
        bool ownerNamed = owner == Count;
        const auto rows = [&](const std::vector<Rule> &rules) {
            for (const auto &rule : rules) {
                if (rule.setting != id) continue;
                if (!first) out.raw(", ");
                first = false;
                unsigned ways = 0;
                for (const auto &way : rule.ways) ways += unsigned(way.end() - way.first) + 1;
                if (ways > 1) out.raw("{\"any\": [");
                bool firstWay = true;
                for (const auto &way : rule.ways)
                    for (int one = way.first; one <= way.end(); ++one) {
                        if (!firstWay) out.raw(", ");
                        firstWay = false;
                        wayOf(out, Id(one), way.atLeast);
                        ownerNamed |= ways == 1 && Id(one) == owner;
                    }
                if (ways > 1) out.raw("]}");
            }
        };
        rows(requirementRules());
        rows(hardRequirementRules());
        if (!ownerNamed) {
            if (!first) out.raw(", ");
            wayOf(out, owner, 1);
        }
        out.raw("]");
    }

    // The whole catalogue. `file`: a configuration whose values are named beside each entry ("value": null for one it
    // leaves native), or null. The "build" member is filled by the script that puts the catalogue beside a build.
    inline std::string json(const Config *file) {
        Writer out;
        out.raw("{\n\"schema\": 1,\n\"build\": null,\n\"entries\": ");
        out.number(int(Count));
        out.raw(",\n\"ticks_per_second\": 4,\n\"settings\": {\n");
        for (const auto &entry : descriptors) {
            if (entry.id) out.raw(",\n");
            out.quoted(keyOf(entry.id));
            out.raw(": {");
            const bool choice = entry.kind == Kind::PolicyChoice;
            out.name("type", true);
            out.quoted(isSwitch(entry.kind) ? "bool" : choice ? "choice" : isList(entry.kind) ? "list" : isSet(entry.kind) ? "set" : "int");
            if (choice) {
                const ChoiceNames choices = choiceNames(choiceTable(entry));
                std::vector<std::string> names;
                for (unsigned i = 0; i < choices.count; ++i) names.emplace_back(choices.names[i]);
                out.name("options");
                nameList(out, names);
            } else if (isList(entry.kind) || isSet(entry.kind)) {
                const auto names = namesOf(entry);
                out.name("names");
                nameList(out, names);
                if (isList(entry.kind)) {
                    const size_t most = entry.kind == Kind::CreatureList ? listLength : roomOrderLength;
                    out.name("most_items");
                    out.number(int(names.size() < most ? names.size() : most));
                }
                if (entry.kind == Kind::RoomOrder || entry.kind == Kind::ObjectiveList) out.raw(", \"may_be_empty\": false");
            } else if (!isSwitch(entry.kind)) {
                out.name("min");
                out.number(entry.minimum);
                out.name("max");
                out.number(entry.maximum);
                if (entry.kind == Kind::RoomArea) {
                    out.name("safe_max");
                    out.number(areaSafeMaximum);
                }
                if (entry.kind == Kind::PolicyCount) out.raw(", \"also\": [\"all\"]");
            }
            nativeOf(out, entry);
            if (file) {
                const Setting &setting = (*file)[entry.id];
                out.name("value");
                if (setting.set) valueOf(out, entry, setting);
                else out.raw("null");
            }
            needsOf(out, entry.id);
            out.name("replaced_by");
            std::vector<std::string> by;
            for (const auto *const rules : {&replacementRules(), &hardReplacementRules()})
                for (const auto &row : *rules)
                    if (row.replaced == entry.id) by.push_back(keyOf(row.by));
            nameList(out, by);
            out.name("class");
            out.quoted(classNames[unsigned(classOf(entry))]);
            const char *const reason = protectedBecause(entry);
            out.name("protected");
            out.raw(reason ? "true" : "false");
            if (reason) {
                out.name("protected_because");
                out.quoted(reason);
            }
            out.name("scope");
            out.quoted(within(entry.section, "hard_strategy") ? "hard" : "shared");
            out.name("status");
            out.quoted(experimental(entry) ? "experimental" : "active");
            out.raw("}");
        }
        out.raw("\n},\n\"missing_controls\": [");
        for (size_t i = 0; i < std::size(missingControls); ++i) {
            out.raw(i ? ",\n{" : "\n{");
            out.name("what", true);
            out.quoted(missingControls[i].what);
            out.name("why");
            out.quoted(missingControls[i].why);
            out.raw("}");
        }
        out.raw("\n],\n\"coupled\": [");
        for (size_t i = 0; i < std::size(coupledSettings); ++i) {
            out.raw(i ? ",\n{" : "\n{");
            out.name("settings", true);
            out.quoted(coupledSettings[i].settings);
            out.name("how");
            out.quoted(coupledSettings[i].how);
            out.raw("}");
        }
        out.raw("\n]\n}\n");
        return out.text;
    }
}

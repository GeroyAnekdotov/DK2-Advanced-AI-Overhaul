// Created and maintained by GeroyAnekdotov.
// Copyright (c) 2026 GeroyAnekdotov.
#include "value_codec.h"

#include <algorithm>
#include <iterator>

namespace aaocm {
    namespace {
        const behavior::Descriptor &descriptorOf(EntryId id) { return behavior::descriptors[id]; }

        // The quoted names of a one-line array, in order (the reader has accepted the text already).
        std::vector<std::string> quotedNames(std::string_view text) {
            std::vector<std::string> names;
            size_t i = 0;
            while ((i = text.find('"', i)) != std::string_view::npos) {
                const size_t close = text.find('"', i + 1);
                if (close == std::string_view::npos) break;
                names.emplace_back(text.substr(i + 1, close - i - 1));
                i = close + 1;
            }
            return names;
        }

        int itemByName(ItemSpace space, std::string_view name) {
            switch (space) {
            case ItemSpace::Rooms: return int(behavior::roomByName(name));
            case ItemSpace::Objectives: return int(behavior::objectiveByName(name));
            case ItemSpace::Creatures: return int(behavior::creatureByName(name));
            case ItemSpace::CreaturesAndHeroes: return int(behavior::prisonerByName(name));
            case ItemSpace::Spells: return int(behavior::spellByName(name));
            default: return 0;
            }
        }
    }

    Shape shapeOf(EntryId id) {
        switch (descriptorOf(id).kind) {
        case Kind::Switch:
        case Kind::Reconstruction:
        case Kind::Correction:
        case Kind::PolicySwitch:
        case Kind::ProfileSwitch: return Shape::Switch;
        case Kind::PolicyChoice: return Shape::Choice;
        case Kind::PolicyCount: return Shape::Count;
        case Kind::RoomList:
        case Kind::SpellList: return Shape::Set;
        case Kind::RoomOrder:
        case Kind::ObjectiveList:
        case Kind::RoomSequence:
        case Kind::CreatureList: return Shape::OrderedList;
        default: return Shape::Number;
        }
    }

    ItemSpace itemSpace(EntryId id) {
        const auto &d = descriptorOf(id);
        switch (d.kind) {
        case Kind::RoomList:
        case Kind::RoomOrder:
        case Kind::RoomSequence: return ItemSpace::Rooms;
        case Kind::ObjectiveList: return ItemSpace::Objectives;
        // Name table 1: the prisoner lists (creatures and heroes); 2: the researchers, creatures and
        // heroes that can research.
        case Kind::CreatureList: return d.room == 1 || d.room == 2 ? ItemSpace::CreaturesAndHeroes : ItemSpace::Creatures;
        case Kind::SpellList: return ItemSpace::Spells;
        default: return ItemSpace::None;
        }
    }

    bool listMayBeEmpty(EntryId id) {
        const Kind kind = descriptorOf(id).kind;
        return kind != Kind::RoomOrder && kind != Kind::ObjectiveList;
    }

    unsigned listCapacity(EntryId id) {
        return descriptorOf(id).kind == Kind::CreatureList ? behavior::listLength : behavior::roomOrderLength;
    }

    std::vector<int> allowedItems(EntryId id) {
        std::vector<int> items;
        const auto &d = descriptorOf(id);
        // The researcher list offers only the creatures that can research (Creatures.kwd job class 3).
        if (d.kind == Kind::CreatureList && d.room == 2) {
            for (const auto &researcher : behavior::researcherNames) items.push_back(researcher.type);
            return items;
        }
        switch (itemSpace(id)) {
        case ItemSpace::Rooms:
            for (int type = 1; type < int(std::size(behavior::roomNames)); ++type)
                if (behavior::roomNames[type] && ((d.maximum >> type) & 1)) items.push_back(type);
            break;
        case ItemSpace::Objectives:
            for (int type = 1; type < int(std::size(behavior::objectiveNames)); ++type)
                if ((d.maximum >> type) & 1) items.push_back(type);
            break;
        case ItemSpace::Spells:
            for (int type = 1; type < int(std::size(behavior::spellNames)); ++type)
                if (behavior::spellNames[type] && ((d.maximum >> type) & 1)) items.push_back(type);
            break;
        case ItemSpace::CreaturesAndHeroes:
            for (const auto &hero : behavior::heroNames) items.push_back(hero.type);
            [[fallthrough]];
        case ItemSpace::Creatures:
            for (const auto &creature : behavior::creatureNames) items.push_back(creature.type);
            break;
        default: break;
        }
        return items;
    }

    std::string itemConfigName(ItemSpace space, int item) {
        switch (space) {
        case ItemSpace::Rooms:
            return item > 0 && item < int(std::size(behavior::roomNames)) && behavior::roomNames[item] ? behavior::roomNames[item] : "";
        case ItemSpace::Objectives:
            return item > 0 && item < int(std::size(behavior::objectiveNames)) ? behavior::objectiveNames[item] : "";
        case ItemSpace::Spells:
            return item > 0 && item < int(std::size(behavior::spellNames)) && behavior::spellNames[item] ? behavior::spellNames[item] : "";
        case ItemSpace::CreaturesAndHeroes:
            for (const auto &hero : behavior::heroNames)
                if (hero.type == item) return hero.name;
            [[fallthrough]];
        case ItemSpace::Creatures:
            for (const auto &creature : behavior::creatureNames)
                if (creature.type == item) return creature.name;
            return "";
        default: return "";
        }
    }

    std::vector<std::string> choiceValues(EntryId id) {
        std::vector<std::string> values;
        const auto table = behavior::choiceNames(behavior::choiceTable(descriptorOf(id)));
        for (unsigned i = 0; i < table.count; ++i) values.emplace_back(table.names[i]);
        return values;
    }

    Value decode(EntryId id, std::string_view text) {
        const auto &d = descriptorOf(id);
        Value value;
        const std::string file = "[" + std::string(d.section) + "]\n" + d.key + " = " + std::string(behavior::trim(text)) + "\n";
        const auto parsed = behavior::parse(file);
        if (!parsed.ok()) {
            value.valid = false;
            value.native = false;
            value.error = parsed.problems.empty() ? "rejected by the game's reader" : parsed.problems.front().reason;
            return value;
        }
        const behavior::Setting &setting = parsed.config[id];
        if (!setting.set) return value; // native
        value.native = false;
        value.number = setting.value;
        const ItemSpace space = itemSpace(id);
        if (space != ItemSpace::None) {
            value.number = 0;
            for (const auto &name : quotedNames(text)) value.items.push_back(itemByName(space, name));
        }
        return value;
    }

    std::string encode(EntryId id, const Value &value) {
        if (value.native) return std::string(nativeText);
        switch (shapeOf(id)) {
        case Shape::Switch: return value.number ? "true" : "false";
        case Shape::Choice: {
            const auto values = choiceValues(id);
            return value.number >= 0 && value.number < int(values.size()) ? "\"" + values[size_t(value.number)] + "\""
                                                                            : std::string(nativeText);
        }
        case Shape::Count: return value.number == 0 ? "\"all\"" : std::to_string(value.number);
        case Shape::Set:
        case Shape::OrderedList: {
            const ItemSpace space = itemSpace(id);
            std::string text = "[";
            for (size_t i = 0; i < value.items.size(); ++i)
                text += (i ? ", \"" : "\"") + itemConfigName(space, value.items[i]) + "\"";
            return text + "]";
        }
        default: return std::to_string(value.number);
        }
    }

    Value nativeEquivalent(EntryId id) {
        const auto &d = descriptorOf(id);
        Value value;
        value.native = false;
        switch (d.kind) {
        case Kind::Switch: value.number = 1; return value;          // the call is made
        case Kind::Reconstruction:
        case Kind::Correction: value.number = 0; return value;      // original machine code; no correction
        case Kind::PolicySwitch:
        case Kind::ProfileSwitch: value.number = d.stock ? 1 : 0; return value;
        case Kind::PolicyChoice: value.number = 0; return value;
        case Kind::PolicyCount: value.number = 0; return value;     // "all"
        case Kind::RoomOrder:
            // The Master Keeper's room order, the same in all nine Skirmish profiles (config/AAO_Behavior_Normal.toml).
            for (const char *name : {"treasury", "lair", "hatchery", "library", "training_room", "workshop", "prison",
                                     "torture_chamber", "temple", "graveyard", "casino", "combat_pit"})
                value.items.push_back(int(behavior::roomByName(name)));
            return value;
        case Kind::RoomList:
            if (d.stock == -1) value.items = allowedItems(id); // every room
            return value;                                      // stock 0: none
        case Kind::RoomSequence:
        case Kind::CreatureList:
        case Kind::SpellList: return value;                    // none
        case Kind::ObjectiveList:
        case Kind::CorrectionTicks: value.valid = false; return value; // no such step / no correction
        default:
            if (d.stock >= d.minimum && d.stock <= d.maximum) { value.number = d.stock; return value; }
            value.valid = false; // the engine's value (a map's profile) or the policy is off
            return value;
        }
    }

    bool differsFromOriginal(EntryId id, const Value &value, const Value &original) {
        if (value.native || descriptorOf(id).kind == Kind::Reconstruction) return false;
        if (!original.valid || original.native) return true;
        if (shapeOf(id) == Shape::Set) {
            std::vector<int> mine = value.items, theirs = original.items;
            std::sort(mine.begin(), mine.end());
            std::sort(theirs.begin(), theirs.end());
            return mine != theirs;
        }
        if (shapeOf(id) == Shape::OrderedList) return value.items != original.items;
        return value.number != original.number;
    }
}

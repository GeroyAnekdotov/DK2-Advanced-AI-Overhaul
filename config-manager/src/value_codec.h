// Created and maintained by GeroyAnekdotov.
// Copyright (c) 2026 GeroyAnekdotov.
#pragma once

// The typed view of one entry's value text, decoded with the game's own reader.
//
// decode() runs behavior::parse on a one-entry file ("[section]\nkey = value"), so a value is valid here exactly when
// the game accepts it, and its meaning is the game's. encode() writes the canonical text of a typed value; the round trip
// decode(encode(v)) == v is tested for every entry.

#include "config_document.h"

#include <string>
#include <string_view>
#include <vector>

namespace aaocm {
    using Kind = behavior::Kind;

    // What the items of a list entry are.
    enum class ItemSpace { None, Rooms, Objectives, Creatures, CreaturesAndHeroes, Spells };

    struct Value {
        bool native = true;      // "native": the engine's own value or call
        bool valid = true;       // the game's reader accepts the text
        std::string error;       // its reason when not
        int number = 0;          // a number; 0 or 1 for a switch; the index of a choice; 0 for "all" of a count
        std::vector<int> items;  // a list: the type ids in the order written

        bool operator==(const Value &other) const {
            return native == other.native && valid == other.valid && number == other.number && items == other.items;
        }
    };

    Value decode(EntryId id, std::string_view text);
    std::string encode(EntryId id, const Value &value); // the native text when value.native

    // The kind of value an entry takes.
    enum class Shape { Number, Switch, Choice, Count, Set, OrderedList };
    Shape shapeOf(EntryId id);
    ItemSpace itemSpace(EntryId id);
    bool listMayBeEmpty(EntryId id);    // RoomOrder and ObjectiveList need at least one item
    unsigned listCapacity(EntryId id);  // 15 rooms, 32 creatures
    // The items a list entry may name, in the schema's order.
    std::vector<int> allowedItems(EntryId id);
    // The configuration name of an item ("training_room", "elite_goblin", "heal"), or "".
    std::string itemConfigName(ItemSpace space, int item);
    // The names of a choice entry's values, in index order.
    std::vector<std::string> choiceValues(EntryId id);

    // What "native" means for an entry, as a typed value when the schema knows it (a stock value inside the range, a
    // switch's stock, the Master Keeper's room order); valid=false when the engine decides at run time.
    Value nativeEquivalent(EntryId id);

    // Whether `value` makes the keeper differ from the original Master Keeper, a comparison kept apart from the one with
    // the profile's supplied default (an approved default may itself differ from the original). `original` is the value
    // "native" stands for (nativeEquivalent, or the room area the file gives "native" rooms). Not a difference:
    // "native"; a value equal to the original one (a list of the Set shape in any order); a [reconstruction] entry,
    // whose C++ is verified equivalent to the original machine code. A value whose original is decided by the engine
    // at run time (original.valid false) differs.
    bool differsFromOriginal(EntryId id, const Value &value, const Value &original);
}

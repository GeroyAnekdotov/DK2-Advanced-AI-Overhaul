// Created and maintained by GeroyAnekdotov.
// Copyright (c) 2026 GeroyAnekdotov.
#include "consistency.h"

#include "catalog.h"
#include "lang.h"
#include "names.h"

#include <algorithm>
#include <string_view>

namespace aaocm::consistency {
    namespace B = aao::behavior;

    namespace {
        constexpr int treasury = 1, guardRoom = 9;

        bool contains(const std::vector<int> &items, int item) {
            return std::find(items.begin(), items.end(), item) != items.end();
        }

        std::string number(unsigned value) { // 75000 -> "75,000"
            std::string digits = std::to_string(value), out;
            for (size_t i = 0; i < digits.size(); ++i) {
                if (i && (digits.size() - i) % 3 == 0) out += ',';
                out += digits[i];
            }
            return out;
        }

        // What one profile's values say, with "native" resolved.
        struct View {
            const Values &current;

            Value value(EntryId id) const { return effective(current, id); }
            bool on(EntryId id) const {
                const Value v = value(id);
                return v.valid && v.number != 0;
            }
            // A number the keeper really uses; `fallback` when the engine or a map decides it.
            int numberOr(EntryId id, int fallback) const {
                const Value v = value(id);
                return v.valid ? v.number : fallback;
            }
            bool isSet(EntryId id) const { return !current[size_t(id)].native && current[size_t(id)].valid; }
            std::string label(EntryId id) const { return settingInfo(id).label; }
            std::string group(EntryId id) const { return settingInfo(id).group; }
            // The entry of a section that belongs to an item (a room size, a creature's limit), or -1.
            static int entryOf(std::string_view section, int item) {
                for (const auto &d : B::descriptors)
                    if (d.room == item && std::string_view(d.section) == section) return int(d.id);
                return -1;
            }
        };

        std::string roomName(int room) { return itemDisplayName(ItemSpace::Rooms, room); }
        std::string creatureName(int type) { return itemDisplayName(ItemSpace::CreaturesAndHeroes, type); }

        void add(std::vector<Finding> &out, const char *code, Severity severity, std::string group,
                 std::vector<EntryId> entries, std::string text, int item = -1) {
            Finding finding;
            finding.code = code;
            finding.severity = severity;
            finding.group = std::move(group);
            finding.entries = std::move(entries);
            finding.item = item;
            finding.text = std::move(text);
            out.push_back(std::move(finding));
        }

        // -------------------------------------------------------------------------------------------------------------
        // Gold storage and the building order.
        //
        // The game: a room is started only when the keeper holds its starting funds (room price x the tiles the price
        // test asks for; 004FC690). Gold is kept only on the sixteen ring tiles of the Dungeon Heart and on Treasury
        // tiles (004BA420, 004F4090); what does not fit stays on the floor. The original selection never passes over a
        // room it cannot pay, so a room whose funds are above the store stops the order for good. With [construction]
        // storage_recovery the keeper builds its Treasury first (when the order lists one) or enlarges it by the tiles
        // the room needs, whatever the creatures' expansion requests permit; that is told as a note, not as a warning.
        // Only a room no Treasury can be built or enlarged for is passed over.
        struct Storage {
            std::vector<int> neverBuilt; // rooms the keeper can never start
            bool orderStops = false;     // the original selection stays at such a room: nothing after it is built
        };

        unsigned storableTreasury(unsigned area, unsigned percent, unsigned store) {
            for (unsigned fitted = area; fitted >= std::min(area, smallestRoomArea) && fitted != 0; --fitted)
                if (startFunds(treasury, fitted, percent) <= store) return fitted;
            return 0;
        }

        Storage storageChecks(const View &view, std::vector<Finding> &out) {
            Storage result;
            const unsigned percent = unsigned(view.numberOr(B::ConInitialTilesPercent, 100));
            const bool recovery = view.on(B::ConStorageRecovery);
            const std::string group = view.group(B::PriOrder);
            const std::string fundsLabel = view.label(B::ConInitialTilesPercent);
            const std::string recoveryLabel = view.label(B::ConStorageRecovery);
            const int treasurySize = View::entryOf("rooms.size", treasury);
            const std::vector<EntryId> orderEntries = {B::PriOrder, B::ConInitialTilesPercent};
            const auto sizeEntry = [](int room) {
                const int id = View::entryOf("rooms.size", room);
                return id < 0 ? B::RoomAreaDefault : EntryId(id);
            };
            const unsigned treasuryArea = roomArea(view.current, treasury);

            unsigned store = heartStore, treasuryTiles = 0;
            bool treasuryBuilt = false;
            const std::vector<int> wholeOrder = effectiveRoomOrder(view.current);
            const bool treasuryOrdered = contains(wholeOrder, treasury);
            for (const int room : wholeOrder) {
                const unsigned area = roomArea(view.current, room);
                const unsigned funds = startFunds(room, area, percent);
                if (room == treasury) {
                    if (treasuryBuilt) continue; // the recovery built it before its turn, for another room
                    if (funds <= store) {
                        treasuryBuilt = true;
                        treasuryTiles = area;
                        store += area * treasuryTileGold;
                        continue;
                    }
                    const unsigned fitted = recovery ? storableTreasury(area, percent, store) : 0;
                    if (fitted) {
                        add(out, "order.treasury_smaller", Severity::Note, group,
                            {EntryId(treasurySize), B::ConInitialTilesPercent},
                            lang::format("ui.check.order.treasury_smaller",
                                         {std::to_string(area), number(funds), number(store), std::to_string(fitted)}));
                        treasuryBuilt = true;
                        treasuryTiles = fitted;
                        store += fitted * treasuryTileGold;
                        continue;
                    }
                    result.neverBuilt.push_back(room);
                    add(out, "order.treasury_blocked", Severity::Contradiction, group,
                        {EntryId(treasurySize), B::ConInitialTilesPercent},
                        lang::format(recovery ? "ui.check.order.treasury_never" : "ui.check.order.treasury_blocked",
                                     {std::to_string(area), number(funds), number(store), fundsLabel, recoveryLabel}));
                    if (!recovery) {
                        result.orderStops = true;
                        break;
                    }
                    continue;
                }
                if (funds <= store) continue;
                if (!recovery) {
                    // The original selection: this room is chosen again and again; nothing after it is built.
                    result.neverBuilt.push_back(room);
                    result.orderStops = true;
                    add(out, "order.blocked", Severity::Contradiction, group,
                        {B::PriOrder, sizeEntry(room), B::ConInitialTilesPercent, B::ConStorageRecovery},
                        lang::format(treasuryBuilt ? "ui.check.order.blocked" : "ui.check.order.blocked_before_treasury",
                                     {roomName(room), number(funds), number(store), fundsLabel, recoveryLabel,
                                      std::to_string(treasuryTiles)}));
                    break;
                }
                // With the recovery: the Treasury first when the order lists one, then its growth.
                if (!treasuryBuilt && treasuryOrdered) {
                    const unsigned fitted = storableTreasury(treasuryArea, percent, store);
                    if (fitted) {
                        add(out, "order.treasury_first", Severity::Note, group, orderEntries,
                            lang::format("ui.check.order.treasury_first", {roomName(room), number(funds), number(store)}));
                        treasuryBuilt = true;
                        treasuryTiles = fitted;
                        store += fitted * treasuryTileGold;
                    }
                }
                if (funds <= store) continue;
                if (treasuryBuilt) {
                    const unsigned more = (funds - store + treasuryTileGold - 1) / treasuryTileGold;
                    add(out, "order.treasury_grows", Severity::Note, group,
                        {sizeEntry(room), EntryId(treasurySize), B::ConInitialTilesPercent},
                        lang::format("ui.check.order.treasury_grows", {roomName(room), number(funds), number(store),
                                                                    std::to_string(treasuryTiles), std::to_string(more)}));
                    treasuryTiles += more;
                    store += more * treasuryTileGold;
                    continue;
                }
                result.neverBuilt.push_back(room);
                add(out, "order.passed_over", Severity::Contradiction, group,
                    {B::PriOrder, sizeEntry(room), B::ConInitialTilesPercent},
                    lang::format("ui.check.order.passed_over", {roomName(room), number(funds), number(store), fundsLabel}));
            }

            // The reminder the launcher shows whenever the Treasury is not the first room. Not for a keeper whose own strategy
            // decides when each room comes ([hard_strategy.rooms], AAO - Hard): the order is then not the effective one.
            const std::vector<int> order = effectiveRoomOrder(view.current);
            if (!order.empty() && order.front() != treasury && !(view.on(B::HsEnabled) && view.on(B::HsRooms)))
                add(out, "order.treasury_not_first", Severity::Advisory, group, {B::PriOrder, B::ConInitialTilesPercent},
                    lang::text("ui.check.order.treasury_not_first"));

            // Attacks that wait for every room wait for a room that never comes.
            if (!result.neverBuilt.empty() && view.on(B::AttackAfterAllRooms))
                add(out, "attack.waits_for_blocked_room", Severity::Contradiction, view.group(B::AttackAfterAllRooms),
                    {B::AttackAfterAllRooms, B::PriOrder},
                    lang::format("ui.check.attack.waits_for_blocked_room",
                                 {view.label(B::AttackAfterAllRooms), roomName(result.neverBuilt.front())}));

            // A further Portal that waits for a room of its stage which is never built. The stage's rooms are chosen
            // before the order, so only the store decides.
            if (view.on(B::ExpStagedPortals) && view.value(B::ExpObjectives).valid) {
                // The most the keeper can ever store without the recovery's growth.
                unsigned most = heartStore;
                if (!treasuryOrdered) {
                } else if (const unsigned funds = startFunds(treasury, treasuryArea, percent); funds <= heartStore) {
                    most += treasuryArea * treasuryTileGold;
                } else if (recovery) {
                    most += storableTreasury(treasuryArea, percent, heartStore) * treasuryTileGold;
                }
                const bool unlimited = recovery && most > heartStore; // the recovery enlarges the Treasury as needed
                const auto never = [&](int room) {
                    if (room == treasury) return contains(result.neverBuilt, treasury);
                    return !unlimited && startFunds(room, roomArea(view.current, room), percent) > most;
                };
                static constexpr struct {
                    EntryId all, any2, any3;
                } stages[] = {{B::ExpStage1All, B::ExpStage1Any2, B::ExpStage1Any3},
                              {B::ExpStage2All, B::ExpStage2Any2, B::ExpStage2Any3},
                              {B::ExpStage3All, B::ExpStage3Any2, B::ExpStage3Any3}};
                for (const auto &stage : stages) {
                    int blocked = 0;
                    EntryId list = stage.all;
                    for (const int room : view.value(stage.all).items)
                        if (!blocked && never(room)) blocked = room;
                    const auto anyOf = [&](EntryId id, size_t needed) {
                        const std::vector<int> rooms = view.value(id).items;
                        if (blocked || rooms.size() < needed) return;
                        size_t possible = 0;
                        int firstNever = 0;
                        for (const int room : rooms) {
                            if (!never(room)) ++possible;
                            else if (!firstNever) firstNever = room;
                        }
                        if (possible < needed && firstNever) {
                            blocked = firstNever;
                            list = id;
                        }
                    };
                    anyOf(stage.any2, 2);
                    anyOf(stage.any3, 3);
                    if (!blocked) continue;
                    const unsigned funds = startFunds(blocked, roomArea(view.current, blocked), percent);
                    add(out, "portals.stage_room_blocked", Severity::Contradiction, view.group(list),
                        {list, sizeEntry(blocked), B::ConInitialTilesPercent},
                        lang::format("ui.check.portals.stage_room_blocked", {roomName(blocked), number(funds), number(most)}));
                    break; // one warning names the first stage that cannot be met; the later ones follow from it
                }
            }
            return result;
        }

        // -------------------------------------------------------------------------------------------------------------
        // Levels the army must have against the level the keeper trains to.
        //
        // The game: the keeper sends creatures to train while one of them is below the training level
        // ([training] train_to_level; "native": the attack level), 004FAB10. The Training Room trains to level 4 and the
        // Combat Pit to 8. An attack needs more than the minimum number of creatures at the attack level (004FAEF0), and
        // the army by hand takes only fighters at its own level. A level above what training gives is reached only in
        // real fights.
        void levelChecks(const View &view, std::vector<Finding> &out) {
            const Value attack = view.value(B::AttackMinimumCreatureLevel);
            if (!attack.valid) return;
            const unsigned attackLevel = unsigned(attack.number);
            const unsigned training = unsigned(view.numberOr(B::TrnTrainToLevel, int(attackLevel)));
            const unsigned reach = std::max(selfTrainedLevel, std::min(training, highestTrainedLevel));
            const bool trainingSet = view.value(B::TrnTrainToLevel).valid;
            if (attackLevel > reach)
                add(out, "attack.level_above_training", Severity::Contradiction, view.group(B::AttackMinimumCreatureLevel),
                    {B::AttackMinimumCreatureLevel, B::TrnTrainToLevel},
                    trainingSet && training < highestTrainedLevel
                        ? lang::format("ui.check.attack.level_above_training",
                                       {view.label(B::AttackMinimumCreatureLevel), std::to_string(attackLevel),
                                        view.label(B::TrnTrainToLevel), std::to_string(reach)})
                        : lang::format("ui.check.attack.level_above_rooms",
                                       {view.label(B::AttackMinimumCreatureLevel), std::to_string(attackLevel),
                                        std::to_string(reach)}));
            if (view.on(B::ArmyEnabled)) {
                const unsigned armyLevel = unsigned(view.numberOr(B::ArmyMinimumLevel, int(attackLevel)));
                if (armyLevel > reach && armyLevel > attackLevel)
                    add(out, "army.level_above_training", Severity::Contradiction, view.group(B::ArmyMinimumLevel),
                        {B::ArmyMinimumLevel, B::TrnTrainToLevel},
                        lang::format("ui.check.army.level_above_training",
                                     {view.label(B::ArmyMinimumLevel), std::to_string(armyLevel),
                                      view.label(B::TrnTrainToLevel), std::to_string(reach)}));
            }
        }

        // -------------------------------------------------------------------------------------------------------------
        // Creatures that are all sent away.
        //
        // The game: a type on the "always" list has the limit 0, and a "At most" value is a limit whatever the rooms
        // (populationLimit). While a spell waits for research, the keeper has a Library and its Portal is at its limit,
        // the original computer player sends its weakest other creature out through the Portal to make room for
        // researchers until it has two (004FA8D0). With fewer than two researchers ever allowed, that never ends.
        void creatureChecks(const View &view, std::vector<Finding> &out) {
            const std::vector<int> always = view.value(B::ExpelAlways).items;
            const std::string group = view.group(B::ExpelAlways);
            bool everyType = true;
            for (const auto &creature : B::creatureNames)
                if (!isEliteCreature(creature.type) && !contains(always, creature.type)) everyType = false;
            if (everyType) {
                add(out, "creatures.all_removed", Severity::Contradiction, group, {B::ExpelAlways},
                    lang::text("ui.check.creatures.all_removed"));
                return; // the researchers are among them
            }
            unsigned allowed = 0;
            bool limited = true;
            for (const auto &researcher : B::researcherNames) {
                if (isHero(researcher.type)) continue; // a hero researcher comes only by conversion or a hero Portal
                if (contains(always, researcher.type)) continue;
                const int id = View::entryOf("creatures.expel.maximum", researcher.type);
                const Value most = id < 0 ? Value{} : view.value(EntryId(id));
                if (id >= 0 && most.valid && most.number > 0) allowed += unsigned(most.number);
                else limited = false;
            }
            if (limited && allowed < 2)
                add(out, "creatures.researchers_removed", Severity::Contradiction, group, {B::ExpelAlways},
                    lang::text("ui.check.creatures.researchers_removed"));
        }

        // -------------------------------------------------------------------------------------------------------------
        // Attacks and Call to Arms that end the moment they begin.
        //
        // The game: the Call to Arms removal 004FEFC0 removes the call when its counter is 0 (the counter starts at
        // [defence] remove_call_to_arms_after), or when fewer hostile creatures and Hearts than remove_call_to_arms_enemy
        // stand within remove_call_to_arms_range tiles (range 0: none ever does); the profile's pause follows. An attack
        // by hand ends when it has lasted [attack.army] call_to_arms_hold_ticks.
        void attackChecks(const View &view, std::vector<Finding> &out) {
            if (view.isSet(B::RemoveCallToArmsAfter) && view.value(B::RemoveCallToArmsAfter).number == 0)
                add(out, "call_to_arms.removed_at_once", Severity::Contradiction, view.group(B::RemoveCallToArmsAfter),
                    {B::RemoveCallToArmsAfter},
                    lang::format("ui.check.call_to_arms.removed_at_once", {view.label(B::RemoveCallToArmsAfter)}));
            if (view.isSet(B::RemoveCallToArmsRange) && view.value(B::RemoveCallToArmsRange).number == 0 &&
                view.numberOr(B::RemoveCallToArmsEnemy, 1) >= 1)
                add(out, "call_to_arms.no_range", Severity::Contradiction, view.group(B::RemoveCallToArmsRange),
                    {B::RemoveCallToArmsRange, B::RemoveCallToArmsEnemy},
                    lang::format("ui.check.call_to_arms.no_range",
                                 {view.label(B::RemoveCallToArmsRange), view.label(B::RemoveCallToArmsEnemy)}));
            if (view.on(B::ArmyEnabled) && view.on(B::ArmyWithoutCall) && view.isSet(B::ArmyCallHoldTicks) &&
                view.value(B::ArmyCallHoldTicks).number == 0)
                add(out, "army.hand_attack_ends_at_once", Severity::Contradiction, view.group(B::ArmyCallHoldTicks),
                    {B::ArmyCallHoldTicks, B::ArmyWithoutCall},
                    lang::format("ui.check.army.hand_attack_ends_at_once",
                                 {view.label(B::ArmyCallHoldTicks), view.label(B::ArmyWithoutCall)}));
        }

        // The keeper creates an Imp only while it has fewer than [profile] max_imps (00500C20).
        void impChecks(const View &view, std::vector<Finding> &out) {
            if (view.isSet(B::MaxImps) && view.value(B::MaxImps).number == 0)
                add(out, "imps.never_created", Severity::Advisory, view.group(B::MaxImps), {B::MaxImps},
                    lang::format("ui.check.imps.never_created", {view.label(B::MaxImps)}));
        }

        // -------------------------------------------------------------------------------------------------------------
        // The warnings of the Temple recipes, as the launcher has shown them since 0.9.5.
        void templeChecks(const View &view, std::vector<Finding> &out) {
            const std::string group = view.group(B::SacEnabled);
            if (!view.on(B::SacEnabled))
                add(out, "temple.off", Severity::Advisory, group, {B::SacEnabled}, lang::text("ui.temple.warning.off"));
            // The mode of a type: Exchange only (its list; it wins), Remove (the always list), else Keep, with or
            // without a maximum. Only a Keep without a maximum never offers a creature.
            const Value always = view.value(B::SacAlways), exchange = view.value(B::SacExchangeOnly);
            const auto exchangeOnly = [&](int type) { return contains(exchange.items, type); };
            const auto removed = [&](int type) { return !exchangeOnly(type) && contains(always.items, type); };
            const auto unwantedRule = [&](int type) {
                if (exchangeOnly(type) || contains(always.items, type)) return true;
                const int id = View::entryOf("creatures.sacrifice.maximum", type);
                if (id < 0) return false;
                const Value value = view.value(EntryId(id));
                return !value.native && value.number > 0;
            };
            const auto recipeOn = [&](const B::SacrificeRecipeInfo &recipe) {
                const int id = findEntry("creatures.sacrifice.recipes", recipe.key);
                return id >= 0 && view.on(EntryId(id));
            };
            int index = -1;
            for (const auto &recipe : B::sacrificeRecipes) {
                ++index;
                const int id = findEntry("creatures.sacrifice.recipes", recipe.key);
                if (id < 0 || !view.on(EntryId(id))) continue;
                std::vector<std::string> seen;
                for (unsigned k = 0; k < recipe.count; ++k) {
                    if (recipe.kinds[k] != 1 || unwantedRule(recipe.ids[k])) continue;
                    std::string warning = lang::format("ui.temple.warning.never_surplus", {creatureName(recipe.ids[k])});
                    if (std::find(seen.begin(), seen.end(), warning) != seen.end()) continue;
                    seen.push_back(warning);
                    add(out, "temple.never_surplus", Severity::Advisory, group, {EntryId(id)}, std::move(warning), index);
                }
                // A creature that is removed is offered whether or not the recipe's spell can be offered; only the mode
                // Exchange only waits for it.
                for (unsigned s = 0; s < recipe.count; ++s) {
                    if (recipe.kinds[s] == 1) continue;
                    for (unsigned k = 0; k < recipe.count; ++k) {
                        if (recipe.kinds[k] != 1 || exchangeOnly(recipe.ids[k]) || !unwantedRule(recipe.ids[k])) continue;
                        std::string warning = lang::format("ui.temple.warning.spell_remove",
                            {creatureName(recipe.ids[k]), itemDisplayName(ItemSpace::Spells, recipe.ids[s])});
                        if (std::find(seen.begin(), seen.end(), warning) != seen.end()) continue;
                        seen.push_back(warning);
                        add(out, "temple.spell_remove", Severity::Advisory, group, {EntryId(id), B::SacExchangeOnly},
                            std::move(warning), index);
                    }
                }
                // Unless another enabled recipe uses it in turn (Rogue + Rogue, then Salamander + Salamander).
                const bool goesOn = std::any_of(std::begin(B::sacrificeRecipes), std::end(B::sacrificeRecipes),
                                                [&](const auto &other) {
                    if (!recipeOn(other)) return false;
                    for (unsigned k = 0; k < other.count; ++k)
                        if (other.kinds[k] == 1 && other.ids[k] == recipe.reward) return true;
                    return false;
                });
                if (!goesOn && removed(recipe.reward))
                    add(out, "temple.reward_surplus", Severity::Advisory, group, {EntryId(id), B::SacAlways},
                        lang::format("ui.temple.warning.reward_surplus", {creatureName(recipe.reward)}), index);
                // A hero among keeper creatures: they anger each other in shared work rooms (alignment).
                if (isHero(recipe.reward))
                    add(out, "temple.hero_reward", Severity::Advisory, group, {EntryId(id)},
                        lang::format("ui.temple.warning.hero_reward", {creatureName(recipe.reward)}), index);
            }
            // An Exchange only type that no enabled recipe uses is never offered: it is simply kept.
            if (view.on(B::SacEnabled))
                for (int type : exchange.items) {
                    const bool used = std::any_of(std::begin(B::sacrificeRecipes), std::end(B::sacrificeRecipes),
                                                  [&](const auto &recipe) {
                        if (!recipeOn(recipe)) return false;
                        for (unsigned k = 0; k < recipe.count; ++k)
                            if (recipe.kinds[k] == 1 && recipe.ids[k] == type) return true;
                        return false;
                    });
                    if (!used)
                        add(out, "temple.exchange_unused", Severity::Advisory, group, {B::SacExchangeOnly},
                            lang::format("ui.temple.warning.exchange_unused", {creatureName(type)}));
                }
        }
    }

    Value nativeValue(const Values &current, EntryId id) {
        if (B::descriptors[id].kind == Kind::RoomArea) {
            const Value area = current[B::RoomAreaDefault];
            return area.native ? nativeEquivalent(B::RoomAreaDefault) : area;
        }
        return nativeEquivalent(id);
    }

    Value effective(const Values &current, EntryId id) {
        return current[size_t(id)].native ? nativeValue(current, id) : current[size_t(id)];
    }

    unsigned roomTilePrice(int room) {
        // Rooms.kwd of Dungeon Keeper II 1.7: the price word of each room record.
        switch (room) {
        case 1: return 200;   // Treasury
        case 2: return 300;   // Lair
        case 4: return 300;   // Hatchery
        case 6: return 600;   // Library
        case 7: return 500;   // Training Room
        case 8: return 200;   // Wooden Bridge
        case 9: return 600;   // Guard Room
        case 10: return 600;  // Workshop
        case 11: return 750;  // Prison
        case 12: return 1500; // Torture Chamber
        case 13: return 3000; // Temple
        case 14: return 2000; // Graveyard
        case 15: return 750;  // Casino
        case 16: return 750;  // Combat Pit
        case 17: return 500;  // Stone Bridge
        default: return 0;
        }
    }

    unsigned startFunds(int room, unsigned area, unsigned percent) {
        unsigned tiles = area;
        if (percent < 100) {
            tiles = (area * percent + 99) / 100;
            if (tiles == 0 && area != 0) tiles = 1;
        }
        return roomTilePrice(room) * tiles;
    }

    unsigned roomArea(const Values &current, int room) {
        const int id = View::entryOf("rooms.size", room);
        const Value value = id < 0 ? effective(current, B::RoomAreaDefault) : effective(current, EntryId(id));
        if (value.valid && value.number > 0) return unsigned(value.number);
        const Value loaded = nativeEquivalent(B::RoomAreaDefault);
        return loaded.valid ? unsigned(loaded.number) : 25;
    }

    std::vector<int> effectiveRoomOrder(const Values &current) {
        const View view{current};
        const bool guards = view.on(B::ConGuardRoom);
        std::vector<int> order;
        const auto take = [&](const std::vector<int> &rooms, bool configured) {
            for (const int room : rooms) {
                if (contains(order, room)) continue;
                if (room == guardRoom && !(configured && guards)) continue; // never chosen unless the order names it
                order.push_back(room);
            }
        };
        take(view.value(B::PriOrder).items, true);
        take(nativeEquivalent(B::PriOrder).items, false);
        return order;
    }

    bool templeFinding(const Finding &finding) { return finding.code.rfind("temple.", 0) == 0; }

    std::vector<Finding> check(const Values &current) {
        const View view{current};
        std::vector<Finding> out;
        storageChecks(view, out);
        levelChecks(view, out);
        creatureChecks(view, out);
        attackChecks(view, out);
        impChecks(view, out);
        templeChecks(view, out);
        return out;
    }
}

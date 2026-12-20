// Created and maintained by GeroyAnekdotov.
// Copyright (c) 2026 GeroyAnekdotov.
#include "names.h"

#include "lang.h"

#include <string_view>

namespace aaocm {
    namespace {
        // An item by its configuration name, and its picture. The name a player reads is the language file's
        // (lang.h): name.room.<config>, name.creature.<config> (heroes included; an elite variant is
        // name.creature.elite around its base creature's name), name.spell.<config> and name.goal.<config>.
        struct Named {
            std::string_view config, icon;
        };

        // Rooms by their configuration name. Pictures: GUI\Rooms of EngineTextures.WAD.
        constexpr Named rooms[] = {
            {"treasury", "GUI\\Rooms\\Treasury.png"},
            {"lair", "GUI\\Rooms\\lair.png"},
            {"portal", "GUI\\Rooms\\portal.png"},
            {"hatchery", "GUI\\Rooms\\hatchery.png"},
            {"heart", "GUI\\Rooms\\heart.png"},
            {"library", "GUI\\Rooms\\dark_library.png"},
            {"training_room", "GUI\\Rooms\\training.png"},
            {"wooden_bridge", "GUI\\Rooms\\Bridge_Wooden.png"},
            {"guard_room", "GUI\\Rooms\\guard_room.png"},
            {"workshop", "GUI\\Rooms\\workshop.png"},
            {"prison", "GUI\\Rooms\\prison.png"},
            {"torture_chamber", "GUI\\Rooms\\torture.png"},
            {"temple", "GUI\\Rooms\\temple.png"},
            {"graveyard", "GUI\\Rooms\\graveyard.png"},
            {"casino", "GUI\\Rooms\\casino.png"},
            {"combat_pit", "GUI\\Rooms\\pit.png"},
            // [rooms.upkeep] required_rooms: either training room. Two pictures joined on the diagonal (textures.h).
            {"training_room_or_combat_pit", "GUI\\Rooms\\training.png|GUI\\Rooms\\pit.png"},
        };

        // Keeper creatures and heroes by configuration name. Pictures: GUI\Creatures\Evil and GUI\Creatures\Good.
        constexpr Named creatures[] = {
            {"bile_demon", "GUI\\Creatures\\Evil\\bile_demon.png"},
            {"mistress", "GUI\\Creatures\\Evil\\mistress.png"},
            {"warlock", "GUI\\Creatures\\Evil\\warlock.png"},
            {"dark_elf", "GUI\\Creatures\\Evil\\dark_elf.png"},
            {"goblin", "GUI\\Creatures\\Evil\\goblin.png"},
            {"vampire", "GUI\\Creatures\\Evil\\vampire.png"},
            {"skeleton", "GUI\\Creatures\\Evil\\skeleton.png"},
            {"troll", "GUI\\Creatures\\Evil\\troll.png"},
            {"salamander", "GUI\\Creatures\\Evil\\salamander.png"},
            {"firefly", "GUI\\Creatures\\Evil\\firefly.png"},
            {"black_knight", "GUI\\Creatures\\Evil\\black_knight.png"},
            {"dark_angel", "GUI\\Creatures\\Evil\\dark_angel.png"},
            {"rogue", "GUI\\Creatures\\Evil\\rogue.png"},
            // The manager's own pictogram (config-manager/art/make_icons.py) where no original is found (local_art.h).
            {"maiden_of_the_nest", "@CREATURE_MAIDEN"},
            {"knight", "GUI\\Creatures\\Good\\knight.png"},
            {"dwarf", "GUI\\Creatures\\Good\\dwarf.png"},
            {"giant", "GUI\\Creatures\\Good\\giant.png"},
            {"wizard", "GUI\\Creatures\\Good\\wizard.png"},
            {"elven_archer", "GUI\\Creatures\\Good\\elf.png"},
            {"thief", "GUI\\Creatures\\Good\\thief.png"},
            {"monk", "GUI\\Creatures\\Good\\monk.png"},
            {"fairy", "GUI\\Creatures\\Good\\fairy.png"},
            {"guard", "GUI\\Creatures\\Good\\guard.png"},
            {"stone_knight", "GUI\\Creatures\\Good\\stone_knight.png"},
            {"royal_guard", "GUI\\Creatures\\Good\\royal_guard.png"},
        };

        // Keeper spells: the game's archive has no picture of them and the manager draws none. The DK2 World Editor's
        // icons are shown where they are available (local_art.h); without them a spell is shown by its name.
        constexpr Named spells[] = {
            {"sight_of_evil", "@SPELL_SIGHT_OF_EVIL"},
            {"possession", "@SPELL_POSSESSION"},
            {"call_to_arms", "@SPELL_CALL_TO_ARMS"},
            {"create_imp", "@SPELL_CREATE_IMP"},
            {"summon_horny", "@SPELL_SUMMON_HORNY"},
            {"thunderbolt", "@SPELL_THUNDERBOLT"},
            {"turncoat", "@SPELL_TURNCOAT"},
            {"tremor", "@SPELL_TREMOR"},
            {"inferno", "@SPELL_INFERNO"},
            {"heal", "@SPELL_HEAL"},
            {"chicken", "@SPELL_CHICKEN"},
            {"create_gold", "@SPELL_CREATE_GOLD"},
        };

        // The game's archive has no picture of a gem seam, a Mana Vault or a magic item; the manager draws its own
        // (config-manager/art/make_icons.py, original artwork embedded in the program, "@" names). The neutral
        // creatures' picture is a level marker with the number 1.
        constexpr Named objectives[] = {
            {"portal", "GUI\\Rooms\\portal.png"},
            {"infinite_gold", "@ITEM_GEMS"},
            {"finite_gold", "GUI\\Rooms\\Treasury.png"},
            {"mana_vault", "@ITEM_MANA_VAULT"},
            {"neutral_creature", "@ITEM_NEUTRAL_LEVEL"},
            {"magic_item", "@ITEM_MAGIC"},
        };

        template <size_t N> const Named *lookup(const Named (&table)[N], std::string_view config) {
            for (const auto &named : table)
                if (named.config == config) return &named;
            return nullptr;
        }

        const Named *named(ItemSpace space, int item, std::string &config) {
            config = itemConfigName(space, item);
            if (config.empty()) return nullptr;
            std::string_view base = config;
            if (space == ItemSpace::Creatures || space == ItemSpace::CreaturesAndHeroes) {
                if (base.starts_with("elite_")) base.remove_prefix(6);
                return lookup(creatures, base);
            }
            if (space == ItemSpace::Rooms) return lookup(rooms, base);
            if (space == ItemSpace::Spells) return lookup(spells, base);
            if (space == ItemSpace::Objectives) return lookup(objectives, base);
            return nullptr;
        }
    }

    bool isEliteCreature(int type) { return type >= 32 && type <= 44; }

    bool isHero(int type) {
        for (const auto &hero : behavior::heroNames)
            if (hero.type == type) return true;
        return false;
    }

    int baseCreature(int type) {
        const std::string name = itemConfigName(ItemSpace::Creatures, type);
        if (!name.starts_with("elite_")) return type;
        return int(behavior::creatureByName(std::string_view(name).substr(6)));
    }

    std::string itemDisplayName(ItemSpace space, int item) {
        std::string config;
        const Named *found = named(space, item, config);
        if (!found) return config;
        const bool creature = space == ItemSpace::Creatures || space == ItemSpace::CreaturesAndHeroes;
        const char *prefix = creature                    ? "name.creature."
                             : space == ItemSpace::Rooms  ? "name.room."
                             : space == ItemSpace::Spells ? "name.spell."
                                                          : "name.goal.";
        const std::string name = lang::text(prefix + std::string(found->config));
        return creature && config.starts_with("elite_") ? lang::format("name.creature.elite", {name}) : name;
    }

    std::string itemIconName(ItemSpace space, int item) {
        std::string config;
        const Named *found = named(space, item, config);
        return found ? std::string(found->icon) : std::string();
    }
}

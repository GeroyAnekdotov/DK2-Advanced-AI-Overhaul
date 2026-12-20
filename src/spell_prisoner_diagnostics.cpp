// Created and maintained by GeroyAnekdotov.
// Copyright (c) 2026 GeroyAnekdotov.
// Read-only records of keeper spells and prisoners for every keeper. The engine facts this file reads
// (docs/NATIVE_ENGINE_RESEARCH.md, "Spellcasting, torture and prisoner healing"):
//   - A player's spell records: CPlayer +0x72 (pointer) and +0x6E (count), 17 bytes each: the spell id (+0), its state
//     (+1; 3 can be cast) and the game tick of its last cast (+5, also +9). Both cast routines, 004BBF90 (at a thing) and
//     004BBD30 (at a position), stamp +5 and +9 with the tick, take the cost from the mana (004C19C0) and add it to the
//     dword CPlayer +0x10F2. A changed stamp is therefore a cast, and the dword's change the mana it cost.
//   - The spell data: CWorld +0x1604, 0x7A bytes each, +0x160C of them, found by the id byte +0x75 as 0050DD60 finds it;
//     +0x3E the recharge (004BE390), +0x54 the flags, +0x58 the cost.
//   - A cast at a thing creates a shot (004B7CD0) of the caster whose +0x147 names the target.
//   - The torture tick 0047B590: every word Obj6F2550 +0x40 ticks it adds that word to the prisoner's +0x4F6, gives the
//     damage routine the creature data word +0x79F, and once +0x4F6 passes the conversion threshold (creature data +0x76C,
//     scaled from level 2 by the word Obj6F2550 +0x27F of the level) draws below 100: under the byte Obj6F2550 +0x49D the
//     prisoner dies, otherwise it joins the room's owner (004F2800).
// Nothing here calls an engine function, draws a random number or writes engine memory.
#include "spell_prisoner_diagnostics.h"
#include "spell_prisoner_rules.h"
#include "diagnostic_room_names.h"
#include "diagnostic_scene_objects.h"

#include <array>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <dk2/MyComputerPlayer.h>
#include <dk2/Obj6F2550.h>
#include <dk2/entities/CCreature.h>
#include <dk2/entities/CPlayer.h>
#include <dk2/entities/CRoom.h>
#include <dk2/entities/CShot.h>
#include <dk2/entities/creature_state.h>
#include <dk2/entities/entities_type.h>
#include <dk2/room_type.h>
#include <dk2/CWorld.h>
#include <dk2/world/map/MyMapElement.h>
#include <dk2_globals.h>

namespace {
    using namespace aao::spells;
    namespace rules = aao::prisoners;

    bool enabled = false;
    aao::SpellPrisonerEmitter output = nullptr;

    template <class T>
    T readAt(const void *base, unsigned offset) {
        T value;
        std::memcpy(&value, static_cast<const uint8_t *>(base) + offset, sizeof(value));
        return value;
    }

    // ---------------------------------------------------------------------------------------------------------------
    // Spell records.

    constexpr unsigned maxSpells = 32, recordSize = 17, spellDataSize = 0x7A;
    constexpr unsigned dataRecharge = 0x3E, dataFlags = 0x54, dataCost = 0x58, dataId = 0x75;

    struct SpellRecord {
        uint8_t id = 0;
        int32_t status = 0;
        uint32_t stamp = 0;
    };

    unsigned readSpellRecords(const dk2::CPlayer &player, std::array<SpellRecord, maxSpells> &records) {
        const auto *base = reinterpret_cast<const uint8_t *>(static_cast<uintptr_t>(uint32_t(player.keeperSpellInfos)));
        if (!base || player.keeperSpellInfos_count <= 0) return 0;
        const unsigned count = unsigned(player.keeperSpellInfos_count) < maxSpells
            ? unsigned(player.keeperSpellInfos_count) : maxSpells;
        for (unsigned i = 0; i < count; ++i) {
            const uint8_t *record = base + i * recordSize;
            records[i] = {record[0], readAt<int32_t>(record, 1), readAt<uint32_t>(record, 5)};
        }
        return count;
    }

    // 0050DD60, read in place: from the index id - 1 (at most the last) down to the record whose id byte is `id`; the
    // search stops at a lower id (the records are in id order).
    const uint8_t *spellData(unsigned id) {
        const auto &world = dk2::CWorld_instance;
        const auto *base = reinterpret_cast<const uint8_t *>(world.keeperSpellDataObjArr);
        const int count = world.keeperSpellDataObjArr_count;
        if (!base || count <= 0 || !id) return nullptr;
        int index = int(id) - 1 < count - 1 ? int(id) - 1 : count - 1;
        for (; index >= 0; --index) {
            const uint8_t *data = base + unsigned(index) * spellDataSize;
            if (data[dataId] == id) return data;
            if (data[dataId] < id) return nullptr;
        }
        return nullptr;
    }

    int spellCost(unsigned id) {
        const uint8_t *data = spellData(id);
        return data ? readAt<int32_t>(data, dataCost) : -1;
    }

    struct HealNeed {
        bool active = false;
        int execution = -1;
        unsigned reported = 0;
    };

    struct KeeperSpells {
        unsigned tag = 0;
        bool known = false;
        unsigned count = 0;
        std::array<SpellRecord, maxSpells> records{};
        int32_t manaLoss = 0;   // CPlayer +0x10F2 at the last comparison
        int32_t mana = 0;       // the mana at the last comparison (the start of the current step)
        bool computer = false;
        bool healPolicy = false; // [prisoners] heal_tortured acts for this keeper
        HealNeed needs[2];      // 0 prisoners, 1 fights
        // What SPELL_SUMMARY reports, per spell record; the availability last reported.
        struct Use {
            unsigned casts = 0, held = 0;
            int reported = -1;
            uint32_t reportedTick = 0;
            unsigned changes = 0;
        };
        std::array<Use, maxSpells> use{};
        unsigned refused = 0, summaryTick = 0;
        int64_t manaSpent = 0;
    };

    constexpr unsigned maxKeepers = 16;
    std::array<KeeperSpells, maxKeepers> keepers{};

    KeeperSpells *keeperState(unsigned tag) {
        for (auto &keeper : keepers)
            if (keeper.tag == tag) return &keeper;
        for (auto &keeper : keepers)
            if (!keeper.tag) {
                keeper = {};
                keeper.tag = tag;
                return &keeper;
            }
        return nullptr;
    }

    // ---------------------------------------------------------------------------------------------------------------
    // Things.

    const dk2::CPlayer *playerByTag(unsigned tag) {
        const auto *player = aao::sceneObject<dk2::CPlayer>(tag);
        return player && player->plist == &dk2::CWorld_instance.playerList ? player : nullptr;
    }

    int32_t fullHealth(const dk2::CCreature &creature) {
        const auto *data = creature.creatureData;
        if (!data) return 0;
        const int32_t base = readAt<uint16_t>(data, 0x692);
        if (creature.level == 1) return base;
        const int32_t table = readAt<int16_t>(dk2::g_pObj6F2550, 0xE1u + unsigned(creature.level) * 2u);
        return table * base / 100;
    }

    struct TileRoom {
        unsigned tag = 0, type = 0, owner = 0;
    };

    TileRoom roomUnder(const dk2::CThing &thing) {
        const auto &map = dk2::CWorld_instance.cmap;
        const unsigned x = unsigned(thing.f16_pos.x) >> 12, y = unsigned(thing.f16_pos.y) >> 12;
        if (!map.mapElements || map.width <= 0 || map.height <= 0 || x >= unsigned(map.width) ||
            y >= unsigned(map.height)) return {};
        const unsigned tag = map.mapElements[y * unsigned(map.width) + x]._roomIdFFF & 0xFFF;
        const auto *room = aao::sceneObject<dk2::CRoom>(tag);
        if (!room) return {};
        return {tag, room->typeId, room->playerId};
    }

    bool holdingRoom(unsigned type) { return type == CRoom_typeId_Prison || type == CRoom_typeId_TortureRoom; }

    // The captor of a creature: the owner of the Prison or Torture Chamber it stands in, else the player its prison
    // word +0x3CB names (a player's tag or, failing that, its number). 0: not held.
    unsigned captorOf(const dk2::CCreature &creature, const TileRoom &room) {
        const unsigned owner = creature.f24_playerId;
        if (holdingRoom(room.type) && room.owner && room.owner != owner) return room.owner;
        const unsigned word = creature.prisonOwner;
        if (!word || word == owner) return 0;
        if (playerByTag(word)) return word;
        aao::SceneTags visited;
        for (unsigned tag = dk2::CWorld_instance.playerList.allocatedList; tag;) {
            const auto *player = aao::sceneObject<dk2::CPlayer>(tag, visited);
            if (!player || player->plist != &dk2::CWorld_instance.playerList) break;
            if (player->playerNumber == word && player->f0_tagId != owner) return player->f0_tagId;
            tag = player->nextIdx;
        }
        return 0;
    }

    // ---------------------------------------------------------------------------------------------------------------
    // Prisoners.

    enum Custody : unsigned { Field, Carried, Prison, Torture, OtherRoom };
    const char *custodyName(unsigned custody) {
        constexpr const char *names[] = {"field", "carried", "prison", "torture", "other_room"};
        return custody < 5 ? names[custody] : "unknown";
    }

    struct Captive {
        bool active = false;
        bool seen = false;
        bool computerCaptor = false;
        unsigned owner = 0, captor = 0, type = 0, level = 0;
        uint16_t createdX = 0, createdY = 0;
        unsigned custody = Field;
        TileRoom room{};
        int32_t health = 0, full = 0, minHealth = 0, reportedHealth = 0;
        unsigned tortured = 0, cycles = 0;
        int64_t threshold = -1;
        int32_t change = 0;
        unsigned firstTick = 0, tortureTick = 0, reported = 0, lastSeen = 0;
        unsigned heals = 0, healCasts = 0;
        bool unconscious = false;
        int x = 0, y = 0;
    };

    std::array<Captive, aao::sceneSize> captives{};
    bool rulesReported = false;

    unsigned torturePeriod() { return readAt<uint16_t>(&dk2::Obj6F2550_instance, 0x40); }
    unsigned deathChance() { return readAt<uint8_t>(&dk2::Obj6F2550_instance, 0x49D); }

    int64_t thresholdOf(const dk2::CCreature &creature) {
        const auto *data = creature.creatureData;
        if (!data) return -1;
        const int base = readAt<int32_t>(data, 0x76C);
        const int table = readAt<int16_t>(dk2::g_pObj6F2550, 0x27Fu + unsigned(creature.level) * 2u);
        return rules::conversionThreshold(base, creature.level, table);
    }

    int32_t tortureChange(const dk2::CCreature &creature) {
        return creature.creatureData ? readAt<int16_t>(creature.creatureData, 0x79F) : 0;
    }

    // Heals cast at a creature, kept until a later sweep sees their effect.
    struct PendingEffect {
        unsigned target = 0, keeper = 0, spell = 0, castTick = 0, type = 0;
        uint16_t createdX = 0, createdY = 0;
        int32_t health = 0, full = 0;
        bool computer = false;
        const char *relation = "";
    };
    constexpr unsigned maxPending = 32;
    std::array<PendingEffect, maxPending> pending{};

    void emitTo(const char *event, int keeper, bool computer, unsigned tick, const char *fields) {
        if (output) output(event, keeper, computer, tick, fields);
    }

    // ---------------------------------------------------------------------------------------------------------------
    // Casts.

    struct Target {
        const char *kind = "unknown";
        unsigned id = 0;
        int owner = -1;
        const char *relation = "unknown";
        unsigned type = 0, level = 0;
        int32_t health = -1, full = -1;
        TileRoom room{};
        int x = -1, y = -1;
        bool creature = false;
        uint16_t createdX = 0, createdY = 0;
        int64_t shotAge = -1;
    };

    const char *relationOf(const dk2::CCreature &creature, unsigned keeper, const TileRoom &room) {
        const unsigned owner = creature.f24_playerId;
        if (owner == keeper) return "own";
        const unsigned captor = captorOf(creature, room);
        if (captor == keeper) return "held_prisoner";
        if (captor) return "prisoner_of_other";
        if (owner == unsigned(dk2::g_goodPlayerId)) return "hero";
        if (owner == unsigned(dk2::g_neutralPlayerId)) return "neutral";
        return "other_keeper";
    }

    // The shot the cast created: the caster's youngest shot of the spell's shot type (the spell data byte +0x42, or
    // +0x4B for the upgraded spell; 004BC07A, 004BC091).
    Target castTarget(unsigned keeper, const uint8_t *data) {
        Target target;
        if (!data) {
            target.kind = "no_spell_data";
            return target;
        }
        const uint8_t shotType = data[0x42], upgradedType = data[0x4B];
        const dk2::CShot *best = nullptr;
        for (unsigned tag = 1; tag < aao::sceneSize; ++tag) {
            if (!dk2::sceneObjectsPresent[tag]) continue;
            const auto *shot = aao::sceneObject<dk2::CShot>(tag);
            if (!shot || shot->f24_playerId != keeper) continue;
            if (shot->typeId != shotType && (!upgradedType || shot->typeId != upgradedType)) continue;
            if (!best || shot->age < best->age) best = shot;
        }
        if (!best) {
            target.kind = "no_shot";
            return target;
        }
        target.shotAge = best->age;
        target.x = int(uint32_t(best->targetPositionX) >> 12);
        target.y = int(uint32_t(best->targetPositionY) >> 12);
        const unsigned id = best->targetThingId;
        if (!id) {
            target.kind = "position";
            return target;
        }
        target.id = id;
        if (const auto *creature = aao::sceneObject<dk2::CCreature>(id)) {
            target.kind = "creature";
            target.creature = true;
            target.owner = creature->f24_playerId;
            target.room = roomUnder(*creature);
            target.relation = relationOf(*creature, keeper, target.room);
            target.type = creature->typeId;
            target.level = creature->level;
            target.health = creature->f3C_health;
            target.full = fullHealth(*creature);
            target.x = int(unsigned(creature->f16_pos.x) >> 12);
            target.y = int(unsigned(creature->f16_pos.y) >> 12);
            target.createdX = creature->createdAtMapX;
            target.createdY = creature->createdAtMapY;
        } else if (const auto *thing = static_cast<const dk2::CThing *>(dk2::sceneObjects[id]);
                   dk2::sceneObjectsPresent[id] && thing && thing->f0_tagId == id) {
            const uint32_t kind = thing->fE_type;
            target.kind = kind == 2 ? "object" : kind == 3 ? "trap" : kind == 4 ? "door" : "thing";
            target.owner = thing->f24_playerId;
            target.relation = thing->f24_playerId == keeper ? "own" : "other";
            target.x = int(unsigned(thing->f16_pos.x) >> 12);
            target.y = int(unsigned(thing->f16_pos.y) >> 12);
        } else {
            target.kind = "gone";
        }
        return target;
    }

    void addPending(const Target &target, unsigned keeper, bool computer, unsigned spell, unsigned tick) {
        if (!target.creature) return;
        PendingEffect *slot = &pending[0];
        for (auto &entry : pending) {
            if (!entry.target) { slot = &entry; break; }
            if (entry.castTick < slot->castTick) slot = &entry;
        }
        *slot = {target.id, keeper, spell, tick, target.type, target.createdX, target.createdY, target.health,
            target.full, computer, target.relation};
        if (std::strcmp(target.relation, "held_prisoner") == 0) ++captives[target.id].healCasts;
    }

    struct Comparison {
        const char *context = "outside_computer_tick";
        bool exactMana = false;
        bool battleOrImps = false;
        unsigned spentActions = 0;
    };

    void compareSpells(const dk2::CPlayer &player, KeeperSpells &state, unsigned tick, const Comparison &how) {
        std::array<SpellRecord, maxSpells> records{};
        const unsigned count = readSpellRecords(player, records);
        const int32_t manaLoss = player.oneShotManaLoss, mana = player.mana;
        if (!state.known) {
            state.known = true;
            state.count = count;
            state.records = records;
            state.manaLoss = manaLoss;
            state.mana = mana;
            if (!how.exactMana) { // the first sweep: the spell book of the keeper
                char fields[600];
                int used = std::snprintf(fields, sizeof(fields), "source=observation mana=%d max_mana=%d spells=",
                    mana, player.maxMana);
                for (unsigned i = 0; i < count && used > 0 && unsigned(used) < sizeof(fields); ++i)
                    used += std::snprintf(fields + used, sizeof(fields) - unsigned(used), "%s%u:%d", i ? "," : "",
                        unsigned(records[i].id), int(records[i].status));
                if (!count) std::snprintf(fields + used, sizeof(fields) - unsigned(used), "-");
                emitTo("SPELL_BOOK", int(state.tag), state.computer, tick, fields);
            }
            return;
        }
        const int32_t spent = manaSpent(state.manaLoss, manaLoss); // the counter may be set back
        int unexplained = spent;
        state.manaSpent += spent;
        unsigned casts = 0;
        for (unsigned i = 0; i < count; ++i) {
            const SpellRecord &now = records[i];
            const SpellRecord *before = nullptr;
            for (unsigned j = 0; j < state.count; ++j)
                if (state.records[j].id == now.id) { before = &state.records[j]; break; }
            if (before && before->status != now.status) {
                char fields[256];
                std::snprintf(fields, sizeof(fields),
                    "source=observation change=%s spell_id=%u spell_name=%s status=%d status_name=%s previous_status=%d "
                    "previous_status_name=%s cost=%d mana=%d",
                    now.status == statusAvailable ? "researched" : "status_changed", unsigned(now.id),
                    spellName(now.id), int(now.status), statusName(now.status), int(before->status),
                    statusName(before->status), spellCost(now.id), mana);
                emitTo("SPELL_RESEARCH", int(state.tag), state.computer, tick, fields);
            }
            if (now.stamp && (!before || before->stamp != now.stamp)) {
                const uint8_t *data = spellData(now.id);
                // A stamp without mana is no cast; SPELL_SUMMARY counts it and SPELL_AVAILABILITY names the reason
                // once. It is not looked for a shot either: that search walks every scene object.
                if (judgeStamp(data ? readAt<int32_t>(data, dataCost) : -1, unexplained) == Stamp::Held) {
                    ++state.use[i].held;
                    continue;
                }
                ++casts;
                ++state.use[i].casts;
                const uint32_t flags = data ? readAt<uint32_t>(data, dataFlags) : 0;
                const Target target = castTarget(state.tag, data);
                char fields[900];
                std::snprintf(fields, sizeof(fields),
                    "source=observation outcome=cast spell_id=%u spell_name=%s purpose=%s context=%s cast_tick=%u cost=%d "
                    "spent_since_last=%d mana_before=%d mana_after=%d mana_exact=%u spell_status=%d target_kind=%s "
                    "target_id=%u target_owner=%d target_relation=%s target_type=%u target_name=%s target_level=%u "
                    "target_health=%d target_full_health=%d target_room=%s target_room_owner=%u x=%d y=%d mana_confirmed=%u "
                    "shot_age=%lld",
                    unsigned(now.id), spellName(now.id), spellPurpose(now.id, flags), how.context, now.stamp,
                    data ? readAt<int32_t>(data, dataCost) : -1, spent, how.exactMana ? state.mana : -1, mana,
                    unsigned(how.exactMana), int(now.status), target.kind, target.id, target.owner, target.relation,
                    target.type, target.creature ? CCreature_typeId_toString(int(target.type)) : "-", target.level,
                    target.health, target.full,
                    target.room.tag ? aao::diagnosticRoomName(target.room.type) : "none", target.room.owner,
                    target.x, target.y, unsigned(spent > 0 || (data && readAt<int32_t>(data, dataCost) == 0)),
                    static_cast<long long>(target.shotAge));
                emitTo("SPELL_CAST", int(state.tag), state.computer, tick, fields);
                addPending(target, state.tag, state.computer, now.id, tick);
            }
        }
        // 00503060 spends an action for 004BBF90 whatever it answers, and only for a cast otherwise: an action spent in
        // that step without a cast is a cast 004BBF90 refused after 004BBA40 accepted it (a target at full health, or
        // the mana gone between the two).
        if (how.battleOrImps && how.spentActions && !casts) {
            char fields[200];
            ++state.refused;
            std::snprintf(fields, sizeof(fields),
                "source=observation outcome=refused reason=ENGINE_REFUSED_AT_CAST context=%s actions_spent=%u mana=%d",
                how.context, how.spentActions, mana);
            emitTo("SPELL_CAST_REFUSED", int(state.tag), state.computer, tick, fields);
        }
        state.count = count;
        state.records = records;
        state.manaLoss = manaLoss;
        state.mana = mana;
    }

    // The availability of a keeper's spells when it changes (SPELL_AVAILABILITY), and every 480 ticks in
    // which something happened the casts, refusals, held stamps and mana of the time (SPELL_SUMMARY).
    constexpr unsigned summaryInterval = 480, availabilityPause = 480;
    void writeSpellSummary(KeeperSpells &state, unsigned tick) {
        char casts[300]{}, held[300]{};
        size_t castsUsed = 0, heldUsed = 0;
        const auto add = [](char (&text)[300], size_t &used, const char *name, unsigned count) {
            const int length = std::snprintf(text + used, sizeof(text) - used, "%s%s:%u", used ? "," : "", name, count);
            if (length > 0 && size_t(length) < sizeof(text) - used) used += size_t(length);
        };
        for (unsigned i = 0; i < state.count; ++i) {
            if (state.use[i].casts) add(casts, castsUsed, spellName(state.records[i].id), state.use[i].casts);
            if (state.use[i].held) add(held, heldUsed, spellName(state.records[i].id), state.use[i].held);
            state.use[i].casts = state.use[i].held = 0;
        }
        if (castsUsed || state.refused) {
            char fields[800];
            std::snprintf(fields, sizeof(fields),
                "source=observation ticks=%u casts=%s refused=%u mana_spent=%lld mana=%d stamps_held_without_mana=%s",
                tick - state.summaryTick, castsUsed ? casts : "-", state.refused,
                static_cast<long long>(state.manaSpent), state.mana, heldUsed ? held : "-");
            emitTo("SPELL_SUMMARY", int(state.tag), state.computer, tick, fields);
        }
        state.refused = 0;
        state.manaSpent = 0;
        state.summaryTick = tick;
    }

    void reviewSpells(const dk2::CPlayer &player, KeeperSpells &state, unsigned tick) {
        for (unsigned i = 0; i < state.count; ++i) {
            const SpellRecord &record = state.records[i];
            auto &use = state.use[i];
            const uint8_t *data = spellData(record.id);
            if (!data) continue;
            const int cost = readAt<int32_t>(data, dataCost);
            // Without the mana the engine holds the stamp, so the recharge would never end: the mana comes first.
            const int recharge = player.mana < cost ? 0 : rechargeLeft(record.stamp, tick, readAt<int32_t>(data, dataRecharge));
            const Execution now = execution(record.status, recharge, player.mana, cost);
            if (use.reported < 0) { // the spell book record names the first state
                if (now != Execution::Recharging) use.reported = int(now);
                use.reportedTick = tick;
                continue;
            }
            use.changes += now != Execution::Recharging && int(now) != use.reported;
            if (!availabilityChanged(Execution(use.reported), now, tick - use.reportedTick, availabilityPause)) continue;
            char fields[300];
            std::snprintf(fields, sizeof(fields),
                "source=observation reason=%s spell_id=%u spell_name=%s previous=%s mana=%d cost=%d status_name=%s "
                "changed_sweeps=%u",
                executionName(now), unsigned(record.id), spellName(record.id), executionName(Execution(use.reported)),
                player.mana, cost, statusName(record.status), use.changes);
            emitTo("SPELL_AVAILABILITY", int(state.tag), state.computer, tick, fields);
            use.reported = int(now);
            use.reportedTick = tick;
            use.changes = 0;
        }
        if (!state.summaryTick) state.summaryTick = tick;
        if (tick - state.summaryTick >= summaryInterval) writeSpellSummary(state, tick);
    }

    bool sameCreature(const dk2::CCreature &creature, unsigned type, uint16_t x, uint16_t y) {
        return creature.typeId == type && creature.createdAtMapX == x && creature.createdAtMapY == y;
    }

    void resolveEffects(unsigned tick) {
        for (auto &entry : pending) {
            if (!entry.target || tick - entry.castTick < 12) continue;
            const auto *creature = aao::sceneObject<dk2::CCreature>(entry.target);
            const bool same = creature && sameCreature(*creature, entry.type, entry.createdX, entry.createdY);
            const int32_t health = same ? creature->f3C_health : -1;
            const char *effect = !same ? "target_gone"
                : rules::healthRose(entry.health, health, entry.full) ? "health_rose"
                : health < entry.health ? "health_fell" : "no_change";
            char fields[400];
            std::snprintf(fields, sizeof(fields),
                "source=observation spell_id=%u spell_name=%s cast_tick=%u target_id=%u target_relation=%s "
                "target_type=%u target_name=%s target_owner=%d health_before=%d health_after=%d full_health=%d effect=%s",
                entry.spell, spellName(entry.spell), entry.castTick, entry.target, entry.relation, entry.type,
                CCreature_typeId_toString(int(entry.type)), same ? int(creature->f24_playerId) : -1, entry.health,
                health, entry.full, effect);
            emitTo("SPELL_EFFECT", int(entry.keeper), entry.computer, tick, fields);
            entry = {};
        }
    }

    // ---------------------------------------------------------------------------------------------------------------
    // The prisoner sweep.

    void writeCaptive(const char *event, const char *change, unsigned tag, const Captive &captive, unsigned tick,
                      const char *extra = "") {
        const int progress = rules::progressPercent(captive.tortured, captive.threshold);
        const int64_t survival = rules::survivalTicks(captive.health, captive.change, torturePeriod());
        char fields[900];
        std::snprintf(fields, sizeof(fields),
            "source=observation change=%s object_id=%u creature_type=%u creature_name=%s level=%u owner=%u captor=%u "
            "custody=%s room_id=%u room_name=%s room_owner=%u health=%d full_health=%d min_health=%d tortured=%u "
            "convert_threshold=%lld progress_percent=%d health_change_per_period=%d period=%u survival_ticks=%lld "
            "convertible_before_exhausted=%d threshold_passes=%u heal_casts=%u heals_seen=%u held_since=%u "
            "torture_since=%u unconscious=%u x=%d y=%d%s%s",
            change, tag, captive.type, CCreature_typeId_toString(int(captive.type)), captive.level, captive.owner,
            captive.captor, custodyName(captive.custody), captive.room.tag,
            captive.room.tag ? aao::diagnosticRoomName(captive.room.type) : "none", captive.room.owner, captive.health,
            captive.full, captive.minHealth, captive.tortured, static_cast<long long>(captive.threshold), progress,
            captive.change, torturePeriod(), static_cast<long long>(survival),
            rules::convertibleBeforeExhaustion(captive.health, captive.change, torturePeriod(), captive.tortured,
                captive.threshold),
            captive.cycles, captive.healCasts, captive.heals, captive.firstTick, captive.tortureTick,
            unsigned(captive.unconscious), captive.x,
            captive.y, *extra ? " " : "", extra);
        emitTo(event, int(captive.captor), captive.computerCaptor, tick, fields);
    }

    void finishCaptive(unsigned tag, Captive &captive, unsigned tick, const char *outcome, const char *cause,
                       int observedOwner) {
        char extra[200];
        std::snprintf(extra, sizeof(extra), "outcome=%s cause=%s observed_owner=%d held_ticks=%u torture_ticks=%u",
            outcome, cause, observedOwner, tick - captive.firstTick,
            captive.tortureTick ? tick - captive.tortureTick : 0u);
        writeCaptive("PRISONER_OUTCOME", outcome, tag, captive, tick, extra);
        captive = {};
    }

    void observeCaptive(const dk2::CCreature &creature, unsigned captor, const TileRoom &room, unsigned tick) {
        const unsigned tag = creature.f0_tagId;
        Captive &captive = captives[tag];
        if (captive.active && !sameCreature(creature, captive.type, captive.createdX, captive.createdY))
            finishCaptive(tag, captive, tick, "lost", "IDENTITY_REPLACED", -1);
        const auto *captorPlayer = playerByTag(captor);
        Captive now = captive;
        now.seen = true;
        now.lastSeen = tick;
        now.owner = creature.f24_playerId;
        now.captor = captor;
        now.computerCaptor = captorPlayer && captorPlayer->computerPlayerOn;
        now.type = creature.typeId;
        now.level = creature.level;
        now.createdX = creature.createdAtMapX;
        now.createdY = creature.createdAtMapY;
        now.room = room;
        now.health = creature.f3C_health;
        now.full = fullHealth(creature);
        now.tortured = creature.torturedDuration;
        now.threshold = thresholdOf(creature);
        now.change = tortureChange(creature);
        // 0x200000 (Flame: CreatureDying) is the unconscious state: the battle step and the pick-up routines skip it.
        now.unconscious = (creature.stateFlags & StateFlags1_CreatureDying) != 0;
        now.x = int(unsigned(creature.f16_pos.x) >> 12);
        now.y = int(unsigned(creature.f16_pos.y) >> 12);
        const bool tortured = room.type == CRoom_typeId_TortureRoom && room.owner == captor;
        now.custody = creature.beingDragged ? Carried
            : room.type == CRoom_typeId_Prison && room.owner == captor ? Prison
            : tortured || rules::torturedState(creature.cstate.currentStateId) ? Torture
            : room.tag ? OtherRoom : Field;
        if (!captive.active) {
            now.active = true;
            now.firstTick = tick;
            now.minHealth = now.health;
            now.reportedHealth = now.health;
            now.reported = tick;
            if (now.custody == Torture) now.tortureTick = tick;
            captive = now;
            writeCaptive("PRISONER_STATE", "captured", tag, captive, tick);
            return;
        }
        if (now.health < now.minHealth) now.minHealth = now.health;
        if (now.custody == Torture && captive.custody == Torture && now.tortured < captive.tortured) ++now.cycles;
        const bool healed = rules::healthRose(captive.health, now.health, now.full);
        if (healed) ++now.heals;
        const bool custodyChanged = now.custody != captive.custody;
        if (custodyChanged && now.custody == Torture) now.tortureTick = tick;
        captive = now;
        if (custodyChanged) {
            writeCaptive("PRISONER_STATE", now.custody == Torture ? "entered_torture" : "custody_changed", tag,
                captive, tick);
            captive.reported = tick;
            captive.reportedHealth = captive.health;
        } else if (healed) {
            writeCaptive("PRISONER_STATE", "healed", tag, captive, tick);
            captive.reported = tick;
            captive.reportedHealth = captive.health;
        } else if ((captive.custody == Torture &&
                    (tick - captive.reported >= 240 ||
                     int64_t(captive.reportedHealth - captive.health) * 4 >= int64_t(captive.full > 0 ? captive.full : 1))) ||
                   (captive.custody == Prison && tick - captive.reported >= 480)) {
            writeCaptive("PRISONER_STATE", "progress", tag, captive, tick);
            captive.reported = tick;
            captive.reportedHealth = captive.health;
        }
    }

    // A captive not seen held in this sweep: what became of it.
    void settleCaptive(unsigned tag, Captive &captive, unsigned tick) {
        const auto *creature = aao::sceneObject<dk2::CCreature>(tag);
        const bool same = creature && sameCreature(*creature, captive.type, captive.createdX, captive.createdY);
        const int progress = rules::progressPercent(captive.tortured, captive.threshold);
        // A prisoner left in the Prison dies there (DK2 turns it into a Skeleton of the Prison's owner).
        const char *loss = captive.custody == Prison ? "IN_PRISON"
            : rules::lossCause(captive.health, captive.full, progress, captive.custody == Torture);
        if (!same) {
            finishCaptive(tag, captive, tick, "died", loss, -1);
            return;
        }
        const unsigned owner = creature->f24_playerId;
        if (owner == captive.captor) {
            captive.health = creature->f3C_health;
            finishCaptive(tag, captive, tick, "converted", "JOINED_CAPTOR", int(owner));
        } else if (!owner) {
            finishCaptive(tag, captive, tick, "died", loss, int(owner));
        } else if (owner != captive.owner) {
            finishCaptive(tag, captive, tick, "converted", "JOINED_OTHER", int(owner));
        } else {
            captive.health = creature->f3C_health;
            finishCaptive(tag, captive, tick, "released", "NO_LONGER_HELD", int(owner));
        }
    }

    // ---------------------------------------------------------------------------------------------------------------
    // Heal needs of a computer keeper.

    void reviewHealNeed(const dk2::CPlayer &player, KeeperSpells &state, unsigned tick) {
        if (!state.computer) return;
        int status = 1;
        uint32_t stamp = 0;
        for (unsigned i = 0; i < state.count; ++i)
            if (state.records[i].id == Heal) { status = state.records[i].status; stamp = state.records[i].stamp; }
        const uint8_t *data = spellData(Heal);
        const int cost = data ? readAt<int32_t>(data, dataCost) : -1;
        // While the mana is missing the stamp is held, so the recharge says nothing.
        const int recharge = data && player.mana >= cost ? rechargeLeft(stamp, tick, readAt<int32_t>(data, dataRecharge)) : 0;
        const Execution ready = execution(status, recharge, player.mana, cost < 0 ? 0 : cost);

        // Prisoners: those in the keeper's Torture Chamber, and those the torture rate exhausts before the conversion
        // test. No native path selects a prisoner as a target of a keeper spell (00503060 walks the keeper's own
        // creatures; a prisoner stays its owner's), so the selector is "none" unless the AAO policy [prisoners]
        // heal_tortured acts for the keeper ("prisoner_policy").
        unsigned tortured = 0, needing = 0, belowHalf = 0;
        int lowest = 101;
        for (unsigned tag = 1; tag < aao::sceneSize; ++tag) {
            const Captive &captive = captives[tag];
            if (!captive.active || captive.captor != state.tag || captive.custody != Torture) continue;
            ++tortured;
            const int percent = captive.full > 0 ? int(int64_t(captive.health) * 100 / captive.full) : 100;
            if (percent < lowest) lowest = percent;
            belowHalf += captive.full > 0 && int64_t(captive.health) * 2 < captive.full;
            needing += rules::convertibleBeforeExhaustion(captive.health, captive.change, torturePeriod(),
                captive.tortured, captive.threshold) == 0;
        }
        // Fights: the keeper's creatures in battle below half their full health and without the state flag 0x200000,
        // the creatures 00503060 can heal (it also asks for a fighter within 5 tiles; a creature in battle is one).
        unsigned wounded = 0;
        aao::SceneTags visited;
        for (unsigned tag = player.ownedCreature_first; tag;) {
            const auto *creature = aao::sceneObject<dk2::CCreature>(tag, visited);
            if (!creature || creature->f24_playerId != state.tag) break;
            tag = creature->fC_playerNodeY;
            if (!creature->isInBattleFlag || (creature->stateFlags & 0x200000u)) continue;
            const int32_t full = fullHealth(*creature);
            wounded += full > 0 && creature->f3C_health < (full >> 1);
        }

        const struct { const char *context, *selector; unsigned candidates, extra; } contexts[2] = {
            {"prisoners", state.healPolicy ? "prisoner_policy" : "none", needing, belowHalf},
            {"fights", "battle_step", wounded, 0},
        };
        for (unsigned i = 0; i < 2; ++i) {
            HealNeed &need = state.needs[i];
            const bool active = contexts[i].candidates != 0;
            const bool changed = active != need.active || (active && int(ready) != need.execution);
            const bool checkpoint = active && !changed && tick - need.reported >= 480;
            if (!changed && !checkpoint) continue;
            char fields[420];
            std::snprintf(fields, sizeof(fields),
                "source=observation context=%s state=%s selector=%s execution=%s heal_status=%d heal_status_name=%s "
                "recharge_left=%d mana=%d cost=%d candidates=%u below_half=%u tortured_prisoners=%u "
                "lowest_health_percent=%d target_eligible=%u",
                contexts[i].context, changed ? (active ? (need.active ? "changed" : "began") : "ended") : "checkpoint",
                contexts[i].selector, executionName(ready), status, statusName(status), recharge, player.mana,
                cost, contexts[i].candidates, i == 0 ? contexts[i].extra : wounded, i == 0 ? tortured : 0u,
                i == 0 && tortured ? lowest : -1, 1u);
            emitTo("HEAL_NEED", int(state.tag), true, tick, fields);
            need.active = active;
            need.execution = int(ready);
            need.reported = tick;
        }
    }
}

void aao::resetSpellPrisonerDiagnostics() {
    keepers.fill({});
    captives.fill({});
    pending.fill({});
    rulesReported = false;
}

void aao::configureSpellPrisonerDiagnostics(bool on, SpellPrisonerEmitter emit) {
    enabled = on && emit;
    output = emit;
}

void aao::notePrisonerHealPolicy(const dk2::MyComputerPlayer &computer, bool active) {
    if (!enabled || computer.world != &dk2::CWorld_instance || !computer.cplayer) return;
    if (KeeperSpells *state = keeperState(computer.cplayer->f0_tagId)) state->healPolicy = active;
}

void aao::spellTickBegin(const dk2::MyComputerPlayer &computer) {
    if (!enabled || computer.world != &dk2::CWorld_instance || !computer.cplayer) return;
    KeeperSpells *state = keeperState(computer.cplayer->f0_tagId);
    if (!state || !state->known) return; // the first sweep takes the baseline
    state->computer = true;
    // A cast since the last comparison was made outside a computer tick; its mana before is not known.
    compareSpells(*computer.cplayer, *state, computer.world->getGameTick(), {"outside_computer_tick", false, false, 0});
}

void aao::spellStepEnd(const dk2::MyComputerPlayer &computer, const char *context, unsigned spent, bool battleOrImps) {
    if (!enabled || computer.world != &dk2::CWorld_instance || !computer.cplayer) return;
    KeeperSpells *state = keeperState(computer.cplayer->f0_tagId);
    if (!state || !state->known) return;
    compareSpells(*computer.cplayer, *state, computer.world->getGameTick(), {context, true, battleOrImps, spent});
}

void aao::sampleSpellsAndPrisoners(const dk2::CWorld &world, unsigned tick) {
    if (!enabled || &world != &dk2::CWorld_instance) return;
    if (!rulesReported) {
        char fields[300];
        int used = std::snprintf(fields, sizeof(fields),
            "source=observation torture_period=%u conversion_death_chance_percent=%u level_threshold_percent=",
            torturePeriod(), deathChance());
        for (unsigned level = 1; level <= 10 && used > 0 && unsigned(used) < sizeof(fields); ++level)
            used += std::snprintf(fields + used, sizeof(fields) - unsigned(used), "%s%d", level > 1 ? "," : "",
                level == 1 ? 100 : int(readAt<int16_t>(dk2::g_pObj6F2550, 0x27Fu + level * 2u)));
        emitTo("PRISONER_RULES", -1, false, tick, fields);
        rulesReported = true;
    }
    for (auto &captive : captives) captive.seen = false;

    aao::SceneTags players;
    bool complete = true;
    unsigned tag = world.playerList.allocatedList;
    while (tag) {
        const auto *player = aao::sceneObject<dk2::CPlayer>(tag, players);
        if (!player || player->plist != &world.playerList) { complete = false; break; }
        const unsigned id = tag;
        tag = player->nextIdx;
        // Spells: every keeper with a spell book (the heroes and the neutral player have none worth reading).
        if (id != unsigned(dk2::g_goodPlayerId) && id != unsigned(dk2::g_neutralPlayerId) &&
            player->keeperSpellInfos && player->keeperSpellInfos_count > 0) {
            if (KeeperSpells *state = keeperState(id)) {
                state->computer = player->computerPlayerOn != 0;
                compareSpells(*player, *state, tick, {"outside_computer_tick", false, false, 0});
                reviewSpells(*player, *state, tick);
            }
        }
        // Prisoners: every player's creatures, the heroes' included; a prisoner stays in its owner's list.
        aao::SceneTags visited;
        unsigned creatureTag = player->ownedCreature_first;
        while (creatureTag) {
            const auto *creature = aao::sceneObject<dk2::CCreature>(creatureTag, visited);
            if (!creature || creature->f24_playerId != id) break;
            creatureTag = creature->fC_playerNodeY;
            const TileRoom room = roomUnder(*creature);
            const unsigned captor = captorOf(*creature, room);
            if (captor) observeCaptive(*creature, captor, room, tick);
        }
        if (creatureTag) complete = false;
    }
    // A captive not seen held is settled only after a complete sweep, so a broken list never ends one.
    if (complete)
        for (unsigned creature = 1; creature < aao::sceneSize; ++creature)
            if (captives[creature].active && !captives[creature].seen) settleCaptive(creature, captives[creature], tick);

    resolveEffects(tick);
    players.reset();
    for (tag = world.playerList.allocatedList; tag;) {
        const auto *player = aao::sceneObject<dk2::CPlayer>(tag, players);
        if (!player || player->plist != &world.playerList) break;
        const unsigned id = tag;
        tag = player->nextIdx;
        if (!player->computerPlayerOn) continue;
        for (auto &state : keepers)
            if (state.tag == id && state.known) reviewHealNeed(*player, state, tick);
    }
}

void aao::finishSpellPrisonerDiagnostics(unsigned tick) {
    if (!enabled) return;
    for (auto &state : keepers)
        if (state.tag && state.known) writeSpellSummary(state, tick);
    for (unsigned tag = 1; tag < aao::sceneSize; ++tag)
        if (captives[tag].active) writeCaptive("PRISONER_STATE", "held_at_match_end", tag, captives[tag], tick);
}

// Created and maintained by GeroyAnekdotov.
// Copyright (c) 2026 GeroyAnekdotov.
#pragma once

// What a diagnostic mode writes. Rules only, no engine object, so that the test driver checks them
// (tests/session_log_driver.cpp). Nothing here is read by a decision.
//
//   OFF       no log; errors go to the error file (src/ai_diagnostics.cpp, reportError).
//   STANDARD  decisions, state transitions, operations, outcomes, periodic keeper summaries and errors. Samples of
//             unchanged or internal state are left out, and a record that repeats is written once per window with the
//             number of those skipped.
//   FULL      everything. Full scopes ("spells@3+military") keep STANDARD and write everything only for the named
//             subsystems (record categories) and keepers (logical numbers 3 to 9).

#include <array>
#include <cstdint>
#include <cstring>
#include <string_view>

namespace aao::diagnostics {
    enum class Level { Off, Standard, Full };

    inline const char *levelName(Level level) {
        return level == Level::Full ? "FULL" : level == Level::Standard ? "STANDARD" : "OFF";
    }

    inline bool sameText(std::string_view a, std::string_view b) {
        if (a.size() != b.size()) return false;
        for (size_t i = 0; i < a.size(); ++i) {
            const auto upper = [](char c) { return c >= 'a' && c <= 'z' ? char(c - 32) : c; };
            if (upper(a[i]) != upper(b[i])) return false;
        }
        return true;
    }

    // BASIC and DETAILED are the names of older launchers.
    inline bool levelFrom(std::string_view text, Level &level) {
        if (sameText(text, "OFF")) level = Level::Off;
        else if (sameText(text, "STANDARD") || sameText(text, "BASIC") || sameText(text, "DETAILED")) level = Level::Standard;
        else if (sameText(text, "FULL")) level = Level::Full;
        else return false;
        return true;
    }

    inline constexpr std::string_view subsystems[] = {"action", "development", "economy", "map", "military", "prisoners",
        "roster", "runtime", "spells", "strategy"};

    // The scopes written in full: `subsystem` or `subsystem@keeper`, separated by '+' or ','; `all` is every subsystem.
    class Scopes {
    public:
        static constexpr unsigned capacity = 24;

        // False (and no scope) when an item names no subsystem or no keeper 3 to 9.
        bool parse(std::string_view text) {
            count_ = 0;
            while (!text.empty()) {
                const size_t end = text.find_first_of("+,");
                std::string_view item = text.substr(0, end);
                text = end == std::string_view::npos ? std::string_view() : text.substr(end + 1);
                Item parsed;
                if (const size_t at = item.find('@'); at != std::string_view::npos) {
                    const std::string_view keeper = item.substr(at + 1);
                    if (keeper.size() != 1 || keeper[0] < '3' || keeper[0] > '9') return fail();
                    parsed.keeper = keeper[0] - '0';
                    item = item.substr(0, at);
                }
                if (!sameText(item, "all")) {
                    for (unsigned i = 0; i < std::size(subsystems); ++i)
                        if (sameText(item, subsystems[i])) parsed.subsystem = int(i);
                    if (parsed.subsystem < 0) return fail();
                }
                if (count_ == capacity) return fail();
                items_[count_++] = parsed;
            }
            return true;
        }
        bool empty() const { return !count_; }
        // keeper: the logical number, -1 for a record of no keeper (a scope bound to a keeper does not cover it).
        bool covers(std::string_view subsystem, int keeper) const {
            for (unsigned i = 0; i < count_; ++i)
                if ((items_[i].subsystem < 0 || subsystems[items_[i].subsystem] == subsystem) &&
                    (items_[i].keeper < 0 || items_[i].keeper == keeper)) return true;
            return false;
        }
        // Whether some keeper, or a record of none, is covered.
        bool coversAny(std::string_view subsystem) const {
            for (unsigned i = 0; i < count_; ++i)
                if (items_[i].subsystem < 0 || subsystems[items_[i].subsystem] == subsystem) return true;
            return false;
        }

    private:
        struct Item {
            int subsystem = -1, keeper = -1; // -1: every one
        };
        bool fail() {
            count_ = 0;
            return false;
        }
        std::array<Item, capacity> items_{};
        unsigned count_ = 0;
    };

    struct Mode {
        Level level = Level::Off;
        Scopes scopes;
        bool full(std::string_view subsystem, int keeper) const {
            if (level == Level::Off) return false;
            return scopes.empty() ? level == Level::Full : scopes.covers(subsystem, keeper);
        }
        bool fullAnywhere(std::string_view subsystem) const {
            if (level == Level::Off) return false;
            return scopes.empty() ? level == Level::Full : scopes.coversAny(subsystem);
        }
        const char *name() const { return levelName(scopes.empty() ? level : Level::Standard); }
    };

    // The value of `key` among the fields of a record ("" without it).
    inline std::string_view fieldValue(std::string_view fields, std::string_view key) {
        for (size_t at = 0; (at = fields.find(key, at)) != std::string_view::npos; ++at) {
            if ((at && fields[at - 1] != ' ') || fields.substr(at + key.size(), 1) != "=") continue;
            const size_t start = at + key.size() + 1;
            return fields.substr(start, fields.find(' ', start) - start);
        }
        return {};
    }

    // What names the kind of a record beside its event.
    inline std::string_view recordReason(std::string_view fields) {
        for (const std::string_view key : {"reason", "change", "state"})
            if (const auto value = fieldValue(fields, key); !value.empty()) return value;
        return {};
    }

    // Records that only FULL writes: samples of internal state and single steps of routine work. What they add up to is
    // in the summaries (ECONOMY, DUNGEON, ARMY, RESEARCH, MILITARY, ACTION_BUDGET, SPELL_SUMMARY).
    inline bool detailOnly(std::string_view event, std::string_view fields) {
        for (const std::string_view name : {"MAP_LAYOUT", "CREATURE_OBSERVED", "STRATEGY_STATE", "TRAINING_ROOM_SAMPLE",
                 "GOLD_GATE", "GOLD_SEARCH_RETURNED", "GOLD_TARGET", "TREASURY_STORAGE", "NATIVE_READINESS_CHECK",
                 "NATIVE_LEVEL_ADVANCE", "ORIGINAL_AI_COMMAND"})
            if (event == name) return true;
        const auto reason = recordReason(fields);
        if (event == "CREATURE_STATE")
            return reason == "job_changed" || reason == "work_room_changed" || reason == "level_changed" ||
                reason == "identity_replaced";
        if (event == "ROOM_STATE") return reason == "size_or_function_changed";
        if (event == "PRISONER_STATE") return reason == "progress";
        // A sale of a captured room takes one action per tile: the first and the last one are written.
        if (reason == "CAPTURED_ROOM_SOLD")
            return fieldValue(fields, "pending") != "0" && fieldValue(fields, "sold_total") != "1";
        // A creature left alone for its need at every training or job move; WELFARE_CARRIED,
        // WELFARE_SATISFIED and CREATURE_LEAVING tell what became of it.
        if (reason == "WELFARE_HELD") return true;
        if (event == "SPELL_CAST") { // routine casts; SPELL_SUMMARY counts them
            const auto spell = fieldValue(fields, "spell_name");
            return spell == "SightOfEvil" || spell == "CreateImp";
        }
        return false;
    }

    // Records STANDARD writes at most once per window and keeper: they say again that a state goes on.
    inline bool ongoing(std::string_view event, std::string_view reason) {
        for (const std::string_view name : {"RANGED_POSITIONS", "INFINITE_GOLD_COVER_TILES", "EXPEL_WAITS",
                 "GUARDED_OBJECTIVE_WAITS", "INELIGIBLE", "DEVELOPMENT_CHECK", "COMBAT_PIT_PREFERRED",
                 "TRAINING_HELD_EXPEL_PENDING", "SPARRING_NO_FIGHT", "RESEARCHER_KEPT", "HERO_FIGHT_NOT_JUSTIFIED",
                 "GUARD_ROOM_NO_APPROACH", "GUARD_ROOM_NO_SITE", "GUARD_SUPPORT_NO_SITE",
                 // the support rooms' gold wait
                 "GUARD_SUPPORT_WAITS_FOR_GOLD",
                 "ROOM_RESTORE_WAITS", "ROOM_EXPANSION_WAITS", "IMP_RELOCATION_WAITS", "WELFARE_NO_REMEDY",
                 "MINING_MARKS_RELEASED", "ROUTE_ORIGIN_PASSED_OVER",
                 // The waits of infrastructure recovery, and remote threats left during an offensive
                 "ROOM_REBUILD_WAITS", "ROOM_RECONNECT_NO_WAY", "THREAT_LEFT_DURING_OFFENSIVE",
                 // Temple sacrifices waiting, a removal held for the army to replenish, a melee fighter held for a partner
                 "SACRIFICE_WAITS", "REMOVAL_WAITS", "PIT_PARTNER_AWAITED",
                 // A room pattern for an elite creature that cannot be begun or finished yet
                 "ELITE_WAITS", "ELITE_PROJECT_WAITS",
                 // What keeps the army's banner where it stands; the offensive's own removal values in force
                 "ARMY_CALL_KEPT", "ARMY_CALL_RULE"})
            if (reason == name) return true;
        return event == "NATIVE_ATTACK_CHECK" && reason != "ORIGINAL_ATTACK_STATE_CHANGED";
    }

    inline uint64_t textHash(std::string_view text, uint64_t hash = 14695981039346656037ull) {
        for (const char c : text) hash = (hash ^ uint8_t(c)) * 1099511628211ull;
        return hash;
    }

    // The repetitions of one match: per keeper, event and reason. A record with the content of the one before it, a
    // second `ongoing` record of a window and the records past `limit` of a window are skipped and counted.
    class Repeats {
    public:
        static constexpr unsigned window = 480, limit = 16, capacity = 1024;
        struct Entry {
            uint64_t key = 0, content = 0;
            unsigned start = 0, written = 0, skipped = 0, total = 0;
            int keeper = -1;
            char name[72]{};
        };
        struct Answer {
            bool write = true;
            unsigned skipped = 0; // the records skipped since the one written before
        };

        void reset() { entries_.fill({}); }

        Answer judge(std::string_view event, std::string_view fields, int keeper, unsigned tick) {
            const auto reason = recordReason(fields);
            uint64_t key = textHash(reason, textHash(event) * 31 + uint64_t(keeper + 1));
            if (ongoing(event, reason)) key = textHash(fieldValue(fields, "creature"), key); // a state of that creature
            // An objective's verdict is a state of its target, so that the verdicts on the other candidates of one check
            // are not hidden behind the first one's (each target is still written at most once per window).
            if (event == "EXPANSION_OBJECTIVE" && ongoing(event, reason))
                for (const std::string_view field : {"objective", "target_x", "target_y"})
                    key = textHash(fieldValue(fields, field), textHash(" ", key));
            if (!key) key = 1;
            Entry *entry = nullptr;
            for (unsigned probe = 0; probe < 32 && !entry; ++probe) {
                Entry &slot = entries_[(key + probe) % capacity];
                if (slot.key == key) entry = &slot;
                else if (!slot.key) {
                    slot.key = key;
                    slot.keeper = keeper;
                    slot.start = tick;
                    setName(slot, event, reason);
                    entry = &slot;
                }
            }
            if (!entry) return {}; // the table is full: written
            const uint64_t content = textHash(fields);
            if (tick - entry->start >= window) { // also a tick that moved back (a load)
                entry->start = tick;
                entry->written = 0;
            }
            const bool same = entry->total && entry->content == content;
            entry->content = content;
            ++entry->total;
            if (same || entry->written >= (ongoing(event, reason) ? 1u : limit)) {
                ++entry->skipped;
                return {false, 0};
            }
            ++entry->written;
            const Answer answer{true, entry->skipped};
            entry->skipped = 0;
            return answer;
        }

        // The skipped records no later record has named.
        template <class Visit>
        void pending(Visit &&visit) {
            for (auto &entry : entries_)
                if (entry.key && entry.skipped) visit(entry);
        }

    private:
        static void setName(Entry &entry, std::string_view event, std::string_view reason) {
            size_t used = 0;
            for (const std::string_view part : {event, std::string_view(reason.empty() ? "" : ":"), reason})
                for (const char c : part)
                    if (used + 1 < sizeof(entry.name)) entry.name[used++] = c;
        }
        std::array<Entry, capacity> entries_{};
    };
}

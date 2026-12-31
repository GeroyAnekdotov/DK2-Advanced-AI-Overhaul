// Created and maintained by GeroyAnekdotov.
// Copyright (c) 2026 GeroyAnekdotov.
#include "requirements.h"

#include "catalog.h"
#include "lang.h"

#include <algorithm>

namespace aaocm::requirements {
    namespace B = behavior;

    // The tables are those of src/setting_requirements.h; [hard_strategy] has its own there, which the launcher does not show.
    const std::vector<Rule> &rules() { return behavior::requirementRules(); }
    const std::vector<Replacement> &replacements() { return behavior::replacementRules(); }

    namespace {
        // Everything a setting needs: its rows of the table, then the switch it is a detail of. Made once for all.
        const std::vector<Rule> &needs(EntryId id) {
            static const std::vector<std::vector<Rule>> all = [] {
                std::vector<std::vector<Rule>> result(B::Count);
                for (const auto &rule : rules()) result[size_t(rule.setting)].push_back(rule);
                for (const auto &info : settings()) {
                    auto &own = result[size_t(info.id)];
                    const bool named = std::any_of(own.begin(), own.end(), [&](const Rule &rule) {
                        return std::any_of(rule.ways.begin(), rule.ways.end(),
                                           [&](const Way &way) { return int(way.first) == info.dependsOn; });
                    });
                    if (info.dependsOn >= 0 && !named) own.push_back({info.id, {{EntryId(info.dependsOn)}}});
                }
                return result;
            }();
            return all[size_t(id)];
        }

        // One look at a configuration: every setting is judged once, however many others need it.
        class Look {
        public:
            explicit Look(const Values &values) : values_(values), asked_(B::Count, unknown), works_(B::Count, unknown) {}
            bool asked(EntryId id) {
                char &known = asked_[size_t(id)];
                if (known == unknown) known = askedFor(values_, id);
                return known != 0;
            }
            bool works(EntryId id) {
                if (works_[size_t(id)] == unknown) {
                    works_[size_t(id)] = 0; // a circle of needs would not work; the table has none
                    const auto &own = needs(id);
                    works_[size_t(id)] = asked(id) && std::all_of(own.begin(), own.end(), [&](const Rule &rule) { return met(rule); });
                }
                return works_[size_t(id)] != 0;
            }
            bool met(const Rule &rule) {
                for (const auto &way : rule.ways)
                    for (int id = way.first; id <= way.end(); ++id)
                        if (asked(EntryId(id)) &&
                            (way.atLeast <= 1 || consistency::effective(values_, EntryId(id)).number >= way.atLeast) &&
                            // A detail of the asking setting itself (the choice of elite creatures) needs only to be set.
                            (settingInfo(EntryId(id)).dependsOn == int(rule.setting) || works(EntryId(id))))
                            return true;
                return false;
            }
        private:
            static constexpr char unknown = 2;
            const Values &values_;
            std::vector<char> asked_, works_;
        };

        bool sameWays(const Rule &a, const Rule &b) {
            return a.ways.size() == b.ways.size() &&
                   std::equal(a.ways.begin(), a.ways.end(), b.ways.begin(), [](const Way &x, const Way &y) {
                       return x.first == y.first && x.end() == y.end() && x.atLeast == y.atLeast;
                   });
        }
        void collect(Look &look, EntryId id, std::vector<Rule> &out) {
            for (const auto &rule : needs(id)) {
                if (look.met(rule)) continue;
                // A way that is on and only lacks something itself: its own need is the one to name.
                const auto idle = std::find_if(rule.ways.begin(), rule.ways.end(), [&](const Way &way) {
                    return way.first == way.end() && way.atLeast <= 1 && look.asked(way.first);
                });
                if (idle != rule.ways.end()) collect(look, idle->first, out);
                else if (std::none_of(out.begin(), out.end(), [&](const Rule &other) { return sameWays(other, rule); }))
                    out.push_back(rule);
            }
        }
    }

    bool askedFor(const Values &values, EntryId id) {
        const Value value = consistency::effective(values, id);
        if (!value.valid) return false;
        const Shape shape = shapeOf(id);
        if (shape == Shape::Set || shape == Shape::OrderedList) return !value.items.empty();
        return value.number != 0;
    }

    bool working(const Values &values, EntryId id) { return Look(values).works(id); }

    bool nothingChosen(const Values &values, EntryId id) {
        if (!askedFor(values, id)) return false;
        const auto open = missing(values, id);
        return !open.empty() && std::all_of(open.begin(), open.end(), [](const Rule &rule) {
            return std::all_of(rule.ways.begin(), rule.ways.end(), [](const Way &way) { return way.first != way.end(); });
        });
    }

    bool eliteCreature(EntryId id) { return id >= B::ElPriFirefly && id <= B::ElPriDarkAngel; }

    int eliteNumber(const Values &values, EntryId id) {
        int place = id == B::ElPriWarlock ? 1 : id == B::ElPriBlackKnight ? 2 : 3;
        if (place == 3)
            for (int other = B::ElPriFirefly; other < int(id); ++other)
                place += other != B::ElPriWarlock && other != B::ElPriBlackKnight;
        const auto taken = [&](int number) {
            for (int other = B::ElPriFirefly; other <= B::ElPriDarkAngel; ++other)
                if (other != int(id) && !values[size_t(other)].native && values[size_t(other)].number == number) return true;
            return false;
        };
        const int last = B::descriptors[id].maximum; // as many numbers as creatures: one is always free
        for (int number = place; number <= last; ++number)
            if (!taken(number)) return number;
        for (int number = place - 1; number >= 1; --number)
            if (!taken(number)) return number;
        return place;
    }

    std::vector<Rule> missing(const Values &values, EntryId id) {
        std::vector<Rule> out;
        Look look(values);
        collect(look, id, out);
        return out;
    }

    EntryId replacedBy(const Values &values, EntryId id) {
        for (const auto &row : replacements())
            if (row.replaced == id && (row.whileIdle ? askedFor(values, row.by) : working(values, row.by))) return row.by;
        return B::Count;
    }

    bool featureOff(const Values &values, EntryId id) {
        for (int owner = settingInfo(id).dependsOn; owner >= 0; owner = settingInfo(EntryId(owner)).dependsOn)
            if (!askedFor(values, EntryId(owner))) return true;
        return false;
    }

    std::vector<EntryId> notWorking(const Values &values) {
        std::vector<EntryId> result;
        Look look(values);
        for (const auto &info : settings()) {
            // Numbers and lists of the supplied files stand ready beside a switch that is off; only a switch, or a value
            // the player chose, says that something is meant to happen.
            if (values[size_t(info.id)].native || shapeOf(info.id) != Shape::Switch || !look.asked(info.id) || look.works(info.id) ||
                featureOff(values, info.id) || nothingChosen(values, info.id))
                continue;
            result.push_back(info.id);
        }
        return result;
    }

    std::vector<EntryId> stopped(const Values &before, const Values &after, EntryId changed) {
        std::vector<EntryId> result;
        Look was(before), now(after);
        for (const auto &info : settings()) {
            if (info.id == changed || shapeOf(info.id) != Shape::Switch) continue;
            bool detail = false;
            for (int owner = info.dependsOn; owner >= 0; owner = settingInfo(EntryId(owner)).dependsOn)
                detail |= owner == int(changed) || !now.asked(EntryId(owner));
            if (!detail && was.works(info.id) && now.asked(info.id) && !now.works(info.id))
                result.push_back(info.id);
        }
        return result;
    }

    Plan plan(const Values &values, EntryId id, const Values *reference, bool (*allowed)(EntryId)) {
        Plan result;
        Values now = values;
        for (int round = 0; round < 64; ++round) {
            bool progress = false;
            result.open.clear();
            for (const auto &rule : missing(now, id)) {
                bool changed = false;
                for (const auto &way : rule.ways) {
                    if (way.first != way.end() || (allowed && !allowed(way.first))) continue;
                    Value wanted;
                    wanted.native = false;
                    if (shapeOf(way.first) == Shape::Switch) {
                        wanted.number = 1;
                    } else if (reference && askedFor(*reference, way.first) &&
                               consistency::effective(*reference, way.first).number >= (way.atLeast > 1 ? way.atLeast : 0)) {
                        wanted = consistency::effective(*reference, way.first);
                        wanted.native = false;
                    } else if (way.atLeast > 1) {
                        wanted.number = way.atLeast;
                    } else {
                        continue;
                    }
                    now[size_t(way.first)] = wanted;
                    result.changes.emplace_back(way.first, wanted);
                    changed = progress = true;
                    break;
                }
                if (!changed) result.open.push_back(rule);
            }
            if (!progress) break;
        }
        return result;
    }

    std::string describe(const Rule &rule) {
        std::string text;
        for (const auto &way : rule.ways) {
            if (!text.empty()) text += lang::text("ui.needs.or");
            if (way.first != way.end()) text += lang::text("ui.needs.elite_rank"); // the one range of the table
            else if (way.atLeast > 1)
                text += lang::format("ui.needs.at_least", {settingInfo(way.first).label, std::to_string(way.atLeast)});
            else text += lang::format("ui.needs.setting", {settingInfo(way.first).label});
        }
        return text;
    }
}

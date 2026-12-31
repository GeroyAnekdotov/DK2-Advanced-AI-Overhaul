// Created and maintained by GeroyAnekdotov.
// Copyright (c) 2026 GeroyAnekdotov.
#include "import.h"

#include "app_version.h"
#include "catalog.h"
#include "lang.h"
#include "launcher.h"
#include "value_codec.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fstream>

namespace aaocm {
    namespace B = behavior;

    const std::vector<ChangedDefault> &changedDefaults() {
        static const std::vector<ChangedDefault> table = [] {
            const auto at = [](const char *section, const char *key) { return EntryId(findEntry(section, key)); };
            return std::vector<ChangedDefault>{
                // Sight of Evil is off in every AAO profile.
                {B::FnSightOfEvil, "\"native\"", "false", B::TrnPitHeal, "0.2.0-test.33"},
                {B::MaxImps, "\"native\"", "15", B::SplHealImps, "0.9.7"},
                {B::ConInitialTilesPercent, "50", "100", B::SplHealImps, "0.9.7"},
                // 0.9.8: new supplied values of AAO - Normal and AAO - Easy. A file of a published version that still has
                // the value it was supplied with takes the new one; a value the player chose stays.
                {B::ConInitialTilesPercent, "50", "80", B::SplHealImps, "0.9.8"}, // a file from before 0.9.7
#include "changed_defaults_0_9_8.inc"
            };
        }();
        return table;
    }

    namespace {
        std::string shortened(const std::string &text) {
            return text.size() > 60 ? text.substr(0, 57) + "..." : text;
        }
    }

    namespace {
        // The value text of a key the present schema does not know, or "" when the file does not name it.
        std::string rawValue(const ConfigDocument &document, std::string_view section, std::string_view key) {
            std::string at;
            for (int number = 1; number <= document.lineCount(); ++number) {
                const LexedLine line = lexLine(document.lineText(number));
                if (line.kind == LexedLine::Header) at = line.section;
                else if (line.kind == LexedLine::KeyValue && at == section && line.key == key)
                    return document.lineText(number).substr(line.valueBegin, line.valueEnd - line.valueBegin);
            }
            return {};
        }
        std::vector<std::string> listNames(const std::string &value) {
            std::vector<std::string> names;
            for (size_t from = value.find('"'); from != std::string::npos && value.find('[') != std::string::npos;) {
                const size_t to = value.find('"', from + 1);
                if (to == std::string::npos) break;
                names.push_back(value.substr(from + 1, to - from - 1));
                from = value.find('"', to + 1);
            }
            return names;
        }
        std::string listText(const std::vector<std::string> &names) {
            std::string text = "[";
            for (size_t i = 0; i < names.size(); ++i) text += (i ? ", \"" : "\"") + names[i] + "\"";
            return text + "]";
        }
        bool contains(const std::vector<std::string> &names, const std::string &name) {
            return std::find(names.begin(), names.end(), name) != names.end();
        }
        // Entries without a successor, or with one templeRules gives: they are not reported as unknown.
        bool retired(std::string_view section, std::string_view key) {
            return section == "creatures.expel.surplus_action" ||
                (section == "creatures.sacrifice" && (key == "check_interval_ticks" || key == "ingredient_wait_ticks")) ||
                (section == "creatures.sacrifice.recipes" && key == "imp") ||
                (section == "prisoners" && key == "heal_from_category");
        }
    }

    bool templeRules(const ConfigDocument &old, std::map<EntryId, std::string> &values) {
        if (rawValue(old, "creatures.expel.surplus_action", "goblin").empty()) return false;
        const auto entry = [&](const char *section, const char *key) {
            const int id = findEntry(section, key);
            return id < 0 ? std::string(nativeText) : old.valueText(EntryId(id));
        };
        if (old.valueText(B::SacEnabled) != "true") return true;
        std::vector<std::string> before = listNames(old.valueText(B::ExpelAlways)), after = before;
        for (const auto &creature : B::creatureNames) {
            const std::string name = creature.name;
            const std::string action = rawValue(old, "creatures.expel.surplus_action", name);
            const std::string keep = entry("creatures.expel.keep", creature.name);
            std::string maximum = entry("creatures.expel.maximum", creature.name);
            if (!listNames(entry("creatures.expel.if_rooms_exist", creature.name)).empty()) {
                if (keep == nativeText || keep == "0") {
                    if (!contains(after, name)) after.push_back(name);
                } else if (maximum == nativeText || std::atoi(keep.c_str()) < std::atoi(maximum.c_str())) {
                    maximum = keep;
                }
            }
            values[EntryId(findEntry("creatures.sacrifice.maximum", creature.name))] =
                contains(after, name) ? std::string(nativeText) : maximum;
            if (action != "\"sacrifice_only\"") continue;
            before.erase(std::remove(before.begin(), before.end(), name), before.end());
            values[EntryId(findEntry("creatures.expel.if_rooms_exist", creature.name))] = "[]";
            values[EntryId(findEntry("creatures.expel.maximum", creature.name))] = std::string(nativeText);
        }
        values[B::ExpelAlways] = listText(before);
        values[B::SacAlways] = listText(after);
        return true;
    }

    std::string carrySettings(const std::string &oldBytes, const std::string *oldDefault, const std::string &templateBytes,
                              CarryReport &report, unsigned profileId) {
        const ConfigDocument old = ConfigDocument::fromBytes(oldBytes);
        const ConfigDocument before = ConfigDocument::fromBytes(oldDefault ? *oldDefault : std::string());
        ConfigDocument result = ConfigDocument::fromBytes(templateBytes);
        // The user's rules of the retired layout, when they differ from the ones that file was supplied with.
        std::map<EntryId, std::string> moved, movedBefore;
        if (templeRules(old, moved) && oldDefault && templeRules(before, movedBefore))
            for (const auto &[id, value] : movedBefore)
                if (const auto own = moved.find(id); own != moved.end() && own->second == value) moved.erase(own);
        for (int i = 0; i < B::Count; ++i) {
            const EntryId id = EntryId(i);
            const auto rule = moved.find(id);
            // Not named: the old file left it to its version; this version's value stands.
            if (rule == moved.end() && !old.present(id)) continue;
            const std::string value = rule != moved.end() ? rule->second : old.valueText(id);
            if (value == result.valueText(id)) continue;
            if (rule != moved.end()) {
                // carried as it is
            } else if (oldDefault) {
                if (before.valueText(id) == value) continue; // the user never changed it
            } else {
                bool replaced = false;
                for (const auto &change : changedDefaults())
                    replaced |= change.id == id && value == change.oldValue && !old.present(change.marker) &&
                        (!change.newValue || result.valueText(id) == change.newValue) &&
                        (!change.profile || change.profile == profileId);
                if (replaced) continue;
            }
            const std::string shipped = result.valueText(id);
            if (!result.setValueText(id, value)) {
                report.notes.push_back(lang::format("message.import.note_cannot_write", {entryName(id), shortened(value)}));
                continue;
            }
            bool refused = false;
            for (const auto &problem : result.validate()) refused |= problem.id == i;
            if (refused) {
                result.setValueText(id, shipped);
                report.notes.push_back(lang::format("message.import.note_not_accepted", {entryName(id), shortened(value)}));
                continue;
            }
            ++report.carried;
        }
        // Sacrifices are not introduced into a file written before they existed, so it
        // keeps its behaviour. The rest of their settings take this version's values, which act only with the switch on.
        if (!old.present(B::SacEnabled) && result.present(B::SacEnabled)) {
            const std::string shipped = result.valueText(B::SacEnabled);
            if (shipped != "false" && shipped != "\"native\"" && result.setValueText(B::SacEnabled, "false"))
                report.sacrificesKeptOff = true;
        }
        // Keys of the old file that this version does not know (retired or renamed entries).
        std::string section;
        for (int number = 1; number <= old.lineCount(); ++number) {
            const LexedLine line = lexLine(old.lineText(number));
            if (line.kind == LexedLine::Header) section = line.section;
            if (line.kind != LexedLine::KeyValue || findEntry(section, line.key) >= 0 || retired(section, line.key))
                continue;
            report.notes.push_back(lang::format("message.import.note_unknown_setting", {section + "." + line.key}));
        }
        const std::string bytes = result.toBytes();
        report.changed = bytes != oldBytes;
        return bytes;
    }

    std::string schemaKey(unsigned profile) {
        return "schema." + toUtf8(fs::path(aao::profiles::table[profile].file).stem().wstring());
    }
    const char *schemaVersion() { return AAOCM_SCHEMA_VERSION; }

    namespace {
        // Carries one profile's file from `oldBytes`; writes it (with a backup of the present file) when it differs.
        std::string carryProfile(const Install &install, unsigned profile, const std::string &oldBytes,
                                 const std::string *oldDefault, bool &ok) {
            const ProfileFiles own = profileFiles(install, profile);
            const std::string label = profileLabel(profile);
            std::string templateBytes, error;
            ok = false;
            if (!readFile(own.defaults, templateBytes, error)) return lang::format("message.import.default_missing", {label});
            CarryReport report;
            const std::string bytes =
                carrySettings(oldBytes, oldDefault, templateBytes, report, aao::profiles::table[profile].id);
            if (!ConfigDocument::fromBytes(bytes).validate().empty())
                return lang::format("message.import.result_invalid", {label});
            std::string present;
            std::error_code code;
            const bool exists = fs::exists(own.active, code) && readFile(own.active, present, error);
            if (!exists || present != bytes) {
                if (exists && !backupProfileFile(install, profile, error) && !error.empty())
                    return lang::format("message.import.no_backup", {label, error});
                if (!writeProfileFile(install, profile, bytes, error))
                    return lang::format("message.import.write_failed", {label, error});
            }
            ok = true;
            const std::string sacrifices =
                report.sacrificesKeptOff ? " " + lang::format("message.import.sacrifices_kept_off", {label}) : std::string();
            if (report.notes.empty())
                return lang::format("message.import.kept", {label, std::to_string(report.carried)}) + sacrifices;
            std::string notes;
            for (size_t i = 0; i < report.notes.size(); ++i) notes += (i ? "; " : "") + report.notes[i];
            return lang::format("message.import.kept_left_out", {label, std::to_string(report.carried), notes}) + sacrifices;
        }
    }

    std::string officialKey(unsigned profile) {
        return "official." + toUtf8(fs::path(aao::profiles::table[profile].file).stem().wstring());
    }
    std::string settingsMark(const ConfigDocument &document) { // FNV-1a over every setting and its value
        uint64_t hash = 0xCBF29CE484222325u;
        for (int i = 0; i < B::Count; ++i)
            for (const char c : entryName(EntryId(i)) + "=" + document.valueText(EntryId(i)) + "\n")
                hash = (hash ^ static_cast<unsigned char>(c)) * 0x100000001B3u;
        char text[17];
        std::snprintf(text, sizeof(text), "%016llx", static_cast<unsigned long long>(hash));
        return text;
    }
    OfficialState officialState(const ConfigDocument &active, const ConfigDocument &defaults) {
        OfficialState state;
        for (int i = 0; i < B::Count; ++i)
            state.differing += !(decode(EntryId(i), active.valueText(EntryId(i))) == decode(EntryId(i), defaults.valueText(EntryId(i))));
        state.rejected = !active.validate().empty();
        return state;
    }
    TransferResult restoreOfficial(const Install &install, unsigned profile) {
        TransferResult result;
        std::string bytes;
        if (profile >= aao::profiles::count) {
            result.error = lang::text("message.install.unknown_profile");
            return result;
        }
        if (!readFile(profileFiles(install, profile).defaults, bytes, result.error)) {
            result.error = lang::format("message.import.default_missing", {profileLabel(profile)});
            return result;
        }
        bool ran = false;
        result.rejected = !acceptedByChecker(install, bytes, ran, result.error);
        if (result.rejected) return result;
        result.backup = backupProfileFile(install, profile, result.error).has_value();
        if (!result.backup && !result.error.empty()) {
            result.error = lang::format("message.import.no_backup", {profileLabel(profile), result.error});
            return result;
        }
        if (!writeProfileFile(install, profile, bytes, result.error)) return result;
        writeSettings({{schemaKey(profile), schemaVersion()}, {officialKey(profile), settingsMark(ConfigDocument::fromBytes(bytes))}});
        result.ok = true;
        return result;
    }

    namespace {
        // A profile the launcher does not edit: true when its file is the supplied one, or was the supplied one of an earlier
        // version and is replaced now. False: the player's own file, which is never replaced without the player's word.
        bool followsOfficial(const Install &install, unsigned profile, const std::map<std::string, std::string> &settings,
                             std::map<std::string, std::string> &records, std::vector<std::string> &lines) {
            const ProfileFiles own = profileFiles(install, profile);
            std::string supplied, present, error;
            std::error_code code;
            if (!readFile(own.defaults, supplied, error)) return false;
            const std::string mark = settingsMark(ConfigDocument::fromBytes(supplied));
            const auto seen = settings.find(officialKey(profile));
            if (fs::exists(own.active, code)) {
                if (!readFile(own.active, present, error)) return false;
                const ConfigDocument active = ConfigDocument::fromBytes(present);
                if (!officialState(active, ConfigDocument::fromBytes(supplied)).official()) {
                    if (seen == settings.end() || seen->second != settingsMark(active)) return false;
                    const TransferResult result = restoreOfficial(install, profile);
                    if (!result.ok) {
                        lines.push_back(lang::format("message.import.write_failed", {profileLabel(profile), result.error}));
                        return false;
                    }
                    lines.push_back(lang::format("message.import.official_updated", {profileLabel(profile), schemaVersion()}));
                }
            }
            if (seen == settings.end() || seen->second != mark) records[officialKey(profile)] = mark;
            return true;
        }
    }

    std::vector<std::string> upgradeProfiles(const Install &install, const std::map<std::string, std::string> &settings) {
        std::vector<std::string> lines;
        std::map<std::string, std::string> records;
        for (unsigned profile = 0; profile < aao::profiles::count; ++profile) {
            const std::string key = schemaKey(profile);
            const auto record = settings.find(key);
            const bool current = record != settings.end() && record->second == schemaVersion();
            if (keepsItsStrategy(profile) && followsOfficial(install, profile, settings, records, lines)) {
                if (!current) records[key] = schemaVersion();
                continue;
            }
            if (current) continue;
            const ProfileFiles own = profileFiles(install, profile);
            std::error_code code;
            std::string bytes, error;
            if (!fs::is_regular_file(own.defaults, code)) continue; // not an installation of this version's layout
            std::string oldDefault;
            bool hasDefault = false; // the old file's own default was replaced by this version's: none is known
            if (!fs::exists(own.active, code)) {
                // The file of the earlier name, whose default an extracted archive did not replace. Without one the file is
                // made from the default when it is first opened: nothing to carry.
                const ProfileFiles earlier = legacyFiles(install.dir, profile);
                if (earlier.active.empty() || !fs::is_regular_file(earlier.active, code) ||
                    !readFile(earlier.active, bytes, error)) {
                    records[key] = schemaVersion();
                    continue;
                }
                hasDefault = fs::is_regular_file(earlier.defaults, code) && readFile(earlier.defaults, oldDefault, error);
            } else if (!readFile(own.active, bytes, error)) {
                continue;
            }
            bool ok = false;
            const std::string line = carryProfile(install, profile, bytes, hasDefault ? &oldDefault : nullptr, ok);
            std::string now;
            if (ok && readFile(own.active, now, error) && now != bytes)
                lines.push_back(lang::format("message.import.updated", {line, schemaVersion()}));
            else if (!ok) lines.push_back(line);
            if (ok) records[key] = schemaVersion();
        }
        if (!records.empty()) writeSettings(records);
        return lines;
    }

    bool importSettings(const Install &install, const fs::path &from, std::vector<std::string> &lines, std::string &error) {
        std::error_code code;
        fs::path source = from;
        if (!holdsConfiguration(source) && holdsConfiguration(source / aaoFolder)) source /= aaoFolder;
        if (!holdsConfiguration(source)) {
            error = lang::text("message.import.no_configuration");
            return false;
        }
        if (fs::equivalent(source, install.dir, code)) {
            error = lang::text("message.import.same_installation");
            return false;
        }
        std::map<std::string, std::string> records;
        for (unsigned profile = 0; profile < aao::profiles::count; ++profile) {
            const fs::path file = aao::profiles::table[profile].file;
            fs::path active = source / file;
            fs::path defaults = source / (file.stem().wstring() + L".default.toml");
            if (!fs::is_regular_file(active, code)) // an installation of an earlier version
                if (const ProfileFiles earlier = legacyFiles(source, profile); !earlier.active.empty()) {
                    active = earlier.active;
                    defaults = earlier.defaults;
                }
            std::string bytes, oldDefault, problem;
            if (!fs::is_regular_file(active, code) || !readFile(active, bytes, problem)) continue;
            if (keepsItsStrategy(profile)) {
                lines.push_back(lang::format("message.import.not_edited_here", {profileLabel(profile)}));
                continue;
            }
            const bool hasDefault = fs::is_regular_file(defaults, code) && readFile(defaults, oldDefault, problem);
            bool ok = false;
            lines.push_back(carryProfile(install, profile, bytes, hasDefault ? &oldDefault : nullptr, ok));
            if (ok) records[schemaKey(profile)] = schemaVersion();
            // My Keeper's starting point belongs to its settings: the other installation's comes too, or none does.
            if (ok && profile == myKeeper()) {
                const fs::path start = source / startFile(install).filename();
                std::string record;
                if (fs::is_regular_file(start, code) && readFile(start, record, problem)) writeStartFile(install, record, problem);
                else removeStartFile(install, problem);
            }
        }
        if (lines.empty()) {
            error = lang::text("message.import.no_profile_file");
            return false;
        }
        // The launcher's preferences: every line of the other installation's AAO_ConfigManager.ini but the remembered
        // game folder and the records of its own files.
        std::ifstream ini(source / L"AAO_ConfigManager.ini");
        unsigned preferences = 0;
        for (std::string line; std::getline(ini, line);) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            const size_t equals = line.find('=');
            if (equals == std::string::npos || equals == 0) continue;
            const std::string key = line.substr(0, equals);
            if (key == "install" || key.rfind("schema.", 0) == 0 || key.rfind("official.", 0) == 0) continue;
            records[key] = line.substr(equals + 1);
            ++preferences;
        }
        if (!writeSettings(records)) lines.push_back(lang::text("message.import.preferences_not_written"));
        else if (preferences)
            lines.push_back(lang::format("message.import.preferences_imported", {std::to_string(preferences)}));
        else lines.push_back(lang::text("message.import.preferences_none"));
        return true;
    }

    namespace {
        // The settings the launcher shows in no profile (the strategy of AAO - Hard among them) at the values of `own`. Returns
        // how many were others.
        unsigned withoutUnseen(ConfigDocument &document, const ConfigDocument &own) {
            std::vector<bool> shown(B::Count, false);
            for (const auto &info : settings()) shown[size_t(info.id)] = true;
            unsigned changed = 0;
            for (int i = 0; i < B::Count; ++i)
                if (!shown[size_t(i)] && document.valueText(EntryId(i)) != own.valueText(EntryId(i)))
                    changed += document.setValueText(EntryId(i), own.valueText(EntryId(i)));
            return changed;
        }
        // The advanced AI settings of `document` at the values of `own`, for a profile that does not offer them. Returns how
        // many were others.
        unsigned withoutAdvancedAi(ConfigDocument &document, const ConfigDocument &own) {
            unsigned changed = 0;
            for (const auto &info : settings())
                if (info.advancedAi && document.valueText(info.id) != own.valueText(info.id))
                    changed += document.setValueText(info.id, own.valueText(info.id));
            return changed;
        }
    }

    bool importFile(const fs::path &file, const std::string &templateBytes, std::string &bytes, CarryReport &report,
                    std::string &error, bool advancedAi) {
        std::string old;
        if (!readFile(file, old, error)) return false;
        const ConfigDocument document = ConfigDocument::fromBytes(old);
        bool any = false;
        for (int i = 0; i < B::Count && !any; ++i) any = document.present(EntryId(i));
        if (!any) {
            error = lang::text("message.import.no_settings_in_file");
            return false;
        }
        bytes = carrySettings(old, nullptr, templateBytes, report);
        if (!advancedAi) {
            ConfigDocument result = ConfigDocument::fromBytes(bytes);
            const ConfigDocument own = ConfigDocument::fromBytes(templateBytes);
            if (const unsigned left = withoutAdvancedAi(result, own) + withoutUnseen(result, own)) {
                bytes = result.toBytes();
                report.notes.push_back(lang::format("message.import.advanced_left_out", {std::to_string(left)}));
            }
        }
        if (ConfigDocument::fromBytes(bytes).validate().empty()) return true;
        error = lang::format("message.import.result_invalid", {toUtf8(file.filename().wstring())});
        return false;
    }

    std::string completeSettings(const ConfigDocument &source, const std::string &templateBytes) {
        ConfigDocument result = ConfigDocument::fromBytes(templateBytes);
        for (int i = 0; i < B::Count; ++i) result.setValueText(EntryId(i), source.valueText(EntryId(i)));
        return result.toBytes();
    }

    bool acceptedByChecker(const Install &install, const std::string &bytes, bool &ran, std::string &output) {
        const CheckResult check = runChecker(install, bytes);
        ran = check.ran;
        if (check.ran && check.exitCode != 0) {
            output = check.output.empty() ? std::string(lang::text("ui.save.checker_no_message")) : check.output;
            return false;
        }
        if (!check.ran && install.version != AAOCM_SCHEMA_VERSION) {
            output = lang::format("ui.save.checker_missing_version", {install.version, AAOCM_SCHEMA_VERSION});
            return false;
        }
        return true;
    }

    namespace {
        // Whether `bytes` holds every setting of the source and the game accepts it.
        bool verified(const Install &install, const ConfigDocument &source, const std::string &bytes, TransferResult &result) {
            const ConfigDocument document = ConfigDocument::fromBytes(bytes);
            for (int i = 0; i < B::Count; ++i)
                if (document.valueText(EntryId(i)) != source.valueText(EntryId(i))) {
                    result.error = lang::format("message.import.note_cannot_write",
                                                {entryName(EntryId(i)), shortened(source.valueText(EntryId(i)))});
                    return false;
                }
            for (const auto &problem : document.validate())
                result.error += (result.error.empty() ? "" : "\n") + problem.entry + ": " + problem.reason;
            bool ran = false;
            result.rejected = !result.error.empty() || !acceptedByChecker(install, bytes, ran, result.error);
            return !result.rejected;
        }
    }

    TransferResult exportSettings(const Install &install, const ConfigDocument &source, const std::string &templateBytes,
                                  const fs::path &file) {
        TransferResult result;
        bool complete = true;
        for (int i = 0; i < B::Count; ++i) complete &= source.present(EntryId(i));
        const std::string bytes = complete ? source.toBytes() : completeSettings(source, templateBytes);
        if (verified(install, source, bytes, result)) result.ok = writeExportFile(file, bytes, result.error);
        return result;
    }

    TransferResult copySettings(const Install &install, const ConfigDocument &source, unsigned target, unsigned from) {
        TransferResult result;
        if (target >= aao::profiles::count) {
            result.error = lang::text("message.install.unknown_profile");
            return result;
        }
        if (keepsItsStrategy(target)) {
            result.error = lang::format("message.import.not_edited_here", {profileLabel(target)});
            return result;
        }
        std::string templateBytes;
        if (!readFile(profileFiles(install, target).defaults, templateBytes, result.error)) {
            result.error = lang::format("message.import.default_missing", {profileLabel(target)});
            return result;
        }
        ConfigDocument wanted = ConfigDocument::fromBytes(completeSettings(source, templateBytes));
        const bool strategy = keepsItsStrategy(from); // AAO - Hard's strategy does not leave its profile unseen
        const ConfigDocument own = ConfigDocument::fromBytes(templateBytes);
        if (!offersAdvancedAi(target) || strategy) result.leftOut = withoutAdvancedAi(wanted, own);
        if (strategy) result.leftOut += withoutUnseen(wanted, own);
        const std::string bytes = wanted.toBytes();
        if (!verified(install, wanted, bytes, result)) return result;
        result.backup = backupProfileFile(install, target, result.error).has_value();
        if (!result.backup && !result.error.empty()) {
            result.error = lang::format("message.import.no_backup", {profileLabel(target), result.error});
            return result;
        }
        if (!writeProfileFile(install, target, bytes, result.error)) return result;
        writeSettings({{schemaKey(target), schemaVersion()}});
        result.ok = true;
        return result;
    }

    namespace {
        // The first line of the record names the profile and the version; the settings follow.
        constexpr std::string_view startMark = "# AAO starting point of My Keeper: ";

        std::string startHeader(unsigned from) {
            return std::string(startMark) + aao::profiles::table[from].name + ", AAO " + schemaVersion() +
                   ". Written by the launcher; the game does not read it.\n";
        }
        // The supplied settings of a profile. False when the file is missing or leaves a setting out.
        bool suppliedSettings(const Install &install, unsigned profile, std::string &bytes) {
            std::string error;
            if (!readFile(profileFiles(install, profile).defaults, bytes, error)) return false;
            const ConfigDocument document = ConfigDocument::fromBytes(bytes);
            for (int i = 0; i < B::Count; ++i)
                if (!document.present(EntryId(i))) return false;
            return document.validate().empty();
        }
    }

    std::vector<unsigned> startingProfiles() {
        std::vector<unsigned> result;
        for (const unsigned profile : offeredProfiles())
            if (profile != myKeeper() && !keepsItsStrategy(profile)) result.push_back(profile);
        return result;
    }

    StartingPoint readStartingPoint(const Install &install) {
        StartingPoint start;
        std::string bytes, error;
        std::error_code code;
        if (!fs::is_regular_file(startFile(install), code) || !readFile(startFile(install), bytes, error)) return start;
        const size_t line = bytes.find('\n');
        if (!bytes.starts_with(startMark) || line == std::string::npos) return start;
        const std::string header = bytes.substr(startMark.size(), line - startMark.size());
        const size_t comma = header.find(", AAO ");
        const int profile = aao::profiles::fromName(header.substr(0, comma).c_str());
        if (comma == std::string::npos || profile < 0 || unsigned(profile) == myKeeper()) return start;
        start.values = ConfigDocument::fromBytes(bytes.substr(line + 1));
        start.profile = profile;
        const size_t from = comma + 6;
        start.version = header.substr(from, header.find(". ", from) - from);
        return start;
    }

    TransferResult startMyKeeper(const Install &install, int from) {
        TransferResult result;
        const unsigned target = myKeeper();
        const unsigned source = from == fromOriginal ? target : unsigned(from);
        if (target >= aao::profiles::count || source >= aao::profiles::count || (from != fromOriginal && source == target)) {
            result.error = lang::text("message.install.unknown_profile");
            return result;
        }
        std::string own, reference;
        if (!suppliedSettings(install, target, own) || !suppliedSettings(install, source, reference)) {
            result.error = lang::format("message.start.incomplete", {profileLabel(source)});
            return result;
        }
        const ConfigDocument settings = ConfigDocument::fromBytes(reference);
        const std::string bytes = completeSettings(settings, own); // My Keeper's comments and order, the reference's values
        if (!verified(install, settings, bytes, result)) return result;
        result.backup = backupProfileFile(install, target, result.error).has_value();
        if (!result.backup && !result.error.empty()) {
            result.error = lang::format("message.import.no_backup", {profileLabel(target), result.error});
            return result;
        }
        // The record first: with it a failure of the second write can be taken back, so that the two always agree.
        std::string before, ignored;
        std::error_code code;
        const bool recorded = fs::is_regular_file(startFile(install), code) && readFile(startFile(install), before, ignored);
        if (from == fromOriginal ? !removeStartFile(install, result.error)
                                 : !writeStartFile(install, startHeader(source) + bytes, result.error))
            return result;
        if (!writeProfileFile(install, target, bytes, result.error)) {
            if (recorded) writeStartFile(install, before, ignored);
            else removeStartFile(install, ignored);
            return result;
        }
        writeSettings({{schemaKey(target), schemaVersion()}});
        result.ok = true;
        return result;
    }

    unsigned changedSince(const Install &install, const StartingPoint &start) {
        std::string bytes;
        if (start.profile == fromOriginal || !suppliedSettings(install, unsigned(start.profile), bytes)) return 0;
        const ConfigDocument now = ConfigDocument::fromBytes(bytes);
        unsigned changed = 0;
        for (int i = 0; i < B::Count; ++i) changed += now.valueText(EntryId(i)) != start.values.valueText(EntryId(i));
        return changed;
    }
}

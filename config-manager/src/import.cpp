// Created and maintained by GeroyAnekdotov.
// Copyright (c) 2026 GeroyAnekdotov.
#include "import.h"

#include "app_version.h"
#include "lang.h"
#include "launcher.h"

#include <fstream>

namespace aaocm {
    namespace B = behavior;

    const std::vector<ChangedDefault> &changedDefaults() {
        // Sight of Evil is off in every AAO profile.
        static const std::vector<ChangedDefault> table = {
            {B::FnSightOfEvil, "\"native\"", B::TrnPitHeal, "0.2.0-test.33"},
        };
        return table;
    }

    namespace {
        std::string shortened(const std::string &text) {
            return text.size() > 60 ? text.substr(0, 57) + "..." : text;
        }
    }

    std::string carrySettings(const std::string &oldBytes, const std::string *oldDefault, const std::string &templateBytes,
                              CarryReport &report) {
        const ConfigDocument old = ConfigDocument::fromBytes(oldBytes);
        const ConfigDocument before = ConfigDocument::fromBytes(oldDefault ? *oldDefault : std::string());
        ConfigDocument result = ConfigDocument::fromBytes(templateBytes);
        for (int i = 0; i < B::Count; ++i) {
            const EntryId id = EntryId(i);
            if (!old.present(id)) continue; // not named: the old file left it to its version; this version's value stands
            const std::string value = old.valueText(id);
            if (value == result.valueText(id)) continue;
            if (oldDefault) {
                if (before.valueText(id) == value) continue; // the user never changed it
            } else {
                bool replaced = false;
                for (const auto &change : changedDefaults())
                    replaced |= change.id == id && value == change.oldValue && !old.present(change.marker);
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
        // Keys of the old file that this version does not know (retired or renamed entries).
        std::string section;
        for (int number = 1; number <= old.lineCount(); ++number) {
            const LexedLine line = lexLine(old.lineText(number));
            if (line.kind == LexedLine::Header) section = line.section;
            if (line.kind != LexedLine::KeyValue || findEntry(section, line.key) >= 0) continue;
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
            const std::string bytes = carrySettings(oldBytes, oldDefault, templateBytes, report);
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
            if (report.notes.empty()) return lang::format("message.import.kept", {label, std::to_string(report.carried)});
            std::string notes;
            for (size_t i = 0; i < report.notes.size(); ++i) notes += (i ? "; " : "") + report.notes[i];
            return lang::format("message.import.kept_left_out", {label, std::to_string(report.carried), notes});
        }
    }

    std::vector<std::string> upgradeProfiles(const Install &install, const std::map<std::string, std::string> &settings) {
        std::vector<std::string> lines;
        std::map<std::string, std::string> records;
        for (unsigned profile = 0; profile < aao::profiles::count; ++profile) {
            const std::string key = schemaKey(profile);
            const auto record = settings.find(key);
            if (record != settings.end() && record->second == schemaVersion()) continue;
            const ProfileFiles own = profileFiles(install, profile);
            std::error_code code;
            std::string bytes, error;
            if (!fs::is_regular_file(own.defaults, code)) continue; // not an installation of this version's layout
            if (!fs::exists(own.active, code)) { // made from the default when it is first opened: nothing to carry
                records[key] = schemaVersion();
                continue;
            }
            if (!readFile(own.active, bytes, error)) continue;
            bool ok = false;
            // The old file's own default was replaced by this version's: none is known.
            const std::string line = carryProfile(install, profile, bytes, nullptr, ok);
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
            const fs::path active = source / file;
            const fs::path defaults = source / (file.stem().wstring() + L".default.toml");
            std::string bytes, oldDefault, problem;
            if (!fs::is_regular_file(active, code) || !readFile(active, bytes, problem)) continue;
            const bool hasDefault = fs::is_regular_file(defaults, code) && readFile(defaults, oldDefault, problem);
            bool ok = false;
            lines.push_back(carryProfile(install, profile, bytes, hasDefault ? &oldDefault : nullptr, ok));
            if (ok) records[schemaKey(profile)] = schemaVersion();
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
            if (key == "install" || key.rfind("schema.", 0) == 0) continue;
            records[key] = line.substr(equals + 1);
            ++preferences;
        }
        if (!writeSettings(records)) lines.push_back(lang::text("message.import.preferences_not_written"));
        else if (preferences)
            lines.push_back(lang::format("message.import.preferences_imported", {std::to_string(preferences)}));
        else lines.push_back(lang::text("message.import.preferences_none"));
        return true;
    }
}

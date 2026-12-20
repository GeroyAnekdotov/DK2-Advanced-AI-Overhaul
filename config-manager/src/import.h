// Created and maintained by GeroyAnekdotov.
// Copyright (c) 2026 GeroyAnekdotov.
#pragma once

// Carrying a keeper's settings into the configuration of this version.
//
// A profile's file is never replaced by an older one. The result is always the supplied default of this version, with
// its comments, order and new entries, into which the user's values are written by their keys:
//   - a value of the old file goes over when the old file's own supplied default is known and the value differs from
//     it (the user changed it), or when that default is not known and the value is not one a later version replaced
//     (changedDefaults below);
//   - every other entry keeps the value this version ships: new entries start with their supplied defaults, and a
//     default this version changed on purpose arrives unless the user had chosen otherwise;
//   - a key this version does not know, and a value it does not accept, are left out and named in the report.
//
// Two uses:
//   upgrade  after a newer AAO archive was extracted over an installation: the profile's own file is still the old one
//            and its old default was replaced. AAO_ConfigManager.ini records the version each profile's file was last
//            carried to ("schema.<file stem>"); a file with another record is carried once, with a backup;
//   import   "Import settings...": from another AAO installation, whose own defaults are read beside its files; the
//            launcher's own preferences (AAO_ConfigManager.ini) come over too, except the remembered game folder.

#include "config_document.h"
#include "install.h"

#include <map>
#include <string>
#include <vector>

namespace aaocm {
    struct CarryReport {
        unsigned carried = 0;            // values of the old file written into the result
        std::vector<std::string> notes;  // "section.key = value: reason" for what was left out
        bool changed = false;            // the result differs from the old file's bytes
    };

    // A default that a version replaced on purpose: an old file that still has the old default takes the new one.
    struct ChangedDefault {
        EntryId id;
        const char *oldValue; // as written in the files shipped before
        EntryId marker;       // an entry that version introduced: a file that names it is not older, and keeps its value
        const char *since;    // the version that changed it
    };
    const std::vector<ChangedDefault> &changedDefaults();

    // The template's text with the old file's values carried by key (see above). `oldDefault` may be null.
    std::string carrySettings(const std::string &oldBytes, const std::string *oldDefault, const std::string &templateBytes,
                              CarryReport &report);

    // The record of AAO_ConfigManager.ini for a profile's file, and the version this program carries files to.
    std::string schemaKey(unsigned profile);
    const char *schemaVersion();

    // upgrade: every profile whose own file exists and whose record is not this version is carried, backed up and
    // written; the record is then set. Returns the lines to show ("AAO - Normal: 54 settings kept ..."); an error stops
    // nothing else and is one of the lines. `settings` are the ini's values as read.
    std::vector<std::string> upgradeProfiles(const Install &install, const std::map<std::string, std::string> &settings);

    // import: from the installation in `from` (a game folder or its AAO folder). False with `error` when it holds no
    // AAO configuration. `lines` as above.
    bool importSettings(const Install &install, const fs::path &from, std::vector<std::string> &lines, std::string &error);
}

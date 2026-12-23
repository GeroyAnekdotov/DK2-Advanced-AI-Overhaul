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
// Three uses:
//   upgrade  after a newer AAO archive was extracted over an installation: the profile's own file is still the old one
//            and its old default was replaced. AAO_ConfigManager.ini records the version each profile's file was last
//            carried to ("schema.<file stem>"); a file with another record is carried once, with a backup;
//   import   "Import settings...": from another AAO installation, whose own defaults are read beside its files; the
//            launcher's own preferences (AAO_ConfigManager.ini) come over too, except the remembered game folder;
//   file     "Import settings from a file...": one file, such as an exported one, for the profile being edited.
//
// Export and copying carry nothing over: they give every setting exactly as the editor shows it (completeSettings).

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
        bool sacrificesKeptOff = false;  // A file written before Temple sacrifices: they stay off in it
    };

    // A default that a version replaced on purpose: an old file that still has the old default takes the new one, in a
    // profile whose supplied file has that new value (My Keeper keeps its own). 0.9.8 replaced many defaults of
    // AAO - Normal and AAO - Easy at once (changed_defaults_0_9_8.inc): a player who never changed a value gets the new
    // profile whole, and every value the player chose stays.
    struct ChangedDefault {
        EntryId id;
        const char *oldValue; // as written in the files shipped before
        const char *newValue; // as written in the files of the version that changed it; null: any
        EntryId marker;       // an entry that version introduced: a file that names it is not older, and keeps its value
        const char *since;    // the version that changed it
        unsigned profile = 0; // the profile whose supplied value changed (its id in aao::profiles::table); 0: any, told
                              // by the new value alone. A row of one profile never acts on another profile's file,
                              // nor on a file whose profile is not known (a settings file imported by hand)
    };
    const std::vector<ChangedDefault> &changedDefaults();

    // The template's text with the old file's values carried by key (see above). `oldDefault` may be null. `profileId`
    // is the id of the profile the old file belongs to, 0 when that is not known.
    std::string carrySettings(const std::string &oldBytes, const std::string *oldDefault, const std::string &templateBytes,
                              CarryReport &report, unsigned profileId = 0);

    // The record of AAO_ConfigManager.ini for a profile's file, and the version this program carries files to.
    std::string schemaKey(unsigned profile);
    const char *schemaVersion();

    // The retired entries of the expulsion and the Temple (0.9.5 and 0.9.6): one set of rules with a "surplus action" per
    // creature became two, before and after the Temple. For an old file that had sacrifices on: a creature kept for the
    // Temple alone leaves the first set; the second gets every creature that was always expelled or expelled once its
    // rooms stood, and the maximum of the others. An old file with sacrifices off keeps the supplied second set, which
    // does nothing while they are off. `values` get [creatures.expel] and [creatures.sacrifice] entries as TOML text.
    // False: the file has no such entry.
    bool templeRules(const ConfigDocument &old, std::map<EntryId, std::string> &values);

    // upgrade: every profile whose own file exists and whose record is not this version is carried, backed up and
    // written; the record is then set. A profile without its own file whose file of the earlier name exists gets its own
    // from it; the old file stays as it is. Returns the lines to show ("AAO - Normal: 54 settings kept ..."); an error stops
    // nothing else and is one of the lines. `settings` are the ini's values as read.
    std::vector<std::string> upgradeProfiles(const Install &install, const std::map<std::string, std::string> &settings);

    // import: from the installation in `from` (a game folder or its AAO folder). False with `error` when it holds no
    // AAO configuration. `lines` as above.
    bool importSettings(const Install &install, const fs::path &from, std::vector<std::string> &lines, std::string &error);

    // file: the text for the editor made from one settings file on the profile's supplied default. Nothing is written.
    // False with `error` when the file cannot be read, names no keeper setting, or would not give a valid file.
    bool importFile(const fs::path &file, const std::string &templateBytes, std::string &bytes, CarryReport &report,
                    std::string &error);

    // The template's text with every setting as `source` has it, a setting the source does not name included ("native").
    std::string completeSettings(const ConfigDocument &source, const std::string &templateBytes);

    // The game's checker on a text. False: refused, `output` says why; or not checked although this program was made for
    // another version than the game's. `ran`: the checker gave a verdict.
    bool acceptedByChecker(const Install &install, const std::string &bytes, bool &ran, std::string &output);

    struct TransferResult {
        bool ok = false;
        bool rejected = false;     // the reader or the checker refused the text: `error` holds the checker's words
        bool backup = false;       // the replaced file is in AAO_Config_Backups
        std::string error;
    };
    // Export settings: the source as a complete file; its own text when it names every setting, else the template's. The
    // checker's verdict comes before anything is written.
    TransferResult exportSettings(const Install &install, const ConfigDocument &source, const std::string &templateBytes,
                                  const fs::path &file);
    // Copy settings to profile: every setting of the source into the target profile's file, on the target's supplied
    // default (its comments and order). Checked first; the present file is backed up; nothing else is written but the
    // version record of that file. The source profile and the supplied defaults are only read.
    TransferResult copySettings(const Install &install, const ConfigDocument &source, unsigned target);
}

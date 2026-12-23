#pragma once

// The player-facing texts of the AAO Configuration & Launcher, by stable key.
//
// Created and maintained by GeroyAnekdotov.
// Copyright (c) 2026 GeroyAnekdotov.
//
// Every text the window shows comes from a language file: a UTF-8 JSON object
//   { "language": "English", "texts": { "<key>": "<text>", ... } }
// in the launcher's resource folder, <launcher>\lang (resources.h). The launcher's settings file
// (AAO_ConfigManager.ini) names the file to use with `language=<file name>`; without it, en.json. A text is looked up in
// that file, then in en.json of the same folder, then in the English texts built into the program from en.json at build
// time (ui_texts.inc), so a missing or partial translation shows English and a missing folder still shows every text.
// A translation whose placeholders ({1}, {2}, ...) differ from the English text's is not used for that key, so that a
// mistake in a translation never drops a value from a message. Translators' guide: lang\TRANSLATING.txt.
//
// Keys: setting.<section.key>.label|list_label|description|details|original|unit, option.<section.key>.<value>,
// page.<page>.title|intro, group.<group>.title|intro, launcher.*, shared.*, ui.*, name.*, message.*.

#include <filesystem>
#include <initializer_list>
#include <string>
#include <vector>

namespace aaocm::lang {
    // Reads the language file `file` (a name in `folder`, or a path) and en.json of `folder`. Either may be missing.
    // Called once, before the first text is asked for; without a call only the built-in English texts are used.
    void load(const std::filesystem::path &folder, const std::string &file);

    // The text of `key`. A key no source has is recorded (missingKeys) and shown as the key itself, so that it is seen.
    const char *text(const char *key);
    inline const char *text(const std::string &key) { return text(key.c_str()); }
    // The same, or "" without recording anything when no source has the key (optional texts).
    const char *optional(const char *key);
    inline const char *optional(const std::string &key) { return optional(key.c_str()); }
    bool has(const char *key);
    inline bool has(const std::string &key) { return has(key.c_str()); }
    // The text of `key` with {1}, {2}, ... replaced by `values` in order.
    std::string format(const char *key, std::initializer_list<std::string> values);
    // `pattern` with {1}, {2}, ... replaced by `values` in order.
    std::string fill(const std::string &pattern, std::initializer_list<std::string> values);

    // What was loaded, for the About dialog: the language's name and the file, or the built-in English.
    std::string status();
    // Keys asked for that no source has; problems of the files read (unreadable, invalid, a placeholder mismatch).
    const std::vector<std::string> &missingKeys();
    const std::vector<std::string> &problems();
    // Every key of the built-in English texts, sorted (tests).
    std::vector<std::string> englishKeys();
    // The built-in English text of `key`, or "" when the program has none: what a text means whatever the language
    // file says (catalog.cpp tells the tick units by it).
    const char *english(const char *key);
    inline const char *english(const std::string &key) { return english(key.c_str()); }
}

// Created and maintained by GeroyAnekdotov.
// Copyright (c) 2026 GeroyAnekdotov.
// AAO behaviour configuration check: aao_config_check.exe <file>
//   and the catalogue of the settings: aao_config_check.exe --catalogue [file]
//   and what a file asks for without effect: aao_config_check.exe --idle <file>
//
// Reads AAO_Behavior_Normal.toml with the table and the reader the game uses (behavior_config.h) and prints every reason for
// which the game would reject it. The launcher runs it before the game, so an invalid file stops the launch with a
// clear message instead of a match played by the original computer player. It writes nothing.
//
// --catalogue prints every setting this build knows as JSON (setting_catalogue.h): its type, the values it takes, what
// "native" stands for, what it needs, and whether it is a strategic choice. With a file, the value the file sets as well;
// an invalid file gives its errors in place of a catalogue.
// --idle prints, as JSON, the settings the file names that the keeper would not use: those that lack a setting they need
// ("lacks") and those another setting has taken the place of ("replaced_by"). It is what the game writes as BEHAVIOR_IDLE.
// Exit codes: 0 the file is valid; 1 usage; 2 the file is invalid or cannot be read.

#include "behavior_config.h"
#include "setting_catalogue.h"
#include "setting_requirements.h"

int wmain(int argc, wchar_t **argv) {
    namespace behavior = aao::behavior;
    const bool catalogue = argc >= 2 && std::wstring_view(argv[1]) == L"--catalogue";
    const bool idle = argc == 3 && std::wstring_view(argv[1]) == L"--idle";
    if (argc != 2 && !(catalogue && argc == 3) && !idle) {
        std::puts("Usage: aao_config_check.exe <AAO_Behavior_Normal.toml>\n"
                  "       aao_config_check.exe --catalogue [file]\n"
                  "       aao_config_check.exe --idle <file>");
        return 1;
    }
    if (catalogue && argc == 2) {
        std::fputs(behavior::catalogue::json(nullptr).c_str(), stdout);
        return 0;
    }
    const wchar_t *const path = argv[catalogue || idle ? 2 : 1];
    std::string text;
    if (!behavior::readFile(path, text)) {
        std::printf("The behaviour configuration cannot be read (missing, locked or larger than 256 KiB): %ls\n", path);
        return 2;
    }
    const auto parsed = behavior::parse(text);
    if (parsed.ok() && catalogue) {
        std::fputs(behavior::catalogue::json(&parsed.config).c_str(), stdout);
        return 0;
    }
    if (parsed.ok() && idle) {
        const auto key = [](behavior::Id id) {
            return std::string(behavior::descriptors[id].section) + "." + behavior::descriptors[id].key;
        };
        std::string lacking, replaced;
        for (const auto &entry : behavior::idleSettings(parsed.config)) {
            std::string &list = entry.replaced ? replaced : lacking;
            list += (list.empty() ? "\n  {\"setting\": \"" : ",\n  {\"setting\": \"") + key(entry.setting) +
                (entry.replaced ? "\", \"replaced_by\": \"" : "\", \"lacks\": \"") +
                (entry.need == behavior::Count ? std::string("none") : key(entry.need)) + "\"}";
        }
        std::printf("{\"idle\": [%s%s], \"replaced\": [%s%s]}\n", lacking.c_str(), lacking.empty() ? "" : "\n", replaced.c_str(),
            replaced.empty() ? "" : "\n");
        return 0;
    }
    if (parsed.ok()) {
        std::printf("The behaviour configuration is valid: %u of %u entries named, %u set.\n", parsed.entries,
            unsigned(behavior::Count), parsed.config.overrides());
        return 0;
    }
    std::printf("The behaviour configuration is invalid, %u error%s: %ls\n", parsed.rejections,
        parsed.rejections == 1 ? "" : "s", path);
    for (const auto &error : parsed.errors) std::printf("  %s\n", error.c_str());
    if (parsed.rejections > parsed.errors.size())
        std::printf("  ... and %u more\n", unsigned(parsed.rejections - parsed.errors.size()));
    std::puts("One error rejects the whole file: the game would apply none of its values.");
    return 2;
}

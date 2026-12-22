// Created and maintained by GeroyAnekdotov.
// Copyright (c) 2026 GeroyAnekdotov.
// AAO behaviour configuration check: aao_config_check.exe <file>
//
// Reads AAO_Behavior_Normal.toml with the table and the reader the game uses (behavior_config.h) and prints every reason for
// which the game would reject it. The launcher runs it before the game, so an invalid file stops the launch with a
// clear message instead of a match played by the original computer player. It writes nothing.
// Exit codes: 0 the file is valid; 1 usage; 2 the file is invalid or cannot be read.

#include "behavior_config.h"

int wmain(int argc, wchar_t **argv) {
    namespace behavior = aao::behavior;
    if (argc != 2) {
        std::puts("Usage: aao_config_check.exe <AAO_Behavior_Normal.toml>");
        return 1;
    }
    std::string text;
    if (!behavior::readFile(argv[1], text)) {
        std::printf("The behaviour configuration cannot be read (missing, locked or larger than 256 KiB): %ls\n", argv[1]);
        return 2;
    }
    const auto parsed = behavior::parse(text);
    if (parsed.ok()) {
        std::printf("The behaviour configuration is valid: %u of %u entries named, %u set.\n", parsed.entries,
            unsigned(behavior::Count), parsed.config.overrides());
        return 0;
    }
    std::printf("The behaviour configuration is invalid, %u error%s: %ls\n", parsed.rejections,
        parsed.rejections == 1 ? "" : "s", argv[1]);
    for (const auto &error : parsed.errors) std::printf("  %s\n", error.c_str());
    if (parsed.rejections > parsed.errors.size())
        std::printf("  ... and %u more\n", unsigned(parsed.rejections - parsed.errors.size()));
    std::puts("One error rejects the whole file: the game would apply none of its values.");
    return 2;
}

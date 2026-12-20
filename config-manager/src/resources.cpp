// The launcher's resource folder (resources.h).
//
// Created and maintained by GeroyAnekdotov.
// Copyright (c) 2026 GeroyAnekdotov.

#include "resources.h"

#include "install.h"
#include "local_art.h"

#include <string_view>
#include <system_error>

namespace aaocm {
    namespace fs = std::filesystem;

    namespace {
        // AAO's own pictures by the name the interface asks for: config-manager/art, made by make_icons.py.
        struct Art {
            std::string_view name;
            std::wstring_view file;
        };
        constexpr Art art[] = {
            {"@AAO_APP", L"aao_app_256.png"},           // the title band and the About dialog
            {"@AAO_APP_SMALL", L"aao_app_64.png"},      // General and AAO - Normal
            {"@AAO_LAUNCH", L"aao_launch_64.png"},      // Launch game
            {"@AAO_EASY", L"aao_easy_64.png"},          // AAO - Easy
            {"@AAO_MYKEEPER", L"aao_mykeeper_64.png"},  // My Keeper
            {"@ITEM_GEMS", L"item_gems.png"},
            {"@ITEM_MANA_VAULT", L"item_mana_vault.png"},
            {"@ITEM_MAGIC", L"item_magic.png"},
            {"@ITEM_NEUTRAL_LEVEL", L"item_neutral_level.png"},
            {"@CREATURE_MAIDEN", L"creature_maiden.png"},
        };
    }

    fs::path launcherResources() {
        static const fs::path found = [] {
            const fs::path here = executableDir();
            for (const fs::path &candidate : {here / L"AAO" / L"Launcher", here / L"Launcher"}) {
                std::error_code error;
                if (fs::is_directory(candidate, error)) return candidate;
            }
            return fs::path();
        }();
        return found;
    }

    fs::path artFile(const std::string &name) {
        const fs::path folder = launcherResources();
        if (folder.empty()) return {};
        for (const auto &entry : art)
            if (entry.name == name) return folder / L"art" / entry.file;
        return {};
    }

    fs::path iconFile(const std::string &name) {
        const fs::path folder = launcherResources();
        const std::string file = shippedOriginalName(name);
        if (folder.empty() || file.empty()) return {};
        return folder / L"icons" / fs::path(file);
    }

    fs::path languageFolder() {
        const fs::path folder = launcherResources();
        return folder.empty() ? fs::path() : folder / L"lang";
    }
}

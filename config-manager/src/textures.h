// Created and maintained by GeroyAnekdotov.
// Copyright (c) 2026 GeroyAnekdotov.
#pragma once

// The game's interface pictures as Direct3D 9 textures, read on first use from Data\EngineTextures.WAD of the user's
// installation. Without the archive (the manager started outside a game folder) every picture is absent and the
// interface draws its own plain glyphs instead.
//
// "@" names are AAO's own pictures (the application and profile chips, read from the launcher's resource folder) or
// the original pictures of local_art.h: the DK2 World Editor's icons and the neutral creatures' level marker, shipped
// in the resource folder or read from the user's computer. An original that is not available is drawn as its name.

#include "local_art.h"
#include "wad.h"

#include "imgui.h"

#include <d3d9.h>

#include <filesystem>
#include <string>
#include <unordered_map>
#include <vector>

namespace aaocm {
    struct Picture {
        ImTextureID id = 0;
        float width = 0, height = 0;
        explicit operator bool() const { return id != 0; }
    };

    class Textures {
    public:
        // localFolders: where the local originals are looked for (localArtFolders()).
        void init(IDirect3DDevice9 *device, const std::filesystem::path &resources,
                  const std::vector<std::filesystem::path> &localFolders);
        void release();
        bool available() const { return wad_.isOpen(); }
        // The source of the pictures, and on a second line the local originals in use, if any.
        const std::string &status() const { return status_; }
        Picture get(const std::string &name);
        // Whether `name` is shown from an original, found at init as a file or built in (the keeper spells have no
        // other picture).
        bool hasLocal(const std::string &name) const { return local_.count(name) != 0; }

    private:
        Picture upload(const Image &image);
        IDirect3DDevice9 *device_ = nullptr;
        WadArchive wad_;
        std::string status_;
        std::unordered_map<std::string, Picture> cache_;
        // The originals found at init (a local file, else the built-in source), by the "@" name they replace.
        std::unordered_map<std::string, Image> local_;
    };

    Textures &textures();
}

// Created and maintained by GeroyAnekdotov.
// Copyright (c) 2026 GeroyAnekdotov.
#pragma once

// A reader of Dungeon Keeper II resource archives (*.WAD, magic "DWFB"), used to show the game's own interface pictures
// from the user's installation. Nothing of the game is copied into the manager or its distribution.
//
// The layout, as read from the files of the pinned GOG 1.7 installation (no third-party format code is used):
//   0x00 "DWFB", 0x04 version (2), 0x08..0x47 zero, 0x48 entry count, 0x4C name table offset, 0x50 name table size,
//   0x54 zero; from 0x58 one 40-byte entry per file: flags, name offset, name size, data offset, data size, a storage
//   type (0: stored as is), unpacked size, three words. A name without a folder continues the folder of the entry
//   before it ("GUI\Rooms\workshop.png", then "Treasury.png" is "GUI\Rooms\Treasury.png").
// Only stored entries are returned; the interface pictures of EngineTextures.WAD and FrontEnd.WAD are stored PNG files.

#include <filesystem>
#include <string>
#include <unordered_map>
#include <vector>

namespace aaocm {
    class WadArchive {
    public:
        bool open(const std::filesystem::path &path, std::string &error);
        bool isOpen() const { return !data_.empty(); }
        // The bytes of a stored entry by its full name, without regard to case; empty when absent or packed.
        std::vector<unsigned char> read(const std::string &name) const;
        std::vector<std::string> names() const;

    private:
        struct Entry {
            size_t offset = 0, size = 0;
            unsigned type = 0;
        };
        std::vector<unsigned char> data_;
        std::unordered_map<std::string, Entry> entries_; // lower-case full name
    };
}

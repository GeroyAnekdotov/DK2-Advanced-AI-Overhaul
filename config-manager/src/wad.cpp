// Created and maintained by GeroyAnekdotov.
// Copyright (c) 2026 GeroyAnekdotov.
#include "wad.h"

#include <cctype>
#include <cstring>
#include <fstream>

namespace aaocm {
    namespace {
        uint32_t word(const std::vector<unsigned char> &data, size_t at) {
            uint32_t value = 0;
            std::memcpy(&value, data.data() + at, 4);
            return value;
        }
        std::string lower(std::string text) {
            for (auto &c : text) c = char(std::tolower(static_cast<unsigned char>(c)));
            return text;
        }
    }

    bool WadArchive::open(const std::filesystem::path &path, std::string &error) {
        data_.clear();
        entries_.clear();
        std::ifstream file(path, std::ios::binary);
        if (!file) {
            error = "not found";
            return false;
        }
        data_.assign(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
        if (data_.size() < 0x58 || std::memcmp(data_.data(), "DWFB", 4) != 0) {
            data_.clear();
            error = "not a Dungeon Keeper II archive";
            return false;
        }
        const uint32_t count = word(data_, 0x48);
        if (count > 100000 || 0x58 + size_t(count) * 40 > data_.size()) {
            data_.clear();
            error = "damaged archive";
            return false;
        }
        std::string folder;
        for (uint32_t i = 0; i < count; ++i) {
            const size_t at = 0x58 + size_t(i) * 40;
            const uint32_t nameOffset = word(data_, at + 4), nameSize = word(data_, at + 8);
            Entry entry{word(data_, at + 12), word(data_, at + 16), word(data_, at + 20)};
            if (size_t(nameOffset) + nameSize > data_.size() || entry.offset + entry.size > data_.size()) continue;
            std::string name(reinterpret_cast<const char *>(data_.data() + nameOffset), nameSize);
            name = name.substr(0, name.find('\0'));
            const size_t slash = name.rfind('\\');
            if (slash != std::string::npos) folder = name.substr(0, slash);
            else if (!folder.empty()) name = folder + "\\" + name;
            entries_.emplace(lower(name), entry);
        }
        return true;
    }

    std::vector<unsigned char> WadArchive::read(const std::string &name) const {
        const auto found = entries_.find(lower(name));
        if (found == entries_.end() || found->second.type != 0) return {};
        const auto begin = data_.begin() + std::ptrdiff_t(found->second.offset);
        return {begin, begin + std::ptrdiff_t(found->second.size)};
    }

    std::vector<std::string> WadArchive::names() const {
        std::vector<std::string> names;
        for (const auto &entry : entries_) names.push_back(entry.first);
        return names;
    }
}

// Dungeon Keeper II - Advanced AI Overhaul
// Created and maintained by GeroyAnekdotov. Copyright (c) 2026 GeroyAnekdotov.
//
// The memory file of a saved game: the format, without the game.
//
// A saved game holds the engine's state and nothing of AAO's memory of its keepers (what a keeper retreated from,
// which rooms it lost, which captured rooms it has judged). AAO keeps that memory in a file of its own beside the save,
// "<save file name>.aao". The save itself is never changed, so the original game reads it as before, and a save
// without such a file is loaded as before: the memory then starts empty and is reconstructed from the world.
//
// The format is described here field by field and does not follow the layout of any C++ type, so a later version of
// AAO can read an earlier file:
//
//   file    = header, records, check
//   header  = "AAOM" (4 bytes), format version (2 bytes), 0 (2 bytes), length of the records (4 bytes)
//   check   = FNV-1a 64 of the header and the records (8 bytes)
//   record  = id (2 bytes), length (4 bytes), then `length` bytes of content
//   content = an integer of 1, 2, 4 or 8 bytes
//           | a list of integers: the size of each (1 byte), then the integers
//           | records (a group; a list of groups holds one record per element, its id the element's index)
//
// Every number is little-endian. A reader looks a field up by its id: a record it does not know is passed over, and a
// field the file does not hold, or holds with another size, keeps its start value. So fields can be added and retired
// without a new format version; the format version changes only with the container itself. A group that changes its
// meaning carries a version of its own (the caller's first field) and is then read by nobody else.

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <type_traits>
#include <vector>

namespace aao::memfile {
    constexpr uint8_t magic[4] = {'A', 'A', 'O', 'M'};
    constexpr uint16_t formatVersion = 1;
    constexpr size_t headerBytes = 12, checkBytes = 8, recordHeaderBytes = 6;

    // FNV-1a, 64 bits. `value` continues an earlier call.
    constexpr uint64_t hashStart = 14695981039346656037ull;
    inline uint64_t hash(const uint8_t *bytes, size_t count, uint64_t value = hashStart) {
        for (size_t at = 0; at < count; ++at) {
            value ^= bytes[at];
            value *= 1099511628211ull;
        }
        return value;
    }

    // Writes records into a byte vector, or reads the records of a span. One description of a type serves both ways:
    //   void describe(Archive &a, Thing &t) { a.value(1, t.x); a.values(2, t.list); a.group(3, t.part, describe); }
    class Archive {
    public:
        explicit Archive(std::vector<uint8_t> &out) : reading(false), out(&out) {}
        Archive(const uint8_t *begin, const uint8_t *end) : reading(true), from(begin), to(end) {}

        const bool reading;

        // An integer, a bool or an enum.
        template <class T> void value(uint16_t id, T &field) {
            static_assert(std::is_integral_v<T> || std::is_enum_v<T>, "an integer, a bool or an enum");
            if (!reading) {
                const size_t at = open(id);
                put(&field, sizeof(T));
                close(at);
                return;
            }
            const uint8_t *body = nullptr;
            uint32_t length = 0;
            if (!find(id, body, length) || length != sizeof(T)) return;
            take(field, body);
        }

        // A list of them.
        template <class T, size_t N> void values(uint16_t id, T (&fields)[N]) { list(id, fields, N); }
        template <class T, size_t N> void values(uint16_t id, std::array<T, N> &fields) { list(id, fields.data(), N); }

        // A list of 16-bit words of any length up to `limit`. A longer or damaged list reads as an empty one.
        void words(uint16_t id, std::vector<uint16_t> &fields, size_t limit) {
            if (!reading) {
                const size_t at = open(id);
                out->push_back(uint8_t(sizeof(uint16_t)));
                if (!fields.empty()) put(fields.data(), fields.size() * sizeof(uint16_t));
                close(at);
                return;
            }
            fields.clear();
            const uint8_t *body = nullptr;
            uint32_t length = 0;
            if (!find(id, body, length) || length < 1 || body[0] != sizeof(uint16_t)) return;
            const size_t count = (length - 1) / sizeof(uint16_t);
            if ((length - 1) % sizeof(uint16_t) || count > limit) return;
            fields.resize(count);
            if (count) std::memcpy(fields.data(), body + 1, count * sizeof(uint16_t));
        }

        // A group of records: `describe(Archive &, T &)` names its fields. When reading, a group the file does not hold
        // is not described at all. Returns whether the group was written or found.
        template <class T, class Describe> bool group(uint16_t id, T &field, Describe describe) {
            if (!reading) {
                const size_t at = open(id);
                describe(*this, field);
                close(at);
                return true;
            }
            const uint8_t *body = nullptr;
            uint32_t length = 0;
            if (!find(id, body, length)) return false;
            Archive inner(body, body + length);
            describe(inner, field);
            return true;
        }

        // A list of groups: one record per element, its id the element's index.
        template <class T, size_t N, class Describe> void groups(uint16_t id, T (&fields)[N], Describe describe) {
            each(id, fields, N, describe);
        }
        template <class T, size_t N, class Describe>
        void groups(uint16_t id, std::array<T, N> &fields, Describe describe) {
            each(id, fields.data(), N, describe);
        }

    private:
        std::vector<uint8_t> *out = nullptr;
        const uint8_t *from = nullptr, *to = nullptr;

        template <class T> static void take(T &field, const uint8_t *body) {
            if constexpr (std::is_same_v<T, bool>) field = body[0] != 0;
            else std::memcpy(&field, body, sizeof(T));
        }

        template <class T> void list(uint16_t id, T *fields, size_t count) {
            static_assert(std::is_integral_v<T> || std::is_enum_v<T>, "integers, bools or enums");
            if (!reading) {
                const size_t at = open(id);
                out->push_back(uint8_t(sizeof(T)));
                put(fields, count * sizeof(T));
                close(at);
                return;
            }
            const uint8_t *body = nullptr;
            uint32_t length = 0;
            if (!find(id, body, length) || length < 1 || body[0] != sizeof(T) || (length - 1) % sizeof(T)) return;
            const size_t held = (length - 1) / sizeof(T);
            for (size_t at = 0; at < count && at < held; ++at) take(fields[at], body + 1 + at * sizeof(T));
        }

        template <class T, class Describe> void each(uint16_t id, T *fields, size_t count, Describe describe) {
            if (count > 0xFFFF) return;
            if (!reading) {
                const size_t at = open(id);
                for (size_t element = 0; element < count; ++element) group(uint16_t(element), fields[element], describe);
                close(at);
                return;
            }
            const uint8_t *body = nullptr;
            uint32_t length = 0;
            if (!find(id, body, length)) return;
            Archive inner(body, body + length);
            for (size_t element = 0; element < count; ++element) inner.group(uint16_t(element), fields[element], describe);
        }

        void put(const void *bytes, size_t count) {
            const uint8_t *const first = static_cast<const uint8_t *>(bytes);
            out->insert(out->end(), first, first + count);
        }
        size_t open(uint16_t id) {
            out->push_back(uint8_t(id));
            out->push_back(uint8_t(id >> 8));
            out->insert(out->end(), 4, uint8_t(0));
            return out->size();
        }
        void close(size_t at) {
            const uint32_t length = uint32_t(out->size() - at);
            for (unsigned byte = 0; byte < 4; ++byte) (*out)[at - 4 + byte] = uint8_t(length >> (8 * byte));
        }
        // The first record of this id among the records of the span. A record that does not fit ends the search.
        bool find(uint16_t id, const uint8_t *&body, uint32_t &length) const {
            const uint8_t *at = from;
            while (at && size_t(to - at) >= recordHeaderBytes) {
                const uint16_t found = uint16_t(at[0] | at[1] << 8);
                const uint32_t size = uint32_t(at[2]) | uint32_t(at[3]) << 8 | uint32_t(at[4]) << 16 | uint32_t(at[5]) << 24;
                if (size > size_t(to - at) - recordHeaderBytes) return false;
                if (found == id) {
                    body = at + recordHeaderBytes;
                    length = size;
                    return true;
                }
                at += recordHeaderBytes + size;
            }
            return false;
        }
    };

    // A file under construction: the header's place first, then the caller's records, then seal().
    inline void begin(std::vector<uint8_t> &file) {
        file.clear();
        file.insert(file.end(), magic, magic + 4);
        file.push_back(uint8_t(formatVersion));
        file.push_back(uint8_t(formatVersion >> 8));
        file.insert(file.end(), 6, uint8_t(0));
    }
    inline void seal(std::vector<uint8_t> &file) {
        const uint32_t length = uint32_t(file.size() - headerBytes);
        for (unsigned byte = 0; byte < 4; ++byte) file[8 + byte] = uint8_t(length >> (8 * byte));
        const uint64_t check = hash(file.data(), file.size());
        for (unsigned byte = 0; byte < 8; ++byte) file.push_back(uint8_t(check >> (8 * byte)));
    }

    enum class Verdict : uint8_t {
        Good,
        TooShort,    // not even a header and a check
        OtherFile,   // not a memory file
        OtherFormat, // a container this version does not read
        Damaged,     // the length or the check does not fit
    };
    constexpr const char *verdictName(Verdict verdict) {
        return verdict == Verdict::Good ? "GOOD" : verdict == Verdict::TooShort ? "TOO_SHORT"
             : verdict == Verdict::OtherFile ? "NOT_A_MEMORY_FILE" : verdict == Verdict::OtherFormat ? "OTHER_FORMAT"
             : "DAMAGED";
    }
    // Judges a whole file. `records` and `end` receive the span of its records when it is good.
    inline Verdict open(const std::vector<uint8_t> &file, const uint8_t *&records, const uint8_t *&end) {
        if (file.size() < headerBytes + checkBytes) return Verdict::TooShort;
        if (std::memcmp(file.data(), magic, 4)) return Verdict::OtherFile;
        if (uint16_t(file[4] | file[5] << 8) != formatVersion) return Verdict::OtherFormat;
        const uint32_t length = uint32_t(file[8]) | uint32_t(file[9]) << 8 | uint32_t(file[10]) << 16
                              | uint32_t(file[11]) << 24;
        if (size_t(length) != file.size() - headerBytes - checkBytes) return Verdict::Damaged;
        uint64_t check = 0;
        for (unsigned byte = 0; byte < 8; ++byte)
            check |= uint64_t(file[headerBytes + length + byte]) << (8 * byte);
        if (check != hash(file.data(), headerBytes + length)) return Verdict::Damaged;
        records = file.data() + headerBytes;
        end = records + length;
        return Verdict::Good;
    }

    // Which saved game a memory file belongs to: the save file's size and the FNV-1a 64 of its bytes, taken after the
    // engine has written it. A memory file is used only with the save whose bytes it names, whatever the files are
    // called; `tick` is the game tick of the save, for the record.
    struct Stamp {
        uint64_t size = 0, hash = 0;
        uint32_t tick = 0;
        bool names(const Stamp &save) const { return size == save.size && hash == save.hash; }
    };
    inline void describe(Archive &archive, Stamp &stamp) {
        archive.value(1, stamp.size);
        archive.value(2, stamp.hash);
        archive.value(3, stamp.tick);
    }
}

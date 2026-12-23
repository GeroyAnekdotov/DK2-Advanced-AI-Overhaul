// Dungeon Keeper II - Advanced AI Overhaul
// Created and maintained by GeroyAnekdotov. Copyright (c) 2026 GeroyAnekdotov.
//
// The memory file of a saved game (src/memory_file.h), without the game: a round trip of every kind of field, a reader
// that knows more or fewer fields than the file holds, a field of another size, lists of another length, and every
// way a file is refused (too short, another file, another format, a changed byte, a cut end, another save).

#include <array>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

#include "memory_file.h"

namespace memoryfiletest {
int run();

namespace {
    namespace mf = aao::memfile;

    enum class Kind : uint8_t { None, Portal, Gold };
    struct Part {
        bool used = false;
        uint16_t x = 0, y = 0;
        uint32_t tick = 0;
        bool operator==(const Part &other) const {
            return used == other.used && x == other.x && y == other.y && tick == other.tick;
        }
    };
    struct Thing {
        uint8_t tiny = 7;
        uint16_t word = 0;
        uint32_t tick = 0;
        uint64_t wide = 0;
        int8_t newest = -1;
        int gold = 0;
        bool set = false;
        Kind kind = Kind::None;
        uint16_t list[4] = {};
        std::array<unsigned, 3> counts{};
        bool flags[3] = {};
        Part part;
        Part parts[3];
        std::array<Part, 2> more{};
        std::vector<uint16_t> tiles;
    };

    void describePart(mf::Archive &a, Part &p) {
        a.value(1, p.used); a.value(2, p.x); a.value(3, p.y); a.value(4, p.tick);
    }
    void describeThing(mf::Archive &a, Thing &t) {
        a.value(1, t.tiny); a.value(2, t.word); a.value(3, t.tick); a.value(4, t.wide); a.value(5, t.newest);
        a.value(6, t.gold); a.value(7, t.set); a.value(8, t.kind);
        a.values(9, t.list); a.values(10, t.counts); a.values(11, t.flags);
        a.group(12, t.part, describePart);
        a.groups(13, t.parts, describePart);
        a.groups(14, t.more, describePart);
        a.words(15, t.tiles, 64);
    }
    bool same(const Thing &a, const Thing &b) {
        bool equal = a.tiny == b.tiny && a.word == b.word && a.tick == b.tick && a.wide == b.wide &&
            a.newest == b.newest && a.gold == b.gold && a.set == b.set && a.kind == b.kind && a.counts == b.counts &&
            a.part == b.part && a.more == b.more && a.tiles == b.tiles;
        for (unsigned at = 0; at < 4; ++at) equal = equal && a.list[at] == b.list[at];
        for (unsigned at = 0; at < 3; ++at) equal = equal && a.flags[at] == b.flags[at] && a.parts[at] == b.parts[at];
        return equal;
    }
    Thing sample() {
        Thing t;
        t.tiny = 200; t.word = 0xBEEF; t.tick = 123456789; t.wide = 0x0123456789ABCDEFull; t.newest = -1;
        t.gold = -42; t.set = true; t.kind = Kind::Gold;
        t.list[0] = 1; t.list[1] = 22; t.list[2] = 333; t.list[3] = 4444;
        t.counts = {5, 0, 4000000000u};
        t.flags[1] = true;
        t.part = {true, 51, 51, 4542};
        t.parts[0] = {true, 1, 2, 3};
        t.parts[2] = {true, 99, 93, 9439};
        t.more[1] = {true, 7, 8, 9};
        t.tiles = {0, 1, 0xFFFF, 258};
        return t;
    }
    std::vector<uint8_t> fileOf(Thing &thing, mf::Stamp stamp) {
        std::vector<uint8_t> file;
        mf::begin(file);
        mf::Archive archive(file);
        archive.group(1, stamp, [](mf::Archive &in, mf::Stamp &s) { mf::describe(in, s); });
        archive.group(100, thing, describeThing);
        mf::seal(file);
        return file;
    }
}

int run() {
    int failures = 0;
    const auto check = [&](bool condition, const char *what) {
        if (condition) return;
        ++failures;
        std::printf("memory file: FAILED %s\n", what);
    };

    // The hash is FNV-1a 64 (the published value of "a"), and continues an earlier call.
    {
        const uint8_t a[] = {'a'}, ab[] = {'a', 'b'};
        check(mf::hash(a, 1) == 0xAF63DC4C8601EC8Cull, "the hash of \"a\"");
        check(mf::hash(ab + 1, 1, mf::hash(ab, 1)) == mf::hash(ab, 2), "a hash continued");
        check(mf::hash(nullptr, 0) == mf::hashStart, "the hash of nothing");
    }

    const mf::Stamp stamp{493405, 0x1122334455667788ull, 4542};
    Thing written = sample();
    const std::vector<uint8_t> file = fileOf(written, stamp);

    // A round trip of every kind of field.
    {
        const uint8_t *records = nullptr, *end = nullptr;
        check(mf::open(file, records, end) == mf::Verdict::Good, "a written file is good");
        check(records == file.data() + mf::headerBytes && end == file.data() + file.size() - mf::checkBytes,
            "the records lie between the header and the check");
        mf::Archive archive(records, end);
        mf::Stamp held;
        check(archive.group(1, held, [](mf::Archive &in, mf::Stamp &s) { mf::describe(in, s); }), "the stamp is found");
        check(held.names(stamp) && held.tick == 4542, "the stamp names its save");
        mf::Stamp other = stamp;
        other.hash ^= 1;
        check(!held.names(other), "a save of other bytes is not named");
        other = stamp;
        other.size += 1;
        check(!held.names(other), "a save of another size is not named");
        Thing read;
        check(archive.group(100, read, describeThing), "the group is found");
        check(same(read, written), "every field comes back");
        Thing none;
        check(!archive.group(101, none, describeThing) && same(none, Thing{}), "a group the file lacks is not described");
        // Written again, the same bytes.
        Thing again = read;
        check(fileOf(again, stamp) == file, "a file read and written again is the same bytes");
    }

    // A reader that knows fewer fields, more fields, or a field with another size.
    {
        const uint8_t *records = nullptr, *end = nullptr;
        mf::open(file, records, end);
        mf::Archive archive(records, end);
        struct Fewer { uint16_t word = 0; uint32_t tick = 0; } fewer;
        archive.group(100, fewer, [](mf::Archive &in, Fewer &f) { in.value(2, f.word); in.value(3, f.tick); });
        check(fewer.word == 0xBEEF && fewer.tick == 123456789, "a reader of fewer fields reads its own");
        struct More { uint16_t word = 0; uint32_t later = 77; Part later2{true, 1, 1, 1}; } more;
        archive.group(100, more, [](mf::Archive &in, More &m) {
            in.value(2, m.word); in.value(200, m.later); in.group(201, m.later2, describePart);
        });
        check(more.word == 0xBEEF && more.later == 77 && more.later2 == (Part{true, 1, 1, 1}),
            "a field the file lacks keeps its start value");
        struct Sized { uint32_t word = 5; uint8_t tick = 6; uint64_t list[4] = {9, 9, 9, 9}; } sized;
        archive.group(100, sized, [](mf::Archive &in, Sized &z) { in.value(2, z.word); in.value(3, z.tick); in.values(9, z.list); });
        check(sized.word == 5 && sized.tick == 6 && sized.list[0] == 9, "a field of another size keeps its start value");
        // Lists of another length: what both have is read, the rest keeps its start value.
        struct Lists { uint16_t longer[6] = {7, 7, 7, 7, 7, 7}; uint16_t shorter[2] = {}; Part parts[5]; Part few[1]; } lists;
        archive.group(100, lists, [](mf::Archive &in, Lists &l) {
            in.values(9, l.longer);
            in.groups(13, l.parts, describePart);
        });
        archive.group(100, lists, [](mf::Archive &in, Lists &l) { in.values(9, l.shorter); in.groups(13, l.few, describePart); });
        check(lists.longer[0] == 1 && lists.longer[3] == 4444 && lists.longer[4] == 7 && lists.longer[5] == 7,
            "a longer list reads what the file holds");
        check(lists.shorter[0] == 1 && lists.shorter[1] == 22, "a shorter list reads its own length");
        check(lists.parts[2] == (Part{true, 99, 93, 9439}) && lists.parts[4] == Part{} && lists.few[0] == (Part{true, 1, 2, 3}),
            "lists of groups of another length");
        // A list of words above its limit reads as an empty one.
        struct Words { std::vector<uint16_t> tiles{1, 2, 3}; } words;
        archive.group(100, words, [](mf::Archive &in, Words &w) { in.words(15, w.tiles, 3); });
        check(words.tiles.empty(), "a list of words above the limit is empty");
        archive.group(100, words, [](mf::Archive &in, Words &w) { in.words(15, w.tiles, 4); });
        check(words.tiles.size() == 4 && words.tiles[2] == 0xFFFF, "a list of words at the limit is read");
    }

    // Every way a file is refused.
    {
        const uint8_t *records = nullptr, *end = nullptr;
        std::vector<uint8_t> bad(file.begin(), file.begin() + 10);
        check(mf::open(bad, records, end) == mf::Verdict::TooShort, "a file shorter than a header and a check");
        bad = file;
        bad[0] = 'X';
        check(mf::open(bad, records, end) == mf::Verdict::OtherFile, "another file");
        bad = file;
        bad[4] = uint8_t(mf::formatVersion + 1);
        check(mf::open(bad, records, end) == mf::Verdict::OtherFormat, "another format version");
        bad = file;
        bad.pop_back();
        check(mf::open(bad, records, end) == mf::Verdict::Damaged, "a cut end");
        bad = file;
        bad.push_back(0);
        check(mf::open(bad, records, end) == mf::Verdict::Damaged, "a longer end");
        bool every = true;
        for (size_t at = 6; at < file.size(); ++at) { // every byte after the magic and the version
            bad = file;
            bad[at] ^= 0x40;
            every = every && mf::open(bad, records, end) == mf::Verdict::Damaged;
        }
        check(every, "any changed byte is found");
        check(std::string(mf::verdictName(mf::Verdict::Damaged)) == "DAMAGED" &&
              std::string(mf::verdictName(mf::Verdict::Good)) == "GOOD", "the verdicts' names");
    }

    // Records that do not fit their span are not followed (a file whose check fits but whose inside is wrong).
    {
        std::vector<uint8_t> records = {2, 0, 0xFF, 0xFF, 0xFF, 0x7F, 1, 2}; // id 2 with a length beyond the span
        mf::Archive archive(records.data(), records.data() + records.size());
        uint16_t word = 5;
        archive.value(2, word);
        check(word == 5, "a record longer than its span is not read");
        std::vector<uint8_t> cut = {2, 0, 2}; // not even a record header
        mf::Archive shorter(cut.data(), cut.data() + cut.size());
        shorter.value(2, word);
        check(word == 5, "a cut record header is not read");
        mf::Archive empty(nullptr, nullptr);
        empty.value(2, word);
        Part part;
        check(word == 5 && !empty.group(1, part, describePart), "an empty span holds nothing");
    }

    if (failures) std::printf("memory file: %d check(s) failed\n", failures);
#ifndef AAO_TEST_GROUP
    else std::printf("memory file: passed\n");
#endif
    return failures ? 1 : 0;
}
} // namespace memoryfiletest

#ifndef AAO_TEST_GROUP
int main() { return memoryfiletest::run(); }
#endif

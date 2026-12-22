// Created and maintained by GeroyAnekdotov.
// Copyright (c) 2026 GeroyAnekdotov.
#pragma once

// The behaviour configuration as the text the user keeps (AAO_Behavior_Normal.toml).
//
// The document is the file's lines with their own line ends. Reading and writing it back without an edit gives the
// same bytes. An edit replaces only the value of one entry inside its line (the key, the spacing and a comment after
// the value stay), or inserts one `key = value` line into the entry's section when the file does not name the entry.
// Comments, blank lines, unknown keys and sections, and everything the manager does not edit are kept as they are.
//
// Entries are located with the lexical rules of the game's reader (behavior::parse in src/behavior_config.h): a `#`
// outside quotation marks starts a comment, `[section]` headers, `key = value` on one line. Whether the text is valid
// is decided by that reader itself (validate()), never by this class.

#include "behavior_config.h"

#include <array>
#include <string>
#include <string_view>
#include <vector>

namespace aaocm {
    namespace behavior = aao::behavior;
    using EntryId = behavior::Id;

    // The quoted word that keeps the engine's own value: the text of an entry the file does not name.
    inline constexpr std::string_view nativeText = "\"native\"";

    struct Problem {
        int line = 0;          // 1-based; 0 when the reader names no line
        std::string entry;     // "section.key", "[section]" or empty
        std::string value;     // as written, shortened by the reader
        std::string reason;
        int id = -1;           // the schema entry the problem names, or -1
    };

    class ConfigDocument {
    public:
        ConfigDocument();
        static ConfigDocument fromBytes(std::string_view bytes);
        std::string toBytes() const;

        // The schema entry as the file names it: present (the first line that names it), its value as written (trimmed,
        // without its comment), or the native text when the file does not name it.
        bool present(EntryId id) const { return where_[id].line >= 0; }
        std::string valueText(EntryId id) const;
        int lineNumber(EntryId id) const { return where_[id].line + 1; } // 0: not named

        // Writes a value. A value that is not one line, or contains a '#', is refused. Setting the native text of an entry
        // the file does not name changes nothing: an absent key is native.
        bool setValueText(EntryId id, std::string_view text);

        // Puts "# " in front of a line (1-based). Only on an explicit request of the user (the problems list), to
        // disable a line the game would reject, such as a key of another schema version.
        bool commentOutLine(int lineNumber);

        int lineCount() const { return int(lines_.size()); }
        const std::string &lineText(int lineNumber) const { return lines_[size_t(lineNumber - 1)].text; }

        // The game's own verdict on the whole text: every reason it would reject the file (empty: valid).
        std::vector<Problem> validate() const;

        bool operator==(const ConfigDocument &other) const { return toBytes() == other.toBytes(); }

    private:
        struct Line {
            std::string text; // without its end
            std::string end;  // "\r\n", "\n" or "" (the last line of a file without a final line end)
        };
        struct Where {
            int line = -1;
            size_t begin = 0, end = 0; // the value inside the line
        };
        std::vector<Line> lines_;
        bool bom_ = false;
        std::array<Where, behavior::Count> where_{};

        void index();
        std::string lineEnd() const; // the style new lines take: the file's first line end, else CRLF
    };

    // The lexical view of one line, by the rules of the game's reader.
    struct LexedLine {
        enum Kind { Blank, Header, KeyValue, Other } kind = Blank;
        std::string section;          // Header: the name between the brackets (trimmed)
        std::string key;              // KeyValue
        size_t valueBegin = 0, valueEnd = 0;
    };
    LexedLine lexLine(std::string_view line);

    // The schema entry of a section and key, or -1.
    int findEntry(std::string_view section, std::string_view key);
    // "section.key"
    std::string entryName(EntryId id);
}

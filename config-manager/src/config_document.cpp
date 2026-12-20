// Created and maintained by GeroyAnekdotov.
// Copyright (c) 2026 GeroyAnekdotov.
#include "config_document.h"

namespace aaocm {
    namespace {
        bool space(char c) { return c == ' ' || c == '\t' || c == '\r'; }

        // The part of a line before its comment: a '#' outside quotation marks starts it (behavior::parse).
        size_t commentStart(std::string_view line) {
            bool quoted = false;
            for (size_t i = 0; i < line.size(); ++i) {
                if (line[i] == '"') quoted = !quoted;
                else if (line[i] == '#' && !quoted) return i;
            }
            return line.size();
        }
    }

    LexedLine lexLine(std::string_view line) {
        LexedLine lexed;
        const size_t cut = commentStart(line);
        size_t begin = 0, end = cut;
        while (begin < end && space(line[begin])) ++begin;
        while (end > begin && space(line[end - 1])) --end;
        if (begin == end) return lexed; // blank or comment only
        const std::string_view row = line.substr(begin, end - begin);
        if (row.front() == '[') {
            if (row.back() != ']') { lexed.kind = LexedLine::Other; return lexed; }
            const std::string_view name = behavior::trim(row.substr(1, row.size() - 2));
            if (!behavior::identifier(name, true)) { lexed.kind = LexedLine::Other; return lexed; }
            lexed.kind = LexedLine::Header;
            lexed.section = std::string(name);
            return lexed;
        }
        const size_t equals = row.find('=');
        if (equals == std::string_view::npos) { lexed.kind = LexedLine::Other; return lexed; }
        const std::string_view key = behavior::trim(row.substr(0, equals));
        if (!behavior::identifier(key, false)) { lexed.kind = LexedLine::Other; return lexed; }
        lexed.kind = LexedLine::KeyValue;
        lexed.key = std::string(key);
        size_t valueBegin = begin + equals + 1;
        while (valueBegin < end && space(line[valueBegin])) ++valueBegin;
        lexed.valueBegin = valueBegin;
        lexed.valueEnd = end;
        return lexed;
    }

    int findEntry(std::string_view section, std::string_view key) {
        const behavior::Descriptor *entry = behavior::find(section, key);
        return entry ? int(entry->id) : -1;
    }

    std::string entryName(EntryId id) {
        return std::string(behavior::descriptors[id].section) + "." + behavior::descriptors[id].key;
    }

    ConfigDocument::ConfigDocument() { index(); }

    ConfigDocument ConfigDocument::fromBytes(std::string_view bytes) {
        ConfigDocument document;
        if (bytes.size() >= 3 && bytes.substr(0, 3) == "\xEF\xBB\xBF") {
            document.bom_ = true;
            bytes.remove_prefix(3);
        }
        while (!bytes.empty()) {
            const size_t newline = bytes.find('\n');
            Line line;
            if (newline == std::string_view::npos) {
                line.text = std::string(bytes);
                bytes = {};
            } else {
                const bool crlf = newline > 0 && bytes[newline - 1] == '\r';
                line.text = std::string(bytes.substr(0, crlf ? newline - 1 : newline));
                line.end = crlf ? "\r\n" : "\n";
                bytes.remove_prefix(newline + 1);
            }
            document.lines_.push_back(std::move(line));
        }
        document.index();
        return document;
    }

    std::string ConfigDocument::toBytes() const {
        std::string bytes = bom_ ? "\xEF\xBB\xBF" : "";
        for (const auto &line : lines_) bytes += line.text + line.end;
        return bytes;
    }

    std::string ConfigDocument::lineEnd() const {
        for (const auto &line : lines_)
            if (!line.end.empty()) return line.end;
        return "\r\n";
    }

    void ConfigDocument::index() {
        where_.fill({});
        std::string section;
        for (size_t i = 0; i < lines_.size(); ++i) {
            const LexedLine lexed = lexLine(lines_[i].text);
            if (lexed.kind == LexedLine::Header) section = lexed.section;
            else if (lexed.kind == LexedLine::Other && !lines_[i].text.empty() &&
                     behavior::trim(lines_[i].text).substr(0, 1) == "[")
                section.clear(); // a malformed header ends the section, as in the game's reader
            if (lexed.kind != LexedLine::KeyValue) continue;
            const int id = findEntry(section, lexed.key);
            if (id < 0 || where_[id].line >= 0) continue; // unknown, or a duplicate (the reader rejects the second)
            where_[id] = {int(i), lexed.valueBegin, lexed.valueEnd};
        }
    }

    std::string ConfigDocument::valueText(EntryId id) const {
        const Where &where = where_[id];
        if (where.line < 0) return std::string(nativeText);
        return lines_[size_t(where.line)].text.substr(where.begin, where.end - where.begin);
    }

    bool ConfigDocument::setValueText(EntryId id, std::string_view text) {
        text = behavior::trim(text);
        if (text.empty() || text.find_first_of("\r\n#") != std::string_view::npos) return false;
        Where &where = where_[id];
        if (where.line >= 0) {
            std::string &line = lines_[size_t(where.line)].text;
            line = line.substr(0, where.begin) + std::string(text) + line.substr(where.end);
            index();
            return true;
        }
        if (text == nativeText) return true; // absent already means native

        // Insert `key = value` after the last entry line of the entry's section (its first block), or right after the
        // header; a section the file lacks is appended at the end.
        const auto &descriptor = behavior::descriptors[id];
        const std::string newLine = std::string(descriptor.key) + " = " + std::string(text);
        const std::string end = lineEnd();
        int header = -1, last = -1;
        std::string section;
        for (size_t i = 0; i < lines_.size(); ++i) {
            const LexedLine lexed = lexLine(lines_[i].text);
            if (lexed.kind == LexedLine::Header) {
                if (header >= 0) break; // the block ended
                section = lexed.section;
                if (section == descriptor.section) header = last = int(i);
            } else if (header >= 0 && lexed.kind == LexedLine::KeyValue) {
                last = int(i);
            }
        }
        if (header >= 0) {
            Line inserted{newLine, end};
            if (lines_[size_t(last)].end.empty()) lines_[size_t(last)].end = end; // the last line of the file
            lines_.insert(lines_.begin() + last + 1, std::move(inserted));
        } else {
            if (!lines_.empty() && lines_.back().end.empty()) lines_.back().end = end;
            if (!lines_.empty() && !behavior::trim(lines_.back().text).empty()) lines_.push_back({"", end});
            lines_.push_back({"[" + std::string(descriptor.section) + "]", end});
            lines_.push_back({newLine, end});
        }
        index();
        return true;
    }

    bool ConfigDocument::commentOutLine(int lineNumber) {
        if (lineNumber < 1 || lineNumber > int(lines_.size())) return false;
        std::string &text = lines_[size_t(lineNumber - 1)].text;
        text = "# " + text;
        index();
        return true;
    }

    std::vector<Problem> ConfigDocument::validate() const {
        const auto parsed = behavior::parse(toBytes());
        std::vector<Problem> problems;
        for (const auto &problem : parsed.problems) {
            Problem item{int(problem.line), problem.entry, problem.value, problem.reason, -1};
            const size_t dot = problem.entry.rfind('.');
            if (!problem.entry.empty() && problem.entry.front() != '[' && dot != std::string::npos)
                item.id = findEntry(std::string_view(problem.entry).substr(0, dot),
                                    std::string_view(problem.entry).substr(dot + 1));
            problems.push_back(std::move(item));
        }
        if (parsed.rejections > parsed.problems.size()) {
            Problem more;
            more.reason = "... and " + std::to_string(parsed.rejections - parsed.problems.size()) + " more";
            problems.push_back(std::move(more));
        }
        return problems;
    }
}

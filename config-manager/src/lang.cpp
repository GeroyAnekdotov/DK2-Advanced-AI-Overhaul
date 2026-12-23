// The language files of the AAO Configuration & Launcher (lang.h).
//
// Created and maintained by GeroyAnekdotov.
// Copyright (c) 2026 GeroyAnekdotov.

#include "lang.h"

#include "ui_texts.inc"

#include <algorithm>
#include <cstring>
#include <fstream>
#include <iterator>
#include <map>
#include <mutex>
#include <set>
#include <sstream>
#include <string_view>
#include <unordered_map>

namespace aaocm::lang {
    namespace fs = std::filesystem;

    namespace {
        struct State {
            std::unordered_map<std::string, std::string> selected, english;
            std::string selectedName, selectedFile;
            std::vector<std::string> missing, problems;
            std::set<std::string> missingSet;
        };

        State &state() {
            static State instance;
            return instance;
        }

        // A minimal JSON reader for the language file: an object whose members are strings or objects of strings.
        // Other values are skipped. False on a syntax error, with the reason.
        class Reader {
        public:
            explicit Reader(std::string_view text) : s_(text) {
                if (s_.size() >= 3 && std::memcmp(s_.data(), "\xEF\xBB\xBF", 3) == 0) at_ = 3; // a byte order mark
            }

            bool document(std::string &language, std::map<std::string, std::string> &texts, std::string &error) {
                if (!expect('{')) return fail(error, "an object is expected");
                if (peek('}')) return ++at_, true;
                for (;;) {
                    std::string name;
                    if (!string(name) || !expect(':')) return fail(error, "a member name is expected");
                    if (name == "texts") {
                        if (!expect('{')) return fail(error, "\"texts\" must be an object");
                        if (!peek('}'))
                            for (;;) {
                                std::string key, value;
                                if (!string(key) || !expect(':')) return fail(error, "a key is expected in \"texts\"");
                                if (!string(value)) return fail(error, "the text of " + key + " is not a string");
                                texts[key] = std::move(value);
                                if (peek(',')) {
                                    ++at_;
                                    continue;
                                }
                                break;
                            }
                        if (!expect('}')) return fail(error, "\"texts\" is not closed");
                    } else if (name == "language") {
                        if (!string(language)) return fail(error, "\"language\" must be a string");
                    } else if (!skip()) {
                        return fail(error, "invalid value of " + name);
                    }
                    if (peek(',')) {
                        ++at_;
                        continue;
                    }
                    break;
                }
                if (!expect('}')) return fail(error, "the object is not closed");
                space();
                return at_ == s_.size() || fail(error, "text after the object");
            }

        private:
            std::string_view s_;
            size_t at_ = 0;

            bool fail(std::string &error, const std::string &why) {
                size_t line = 1;
                for (size_t i = 0; i < std::min(at_, s_.size()); ++i) line += s_[i] == '\n';
                error = why + " (line " + std::to_string(line) + ")";
                return false;
            }
            void space() {
                while (at_ < s_.size() && (s_[at_] == ' ' || s_[at_] == '\t' || s_[at_] == '\r' || s_[at_] == '\n')) ++at_;
            }
            bool peek(char c) {
                space();
                return at_ < s_.size() && s_[at_] == c;
            }
            bool expect(char c) {
                if (!peek(c)) return false;
                ++at_;
                return true;
            }
            static void utf8(unsigned code, std::string &out) {
                if (code < 0x80) out += char(code);
                else if (code < 0x800) out += char(0xC0 | (code >> 6)), out += char(0x80 | (code & 0x3F));
                else if (code < 0x10000)
                    out += char(0xE0 | (code >> 12)), out += char(0x80 | ((code >> 6) & 0x3F)), out += char(0x80 | (code & 0x3F));
                else
                    out += char(0xF0 | (code >> 18)), out += char(0x80 | ((code >> 12) & 0x3F)),
                        out += char(0x80 | ((code >> 6) & 0x3F)), out += char(0x80 | (code & 0x3F));
            }
            bool hex4(unsigned &code) {
                if (at_ + 4 > s_.size()) return false;
                code = 0;
                for (int i = 0; i < 4; ++i) {
                    const char c = s_[at_++];
                    code <<= 4;
                    if (c >= '0' && c <= '9') code |= unsigned(c - '0');
                    else if (c >= 'a' && c <= 'f') code |= unsigned(c - 'a' + 10);
                    else if (c >= 'A' && c <= 'F') code |= unsigned(c - 'A' + 10);
                    else return false;
                }
                return true;
            }
            bool string(std::string &out) {
                if (!expect('"')) return false;
                out.clear();
                while (at_ < s_.size()) {
                    const char c = s_[at_++];
                    if (c == '"') return true;
                    if (static_cast<unsigned char>(c) < 0x20) return false;
                    if (c != '\\') {
                        out += c;
                        continue;
                    }
                    if (at_ >= s_.size()) return false;
                    switch (s_[at_++]) {
                    case '"': out += '"'; break;
                    case '\\': out += '\\'; break;
                    case '/': out += '/'; break;
                    case 'b': out += '\b'; break;
                    case 'f': out += '\f'; break;
                    case 'n': out += '\n'; break;
                    case 'r': out += '\r'; break;
                    case 't': out += '\t'; break;
                    case 'u': {
                        unsigned code = 0;
                        if (!hex4(code)) return false;
                        if (code >= 0xD800 && code < 0xDC00) { // a surrogate pair
                            unsigned low = 0;
                            if (at_ + 2 > s_.size() || s_[at_] != '\\' || s_[at_ + 1] != 'u') return false;
                            at_ += 2;
                            if (!hex4(low) || low < 0xDC00 || low > 0xDFFF) return false;
                            code = 0x10000 + ((code - 0xD800) << 10) + (low - 0xDC00);
                        }
                        utf8(code, out);
                        break;
                    }
                    default: return false;
                    }
                }
                return false;
            }
            bool skip() {
                space();
                if (at_ >= s_.size()) return false;
                const char c = s_[at_];
                if (c == '"') {
                    std::string ignored;
                    return string(ignored);
                }
                if (c == '{' || c == '[') {
                    const char close = c == '{' ? '}' : ']';
                    ++at_;
                    if (peek(close)) return ++at_, true;
                    for (;;) {
                        if (c == '{') {
                            std::string ignored;
                            if (!string(ignored) || !expect(':')) return false;
                        }
                        if (!skip()) return false;
                        if (peek(',')) {
                            ++at_;
                            continue;
                        }
                        return expect(close);
                    }
                }
                while (at_ < s_.size() && std::strchr(",}] \t\r\n", s_[at_]) == nullptr) ++at_;
                return true;
            }
        };

        // The placeholders {1}..{9} a text uses.
        std::set<char> placeholders(std::string_view text) {
            std::set<char> found;
            for (size_t i = 0; i + 2 < text.size(); ++i)
                if (text[i] == '{' && text[i + 1] >= '1' && text[i + 1] <= '9' && text[i + 2] == '}') found.insert(text[i + 1]);
            return found;
        }

        const char *builtIn(std::string_view key) {
            const auto *begin = std::begin(texts::english), *end = std::end(texts::english);
            const auto *found = std::lower_bound(begin, end, key, [](const texts::Text &text, std::string_view k) {
                return std::string_view(text.key) < k;
            });
            return found != end && std::string_view(found->key) == key ? found->text : nullptr;
        }

        bool readFile(const fs::path &path, std::string &language, std::map<std::string, std::string> &texts,
                      std::string &error) {
            std::ifstream file(path, std::ios::binary);
            if (!file) {
                error = "cannot be read";
                return false;
            }
            std::stringstream buffer;
            buffer << file.rdbuf();
            return Reader(buffer.str()).document(language, texts, error);
        }

        std::string utf8Path(const fs::path &path) {
            const auto text = path.u8string();
            return std::string(text.begin(), text.end());
        }

        const char *lookup(const char *key) {
            auto &s = state();
            const auto selected = s.selected.find(key);
            if (selected != s.selected.end()) return selected->second.c_str();
            const auto english = s.english.find(key);
            if (english != s.english.end()) return english->second.c_str();
            return builtIn(key);
        }
    }

    void load(const fs::path &folder, const std::string &file) {
        auto &s = state();
        s.selected.clear();
        s.english.clear();
        s.selectedName.clear();
        s.selectedFile.clear();
        s.problems.clear();
        std::error_code error;
        // en.json of the folder: the English texts as shipped, which may be newer than the program's own.
        const fs::path englishPath = folder / L"en.json";
        if (!folder.empty() && fs::exists(englishPath, error)) {
            std::string name, why;
            std::map<std::string, std::string> texts;
            if (readFile(englishPath, name, texts, why)) {
                for (auto &[key, text] : texts) {
                    const char *own = builtIn(key);
                    if (own && placeholders(own) != placeholders(text)) {
                        s.problems.push_back("en.json: the placeholders of " + key + " differ from the program's; not used");
                        continue;
                    }
                    s.english.emplace(key, std::move(text));
                }
            } else {
                s.problems.push_back("en.json: " + why);
            }
        }
        const std::string chosen = file.empty() ? "en.json" : file;
        if (chosen == "en.json" || folder.empty()) return;
        fs::path path(std::u8string(chosen.begin(), chosen.end()));
        if (path.is_relative()) path = folder / path;
        std::string name, why;
        std::map<std::string, std::string> texts;
        if (!readFile(path, name, texts, why)) {
            s.problems.push_back(utf8Path(path.filename()) + ": " + why + "; English is shown");
            return;
        }
        s.selectedName = name.empty() ? utf8Path(path.stem()) : name;
        s.selectedFile = utf8Path(path);
        for (auto &[key, text] : texts) {
            const auto english = s.english.find(key);
            const char *reference = english != s.english.end() ? english->second.c_str() : builtIn(key);
            if (!reference) continue; // a key the program does not use
            if (placeholders(reference) != placeholders(text)) {
                s.problems.push_back(utf8Path(path.filename()) + ": the placeholders of " + key +
                                     " differ from English; English is shown for it");
                continue;
            }
            s.selected.emplace(key, std::move(text));
        }
    }

    const char *text(const char *key) {
        if (const char *found = lookup(key)) return found;
        auto &s = state();
        static std::mutex guard;
        std::lock_guard lock(guard);
        if (s.missingSet.insert(key).second) s.missing.push_back(key);
        return s.missingSet.find(key)->c_str();
    }

    const char *optional(const char *key) {
        const char *found = lookup(key);
        return found ? found : "";
    }

    bool has(const char *key) { return lookup(key) != nullptr; }

    std::string fill(const std::string &pattern, std::initializer_list<std::string> values) {
        std::string out;
        out.reserve(pattern.size() + 32);
        for (size_t i = 0; i < pattern.size(); ++i) {
            if (pattern[i] == '{' && i + 2 < pattern.size() && pattern[i + 1] >= '1' && pattern[i + 1] <= '9' &&
                pattern[i + 2] == '}') {
                const size_t index = size_t(pattern[i + 1] - '1');
                if (index < values.size()) {
                    out += *(values.begin() + index);
                    i += 2;
                    continue;
                }
            }
            out += pattern[i];
        }
        return out;
    }

    std::string format(const char *key, std::initializer_list<std::string> values) { return fill(text(key), values); }

    std::string status() {
        const auto &s = state();
        if (!s.selectedFile.empty())
            return fill(text("ui.about.language_file"), {s.selectedName, std::to_string(s.selected.size()), s.selectedFile});
        if (!s.english.empty()) return fill(text("ui.about.language_english_file"), {std::to_string(s.english.size())});
        return text("ui.about.language_built_in");
    }

    const std::vector<std::string> &missingKeys() { return state().missing; }

    const std::vector<std::string> &problems() { return state().problems; }

    std::vector<std::string> englishKeys() {
        std::vector<std::string> keys;
        for (const auto &text : texts::english) keys.emplace_back(text.key);
        return keys;
    }

    const char *english(const char *key) {
        const char *found = builtIn(key);
        return found ? found : "";
    }
}

// Created and maintained by GeroyAnekdotov.
// Copyright (c) 2026 GeroyAnekdotov.
#include "search.h"

#include "config_document.h"
#include "install.h"

#include <windows.h>

namespace aaocm {
    namespace {
        std::wstring lowered(std::string_view text) {
            std::wstring wide = toWide(std::string(text));
            if (!wide.empty()) CharLowerBuffW(wide.data(), DWORD(wide.size()));
            return wide;
        }

        // Letters and digits of any alphabet. The ideographs and syllables from U+2E80 on are written without spaces, so
        // each begins a word of its own.
        bool inWord(wchar_t c) { return c < 0x2E80 && IsCharAlphaNumericW(c); }

        // Where a word of `text` begins with `word`; with `whole`, where it is `word`. npos: nowhere.
        size_t findWord(const std::wstring &text, const std::wstring &word, bool whole = false) {
            if (word.empty()) return std::wstring::npos;
            for (size_t at = text.find(word); at != std::wstring::npos; at = text.find(word, at + 1)) {
                if (inWord(word.front()) && at > 0 && inWord(text[at - 1])) continue;
                const size_t end = at + word.size();
                if (whole && inWord(word.back()) && end < text.size() && inWord(text[end])) continue;
                return at;
            }
            return std::wstring::npos;
        }

        size_t findSearched(const std::wstring &text, const std::wstring &word) {
            const size_t at = findWord(text, word);
            if (at != std::wstring::npos) return at;
            // "tiles" finds "tile"; "ss" is no plural.
            if (word.size() > 3 && word.back() == L's' && word[word.size() - 2] != L's')
                return findWord(text, word.substr(0, word.size() - 1), true);
            return std::wstring::npos;
        }

        bool found(const std::wstring &text, const std::wstring &word) {
            return findSearched(text, word) != std::wstring::npos;
        }

        // The sentence of `text` around a position.
        std::string sentenceAt(const std::wstring &text, size_t at) {
            const auto ends = [&](size_t i) {
                return text[i] == L'\n' ||
                       ((text[i] == L'.' || text[i] == L'!' || text[i] == L'?') && (i + 1 == text.size() || text[i + 1] == L' ' ||
                                                                                   text[i + 1] == L'\n'));
            };
            size_t from = at, to = at;
            while (from > 0 && !ends(from - 1)) --from;
            while (from < at && text[from] == L' ') ++from;
            while (to < text.size() && !ends(to)) ++to;
            if (to < text.size() && text[to] != L'\n') ++to;
            return toUtf8(text.substr(from, to - from));
        }
    }

    bool wordFound(std::string_view text, std::string_view word) { return found(lowered(text), lowered(word)); }

    SearchQuery::SearchQuery(std::string_view text) {
        const std::wstring query = lowered(text);
        for (size_t at = 0; at < query.size();) {
            const size_t end = query.find_first_of(L" \t", at);
            const size_t stop = end == std::wstring::npos ? query.size() : end;
            if (stop > at) words_.push_back(query.substr(at, stop - at));
            at = stop + 1;
        }
        if (words_.size() != 1) return;
        const std::wstring &only = words_.front();
        bool name = only.find(L'_') != std::wstring::npos;
        for (size_t i = 1; i + 1 < only.size(); ++i)
            name |= only[i] == L'.' && IsCharAlphaW(only[i - 1]) && IsCharAlphaW(only[i + 1]);
        if (!name) return;
        fileName_ = only;
        words_.clear();
        const std::string entry = toUtf8(fileName_);
        for (int i = 0; i < behavior::Count; ++i)
            if (entryName(EntryId(i)) == entry) entry_ = i;
    }

    SearchMatch SearchQuery::match(const SettingInfo &setting) const {
        SearchMatch result;
        if (!fileName_.empty()) {
            result.found = entry_ >= 0 ? setting.id == entry_
                                       : findWord(lowered(entryName(setting.id)), fileName_) != std::wstring::npos;
            result.fileKey = result.found;
            return result;
        }
        if (words_.empty()) return result;
        const std::wstring visible =
            lowered((setting.listLabel.empty() ? setting.label : setting.listLabel) + "\n" + setting.summary);
        const std::wstring unit = lowered(setting.unit);
        for (const auto &word : words_) {
            if (found(visible, word)) continue;
            if (found(unit, word)) {
                result.unit = true;
                continue;
            }
            const size_t at = findSearched(lowered(setting.details), word);
            if (at != std::wstring::npos) {
                if (result.details.empty()) result.details = sentenceAt(toWide(setting.details), at);
                continue;
            }
            if (!found(lowered(behavior::descriptors[setting.id].key), word)) return SearchMatch{};
            result.fileKey = true;
        }
        result.found = true;
        return result;
    }
}

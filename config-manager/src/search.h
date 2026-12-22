// Created and maintained by GeroyAnekdotov.
// Copyright (c) 2026 GeroyAnekdotov.
#pragma once

// The search of the settings: which settings a query finds, and why. The same rule serves every setting, whatever its
// page and tier; the filter and Developer options are the caller's (ui.cpp drawSearch).
//
// A query is words separated by spaces. Every word has to be found in the setting, each in any of these texts:
//   name         the label as search results show it ("Portals: minimum creatures")
//   description  the sentence below the name
//   unit         "tiles", "ticks", "% HP", ...
//   details      the further text of the tooltip
//   file key     the setting's own key in the configuration file ("seam_tiles_per_action")
// A word is found where a word of the text begins with it: "tile" finds "tiles" and "tile", not "hostile". A plural
// ("tiles", "Imps") also finds the singular as a whole word. Letter case does not matter, in any language.
//
// The first three are visible in a result. A match that needs the details or the file key is explained by reason().
//
// A query without spaces that holds '_' or a '.' between letters is a name in the file: "local_treasury.min" finds the
// entries whose "section.key" holds it from the beginning of a word, and a complete "section.key" only that entry.

#include "catalog.h"

#include <string>
#include <string_view>
#include <vector>

namespace aaocm {
    struct SearchMatch {
        bool found = false;
        bool unit = false;      // a word was found in the unit alone, which a control may not show
        std::string details;    // the sentence of the tooltip a word was found in, when no visible text has it
        bool fileKey = false;   // a word was found in the name in the file alone
    };

    class SearchQuery {
    public:
        SearchQuery() = default;
        explicit SearchQuery(std::string_view text);
        bool empty() const { return words_.empty() && fileName_.empty(); }
        SearchMatch match(const SettingInfo &setting) const;

    private:
        std::vector<std::wstring> words_; // lower case
        std::wstring fileName_;           // a query for a name in the file, lower case; words_ is empty then
        int entry_ = -1;                  // the entry a complete "section.key" names
    };

    // Whether a word of `text` begins with `word` (both UTF-8; the rule above). For tests and the query.
    bool wordFound(std::string_view text, std::string_view word);
}

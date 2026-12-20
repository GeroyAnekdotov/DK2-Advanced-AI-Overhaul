// Created and maintained by GeroyAnekdotov.
// Copyright (c) 2026 GeroyAnekdotov.
#pragma once

// Flame's configuration is written back with toml11, which remembers how each table was written. A table that exists only
// as the parent of another one ([a.b.c] makes `a` and `a.b` implicit) may hold tables only: once the game stores a value
// in it, toml::format throws "an implicit table cannot have non-table value" and the whole configuration is not saved
// (for example a file that holds [registry.configuration.video] alone, when the game stores values in
// registry.configuration). toml11 is included by the caller.

namespace aao::toml_tables {

    // Gives a header to every implicit table that holds something else than tables. Returns how many there were.
    template<typename Value>
    unsigned makeExplicit(Value &value) {
        if (!value.is_table()) return 0;
        unsigned changed = 0;
        bool holdsValues = false;
        for (auto &entry : value.as_table()) {
            if (entry.second.is_table()) changed += makeExplicit(entry.second);
            else holdsValues = true;
        }
        if (holdsValues && value.as_table_fmt().fmt == toml::table_format::implicit) {
            value.as_table_fmt().fmt = toml::table_format::multiline;
            ++changed;
        }
        return changed;
    }
}

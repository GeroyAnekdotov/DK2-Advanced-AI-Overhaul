// Created and maintained by GeroyAnekdotov.
// Copyright (c) 2026 GeroyAnekdotov.
#pragma once

// One name for a team wherever it is shown: the Skirmish lobby, the Observer HUD, the Strategy Inspector and the
// match log (MATCH_SLOT team=). Without engine types; aao_log_test checks it.
//
// A team is a group of keepers allied both ways, as the game has them now (the ally tables CPlayer +0x1AE, the
// players 0 to 7). Its name is a number:
// - the number the lobby gave it, when every keeper of the group carries that one number and no group before it
//   took it (the Skirmish the lobby started; skirmish_setup.cpp);
// - else the lowest number no team has, the groups in the order of their lowest keeper. So a loaded game, a map
//   whose script allies keepers and an alliance made during the match get the same numbers in every place too.
// A keeper without an allied keeper has no team (0), unless the lobby put it in a team of its own: a team of one
// keeps the lobby's number, when no other keeper carries that number and no group took it.
#include <array>
#include <cstdint>

namespace aao::teams {
    constexpr unsigned playerLimit = 8;  // the ally table's entries
    constexpr unsigned firstKeeper = 3;

    using Numbers = std::array<uint8_t, playerLimit>; // by logical player number

    // `mutual[n]`: bit m for every keeper m allied both ways with keeper n (both keepers of the match, n != m).
    // `lobby[n]`: the lobby's team of keeper n, 0 without one or when the lobby did not start this match.
    constexpr Numbers numbers(const Numbers &mutual, const Numbers &lobby) {
        // The group of every keeper: the lowest keeper number reached over mutual alliances, 0 without an ally.
        Numbers group{};
        for (unsigned first = firstKeeper; first < playerLimit; ++first) {
            if (group[first] || !mutual[first]) continue;
            group[first] = uint8_t(first);
            for (bool changed = true; changed;) {
                changed = false;
                for (unsigned a = firstKeeper; a < playerLimit; ++a) {
                    if (group[a] != first) continue;
                    for (unsigned b = firstKeeper; b < playerLimit; ++b) {
                        if (b == a || group[b] || !(mutual[a] >> b & 1) || !(mutual[b] >> a & 1)) continue;
                        group[b] = uint8_t(first);
                        changed = true;
                    }
                }
            }
            // A keeper whose entry names nobody that names it back is on its own.
            bool alone = true;
            for (unsigned other = first + 1; other < playerLimit; ++other) alone &= group[other] != first;
            if (alone) group[first] = 0;
        }
        Numbers result{};
        unsigned used = 0; // bit t: a team has the number t
        const auto give = [&](unsigned first, unsigned number) {
            for (unsigned keeper = firstKeeper; keeper < playerLimit; ++keeper)
                if (group[keeper] == first) result[keeper] = uint8_t(number);
            used |= 1u << number;
        };
        for (unsigned first = firstKeeper; first < playerLimit; ++first) {
            if (group[first] != first) continue;
            const unsigned wanted = lobby[first];
            bool shared = wanted != 0 && wanted < playerLimit && !(used >> wanted & 1);
            for (unsigned keeper = first; shared && keeper < playerLimit; ++keeper)
                if (group[keeper] == first) shared = lobby[keeper] == wanted;
            if (shared) give(first, wanted);
        }
        // The lobby's teams of one, before the groups without a lobby number take the lowest free numbers.
        for (unsigned keeper = firstKeeper; keeper < playerLimit; ++keeper) {
            const unsigned wanted = lobby[keeper];
            if (group[keeper] || !wanted || wanted >= playerLimit || (used >> wanted & 1)) continue;
            bool only = true;
            for (unsigned other = firstKeeper; other < playerLimit; ++other) only &= other == keeper || lobby[other] != wanted;
            if (!only) continue;
            result[keeper] = uint8_t(wanted);
            used |= 1u << wanted;
        }
        for (unsigned first = firstKeeper; first < playerLimit; ++first) {
            if (group[first] != first || result[first]) continue;
            unsigned number = 1;
            while (used >> number & 1) ++number;
            give(first, number);
        }
        return result;
    }

    // The character a team is shown with: '1' to '7', 0 without a team.
    constexpr char mark(uint8_t number) { return number && number < playerLimit ? char('0' + number) : char(0); }
}

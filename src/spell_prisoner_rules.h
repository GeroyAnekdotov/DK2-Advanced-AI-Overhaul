// Created and maintained by GeroyAnekdotov.
// Copyright (c) 2026 GeroyAnekdotov.
#pragma once

// The rules of the spell and prisoner records that need no engine object, kept apart so that the test driver can check
// them (tests/session_log_driver.cpp).
// Diagnostics only: nothing here is read by a decision. The native facts are recorded in
// docs/NATIVE_ENGINE_RESEARCH.md (section "Spellcasting, torture and prisoner healing").

#include <cstdint>

namespace aao::spells {
    // Keeper spell ids as the engine uses them (byte +0x75 of the spell data, byte 0 of a player's spell record; the
    // stock KeeperSpells.kwd lists them in this order, and id 12 is not used).
    enum : unsigned {
        SightOfEvil = 1, Possession = 2, CallToArms = 3, CreateImp = 4, SummonHorny = 5, Thunderbolt = 6,
        Turncoat = 7, Tremor = 8, Inferno = 9, Heal = 10, Chicken = 11, CreateGold = 13, OneShotReaper = 14
    };

    inline const char *spellName(unsigned id) {
        switch (id) {
            case SightOfEvil: return "SightOfEvil";
            case Possession: return "Possession";
            case CallToArms: return "CallToArms";
            case CreateImp: return "CreateImp";
            case SummonHorny: return "SummonHorny";
            case Thunderbolt: return "Thunderbolt";
            case Turncoat: return "Turncoat";
            case Tremor: return "Tremor";
            case Inferno: return "Inferno";
            case Heal: return "Heal";
            case Chicken: return "Chicken";
            case CreateGold: return "CreateGold";
            case OneShotReaper: return "OneShotReaper";
            default: return "unknown";
        }
    }

    // The spell data flags (+0x54) the native battle step reads (00503060): 8 a spell on a friendly creature (Heal), 4 a
    // spell against a hostile one, 0x10 a spell that step never casts.
    constexpr uint32_t flagFriendlyTarget = 8, flagHostileTarget = 4;

    inline const char *spellPurpose(unsigned id, uint32_t flags) {
        switch (id) {
            case Heal: return "heal";
            case CallToArms: return "call_to_arms";
            case CreateImp: return "create_imp";
            case CreateGold: return "create_gold";
            case SightOfEvil: return "sight_of_evil";
            case Possession: return "possession";
            case SummonHorny: return "summon_horny";
            case Turncoat: return "turncoat";
            default: break;
        }
        if (flags & flagFriendlyTarget) return "friendly_target";
        if (flags & flagHostileTarget) return "attack";
        return "other";
    }

    // The status of a player's spell record (+1; 004BAFA0 answers 1 for a spell the player has no record of).
    inline const char *statusName(int status) {
        switch (status) {
            case 0: return "none";
            case 1: return "unavailable";
            case 2: return "researchable";
            case 3: return "available";
            default: return "other";
        }
    }
    constexpr int statusAvailable = 3, statusResearchable = 2;

    // What stands between a keeper and a cast of a spell, in the order of the native tests (004BBA40: the state of the
    // spell, then the mana; 004BE390: the recharge). Ready means the engine would accept the cast; whether the keeper
    // chooses to cast is another matter (the selector).
    enum class Execution { Ready, NotResearched, NotAvailable, Recharging, InsufficientMana };

    inline Execution execution(int status, int rechargeLeft, int mana, int cost) {
        if (status == statusResearchable) return Execution::NotResearched;
        if (status != statusAvailable) return Execution::NotAvailable;
        if (rechargeLeft > 0) return Execution::Recharging;
        if (mana < cost) return Execution::InsufficientMana;
        return Execution::Ready;
    }

    inline const char *executionName(Execution value) {
        switch (value) {
            case Execution::Ready: return "READY";
            case Execution::NotResearched: return "NOT_RESEARCHED";
            case Execution::NotAvailable: return "NOT_AVAILABLE";
            case Execution::Recharging: return "RECHARGING";
            case Execution::InsufficientMana: return "INSUFFICIENT_MANA";
        }
        return "UNKNOWN";
    }

    // The engine stamps a spell record (+5) at a cast, and also again every tick while the keeper's mana is below the
    // spell's cost: of the 25,170 stamps of one Alcatraz test match, 393 took mana (always the whole cost and with a
    // shot) and 24,777 took none. So the mana tells a cast from a stamp that is only held.
    //
    // The mana the casts of a comparison took: the growth of the engine's counter CPlayer +0x10F2. The engine sets the
    // counter back now and then; what it holds afterwards was spent since.
    inline int manaSpent(int before, int now) { return now >= before ? now - before : now > 0 ? now : 0; }

    enum class Stamp { Cast, Held };
    // `unexplained`: the spent mana no other spell of this comparison has taken yet; a cast takes its cost from it.
    inline Stamp judgeStamp(int cost, int &unexplained) {
        if (cost <= 0) return Stamp::Cast;
        if (unexplained <= 0) return Stamp::Held;
        unexplained = unexplained > cost ? unexplained - cost : 0;
        return Stamp::Cast;
    }

    // Whether a change of a spell's availability is worth a record. A cast and its recharge are no change; a spell the
    // mana of which comes and goes is reported once per `pause` ticks.
    inline bool availabilityChanged(Execution reported, Execution now, uint32_t sinceReport, uint32_t pause) {
        if (now == reported || now == Execution::Recharging) return false;
        return sinceReport >= pause || now == Execution::NotAvailable || now == Execution::NotResearched ||
            reported == Execution::NotResearched || reported == Execution::NotAvailable;
    }

    // 004BE390: no wait before the first cast (stamp 0); otherwise the recharge (spell data +0x3E) minus the ticks
    // since the last cast, never below 0.
    inline int rechargeLeft(uint32_t stamp, uint32_t tick, int recharge) {
        if (!stamp) return 0;
        const int elapsed = int(tick - stamp);
        return elapsed >= recharge ? 0 : recharge - elapsed;
    }
}

namespace aao::prisoners {
    // States of the torture state class (0047B590 is its handler): 130 to 132.
    inline bool torturedState(unsigned state) { return state >= 130 && state <= 132; }

    // 0047B66B..0047B6C5: the tortured time (creature +0x4F6) a prisoner must pass for the conversion test: the creature
    // data value +0x76C at level 1, else that value times the level table word (Obj6F2550 +0x27F, by level) / 100.
    inline int64_t conversionThreshold(int base, unsigned level, int tableWord) {
        if (level == 1) return base;
        return int64_t(tableWord) * int64_t(base) / 100;
    }

    inline int progressPercent(unsigned tortured, int64_t threshold) {
        if (threshold <= 0) return -1;
        const int64_t percent = int64_t(tortured) * 100 / threshold;
        return percent > 999 ? 999 : int(percent);
    }

    // The ticks a prisoner lasts at the native torture rate: every `period` ticks the damage routine is given the
    // creature data value +0x79F (`change`; a negative value takes health). -1 when torture does not take health.
    inline int64_t survivalTicks(int health, int change, unsigned period) {
        if (change >= 0 || period == 0) return -1;
        if (health <= 0) return 0;
        const int64_t loss = -int64_t(change);
        return (int64_t(health) + loss - 1) / loss * int64_t(period);
    }

    // Whether the prisoner reaches the conversion test before its health runs out (-1: not known).
    inline int convertibleBeforeExhaustion(int health, int change, unsigned period, unsigned tortured, int64_t threshold) {
        if (threshold <= 0) return -1;
        const int64_t survival = survivalTicks(health, change, period);
        if (survival < 0) return 1;
        const int64_t remaining = threshold - int64_t(tortured);
        return survival > remaining ? 1 : 0;
    }

    // A rise of health that counts as a heal, not as the slow change of torture or of rest: a tenth of the full health,
    // at least 100.
    inline bool healthRose(int before, int after, int full) {
        const int step = full / 10 > 100 ? full / 10 : 100;
        return after - before >= step;
    }

    // Why a captive was lost. HEALTH_EXHAUSTED: its last health was low and falling; AT_CONVERSION_TEST: it was at the
    // conversion threshold with health left, where the native death roll (Obj6F2550 +0x49D percent) kills it;
    // UNKNOWN otherwise (a fight, a spell, an observation gap).
    inline const char *lossCause(int lastHealth, int full, int progress, bool tortured) {
        if (tortured && progress >= 95 && lastHealth > 0) return "AT_CONVERSION_TEST";
        if (tortured && full > 0 && int64_t(lastHealth) * 10 <= int64_t(full)) return "HEALTH_EXHAUSTED";
        return "UNKNOWN";
    }
}

// Created and maintained by GeroyAnekdotov.
// Copyright (c) 2026 GeroyAnekdotov.
// AAO test driver: the session and match log transport fixture, the diagnostics infrastructure regressions
// (Observer Mode, Background Execution, match log names, creature ids, gold block trace) and the Native
// Foundation checks of the behaviour configuration (behavior_config.h) and the stock tick policy (aao_core.h).
#include "gold_block_trace.h"
#include "creature_observation_id.h"
#include "session_log.h"
#include "match_log.h"
#include "match_seed.h"
#include "observer_mode.h"
#include "observer_hud.h"
#include "background_mode.h"
#include "behavior_config.h"
#include "aao_core.h"
#include "toml.hpp"
#include "toml_tables.h"
#include "action_budget.h"
#include "spell_prisoner_rules.h"
#include "diagnostic_scope.h"
#include "aao_profiles.h"
#include "lobby_rules.h"
#include "window_size.h"
#include "cheats.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cwchar>
#include <filesystem>
#include <fstream>
#include <memory>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>
#include <Windows.h>

namespace {
    bool goldTraceTest() {
        aao::GoldBlockTrace trace;
        trace.observe(40, true, 3, 12);
        trace.observe(41, true, 3, 12);
        trace.observe(41, true, 2, 12);
        if (trace.elapsed() != 1) return false;
        trace.observe(42, true, 2, 8);
        if (trace.elapsed() != 0) return false;
        trace.observe(43, true, 2, 8);
        if (trace.elapsed() != 1) return false;
        trace.observe(44, false, 2, 8);
        if (trace.elapsed() != 0) return false;
        trace.observe(45, true, 2, 8);
        trace.observe(48, true, 2, 8);
        if (trace.elapsed() != 0) return false;
        trace.observe(49, true, 2, 8);
        trace.observe(10, true, 2, 8);
        return trace.elapsed() == 0;
    }

    bool creatureIdTest() {
        using ID = aao::CreatureObservationId;
        unsigned sequence = 0;
        auto first = ID::observe({}, sequence, 21, 100, 150);
        auto continuous = ID::observe(first, sequence, 21, 100, 150);
        auto replacement = ID::observe(continuous, sequence, 22, 100, 150);
        auto afterGap = ID::observe({}, sequence, 22, 100, 150);
        return first.generation == 1 && continuous.generation == 1 &&
            replacement.generation == 2 && afterGap.generation == 3;
    }

    // Cheats & Sandbox (src/cheats.h): the table of the original codes, the configuration read from the environment,
    // the launcher's requests, the admission and the hotkeys.
    bool cheatsTest() {
        namespace c = aao::cheats;
        const auto fail = [](const char *what) {
            std::printf("cheats: %s\n", what);
            return false;
        };
        // The original table at 0068F550: eight codes, in the order applyCheatCode indexes them.
        const char *codes[] = {"show me the money", "now the rain has gone", "feel the power", "this is my church",
                               "fit the best", "i believe its magic", "do not fear the reaper",
                               "ha ha thisaway ha ha thataway"};
        const unsigned actions[] = {0x43, 0x4B, 0x4E, 0x45, 0x46, 0x48, 0x54, 0x44};
        for (unsigned i = 0; i < c::count; ++i)
            if (std::string_view(c::table[i].code) != codes[i] || c::table[i].actions[0] != actions[i] ||
                c::fromKey(c::table[i].key) != c::Cheat(i) || c::table[i].atStart != (c::Cheat(i) != c::Cheat::Win))
                return fail("the table of the original codes");
        if (c::table[unsigned(c::Cheat::TrapsDoors)].actions[1] != 0x47 || c::fromKey("GOLD") != c::Cheat::Gold ||
            c::fromKey("money") != c::Cheat::Count)
            return fail("traps and doors together, names");

        // Off by default and without ON.
        const c::Config none = c::parseConfig("", "", "");
        if (none.enabled || !c::startText(none.atStart).empty() || !c::keysText(none.key).empty() || !none.problem.empty())
            return fail("off by default");
        if (c::parseConfig("1", "", "").enabled || !c::parseConfig("on", "", "").enabled) return fail("only ON enables");
        const c::Config read = c::parseConfig("ON", "gold+rooms+win+gold+nonsense", "gold:F5+mana:f6+level:F5+spells:C+x:F1");
        if (c::startText(read.atStart) != "gold+rooms" || c::keysText(read.key) != "gold:F5+mana:F6" ||
            read.problem != "start:win")
            return fail("start cheats and hotkeys read, refused items left out");
        if (c::keyDik("F11") != 0x57 || c::keyDik("0") != 0x0B || c::keyDik("C") != 0 || c::keyName(0x3F) != std::string("F5"))
            return fail("the offered keys");

        // The launcher's messages.
        if (c::parseMessage(c::requestMessage(c::Cheat::Spells)) != c::Cheat::Spells ||
            c::parseMessage("CHEAT mana\r\n") != c::Cheat::Mana || c::parseMessage("CHEAT money") != c::Cheat::Count ||
            c::parseMessage("cheat gold") != c::Cheat::Count || c::parseMessage(std::string(80, 'x')) != c::Cheat::Count)
            return fail("the launcher's messages");

        // Admission: single player, a human local keeper, no replay.
        c::Situation s;
        s.enabled = s.match = s.localPlayer = true;
        for (int mode : {1, 2, 4}) {
            s.playMode = mode;
            if (c::admit(s) != c::Refusal::None) return fail("single-player modes admitted");
        }
        s.playMode = 3;
        if (c::admit(s) != c::Refusal::NotSinglePlayer) return fail("a network game refused");
        s.playMode = 0;
        if (c::admit(s) != c::Refusal::NotSinglePlayer) return fail("an unknown mode refused");
        s.playMode = 2;
        s.localComputer = true;
        if (c::admit(s) != c::Refusal::ComputerPlayer) return fail("AI vs AI refused");
        s.localComputer = false;
        s.replay = true;
        if (c::admit(s) != c::Refusal::Replay) return fail("a replay refused");
        s.replay = false;
        s.localPlayer = false;
        if (c::admit(s) != c::Refusal::NoLocalPlayer) return fail("no local player");
        s.localPlayer = true;
        s.match = false;
        if (c::admit(s) != c::Refusal::NoMatch) return fail("outside a match");
        s.enabled = false;
        if (c::admit(s) != c::Refusal::Disabled) return fail("cheats off");

        // Hotkeys: Ctrl+Alt+F5 asks for gold once; its release is swallowed; modifiers always reach the game.
        c::Keyboard keyboard;
        const auto press = [&](const c::Config &config, uint8_t dik, bool down, bool accept = true) {
            return keyboard.event(config, dik, down, accept);
        };
        if (press(read, 0x3F, true).cheat != c::Cheat::Count) return fail("F5 alone");
        if (press(read, 0x3F, false).swallow) return fail("F5 alone released");
        if (press(read, c::dikLeftControl, true).swallow || press(read, c::dikRightAlt, true).swallow)
            return fail("modifiers reach the game");
        auto hit = press(read, 0x3F, true);
        if (hit.cheat != c::Cheat::Gold || !hit.swallow) return fail("Ctrl+Alt+F5");
        hit = press(read, 0x3F, false);
        if (hit.cheat != c::Cheat::Count || !hit.swallow) return fail("Ctrl+Alt+F5 released");
        if (press(read, 0x2E, true).swallow) return fail("Ctrl+Alt+C stays the original's");
        press(read, 0x2E, false);
        if (press(read, 0x40, true, false).swallow) return fail("not in front: left to the game");
        press(read, 0x40, false);
        press(read, c::dikRightAlt, false);
        if (press(read, 0x40, true).cheat != c::Cheat::Count) return fail("Ctrl without Alt");
        press(read, 0x40, false);
        c::Config off = read;
        off.enabled = false;
        press(off, c::dikLeftAlt, true);
        if (press(off, 0x3F, true).swallow) return fail("cheats off: no hotkey");
        return true;
    }

    // The game window's size and place for the launcher's "Window size" (src/window_size.h).
    bool windowSizeTest() {
        namespace ws = aao::window_size;
        const auto fail = [](const char *what) {
            std::printf("window size: %s\n", what);
            return false;
        };
        if (ws::parse("original") != ws::Choice::Original || ws::parse("50") != ws::Choice::Half ||
            ws::parse("75") != ws::Choice::ThreeQuarters || ws::parse("fit") != ws::Choice::Fit ||
            ws::parse("last") != ws::Choice::Last || ws::parse("") != ws::Choice::Flame ||
            ws::parse("100") != ws::Choice::Flame || ws::parse("FIT") != ws::Choice::Flame)
            return fail("the choices");
        // A 3840x2160 monitor with a 48-pixel taskbar; a frame of 16x39.
        const ws::Rect work {0, 0, 3840, 2112};
        const int fw = 16, fh = 39;
        const auto client = [&](const ws::Rect &r) { return std::pair(r.width() - fw, r.height() - fh); };
        const auto centred = [&](const ws::Rect &r) {
            return std::abs((r.left - work.left) - (work.right - r.right)) <= 1 &&
                   std::abs((r.top - work.top) - (work.bottom - r.bottom)) <= 1;
        };
        for (const auto choice : {ws::Choice::Original, ws::Choice::Half, ws::Choice::ThreeQuarters, ws::Choice::Fit,
                                  ws::Choice::Last})
            for (const auto &[w, h] : {std::pair{640, 480}, {1440, 1080}, {2048, 1536}, {1920, 1080}, {800, 600}}) {
                const ws::Rect r = ws::place(choice, w, h, work, fw, fh);
                const auto [cw, ch] = client(r);
                if (!centred(r)) return fail("not centred");
                if (r.left < work.left || r.top < work.top || r.right > work.right || r.bottom > work.bottom)
                    return fail("outside the usable desktop area");
                // The aspect ratio of the resolution, to the pixel.
                if (std::abs(static_cast<long long>(cw) * h - static_cast<long long>(ch) * w) > (std::max)(w, h))
                    return fail("aspect ratio not kept");
                const int percent = choice == ws::Choice::Half ? 50 : choice == ws::Choice::Fit ? 100 : 75;
                if (choice != ws::Choice::Original) {
                    // It fills its share in one direction.
                    const int aw = work.width() * percent / 100 - fw, ah = work.height() * percent / 100 - fh;
                    if (cw > aw || ch > ah || (aw - cw > 1 && ah - ch > 1)) return fail("share of the area");
                } else if (cw != w || ch != h) {
                    return fail("original size changed although it fits");
                }
            }
        // The original size larger than the desktop is reduced to fit it, ratio kept.
        const ws::Rect laptop {0, 0, 1366, 728};
        const ws::Rect big = ws::place(ws::Choice::Original, 2048, 1536, laptop, fw, fh);
        if (big.height() > laptop.height() || big.width() > laptop.width() || big.top != 0) return fail("original reduced");
        // A second monitor left of the first one.
        const ws::Rect left {-1920, 0, 0, 1040};
        const ws::Rect onLeft = ws::place(ws::Choice::Half, 640, 480, left, fw, fh);
        if (onLeft.left < -1920 || onLeft.right > 0) return fail("second monitor");
        // flame:window-last.
        ws::Rect last;
        if (!ws::parseLast("100,-20,1456,1119", last) || last != ws::Rect {100, -20, 1556, 1099}) return fail("read");
        if (ws::format(last) != "100,-20,1456,1119") return fail("write");
        for (const char *bad : {"", "1,2,3", "1,2,3,4", "0,0,1456,1119,5", "a,b,c,d", "0,0,100000,900", "0,0,1456,1119x"})
            if (ws::parseLast(bad, last)) return fail(bad);
        return true;
    }

    // The personality button of the lobby with any number of AAO profiles (src/lobby_rules.h). A left
    // click goes round all of them and back, a right click undoes it, and no original personality is lost.
    bool lobbyProfilesTest() {
        namespace lobby = aao::lobby;
        const auto fail = [](const char *what, unsigned count) {
            std::printf("lobby profiles: %s (%u profiles)\n", what, count);
            return false;
        };
        struct Slot { int personality, choice; };
        constexpr int personalities = 9; // the original IDs, 0 to 8
        for (unsigned count = 0; count <= aao::profiles::offeredLimit; ++count) {
            const auto position = [count](const Slot &slot) {
                return slot.personality == lobby::masterKeeper ? lobby::played(slot.choice, 0, 0, count) : lobby::original;
            };
            const auto left = [&](Slot &slot) {
                const auto click = lobby::leftClick(position(slot), slot.personality, count);
                slot.choice = click.choice;
                if (click.native) slot.personality = (slot.personality + 1) % personalities;
            };
            const auto right = [&](Slot &slot) {
                const auto click = lobby::rightClick(position(slot));
                slot.choice = click.choice;
                if (!click.native) return;
                const int before = slot.personality;
                slot.personality = (slot.personality + personalities - 1) % personalities;
                slot.choice = lobby::afterRightClick(before, slot.personality, count);
            };
            Slot slot{lobby::masterKeeper, lobby::unset};
            unsigned seenOriginal = 0, seenProfiles = 0;
            for (unsigned i = 0; i < personalities + count; ++i) {
                if (position(slot) >= 0) seenProfiles |= 1u << position(slot);
                else seenOriginal |= 1u << slot.personality;
                const Slot before = slot;
                left(slot);
                Slot back = slot;
                right(back);
                if (back.personality != before.personality || position(back) != position(before))
                    return fail("a right click does not undo a left click", count);
            }
            if (slot.personality != lobby::masterKeeper || position(slot) != lobby::original)
                return fail("the round does not close", count);
            if (seenOriginal != (1u << personalities) - 1) return fail("an original personality is missing", count);
            if (seenProfiles != (1u << count) - 1) return fail("a profile is missing", count);
        }
        // The launcher's keeper: the first profile in an untouched slot, the player's choice in a touched one.
        if (lobby::played(lobby::unset, 1, 4, 2) != 0 || lobby::played(lobby::unset, 2, 4, 2) != lobby::original ||
            lobby::played(lobby::original, 1, 4, 2) != lobby::original || lobby::played(1, 1, 4, 2) != 1 ||
            lobby::played(lobby::unset, 1, 4, 0) != lobby::original || lobby::played(5, 1, 4, 2) != lobby::original)
            return fail("the launcher's keeper", 2);
        // The launcher's profile (DK2_AAO_PROFILE) in the launcher's untouched slot, the first one when it
        // is no offered position; a touched slot and every other slot keep their choice.
        if (lobby::played(lobby::unset, 1, 4, 2, 1) != 1 || lobby::played(lobby::unset, 1, 4, 2, 5) != 0 ||
            lobby::played(lobby::unset, 1, 4, 2, -1) != 0 || lobby::played(lobby::unset, 2, 4, 2, 1) != lobby::original ||
            lobby::played(0, 1, 4, 2, 1) != 0 || lobby::played(lobby::original, 1, 4, 2, 1) != lobby::original)
            return fail("the launcher's profile", 2);
        // A saved game: the mark of every profile comes back, an unknown one is the default, no mark is no profile.
        namespace profiles = aao::profiles;
        for (unsigned i = 0; i < profiles::count; ++i)
            if (profiles::fromMark(profiles::markOf(i)) != int(i)) return fail("save mark", profiles::count);
        if (profiles::fromMark(0) != profiles::none || profiles::fromMark(0xFF) != int(profiles::defaultProfile))
            return fail("unknown save mark", profiles::count);
        // A launcher names a profile by its name, in any case; the lobby shows it at its position.
        for (unsigned i = 0; i < profiles::count; ++i) {
            char lower[40]{};
            for (unsigned c = 0; profiles::table[i].name[c] && c + 1 < std::size(lower); ++c)
                lower[c] = char(std::tolower(static_cast<unsigned char>(profiles::table[i].name[c])));
            if (profiles::fromName(profiles::table[i].name) != int(i) || profiles::fromName(lower) != int(i))
                return fail("a profile's name", profiles::count);
            if (profiles::table[i].offered && profiles::offeredAt(unsigned(profiles::positionOf(i))) != int(i))
                return fail("a profile's position", profiles::count);
        }
        if (profiles::fromName(nullptr) != profiles::none || profiles::fromName("") != profiles::none ||
            profiles::fromName("AAO_Norma") != profiles::none || profiles::fromName("AAO_Normal2") != profiles::none)
            return fail("an unknown profile name", profiles::count);
        if (profiles::fromName("AAO_Easy") < 0 || profiles::fromName("AAO_Hard") < 0 || profiles::fromName("AAO_MyKeeper") < 0 ||
            profiles::fromName("AAO_Normal") != int(profiles::defaultProfile))
            return fail("the shipped profiles", profiles::count);
        return true;
    }

    // The rules of the spell and prisoner records (src/spell_prisoner_rules.h).
    // [training.research], [defence.hero_combat] and [defence.guard_room].
    bool researchAndDefenceEntriesTest() {
        namespace behavior = aao::behavior;
        const auto fail = [](const char *what) { std::printf("research and defence entries: %s\n", what); return false; };
        const auto set = behavior::parse("[expansion.route]\npassage_detour_tiles = 8\n[training.research]\nenabled = true\n"
            "creatures = [\"warlock\", \"elite_warlock\"]\ntrain_to_level = 3\nrequired_spells = [\"heal\", \"thunderbolt\"]\n"
            "required_upgraded_spells = []\nrequired_rooms = [\"temple\"]\nstall_ticks = 4800\n"
            "[defence.hero_combat]\nenabled = true\nasset_tiles = 6\nroute_tiles = 4\n"
            "[defence.guard_room]\nstrategic_placement = true\nmaximum = 2\n"
            "support_lair_tiles = 0\nheart_distance = 20\n"
            // The Guard Room in the common controls.
            "[rooms.size]\nguard_room = 12\n[rooms.priority]\norder = [\"treasury\", \"guard_room\", \"lair\"]\n");
        if (!set.ok()) return fail(set.errors.empty() ? "rejected" : set.errors.front().c_str());
        if (set.entries != 17) return fail("entry count");
        const auto &config = set.config;
        if (config.policyValue(behavior::ResRequiredSpells) != ((1 << 10) | (1 << 6)) ||
            config.policyValue(behavior::ResRequiredUpgradedSpells) != 0 ||
            config.roomList(behavior::ResRequiredRooms, 0) != 1u << 13 || config[behavior::ResCreatures].value != 2 ||
            config[behavior::ResCreatures].rooms[0] != 5 || config[behavior::ResCreatures].rooms[1] != 34 ||
            config.policyValue(behavior::GrMaximum) != 2 || config.policyValue(behavior::GrSupportLairTiles) != 0 ||
            config[behavior::AreaGuardRoom].value != 12 || config[behavior::PriOrder].value != 3 ||
            config[behavior::PriOrder].rooms[1] != 9 ||
            config.policyValue(behavior::RtPassageDetour) != 8)
            return fail("values");
        const behavior::Config stock{};
        for (const auto id : {behavior::ResEnabled, behavior::HcEnabled, behavior::GrStrategicPlacement})
            if (!config.policySwitch(id) || stock.policySwitch(id)) return fail("switches");
        if (stock.policyValue(behavior::ResRequiredSpells) || stock.policyValue(behavior::RtPassageDetour) ||
            stock.policyValue(behavior::GrMaximum) != 1 || stock.policyValue(behavior::GrHeartDistance) != 20 ||
            stock.policyValue(behavior::GrSupportLairTiles) != 9 || stock.policyValue(behavior::GrSupportHatcheryTiles) != 9)
            return fail("native values");
        for (const char *invalid : {"[training.research]\nrequired_spells = [\"fireball\"]\n",
                 "[training.research]\nrequired_spells = [\"heal\", \"heal\"]\n", "[training.research]\nrequired_spells = \"heal\"\n",
                 "[training.research]\ntrain_to_level = 11\n", "[rooms.size]\nguard_room = 121\n",
                 // A researcher list names only creatures that can research.
                 "[training.research]\ncreatures = [\"goblin\"]\n", "[training.research]\ncreatures = [\"knight\"]\n",
                 "[training.research]\ncreatures = [\"warlock\", \"warlock\"]\n",
                 // [defence.guard_room] has no size, room order or construction switch: those are common controls.
                 "[defence.guard_room]\ntiles = 16\n", "[defence.guard_room]\nafter_rooms = []\n",
                 "[defence.guard_room]\nenabled = true\n",
                 "[defence.guard_room]\nmaximum = 0\n", "[expansion.route]\npassage_detour_tiles = 65\n"})
            if (behavior::parse(invalid).ok()) return fail(invalid);
        // Every creature that can research, heroes of a Mercenary Portal included, and rooms of 100
        // tiles (the largest verified area) and 120 (the largest the loader takes) are accepted.
        const auto researchers = behavior::parse("[training.research]\ncreatures = [\"warlock\", \"vampire\", "
            "\"dark_angel\", \"elite_warlock\", \"elite_vampire\", \"elite_dark_angel\", \"maiden_of_the_nest\", "
            "\"wizard\", \"fairy\"]\n[rooms.size]\nlibrary = 100\nlair = 120\n[profile]\nroom_area_default = 100\n");
        if (!researchers.ok()) return fail(researchers.errors.empty() ? "researchers" : researchers.errors.front().c_str());
        const auto &list = researchers.config[behavior::ResCreatures];
        const uint8_t expected[] = {5, 8, 23, 34, 42, 44, 45, 16, 20};
        if (list.value != int(std::size(expected))) return fail("researcher count");
        for (size_t i = 0; i < std::size(expected); ++i)
            if (list.rooms[i] != expected[i]) return fail("researcher types");
        if (researchers.config[behavior::AreaLibrary].value != 100 || researchers.config[behavior::RoomAreaDefault].value != 100 ||
            researchers.config[behavior::AreaLair].value != 120)
            return fail("100 tiles");
        if (std::size(behavior::researcherNames) != std::size(expected)) return fail("researcher names");
        for (const auto &creature : behavior::researcherNames)
            if (!behavior::creatureName(creature.type) || std::string_view(behavior::creatureName(creature.type)) != creature.name)
                return fail("researcher name table");
        return true;
    }

    // The four entries of [rooms.placement] and the sections [rooms.upkeep], [economy.mining_relief],
    // [creatures.imp_relocation] and [creatures.welfare]. Not set, every switch is off and the two limits of
    // [rooms.placement] are 0 (no far search, no giving up).
    bool stabilizationEntriesTest() {
        namespace behavior = aao::behavior;
        const auto fail = [](const char *what) { std::printf("stabilization entries: %s\n", what); return false; };
        const auto set = behavior::parse("[rooms.placement]\nfull_size_sites = true\nfar_connection_tiles = 96\n"
            "neutral_room_claim_ticks = 2400\nclear_own_devices = true\n"
            "[rooms.upkeep]\nrestore_damaged = true\nexpand_undersized = true\ncheck_interval_ticks = 240\n"
            "quiet_ticks = 0\nsafe_distance_tiles = 8\n"
            "[economy.mining_relief]\nenabled = true\nhaul_distance_tiles = 24\nreserve_gold = 20000\n"
            "resume_gold = 10000\ncheck_interval_ticks = 120\n"
            "[creatures.imp_relocation]\nenabled = true\ncheck_interval_ticks = 240\nwork_distance_tiles = 12\n"
            "imps_at_work = 3\n"
            "[creatures.welfare]\nenabled = true\nhold_needy = true\ncarry_hungry = true\ncarry_unpaid = false\n"
            "keep_angry_with_remedy = true\ncheck_interval_ticks = 60\nneed_ticks = 300\nhold_limit_ticks = 2400\n");
        if (!set.ok()) return fail(set.errors.empty() ? "rejected" : set.errors.front().c_str());
        if (set.entries != 26) return fail("entry count");
        const auto &config = set.config;
        if (config.policyValue(behavior::PlcFarConnectionTiles) != 96 ||
            config.policyValue(behavior::PlcNeutralRoomClaimTicks) != 2400 || config.policyValue(behavior::UpQuietTicks) != 0 ||
            config.policyValue(behavior::MrReserveGold) != 20000 || config.policyValue(behavior::MrResumeGold) != 10000 ||
            config.policyValue(behavior::IrImpsAtWork) != 3 || config.policyValue(behavior::WfHoldLimitTicks) != 2400 ||
            config.policySwitch(behavior::WfCarryUnpaid))
            return fail("values");
        const behavior::Config stock{};
        for (const auto id : {behavior::PlcFullSizeSites, behavior::PlcClearOwnDevices, behavior::UpRestoreDamaged,
                 behavior::UpExpandUndersized, behavior::MrEnabled, behavior::IrEnabled, behavior::WfEnabled,
                 behavior::WfHoldNeedy, behavior::WfCarryHungry, behavior::WfKeepAngryWithRemedy})
            if (!config.policySwitch(id) || stock.policySwitch(id)) return fail("switches");
        if (stock.policyValue(behavior::PlcFarConnectionTiles) || stock.policyValue(behavior::PlcNeutralRoomClaimTicks) ||
            stock.policyValue(behavior::UpCheckIntervalTicks) != 240 || stock.policyValue(behavior::UpQuietTicks) != 600 ||
            stock.policyValue(behavior::UpSafeDistanceTiles) != 8 || stock.policyValue(behavior::MrHaulDistanceTiles) != 24 ||
            stock.policyValue(behavior::MrReserveGold) != 20000 || stock.policyValue(behavior::MrResumeGold) != 10000 ||
            stock.policyValue(behavior::IrWorkDistanceTiles) != 12 || stock.policyValue(behavior::WfNeedTicks) != 300 ||
            stock.policyValue(behavior::WfCheckIntervalTicks) != 60)
            return fail("native values");
        for (const char *invalid : {"[rooms.placement]\nfar_connection_tiles = 15\n",
                 "[rooms.placement]\nfar_connection_tiles = 256\n", "[rooms.placement]\nneutral_room_claim_ticks = 239\n",
                 "[rooms.placement]\nfull_size_sites = 1\n", "[rooms.upkeep]\nsafe_distance_tiles = 0\n",
                 "[rooms.upkeep]\ncheck_interval_ticks = 29\n", "[economy.mining_relief]\nhaul_distance_tiles = 3\n",
                 "[economy.mining_relief]\nreserve_gold = 1000001\n", "[creatures.imp_relocation]\nimps_at_work = 0\n",
                 "[creatures.imp_relocation]\nwork_distance_tiles = 65\n", "[creatures.welfare]\nneed_ticks = 29\n",
                 "[creatures.welfare]\ncheck_interval_ticks = 14\n", "[creatures.welfare]\nhold_needy = \"yes\"\n"})
            if (behavior::parse(invalid).ok()) return fail(invalid);
        return true;
    }

    // [prisoners], [prisoners.heroes] and [prisoners.keepers]. The lists name keeper creatures and heroes;
    // [creatures.expel] still names keeper creatures only. The category choice is a quoted name of its own table. Not
    // set, the switches are off and every type is unlisted. The rank puts the category before the level.
    // [creatures.elite] and [creatures.elite.priority]: the values, the ranks in the order of the elite types (32 to 44),
    // the refusals, and the native values, under which no pattern is ever begun.
    bool eliteEntriesTest() {
        namespace behavior = aao::behavior;
        const auto fail = [](const char *what) { std::printf("elite entries: %s\n", what); return false; };
        const auto set = behavior::parse(
            "[creatures.elite]\nenabled = true\nminimum_ordinary = 2\nminimum_creatures = 6\nafter_ticks = 2400\n"
            "required_rooms = [\"library\", \"training_room\"]\ngold_reserve = 5000\nmaximum_cost = 20000\n"
            "maximum_dig_tiles = 12\nreused_tiles_percent = 40\nfree_beds = 2\nportal_wait_ticks = 600\n"
            "wait_limit_ticks = 1800\nprepare_limit_ticks = 900\nattempts = 3\nretry_ticks = 1200\nduring_attack = true\n"
            "check_interval_ticks = 120\n[creatures.elite.priority]\nwarlock = 1\nmistress = 2\ndark_angel = 13\n");
        if (!set.ok()) return fail(set.errors.empty() ? "rejected" : set.errors.front().c_str());
        if (set.entries != 20) return fail("entry count");
        const auto &config = set.config;
        if (!config.policySwitch(behavior::ElEnabled) || config.policyValue(behavior::ElMinimumOrdinary) != 2 ||
            config.policyValue(behavior::ElAfterTicks) != 2400 || config.policyValue(behavior::ElGoldReserve) != 5000 ||
            config.policyValue(behavior::ElMaximumCost) != 20000 || config.policyValue(behavior::ElFreeBeds) != 2 ||
            config.policyValue(behavior::ElPortalWaitTicks) != 600 || config.policyValue(behavior::ElAttempts) != 3 ||
            !config.policySwitch(behavior::ElDuringAttack) || config.policyValue(behavior::ElCheckIntervalTicks) != 120 ||
            config.roomList(behavior::ElRequiredRooms, 0) != ((1u << 6) | (1u << 7)))
            return fail("values");
        for (unsigned i = 0; i < 13; ++i) {
            const auto id = behavior::Id(behavior::ElPriFirefly + i);
            if (behavior::descriptors[id].room != 32 + i ||
                config.policyValue(id) != (i == 2 ? 1 : i == 6 ? 2 : i == 12 ? 13 : 0))
                return fail("the ranks");
        }
        for (const char *invalid : {"[creatures.elite.priority]\nknight = 1\n", "[creatures.elite.priority]\nwarlock = 14\n",
                                    "[creatures.elite]\nattempts = 0\n", "[creatures.elite]\nenabled = 2\n"})
            if (behavior::parse(invalid).ok()) return fail(invalid);
        const auto empty = behavior::parse("");
        for (unsigned i = 0; i < 13; ++i)
            if (empty.config.policyValue(behavior::Id(behavior::ElPriFirefly + i)) != 0) return fail("a native rank");
        return !empty.config.policySwitch(behavior::ElEnabled) || fail("native values");
    }

    // [creatures.imp_logistics], [scheduler] and the two entries of [training] of AAO - Hard: the values, the
    // refusals at both ends of each range, and the native values, under which none of it acts.
    bool schedulerEntriesTest() {
        namespace behavior = aao::behavior;
        const auto fail = [](const char *what) { std::printf("scheduler entries: %s\n", what); return false; };
        const auto set = behavior::parse(
            "[creatures.imp_logistics]\nenabled = true\nper_imp_ticks = 90\nminimum_walk_tiles = 8\nminimum_reinforcing = 0\n"
            "moves_per_tick = 3\n[scheduler]\nenabled = true\npark_rooms = true\ntiles_per_tick = 4\nloan_after_ticks = 30\n"
            "loan_minimum_imps = 5\n[training]\nreturn_health_percent = 75\nredrop_ticks = 40\n");
        if (!set.ok()) return fail(set.errors.empty() ? "rejected" : set.errors.front().c_str());
        if (set.entries != 12) return fail("entry count");
        const auto &config = set.config;
        if (!config.policySwitch(behavior::IlEnabled) || config.policyValue(behavior::IlPerImpTicks) != 90 ||
            config.policyValue(behavior::IlMinimumWalkTiles) != 8 || config.policyValue(behavior::IlMinimumReinforcing) != 0 ||
            config.policyValue(behavior::IlMovesPerTick) != 3)
            return fail("the Imp logistics");
        if (!config.policySwitch(behavior::ScEnabled) || !config.policySwitch(behavior::ScParkRooms) ||
            config.policyValue(behavior::ScTilesPerTick) != 4 || config.policyValue(behavior::ScLoanAfterTicks) != 30 ||
            config.policyValue(behavior::ScLoanMinimumImps) != 5)
            return fail("the scheduler");
        if (config.policyValue(behavior::TrReturnHealthPercent) != 75 || config.policyValue(behavior::TrRedropTicks) != 40)
            return fail("the return to training");
        for (const char *invalid : {"[creatures.imp_logistics]\nper_imp_ticks = 14\n", "[creatures.imp_logistics]\nmoves_per_tick = 0\n",
                                    "[creatures.imp_logistics]\nmoves_per_tick = 9\n", "[creatures.imp_logistics]\nminimum_walk_tiles = 2\n",
                                    "[scheduler]\ntiles_per_tick = 0\n", "[scheduler]\ntiles_per_tick = 17\n", "[scheduler]\nenabled = 2\n",
                                    "[scheduler]\nloan_minimum_imps = 65\n", "[training]\nreturn_health_percent = 101\n",
                                    "[training]\nredrop_ticks = 301\n", "[scheduler]\nworks_plots = 1\n"})
            if (behavior::parse(invalid).ok()) return fail(invalid);
        const auto empty = behavior::parse("");
        return !(empty.config.policySwitch(behavior::IlEnabled) || empty.config.policySwitch(behavior::ScEnabled) ||
                 empty.config.policySwitch(behavior::ScParkRooms) || empty.config.policyValue(behavior::ScLoanAfterTicks) != 0 ||
                 empty.config.policyValue(behavior::TrReturnHealthPercent) != 0) || fail("native values");
    }

    // The 21 entries of [attack.force] and [rooms.narrow]: the values, the refusals at both ends of each range, and the native values.
    bool armyForceAndNarrowRoomEntriesTest() {
        namespace behavior = aao::behavior;
        const auto fail = [](const char *what) { std::printf("army force and narrow room entries: %s\n", what); return false; };
        struct Number { behavior::Id id; const char *section, *key; int lowest, highest, native; };
        static const Number numbers[] = {
            {behavior::AfStartPercent, "attack.force", "start_percent", 50, 1000, 150},
            {behavior::AfSendPercent, "attack.force", "send_percent", 50, 1000, 200},
            {behavior::AfMinimumPercent, "attack.force", "minimum_percent", 25, 1000, 100},
        {behavior::AfDistantPercent, "attack.force", "distant_percent", 0, 100, 50},
            {behavior::AfGatherPercent, "attack.force", "gather_percent", 1, 100, 80},
            {behavior::AfWaitLimitTicks, "attack.force", "wait_limit_ticks", 0, 1000000, 2400},
            {behavior::AfReassessTicks, "attack.force", "reassess_ticks", 5, 10000, 30},
            {behavior::AfProgressTicks, "attack.force", "progress_ticks", 30, 10000, 240},
            {behavior::NrFirstTiles, "rooms.narrow", "first_tiles", 3, 9, 3},
            {behavior::NrStepTiles, "rooms.narrow", "step_tiles", 1, 6, 2},
            {behavior::NrLengthTiles, "rooms.narrow", "length_tiles", 3, 15, 9},
            {behavior::NrMaximumTiles, "rooms.narrow", "maximum_tiles", 3, 32, 32},
            {behavior::NrSparePlaces, "rooms.narrow", "spare_places", 0, 8, 1},
            {behavior::NrWallWaitTicks, "rooms.narrow", "wall_wait_ticks", 0, 100000, 1200}};
        struct Switch { behavior::Id id; const char *section, *key; bool native; };
        static const Switch switches[] = {
            {behavior::AfEnabled, "attack.force", "enabled", false}, {behavior::AfContinueWhenAhead, "attack.force", "continue_when_ahead", true},
            {behavior::AfBannerForAllOnly, "attack.force", "banner_for_all_only", true},
            {behavior::AfGuardedByStrength, "attack.force", "guarded_by_strength", true},
            {behavior::AfGuardedStrengthOnly, "attack.force", "guarded_strength_only", false},
            {behavior::NrWorkshop, "rooms.narrow", "workshop", false}, {behavior::NrTortureChamber, "rooms.narrow", "torture_chamber", false},
            {behavior::NrHeartRing, "rooms.narrow", "heart_ring", true}};
        const auto empty = behavior::parse("");
        const auto text = [](const char *section, const char *key, const std::string &value) {
            return "[" + std::string(section) + "]\n" + key + " = " + value + "\n";
        };
        for (const auto &one : numbers) {
            for (const int value : {one.lowest, one.highest}) {
                const auto set = behavior::parse(text(one.section, one.key, std::to_string(value)));
                if (!set.ok() || set.entries != 1 || int(set.config.policyValue(one.id)) != value) return fail(one.key);
            }
            if (behavior::parse(text(one.section, one.key, std::to_string(one.lowest - 1))).ok() ||
                behavior::parse(text(one.section, one.key, std::to_string(one.highest + 1))).ok() ||
                int(empty.config.policyValue(one.id)) != one.native)
                return fail(one.key);
        }
        for (const auto &one : switches) {
            const auto on = behavior::parse(text(one.section, one.key, "true")), off = behavior::parse(text(one.section, one.key, "false"));
            if (!on.ok() || !off.ok() || !on.config.policySwitch(one.id) || off.config.policySwitch(one.id) ||
                empty.config.policySwitch(one.id) != one.native || behavior::parse(text(one.section, one.key, "2")).ok())
                return fail(one.key);
        }
        return true;
    }

    // The 30 entries of [hard_strategy]: the values, the refusals at both ends of each range, the two room
    // lists, and the native values, under which none of it acts.
    bool hardStrategyEntriesTest() {
        namespace behavior = aao::behavior;
        const auto fail = [](const std::string &what) { std::printf("hard strategy entries: %s\n", what.c_str()); return false; };
        const auto text = [](const behavior::Descriptor &entry, const std::string &value) {
            return "[" + std::string(entry.section) + "]\n" + entry.key + " = " + value + "\n";
        };
        const auto empty = behavior::parse("");
        unsigned numbers = 0, switches = 0;
        for (const auto &entry : behavior::descriptors) {
            if (!std::string_view(entry.section).starts_with("hard_strategy")) continue;
            const std::string name = std::string(entry.section) + "." + entry.key;
            if (entry.kind == behavior::Kind::PolicySwitch) {
                ++switches;
                const auto on = behavior::parse(text(entry, "true")), off = behavior::parse(text(entry, "false"));
                // library_layout_first is a detail of elite_layouts and on by itself; every other switch is off natively.
                const bool detail = entry.id == behavior::HsRmLayoutFirst;
                if (!on.ok() || !on.config.policySwitch(entry.id) || !off.ok() || off.config.policySwitch(entry.id) ||
                    empty.config.policySwitch(entry.id) != detail || behavior::parse(text(entry, "2")).ok())
                    return fail(name);
            } else if (entry.kind == behavior::Kind::PolicyValue) {
                ++numbers;
                for (const int value : {entry.minimum, entry.maximum}) {
                    const auto set = behavior::parse(text(entry, std::to_string(value)));
                    if (!set.ok() || int(set.config.policyValue(entry.id)) != value) return fail(name);
                }
                if (behavior::parse(text(entry, std::to_string(entry.minimum - 1))).ok() ||
                    behavior::parse(text(entry, std::to_string(entry.maximum + 1))).ok() ||
                    int(empty.config.policyValue(entry.id)) != entry.stock)
                    return fail(name);
            }
        }
        if (numbers != 88 || switches != 24) return fail("the number of entries");
        // recovery_mode names its three values, and nothing else.
        for (const char *const mode : {"fixed", "dynamic", "hybrid"}) {
            const auto set = behavior::parse(std::string("[hard_strategy.offence]\nrecovery_mode = \"") + mode + "\"\n");
            if (!set.ok() || std::string_view(behavior::choiceNames(2).names[set.config.policyValue(behavior::HsOffRecoveryMode)]) != mode)
                return fail("recovery_mode");
        }
        if (behavior::parse("[hard_strategy.offence]\nrecovery_mode = \"sooner\"\n").ok() ||
            empty.config.policyValue(behavior::HsOffRecoveryMode) != 0)
            return fail("recovery_mode");
        const auto lists = behavior::parse("[hard_strategy.rooms]\nprimary_rooms = [\"library\", \"lair\", \"combat_pit\"]\n"
                                           "[hard_strategy.gold]\nsell_rooms = [\"casino\", \"graveyard\"]\n");
        if (!lists.ok()) return fail(lists.errors.empty() ? "the lists" : lists.errors.front());
        const auto &rooms = lists.config[behavior::HsPrimaryRooms];
        if (rooms.value != 3 || rooms.rooms[0] != 6 || rooms.rooms[1] != 2 || rooms.rooms[2] != 16) return fail("the primary rooms");
        for (const char *invalid : {"[hard_strategy.rooms]\nprimary_rooms = [\"library\", \"library\"]\n",
                                    "[hard_strategy.rooms]\nprimary_rooms = [\"portal\"]\n", "[hard_strategy.gold]\nsell_rooms = [\"heart\"]\n",
                                    "[hard_strategy]\nrooms = true\n"})
            if (behavior::parse(invalid).ok()) return fail(invalid);
        return !empty.config[behavior::HsPrimaryRooms].set && !empty.config[behavior::HsSellRooms].set || fail("native lists");
    }

    // The ten entries of claims, spare Imps and prepared ground: the values, the refusals at both ends of each range, and the native values.
    bool preparedGroundEntriesTest() {
        namespace behavior = aao::behavior;
        const auto fail = [](const char *what) { std::printf("prepared ground entries: %s\n", what); return false; };
        const auto set = behavior::parse(
            "[creatures.imp_logistics]\nclaim_objectives = true\nreal_capacity = true\nminimum_work_ticks = 80\n"
            "gold_from_walls = true\n[scheduler]\nprepare_room = true\nprepare_minimum_imps = 4\nprepare_passage_tiles = 20\n"
            "prepare_within_ticks = 900\n[construction]\nstart_tiles = 2\n[economy]\nroute_width = 3\n");
        if (!set.ok()) return fail(set.errors.empty() ? "rejected" : set.errors.front().c_str());
        if (set.entries != 10) return fail("entry count");
        const auto &config = set.config;
        if (!config.policySwitch(behavior::IlClaimObjectives) || !config.policySwitch(behavior::IlRealCapacity) ||
            config.policyValue(behavior::IlMinimumWorkTicks) != 80 || !config.policySwitch(behavior::IlGoldFromWalls))
            return fail("the Imp logistics");
        if (!config.policySwitch(behavior::ScPrepareRoom) || config.policyValue(behavior::ScPrepareMinimumImps) != 4 ||
            config.policyValue(behavior::ScPreparePassageTiles) != 20 || config.policyValue(behavior::ScPrepareWithinTicks) != 900)
            return fail("the prepared room");
        if (config.policyValue(behavior::ConStartTiles) != 2 || config.policyValue(behavior::EcoRouteWidth) != 3)
            return fail("the first tiles and the width of a route");
        for (const char *invalid : {"[creatures.imp_logistics]\nminimum_work_ticks = 2001\n", "[creatures.imp_logistics]\nreal_capacity = 2\n",
                                    "[scheduler]\nprepare_minimum_imps = 65\n", "[scheduler]\nprepare_passage_tiles = 65\n",
                                    "[scheduler]\nprepare_within_ticks = 100001\n", "[construction]\nstart_tiles = 101\n",
                                    "[economy]\nroute_width = 0\n", "[economy]\nroute_width = 4\n"})
            if (behavior::parse(invalid).ok()) return fail(invalid);
        const auto empty = behavior::parse("");
        return !(empty.config.policySwitch(behavior::IlClaimObjectives) || empty.config.policySwitch(behavior::IlRealCapacity) ||
                 empty.config.policySwitch(behavior::IlGoldFromWalls) || empty.config.policySwitch(behavior::ScPrepareRoom) ||
                 empty.config.policyValue(behavior::IlMinimumWorkTicks) != 0 || empty.config.policyValue(behavior::ConStartTiles) != 0 ||
                 empty.config.policyValue(behavior::EcoRouteWidth) != 1) || fail("native values");
    }

    bool prisonerPolicyEntriesTest() {
        namespace behavior = aao::behavior;
        const auto fail = [](const char *what) { std::printf("prisoner policy entries: %s\n", what); return false; };
        const auto set = behavior::parse(
            "[prisoners]\nconversion_priorities = true\nheal_tortured = true\nheal_below_health_percent = 35\n"
            "heal_mana_reserve = 3000\nheal_repeat_ticks = 120\nkill_unwanted = true\n"
            "[prisoners.heroes]\nvery_high = [\"royal_guard\", \"guard\", \"knight\", \"giant\"]\n"
            "do_not_convert = [\"dwarf\", \"thief\"]\nhigh = []\n"
            "[prisoners.keepers]\nhigh = [\"bile_demon\", \"mistress\"]\nminimal = [\"thief\"]\n");
        if (!set.ok()) return fail(set.errors.empty() ? "rejected" : set.errors.front().c_str());
        if (set.entries != 11) return fail("entry count");
        const auto &config = set.config;
        if (!config.policySwitch(behavior::PrisConversionPriorities) || !config.policySwitch(behavior::PrisHealTortured) ||
            config.policyValue(behavior::PrisHealBelowHealthPercent) != 35 ||
            !config.policySwitch(behavior::PrisKillUnwanted) ||
            config.policyValue(behavior::PrisHealManaReserve) != 3000 ||
            config.policyValue(behavior::PrisHealRepeatTicks) != 120)
            return fail("values");
        const auto &heroes = config[behavior::PrisHeroVeryHigh];
        if (heroes.value != 4 || heroes.rooms[0] != 30 || heroes.rooms[1] != 25 || heroes.rooms[2] != 13 ||
            heroes.rooms[3] != 15)
            return fail("hero list");
        if (!config[behavior::PrisHeroHigh].set || config[behavior::PrisHeroHigh].value != 0) return fail("empty list");
        if (config[behavior::PrisKeeperMinimal].rooms[0] != 18 || config[behavior::PrisHeroDoNotConvert].rooms[1] != 18)
            return fail("thief in both tables");
        if (std::string_view(behavior::creatureName(30)) != "royal_guard" || behavior::prisonerByName("knight") != 13 ||
            behavior::creatureByName("knight") != 0 || behavior::prisonerByName("goblin") != 7)
            return fail("names");
        // Refused: an unknown name, a hero in an expel list, the category choice retired in 0.9.7, a value out of range.
        for (const char *invalid : {"[prisoners.heroes]\nvery_high = [\"imp\"]\n",
                                    "[creatures.expel]\nalways = [\"knight\"]\n",
                                    "[prisoners]\nheal_from_category = \"high\"\n",
                                    "[prisoners]\nheal_below_health_percent = 100\n",
                                    "[prisoners.keepers]\nlow = [\"goblin\", \"goblin\"]\n"})
            if (behavior::parse(invalid).ok()) return fail(invalid);
        // Not set: the stock values, which act as nothing.
        const auto empty = behavior::parse("");
        if (empty.config.policySwitch(behavior::PrisConversionPriorities) ||
            empty.config.policySwitch(behavior::PrisHealTortured) ||
            empty.config.policyValue(behavior::PrisHealBelowHealthPercent) != 0)
            return fail("native values");
        // The choice table and the category orders.
        if (std::string_view(behavior::choiceNames(0).names[1]) != "after_escalation") return fail("choice table");
        // 0.9.7: the rules after a Temple are a list and numbers of their own beside [creatures.expel]; the recipes are
        // switches named after the creature they give, and match the recipe table of the configuration manager.
        {
            const auto parsed = behavior::parse("[creatures.expel]\nalways = [\"firefly\"]\nreplenish_ticks = 480\n"
                                                "[creatures.expel.maximum]\ntroll = 2\n"
                                                "[creatures.sacrifice]\nenabled = true\nalways = [\"goblin\", \"troll\"]\n"
                                                "exchange_only = [\"black_knight\", \"warlock\"]\n"
                                                "maximum_level = 6\n[creatures.sacrifice.maximum]\nwarlock = 5\n"
                                                "[creatures.sacrifice.recipes]\nwarlock = true\n");
            // 0.9.8: the exchange-only types are a list of their own.
            if (!parsed.ok() || parsed.config[behavior::SacExchangeOnly].value != 2 ||
                parsed.config[behavior::SacExchangeOnly].rooms[0] != 22 || parsed.config[behavior::SacExchangeOnly].rooms[1] != 5)
                return fail("the exchange-only types");
            if (!parsed.ok() || parsed.config[behavior::SacAlways].value != 2 ||
                parsed.config[behavior::SacAlways].rooms[1] != 10 || parsed.config[behavior::ExpelAlways].value != 1 ||
                parsed.config.policyValue(behavior::ExpelReplenishTicks) != 480 ||
                parsed.config.policyValue(behavior::SacMaxWarlock) != 5 || parsed.config[behavior::SacMaxTroll].set ||
                !parsed.config.policySwitch(behavior::SacEnabled) ||
                parsed.config.policyValue(behavior::SacMaximumLevel) != 6 ||
                !parsed.config.policySwitch(behavior::SacWarlock) || parsed.config.policySwitch(behavior::SacMistress))
                return fail("the rules after a Temple and the recipes");
            // The retired entries and the recipe AAO does not offer are refused, as every unknown key.
            for (const char *invalid : {"[creatures.expel.surplus_action]\ntroll = \"expel\"\n",
                                        "[creatures.sacrifice.recipes]\nimp = true\n",
                                        "[creatures.sacrifice.recipes]\nblack_knight = true\n",
                                        "[creatures.sacrifice.maximum]\nknight = 1\n",
                                        "[creatures.sacrifice.maximum]\ntroll = 0\n",
                                        "[creatures.sacrifice]\nexchange_only = [\"knight\"]\n",
                                        "[creatures.sacrifice]\nexchange_only = true\n",
                                        "[creatures.sacrifice]\nmaximum_level = 11\n",
                                        "[creatures.sacrifice]\ncheck_interval_ticks = 120\n",
                                        "[creatures.sacrifice]\ningredient_wait_ticks = 0\n"})
                if (behavior::parse(invalid).ok()) return fail(invalid);
            const auto stock = behavior::parse("");
            if (stock.config.policySwitch(behavior::SacEnabled) || stock.config.policySwitch(behavior::SacWarlock) ||
                stock.config[behavior::SacAlways].set || stock.config[behavior::SacExchangeOnly].set ||
                stock.config.policyValue(behavior::SacMaxTroll) != 0 ||
                stock.config.policyValue(behavior::ExpelReplenishTicks) != 0 ||
                !stock.config.policySwitch(behavior::SplHealImps) || stock.config.policySwitch(behavior::PrisKillUnwanted) ||
                stock.config.policySwitch(behavior::UpDisposeBridges) || stock.config.policySwitch(behavior::TrnPitPairs))
                return fail("native values of 0.9.7");
            unsigned recipes = 0;
            for (const auto &entry : behavior::descriptors) {
                if (std::string_view(entry.section) != "creatures.sacrifice.recipes") continue;
                ++recipes;
                bool listed = false;
                for (const auto &recipe : behavior::sacrificeRecipes)
                    listed |= recipe.reward == entry.room && std::string_view(recipe.key) == entry.key;
                if (!listed) return fail("a recipe entry without its recipe");
            }
            if (recipes != std::size(behavior::sacrificeRecipes) || recipes != 18) return fail("recipe count");
        }
        using aao::recon::PrisonerCategory;
        if (aao::recon::prisonerRank(PrisonerCategory::Low, 10) <= aao::recon::prisonerRank(PrisonerCategory::Minimal, 10) ||
            aao::recon::prisonerRank(PrisonerCategory::High, 2) <= aao::recon::prisonerRank(PrisonerCategory::High, 1) ||
            aao::recon::prisonerRank(PrisonerCategory::High, 99) != aao::recon::prisonerRank(PrisonerCategory::High, 63))
            return fail("ranks");
        return true;
    }

    // What the modes OFF, STANDARD and FULL write (src/diagnostic_scope.h).
    bool diagnosticModesTest() {
        using namespace aao::diagnostics;
        const auto fail = [](const char *what) { std::printf("diagnostic modes: %s\n", what); return false; };
        Level level = Level::Off;
        if (!levelFrom("standard", level) || level != Level::Standard || !levelFrom("FULL", level) || level != Level::Full ||
            !levelFrom("Detailed", level) || level != Level::Standard || !levelFrom("off", level) || level != Level::Off ||
            levelFrom("MORE", level) || levelFrom("", level)) return fail("level names");
        // The scopes: a subsystem, a subsystem of a keeper, everything of a keeper; a wrong one leaves none.
        Mode mode;
        mode.level = Level::Standard;
        if (mode.full("spells", 3) || std::strcmp(mode.name(), "STANDARD")) return fail("standard writes no detail");
        if (!mode.scopes.parse("spells@3+Military,all@5")) return fail("scope list");
        if (!mode.full("spells", 3) || mode.full("spells", 4) || !mode.full("military", 4) || !mode.full("map", 5) ||
            mode.full("map", -1) || mode.full("economy", 3) || !mode.full("military", -1) || !mode.fullAnywhere("spells") ||
            !mode.fullAnywhere("economy")) return fail("scopes");
        mode.level = Level::Full; // the scopes narrow FULL
        if (mode.full("economy", 3) || !mode.full("spells", 3) || std::strcmp(mode.name(), "STANDARD"))
            return fail("scopes narrow the full mode");
        for (const char *wrong : {"spell", "spells@2", "spells@10", "spells@", "@3", "spells++map"})
            if (mode.scopes.parse(wrong) || !mode.scopes.empty()) return fail(wrong);
        if (!mode.full("economy", 3) || std::strcmp(mode.name(), "FULL")) return fail("full without scopes");
        mode.level = Level::Off;
        if (mode.full("economy", 3) || mode.fullAnywhere("economy")) return fail("off");
        // Samples and single steps of routine work are for FULL; transitions and outcomes are not.
        if (!detailOnly("CREATURE_OBSERVED", "change=checkpoint") || !detailOnly("CREATURE_STATE", "source=x change=job_changed a=1") ||
            detailOnly("CREATURE_STATE", "source=x change=dying a=1") || !detailOnly("PRISONER_STATE", "change=progress") ||
            detailOnly("PRISONER_STATE", "change=entered_torture") || detailOnly("SPELL_CAST", "outcome=cast spell_name=Heal") ||
            !detailOnly("SPELL_CAST", "outcome=cast spell_name=SightOfEvil x=1") || detailOnly("ARMY", "") ||
            detailOnly("MILITARY_POLICY", "reason=ARMY_ATTACKS")) return fail("detail records");
        if (recordReason("exchange=2 change=dying") != "dying" || recordReason("state=began reason=A") != "A" ||
            !recordReason("a=1").empty()) return fail("record reasons");
        // Repetitions: the same content, an ongoing state, a runaway record; the next written record names the skipped.
        auto repeats = std::make_unique<Repeats>();
        if (!repeats->judge("MILITARY", "a=1", 5, 10).write || repeats->judge("MILITARY", "a=1", 5, 20).write ||
            !repeats->judge("MILITARY", "a=1", 6, 20).write) return fail("unchanged content");
        auto answer = repeats->judge("MILITARY", "a=2", 5, 30);
        if (!answer.write || answer.skipped != 1) return fail("changed content");
        if (!repeats->judge("CREATURE_POLICY", "reason=EXPEL_WAITS a=1", 5, 0).write) return fail("ongoing state, first");
        for (unsigned i = 1; i < 40; ++i) {
            char fields[64];
            std::snprintf(fields, sizeof(fields), "reason=EXPEL_WAITS a=%u", i + 1);
            if (repeats->judge("CREATURE_POLICY", fields, 5, i * 10).write) return fail("ongoing state");
        }
        answer = repeats->judge("CREATURE_POLICY", "reason=EXPEL_WAITS a=99", 5, 480);
        if (!answer.write || answer.skipped != 39) return fail("ongoing state, next window");
        unsigned written = 0;
        for (unsigned i = 0; i < 480; ++i) {
            char fields[64];
            std::snprintf(fields, sizeof(fields), "reason=ROUTE_PLANNED n=%u", i);
            written += repeats->judge("EXPANSION_OBJECTIVE", fields, 5, 1000 + i).write;
        }
        unsigned left = 0, total = 0;
        repeats->pending([&](const Repeats::Entry &entry) {
            if (!std::strcmp(entry.name, "EXPANSION_OBJECTIVE:ROUTE_PLANNED")) left = entry.skipped, total = entry.total;
        });
        if (written != Repeats::limit || left != 480 - Repeats::limit || total != 480) return fail("a record of every tick");
        // The verdicts on two candidates of one check are both written;
        // the same candidate again in the window is not, and another keeper's is.
        const auto verdict = [&](unsigned x, int keeper, unsigned tick, unsigned repeated = 0) {
            char fields[128];
            std::snprintf(fields, sizeof(fields), "reason=INELIGIBLE policy=objectives objective=portal target_x=%u "
                "target_y=30 why=GUARDED_NOT_READY repeats=%u", x, repeated);
            return repeats->judge("EXPANSION_OBJECTIVE", fields, keeper, tick).write;
        };
        if (!verdict(48, 4, 4990) || !verdict(12, 4, 4990) || verdict(48, 4, 5290, 1) || verdict(12, 4, 5290, 1) ||
            !verdict(12, 3, 5290) || !verdict(48, 4, 5470, 2))
            return fail("the verdicts on the candidates of one check");
        return true;
    }

    // Development: the records of a FULL log that STANDARD writes, to the output file, for a look at the volume and at
    // what the digest makes of such a log.
    int standardView(const wchar_t *source, const wchar_t *target) {
        using namespace aao::diagnostics;
        std::ifstream in(std::filesystem::path(source), std::ios::binary);
        std::ofstream out(std::filesystem::path(target), std::ios::binary);
        if (!in || !out) return 2;
        auto repeats = std::make_unique<Repeats>();
        unsigned long long read = 0, written = 0, sequence = 0;
        for (std::string line; std::getline(in, line);) {
            ++read;
            const std::string_view text(line);
            const auto event = fieldValue(text, "event"), category = fieldValue(text, "category");
            const size_t payload = text.find(" flush_failures=");
            const size_t start = payload == std::string_view::npos ? text.npos : text.find(' ', payload + 1);
            const std::string_view fields = start == text.npos ? std::string_view() : text.substr(start + 1);
            if (category != "lifecycle" && category != "integrity" && category != "observer") {
                const auto number = [&](const char *key) {
                    const auto value = fieldValue(text, key);
                    return value.empty() ? -1 : std::atoi(std::string(value).c_str());
                };
                if (detailOnly(event, fields) || (event == "ECONOMY" && number("tick") % 480 > 120) ||
                    !repeats->judge(event, fields, number("keeper"), unsigned(number("tick"))).write) continue;
            }
            const size_t seq = line.find(" seq="), end = line.find(' ', seq + 1);
            if (seq != line.npos) line.replace(seq, end - seq, " seq=" + std::to_string(++sequence));
            if (const size_t detail = line.find(" detail=FULL"); detail != line.npos) line.replace(detail, 12, " detail=STANDARD");
            out << line << '\n';
            ++written;
        }
        std::printf("%llu of %llu records\n", written, read);
        return 0;
    }

    bool spellPrisonerRulesTest() {
        using namespace aao::spells;
        namespace p = aao::prisoners;
        const auto fail = [](const char *what) { std::printf("spell and prisoner rules: %s\n", what); return false; };
        if (std::string_view(spellName(Heal)) != "Heal" || std::string_view(spellName(CreateGold)) != "CreateGold" ||
            std::string_view(spellName(12)) != "unknown") return fail("spell names by engine id");
        if (std::string_view(spellPurpose(Heal, 0)) != "heal" || std::string_view(spellPurpose(Thunderbolt, 4)) != "attack" ||
            std::string_view(spellPurpose(Chicken, 4)) != "attack" || std::string_view(spellPurpose(Tremor, 0)) != "other")
            return fail("spell purposes");
        // The order of the native tests: the state, the recharge, the mana.
        if (execution(2, 0, 100000, 5000) != Execution::NotResearched || execution(1, 0, 100000, 5000) != Execution::NotAvailable ||
            execution(3, 10, 100000, 5000) != Execution::Recharging || execution(3, 0, 4999, 5000) != Execution::InsufficientMana ||
            execution(3, 0, 5000, 5000) != Execution::Ready) return fail("heal execution");
        // A stamp is a cast when mana went with it.
        int unexplained = manaSpent(1000, 6000);
        if (unexplained != 5000 || judgeStamp(5000, unexplained) != Stamp::Cast || unexplained != 0 ||
            judgeStamp(1500, unexplained) != Stamp::Held) return fail("one cast, one held stamp");
        unexplained = manaSpent(1000, 1000);
        if (judgeStamp(10000, unexplained) != Stamp::Held || judgeStamp(0, unexplained) != Stamp::Cast)
            return fail("no mana spent");
        if (manaSpent(9000, 0) != 0 || manaSpent(9000, 5000) != 5000) return fail("the counter set back");
        unexplained = 1800; // Create Imp costs more the more Imps there are
        if (judgeStamp(1500, unexplained) != Stamp::Cast || unexplained != 300) return fail("a scaled cost");
        if (availabilityChanged(Execution::Ready, Execution::Recharging, 9999, 480) ||
            availabilityChanged(Execution::Ready, Execution::InsufficientMana, 100, 480) ||
            !availabilityChanged(Execution::Ready, Execution::InsufficientMana, 480, 480) ||
            !availabilityChanged(Execution::NotResearched, Execution::Ready, 1, 480) ||
            availabilityChanged(Execution::Ready, Execution::Ready, 9999, 480)) return fail("availability changes");
        if (rechargeLeft(0, 500, 100) != 0 || rechargeLeft(450, 500, 100) != 50 || rechargeLeft(400, 500, 100) != 0)
            return fail("recharge left");
        if (!p::torturedState(130) || !p::torturedState(132) || p::torturedState(129) || p::torturedState(133))
            return fail("torture states");
        // 0047B66B: level 1 takes the base, a higher level the table word times the base / 100 (truncated).
        if (p::conversionThreshold(1200, 1, 150) != 1200 || p::conversionThreshold(1200, 4, 150) != 1800 ||
            p::conversionThreshold(1001, 3, 105) != 1051) return fail("conversion threshold");
        if (p::progressPercent(600, 1200) != 50 || p::progressPercent(10, 0) != -1) return fail("progress");
        // 100 health, 7 lost every 4 ticks: 15 periods to 0, 60 ticks.
        if (p::survivalTicks(100, -7, 4) != 60 || p::survivalTicks(100, 0, 4) != -1 || p::survivalTicks(0, -7, 4) != 0)
            return fail("survival");
        if (p::convertibleBeforeExhaustion(100, -7, 4, 1100, 1200) != 0 ||
            p::convertibleBeforeExhaustion(100, -7, 4, 1150, 1200) != 1 ||
            p::convertibleBeforeExhaustion(100, 5, 4, 0, 1200) != 1 ||
            p::convertibleBeforeExhaustion(100, -7, 4, 0, -1) != -1) return fail("convertible before exhaustion");
        if (!p::healthRose(100, 1100, 2000) || p::healthRose(100, 150, 2000) || !p::healthRose(10, 110, 500))
            return fail("health rose");
        if (std::string_view(p::lossCause(500, 1000, 97, true)) != "AT_CONVERSION_TEST" ||
            std::string_view(p::lossCause(50, 1000, 40, true)) != "HEALTH_EXHAUSTED" ||
            std::string_view(p::lossCause(500, 1000, 40, true)) != "UNKNOWN" ||
            std::string_view(p::lossCause(50, 1000, 40, false)) != "UNKNOWN") return fail("loss cause");
        return true;
    }

    bool observerModeRegression() {
        using namespace aao::observer;
        const auto fail = [](const char *what) { std::printf("observer mode: %s\n", what); return false; };
        // 1. Configuration: disabled unless DK2_AAO_OBSERVER names a view.
        if (parseConfig(nullptr).enabled || parseConfig(L"").enabled || parseConfig(L"OFF").enabled ||
            parseConfig(L"bogus").enabled) return fail("disabled by default");
        if (!parseConfig(L"full_map").enabled || parseConfig(L"FULL_MAP").initial != View::FullMap ||
            !parseConfig(L"PLAYER").enabled || parseConfig(L"player_vision").initial != View::PlayerVision)
            return fail("named views enable the mode");
        // 2. Disabled: nothing changes, the hotkey is refused.
        State off;
        off.beginMatch(2);
        if (off.allowed || off.revealAll() || off.refreshPending || off.cycle() || off.switches)
            return fail("disabled mode stays Player Vision");
        // 3. Network games are refused even when enabled.
        State network;
        network.config = parseConfig(L"FULL_MAP");
        network.beginMatch(networkPlayMode);
        if (network.allowed || network.revealAll() || network.cycle()) return fail("network game refused");
        // 4. Skirmish: starts in the configured view, cycles, and restarts from it in every match.
        State state;
        state.config = parseConfig(L"FULL_MAP");
        state.beginMatch(2);
        if (!state.revealAll() || !state.refreshPending || state.switches) return fail("Full Map at match start");
        state.refreshPending = false;
        if (!state.cycle() || state.revealAll() || !state.refreshPending || state.switches != 1)
            return fail("hotkey to Player Vision");
        if (!state.cycle() || !state.revealAll() || state.switches != 2) return fail("hotkey back to Full Map");
        if (!state.endMatch() || state.matchActive || state.revealAll() || state.refreshPending || state.cycle() ||
            state.view != View::PlayerVision) return fail("match end restores Player Vision");
        if (state.endMatch()) return fail("second end needs no refresh");
        state.beginMatch(2);
        if (!state.revealAll() || state.switches) return fail("no carry-over between matches");
        state.cycle();
        state.beginMatch(1);
        if (!state.revealAll() || state.switches) return fail("a loaded or new match restarts from the configured view");
        State player;
        player.config = parseConfig(L"PLAYER");
        player.beginMatch(2);
        if (player.revealAll() || player.refreshPending || !player.cycle() || !player.revealAll())
            return fail("Player Vision start");
        // 5. 0065FAE0 integer square root (table seed, Newton steps, signed exit compare).
        if (nativeFastSqrt(0) != 0 || nativeFastSqrt(1) != 1 || nativeFastSqrt(1638400) != 1280 ||
            nativeFastSqrt(1048576) != 1024 || nativeFastSqrt(1048575) != 1023 || nativeFastSqrt(0xFFFFFFFFu) != 65535)
            return fail("native square root");
        // 6. Native reveal circle (Sight of Evil): 400 ticks, rectangle 10..30, centre (20,20).
        RevealCircle circle{100, 500, 10, 10, 30, 30};
        if (nativeRevealCircle(RevealCircle{}, 300, 20, 20)) return fail("inactive circle");
        if (nativeRevealCircle(circle, 300, 30, 20) || nativeRevealCircle(circle, 300, 9, 20) ||
            nativeRevealCircle(circle, 300, 20, 30)) return fail("outside the rectangle");
        // The upper bounds are exclusive even where the radius would reach the tile (rectangle 10..14, centre 12).
        const RevealCircle narrow{100, 500, 10, 10, 14, 14};
        if (!nativeRevealCircle(narrow, 300, 13, 13) || nativeRevealCircle(narrow, 300, 14, 12) ||
            nativeRevealCircle(narrow, 300, 12, 14)) return fail("exclusive upper bounds");
        if (nativeRevealCircle(circle, 100, 20, 20)) return fail("zero radius at the first tick");
        if (!nativeRevealCircle(circle, 101, 20, 20)) return fail("small radius reveals the centre");
        if (!nativeRevealCircle(circle, 300, 20, 20) || !nativeRevealCircle(circle, 300, 24, 20) ||
            nativeRevealCircle(circle, 300, 25, 20)) return fail("full radius edge");
        if (nativeRevealCircle(RevealCircle{100, 116, 10, 10, 30, 30}, 105, 20, 20)) return fail("zero divisor guarded");
        // 7. The render answer: Full Map reveals every tile, otherwise exactly the native circle.
        State full;
        full.config = parseConfig(L"FULL_MAP");
        full.beginMatch(2);
        if (!renderRevealed(full, RevealCircle{}, 0, 0, 0) || !renderRevealed(full, circle, 300, 90, 90))
            return fail("Full Map reveals to the renderer");
        full.cycle();
        for (int y = 8; y < 32; ++y)
            for (int x = 8; x < 32; ++x)
                for (const int tick : {100, 101, 150, 300, 499})
                    if (renderRevealed(full, circle, tick, x, y) != nativeRevealCircle(circle, tick, x, y))
                        return fail("Player Vision is the native answer");
        if (cycleKeyDik != 0x43) return fail("F9 hotkey");
        return true;
    }

    // src/toml_tables.h: a Flame configuration that a former Prepare-Game.ps1 wrote, which could not be written back
    // once the game had stored a value in registry.configuration.
    bool tomlTablesRegression() {
        const auto fail = [](const char *what) { std::printf("toml tables: %s\n", what); return false; };
        const std::string file = "[flame]\nwindowed = true\n\n[registry.configuration.video]\nScreen_Width = 1024\n";
        std::istringstream in(file);
        auto root = toml::parse(in, "config.toml");
        root["registry"]["configuration"]["Sound"] = 1;
        bool refused = false;
        try {
            (void) toml::format(root);
        } catch (const toml::serialization_error &) {
            refused = true;
        }
        if (!refused) return fail("the reported error is not reproduced");
        if (aao::toml_tables::makeExplicit(root) != 1) return fail("one implicit table holds a value");
        const std::string written = toml::format(root);
        std::istringstream again(written);
        const auto read = toml::parse(again, "config.toml");
        if (read.at("registry").at("configuration").at("Sound").as_integer() != 1 ||
            read.at("registry").at("configuration").at("video").at("Screen_Width").as_integer() != 1024 ||
            !read.at("flame").at("windowed").as_boolean())
            return fail("a value was lost");
        std::istringstream untouched(file);
        auto same = toml::parse(untouched, "config.toml");
        if (aao::toml_tables::makeExplicit(same) != 0) return fail("a table without values keeps its form");
        return true;
    }

    // The ACTION_BUDGET counts. Units go to the step that ran when they disappeared; a window of 600
    // ticks makes one record; a tick that goes back (a loaded save) ends the window.
    bool actionBudgetRegression() {
        const auto fail = [](const char *what) { std::printf("action budget: %s\n", what); return false; };
        aao::BudgetWindow window;
        if (window.due(5)) return fail("an empty window is not due");
        {
            unsigned char left = 4;
            aao::BudgetTick tick(left);
            tick.at(aao::BudgetArmy); left = 3;
            tick.at(aao::BudgetJobs);                        // took nothing
            tick.at(aao::BudgetTaskPhase + 2); left = 1;
            tick.settle();
            tick.addTo(window, 10);
        }
        {
            unsigned char left = 1;
            aao::BudgetTick tick(left);
            tick.at(aao::BudgetResponse); left = 0;
            tick.settle();
            tick.addTo(window, 11);
        }
        if (window.ticks != 2 || window.granted != 5 || window.left != 1 || window.exhausted != 1 || window.beforeTasks != 1 ||
            window.spent[aao::BudgetArmy] != 1 || window.spent[aao::BudgetJobs] || window.spent[aao::BudgetResponse] != 1 ||
            window.spent[aao::BudgetTaskPhase + 2] != 2) return fail("units per step");
        if (window.due(609) || !window.due(610) || !window.due(3)) return fail("the window's length");
        {
            // [hard_strategy.scheduler] reserved_actions: two of four units are kept at the tick's begin and come back
            // before the work beside the task slot. The step before it has the one unit it took, the work beside the slot
            // the two it took, and the kept share is nobody's: three units spent of four, one left.
            aao::BudgetWindow kept;
            unsigned char left = 4;
            aao::BudgetTick tick(left);
            left = 2; tick.moved(-2);                          // the share is kept
            tick.at(aao::BudgetArmy);                          // took nothing
            tick.at(aao::BudgetTaskPhase + 7); left = 1;       // the task slot took one
            left = 3; tick.moved(2);                           // the share comes back
            tick.at(aao::BudgetTaskPhase + 3); left = 1;       // the work beside the slot took two
            tick.at(aao::BudgetWorkforce);
            tick.settle();
            tick.addTo(kept, 20);
            if (kept.granted != 4 || kept.left != 1 || kept.spent[aao::BudgetArmy] || kept.spent[aao::BudgetTaskPhase + 7] != 1 ||
                kept.spent[aao::BudgetTaskPhase + 3] != 2 || kept.spent[aao::BudgetWorkforce]) return fail("the kept share of the budget");
            // Without the note the step that ran last would be short, which is what the note is for.
            aao::BudgetWindow untold;
            unsigned char other = 2;
            aao::BudgetTick blind(other);
            blind.at(aao::BudgetTaskPhase + 7); other = 1;
            other = 3;
            blind.at(aao::BudgetTaskPhase + 3);
            blind.settle();
            blind.addTo(untold, 20);
            if (untold.spent[aao::BudgetTaskPhase + 7]) return fail("the scene of the kept share shows nothing");
        }
        char fields[900];
        window.write(fields, sizeof(fields));
        if (std::string_view(fields) != "reason=PERIODIC_SAMPLE actions_per_tick=1 ticks=2 granted=5 unused=1 "
            "exhausted_ticks=1 exhausted_before_tasks=1 attack_response=1 army=1 plot_dig_phase_2=2") return fail("the record");
        for (unsigned &units : window.spent) units = 600 * 16;
        window.write(fields, sizeof(fields)); // every step: still inside the caller's buffer
        if (std::strlen(fields) + 1 >= sizeof(fields)) return fail("the longest record");
        window.start(700);
        if (window.ticks || window.spent[0] || window.due(701)) return fail("a new window");
        return true;
    }

    // Background Execution rules. Off is the native behaviour in every decision; on, only a windowed,
    // playable, local match continues while inactive, and only real activation counts as active.
    bool backgroundModeRegression() {
        using namespace aao::background;
        const auto fail = [](const char *what) { std::printf("background mode: %s\n", what); return false; };
        // 1. Configuration: off unless DK2_AAO_BACKGROUND says ON.
        if (parseConfig(nullptr).enabled || parseConfig(L"").enabled || parseConfig(L"OFF").enabled ||
            parseConfig(L"0").enabled || parseConfig(L"bogus").enabled) return fail("off by default");
        if (!parseConfig(L"ON").enabled || !parseConfig(L"on").enabled || !parseConfig(L"1").enabled ||
            !parseConfig(L"TRUE").enabled) return fail("ON enables");
        // 2. WM_ACTIVATE wParam: WA_INACTIVE 0, WA_ACTIVE 1, WA_CLICKACTIVE 2, minimized flag in the high word.
        constexpr uint32_t minimized = 0x10000;
        for (const uint32_t wParam : {0u, 1u, 2u, minimized, minimized | 1u, minimized | 2u})
            if (windowActiveFlag(false, wParam) != int(wParam != 0)) return fail("off keeps the native flag");
        if (windowActiveFlag(true, 0) || windowActiveFlag(true, minimized)) return fail("inactive minimized is inactive");
        if (!windowActiveFlag(true, 1) || !windowActiveFlag(true, 2) || !windowActiveFlag(true, minimized | 1u))
            return fail("activation counts, also while restoring from the taskbar");
        // 3. Inactive simulation: windowed, playable, not a network game (that one continues natively).
        if (continueInactive(false, true, true, 2)) return fail("off pauses like the native local game");
        if (!continueInactive(true, true, true, 2) || !continueInactive(true, true, true, 1) ||
            !continueInactive(true, true, true, 4)) return fail("skirmish, campaign and My Pet Dungeon continue");
        if (continueInactive(true, false, true, 2)) return fail("fullscreen keeps the native path");
        if (continueInactive(true, true, false, 2)) return fail("the front-end level keeps the native path");
        if (continueInactive(true, true, true, networkPlayMode)) return fail("network keeps its native path");
        // 4. Presentation: only an inactive visible window of a continuing match; the active path stays native.
        if (!presentInactive(true, false, false) || presentInactive(true, false, true) ||
            presentInactive(true, true, false) || presentInactive(false, false, false))
            return fail("present only inactive visible frames");
        // A minimized window presents nothing, also while its activation flag is set (a restore from the
        // taskbar activates it first); everything else is the decision the loop made before.
        for (const bool active : {false, true})
            for (const bool visible : {false, true})
                if (presentFrame(active, visible, true) || presentFrame(active, visible, false) != (active || visible))
                    return fail("present no frame of a minimized window");
        // 4b. Engine: a continuing inactive match keeps the 3D engine (the native release freed the texture
        // scaler while the world still loaded textures); visible draws, minimized skips the frame; all else native.
        if (inactiveEngine(true, false, false) != InactiveEngine::KeepAndDraw ||
            inactiveEngine(true, false, true) != InactiveEngine::KeepWithoutDraw)
            return fail("a continuing inactive match keeps the engine");
        if (inactiveEngine(false, false, false) != InactiveEngine::Native ||
            inactiveEngine(false, false, true) != InactiveEngine::Native ||
            inactiveEngine(true, true, false) != InactiveEngine::Native ||
            inactiveEngine(true, true, true) != InactiveEngine::Native)
            return fail("mode off, network, fullscreen and the active window keep the native engine path");
        if (int(InactiveEngine::Native) != 0 || int(InactiveEngine::KeepAndDraw) != 1 ||
            int(InactiveEngine::KeepWithoutDraw) != 2)
            return fail("backgroundInactiveEngine values used by CPCEngineInterface::tryReinit3d");
        // 5. Observer hotkey: refused while another application has the focus, only in background mode.
        if (!acceptHotkey(false, true, false) || !acceptHotkey(false, true, true) || !acceptHotkey(true, true, true) ||
            acceptHotkey(true, true, false)) return fail("hotkey needs the focus in background mode");
        // In full screen the focus rule does not apply (no window is followed there; the keyboard is a
        // foreground device), with the mode on and off.
        if (!acceptHotkey(true, false, false) || !acceptHotkey(true, false, true) || !acceptHotkey(false, false, false))
            return fail("full screen: every key the game receives counts");
        if (classify(false, true) != WindowState::Focused || classify(false, false) != WindowState::Unfocused ||
            classify(true, true) != WindowState::Minimized || classify(true, false) != WindowState::Minimized)
            return fail("window state");
        // 6. Transitions: one record per change, heartbeat only after heartbeatMs, intervals and tick deltas exact.
        Tracker tracker;
        tracker.begin(WindowState::Focused, 1000, 100);
        if (tracker.observe(WindowState::Focused, 1000 + heartbeatMs - 1, 400) != Record::None)
            return fail("no record within the heartbeat interval");
        if (tracker.observe(WindowState::Unfocused, 11000, 500) != Record::StateChange ||
            tracker.previous != WindowState::Focused || tracker.state != WindowState::Unfocused ||
            tracker.intervalMs != 10000 || tracker.intervalTicks != 400 || tracker.previousStateMs != 10000 ||
            tracker.previousStateTicks != 400 || tracker.transitions != 1) return fail("focused interval");
        if (ticksPerSecondX100(tracker.intervalTicks, tracker.intervalMs) != 4000) return fail("40 ticks per second");
        if (tracker.observe(WindowState::Unfocused, 11000 + heartbeatMs, 1700) != Record::Heartbeat ||
            tracker.intervalTicks != 1200 || tracker.previousStateTicks || tracker.transitions != 1)
            return fail("heartbeat in the same state");
        if (tracker.observe(WindowState::Minimized, 51000, 2100) != Record::StateChange ||
            tracker.intervalMs != 10000 || tracker.intervalTicks != 400 || tracker.previousStateMs != 40000 ||
            tracker.previousStateTicks != 1600 || tracker.previous != WindowState::Unfocused)
            return fail("unfocused interval spans its heartbeat");
        // An in-place save load lowers the tick: no wrap, the count restarts.
        if (tracker.observe(WindowState::Focused, 61000, 50) != Record::StateChange || tracker.intervalTicks ||
            tracker.previousStateTicks) return fail("smaller tick restarts the count");
        tracker.close(71000, 450);
        if (tracker.previous != WindowState::Focused || tracker.intervalMs != 10000 || tracker.intervalTicks != 400 ||
            tracker.previousStateTicks != 400 || tracker.transitions != 3) return fail("final interval");
        if (ticksPerSecondX100(5, 0) || tickDelta(10, 5) || tickDelta(5, 10) != 5) return fail("guards");
        return true;
    }

    // A record that meets a locked session log is dropped at once: ten attempts against a held lock take less than
    // 300 ms.
    bool probeContention(aao::SessionLog &log, std::filesystem::path path) {
        path += L".lock";
        const auto lock = CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE,
            FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (lock == INVALID_HANDLE_VALUE) return false;
        OVERLAPPED range{};
        bool ok = LockFileEx(lock, LOCKFILE_FAIL_IMMEDIATELY | LOCKFILE_EXCLUSIVE_LOCK, 0, 1, 0, &range);
        if (ok) {
            const auto start = GetTickCount64();
            for (int i = 0; i < 10; ++i) ok = !log.append("event=UNEXPECTED\n") && ok;
            const auto elapsed = GetTickCount64() - start;
            std::printf("contended_attempts=10 elapsed_ms=%llu\n", static_cast<unsigned long long>(elapsed));
            ok = elapsed < 300 && ok;
        }
        CloseHandle(lock);
        return ok;
    }

    void measure(aao::SessionLog &log, unsigned records, bool enabled, const std::string &context) {
        using Clock = std::chrono::steady_clock;
        std::vector<long long> elapsed;
        elapsed.reserve(records);
        unsigned dropped = 0;
        size_t bytes = 0;
        for (unsigned i = 0; i < records; ++i) {
            const std::string row = "event=SAMPLE" + context + " seq=" + std::to_string(i) +
                " payload=" + std::string(4000, 'd') + "\n";
            const auto start = Clock::now();
            const bool written = !enabled || log.append(row);
            elapsed.push_back(std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - start).count());
            if (!written) ++dropped;
            else if (enabled) bytes += row.size();
        }
        std::sort(elapsed.begin(), elapsed.end());
        std::printf("write=%d records=%u bytes=%zu dropped=%u p50_ns=%lld p95_ns=%lld max_ns=%lld\n",
            int(enabled), records, bytes, dropped, elapsed[records / 2], elapsed[records * 95 / 100], elapsed.back());
    }

    // The names of the match log files: the map load number and the version, then the map and the fog state.
    bool matchLogRegression() {
        using namespace aao::match;
        const std::wstring id = L"20261207T100000000Z-4-0123ABCD-4567-89AB-CDEF-0123456789AB";
        const auto name = aao::matchLogFileName(id, 7, "0.1.0-test.35");
        if (name != L"DK2_AAO_MATCH_" + id + L"_0007_0.1.0-test.35.log" || !aao::matchLogName(name) ||
            aao::sessionLogName(name) || aao::matchLogName(aao::sessionLogFileName(id, "test")) ||
            aao::matchLogName(aao::matchLogFileName(id, 0, "test")) ||
            aao::matchLogName(aao::matchLogFileName(id, aao::maximumMapLoadNumber + 1, "test")) ||
            !aao::matchLogName(aao::matchLogFileName(id, aao::maximumMapLoadNumber, "test")) ||
            aao::matchLogName(L"DK2_AAO_MATCH_" + id + L"_07_test.log") ||
            aao::matchLogName(L"DK2_AAO_MATCH_" + id + L"_0007_test.log.bak"))
            return false;
        // Map and fog in the names; unsafe characters replaced, empty map `unknown`, names without them still valid.
        const auto mapped = aao::matchLogFileName(id, 3, L"Alcatraz", 1, "0.1.0-test.36");
        if (mapped != L"DK2_AAO_MATCH_" + id + L"_0003_map-Alcatraz_fog-on_0.1.0-test.36.log" ||
            !aao::matchLogName(mapped) ||
            aao::matchLogFileName(id, 3, L"My Map_v2.kld", 0, "t") !=
                L"DK2_AAO_MATCH_" + id + L"_0003_map-My-Map-v2-kld_fog-off_t.log" ||
            aao::matchLogFileName(id, 3, L"", -1, "t") != L"DK2_AAO_MATCH_" + id + L"_0003_map-unknown_fog-unknown_t.log" ||
            !aao::matchLogName(aao::matchLogFileName(id, 3, L"Ä__", 0, "t")) ||
            !aao::matchLogName(aao::matchLogFileName(id, 3, std::wstring(80, L'A'), 1, "t")) ||
            aao::matchLogName(L"DK2_AAO_MATCH_" + id + L"_0003_map-_fog-on_t.log") ||
            aao::matchLogName(L"DK2_AAO_MATCH_" + id + L"_0003_map-A_fog-maybe_t.log") ||
            aao::matchLogName(aao::matchLogFileName(id, 0, L"Alcatraz", 1, "t")))
            return false;

        const auto is = [](const char *value, std::string_view expected) { return std::string_view(value) == expected; };
        if (!is(gameModeName(1), "campaign") || !is(gameModeName(2), "skirmish") || !is(gameModeName(3), "multiplayer") ||
            !is(gameModeName(4), "my_pet_dungeon") || !is(gameModeName(5), "unknown") || !is(gameModeName(0), "unknown") ||
            !is(networkName(3), "network") || !is(networkName(1), "local") || !is(networkName(2), "local") ||
            !is(networkName(4), "local") || !is(networkName(5), "unknown") || !is(networkName(-1), "unknown"))
            return false;
        // The front-end level is never a match: mode 5, or mode 1 with the 3D front end (-fe3d), or no world.
        if (!playableMapLoad(2, false, false) || !playableMapLoad(4, false, false) || !playableMapLoad(3, false, false) ||
            playableMapLoad(5, false, false) || playableMapLoad(1, true, false) || playableMapLoad(2, false, true))
            return false;

        const auto slot = [](bool computer, bool local, bool network, bool engaged, Authority authority, bool final) {
            SlotFacts facts;
            facts.computerPlayerOn = computer;
            facts.local = local;
            facts.network = network;
            facts.aaoEngaged = engaged;
            facts.authority = authority;
            facts.final = final;
            return facts;
        };
        const auto expect = [&](const SlotFacts &facts, std::string_view control, std::string_view seat,
                                std::string_view aao) {
            return is(controlName(facts), control) && is(seatName(facts), seat) && is(aaoControlName(facts), aao);
        };
        SlotFacts heroes;
        heroes.role = Role::Heroes;
        // Configuration alone never makes a computer keeper AAO or stock: it stays unknown until runtime evidence.
        if (!expect(slot(false, true, false, false, Authority::None, false), "human", "local", "not_applicable") ||
            !expect(slot(false, false, true, false, Authority::None, true), "human", "remote", "not_applicable") ||
            !expect(slot(false, false, false, false, Authority::None, true), "unknown", "unknown", "not_applicable") ||
            !expect(slot(true, false, false, false, Authority::None, false), "unknown", "none", "not_observed") ||
            !expect(slot(true, false, false, false, Authority::None, true), "stock_ai", "none", "not_engaged") ||
            !expect(slot(true, false, false, true, Authority::Controller, false), "aao", "none", "active") ||
            !expect(slot(true, false, false, true, Authority::Observe, true), "stock_ai", "none", "shadow") ||
            !expect(slot(true, false, false, true, Authority::Native, true), "stock_ai", "none", "off") ||
            !expect(heroes, "native_world", "none", "not_applicable"))
            return false;

        // The keeper's end from CPlayer +0x19A (004BE630) and the outcome of MATCH_END.
        if (!is(resultName(0), "in_play") || !is(resultName(1), "defeated") || !is(resultName(2), "won") ||
            !is(resultName(3), "defeated") || !is(resultName(4), "unknown") || !is(resultName(-1), "unknown"))
            return false;
        if (!is(outcomeName(1, 0, true), "won") || !is(outcomeName(1, 2, false), "won") ||
            !is(outcomeName(0, 2, true), "undecided") || !is(outcomeName(0, 2, false), "unknown") ||
            !is(outcomeName(0, 0, true), "unknown") || !is(outcomeName(0, 0, false), "unknown"))
            return false;

        // The launcher's seed request and the native random step (randomInt 005558D0). From the state 1 of
        // CWorld::create_objects, 144 draws give 2510327057, the native state of every new Alcatraz match, and 22 give
        // 448971087, that of Small.
        {
            using aao::seed::Mode;
            const auto same = [](aao::seed::Request request, Mode mode, uint32_t value) {
                return request.mode == mode && (mode != Mode::Fixed || request.value == value);
            };
            if (!same(aao::seed::parse(nullptr), Mode::Native, 0) || !same(aao::seed::parse(""), Mode::Native, 0) ||
                !same(aao::seed::parse("native"), Mode::Native, 0) || !same(aao::seed::parse("NATIVE"), Mode::Native, 0) ||
                !same(aao::seed::parse("Random"), Mode::Random, 0) || !same(aao::seed::parse("0"), Mode::Fixed, 0) ||
                !same(aao::seed::parse("12345"), Mode::Fixed, 12345) ||
                !same(aao::seed::parse("0000000007"), Mode::Fixed, 7) ||
                !same(aao::seed::parse("4294967295"), Mode::Fixed, 4294967295u) ||
                !same(aao::seed::parse("4294967296"), Mode::Invalid, 0) ||
                !same(aao::seed::parse("00000000001"), Mode::Invalid, 0) ||
                !same(aao::seed::parse("-1"), Mode::Invalid, 0) || !same(aao::seed::parse("12a"), Mode::Invalid, 0) ||
                !same(aao::seed::parse("0x10"), Mode::Invalid, 0) || !same(aao::seed::parse(" 5"), Mode::Invalid, 0) ||
                !is(aao::seed::modeName(Mode::Native), "native") || !is(aao::seed::modeName(Mode::Random), "random") ||
                !is(aao::seed::modeName(Mode::Fixed), "fixed") || !is(aao::seed::modeName(Mode::Invalid), "invalid"))
                return false;
            uint32_t state = 1;
            for (unsigned draw = 1; draw <= 144; ++draw) {
                state = aao::seed::nextState(state);
                if (draw == 22 && state != 448971087u) return false;
            }
            if (state != 2510327057u) return false;
            if (aao::seed::drawFrom(0x00002000u, 1000) != 1 || aao::seed::drawFrom(1, 1u << 20) != 1u << 19) return false;
        }

        // isAlly (004BF3D0): ally[other.logical], self excluded; logical 8 and above has no verified entry.
        const unsigned char table[allyTableEntries] = {0, 0, 0, 1, 1, 0, 0, 1};
        const PlayerRef players[] = {{3, 3}, {4, 4}, {5, 5}, {12, 7}, {9, 9}};
        char allies[32];
        if (formatAllies(allies, sizeof(allies), table, 3, players, std::size(players)) ||
            std::string_view(allies) != "4,12")
            return false;
        if (!formatAllies(allies, sizeof(allies), table, 3, players, 4) || std::string_view(allies) != "4,12")
            return false;
        const unsigned char none[allyTableEntries] = {};
        if (!formatAllies(allies, sizeof(allies), none, 3, players, 4) || std::string_view(allies) != "-")
            return false;
        char clipped[3];
        return !formatAllies(clipped, sizeof(clipped), table, 3, players, 4);
    }

    namespace behavior = aao::behavior;

    // The descriptor table is the one source of the configuration: ids are the array index, names are unique, every
    // stock value is inside its own range and room areas name rooms the native selection can choose.
    bool behaviorTableTest() {
        for (unsigned i = 0; i < behavior::descriptors.size(); ++i) {
            const auto &entry = behavior::descriptors[i];
            if (entry.id != i || !entry.section || !entry.key || entry.minimum > entry.maximum) return false;
            // A correction's tick parameter has no stock value inside its range: stock 0 is "off".
            const bool correctionTicks = entry.kind == behavior::Kind::CorrectionTicks;
            // A policy value or count whose stock is 0 below its minimum is off at its native value
            // (gold_mark_batch_tiles) or means "all" (infinite_gold_deposits).
            const bool offBelowRange = (entry.kind == behavior::Kind::PolicyValue || entry.kind == behavior::Kind::PolicyCount) &&
                entry.stock == 0 && entry.minimum > 0;
            if (!correctionTicks && !offBelowRange && entry.stock >= 0 &&
                (entry.stock < entry.minimum || entry.stock > entry.maximum))
                return false;
            if (correctionTicks && (entry.stock != 0 || entry.minimum <= 0)) return false;
            if (entry.kind == behavior::Kind::Correction && (entry.minimum != 0 || entry.maximum != 1 || entry.stock != 0))
                return false;
            // A correction lives in [economy]; [economy] holds corrections, one room list, the policy values of the
            // scattered gold and the switch of the gem marks.
            if ((correctionTicks || entry.kind == behavior::Kind::Correction) && std::string_view(entry.section) != "economy")
                return false;
            if (std::string_view(entry.section) == "economy" && !correctionTicks &&
                entry.kind != behavior::Kind::Correction && entry.kind != behavior::Kind::RoomList &&
                entry.kind != behavior::Kind::PolicyValue && entry.kind != behavior::Kind::PolicySwitch)
                return false;
            // The objective list and the count live in [expansion]; the list's stock is not set.
            if ((entry.kind == behavior::Kind::ObjectiveList || entry.kind == behavior::Kind::PolicyCount) &&
                std::string_view(entry.section) != "expansion")
                return false;
            if (entry.kind == behavior::Kind::ObjectiveList &&
                (entry.minimum != 0 || entry.maximum != int(behavior::objectiveMask) || entry.stock != 0))
                return false;
            // A room list names rooms of a mask that holds no room type above 31 and no "none"; its stock
            // is every room (-1) or none (0); a policy switch's stock is its native value, true.
            if (entry.kind == behavior::Kind::RoomList || entry.kind == behavior::Kind::RoomOrder) {
                if (entry.minimum != 0 || entry.maximum <= 0 || (entry.maximum & 1) || (entry.stock != -1 && entry.stock != 0))
                    return false;
                // 0.9.0: [rooms.upkeep] required_rooms alone may name either training room (behavior::trainingOrPit).
                const int roomBits = entry.id == behavior::UpRequiredRooms ? behavior::expansionRequiredRooms
                                                                            : behavior::requestableRooms;
                if ((entry.maximum & ~roomBits) != 0) return false;
            }
            // A spell list names known spells and is empty natively.
            if (entry.kind == behavior::Kind::SpellList &&
                (entry.minimum != 0 || entry.maximum != behavior::spellMask || entry.stock != 0))
                return false;
            // A policy switch's stock is its native value (free_room_tiles true, combat_pit_first false).
            if (entry.kind == behavior::Kind::PolicySwitch && (entry.minimum != 0 || entry.maximum != 1 ||
                                                               (entry.stock != 0 && entry.stock != 1)))
                return false;
            // And guard_room true (Guard Rooms are built natively). The switches that
            // take something away when false, and the parts of a mechanic whose own switch is off natively.
            const std::string_view key = entry.key;
            const bool onNatively = key == "free_room_tiles" || key == "guard_room" || key == "reinforce" ||
                key == "return_after_combat" || key == "evacuate_wounded_in_combat" || key == "take_guarded" ||
                key == "keep_gold_treasury" || key == "during_combat" || key == "response_to_threat_fix" ||
                key == "blocking_response_to_threat_fix" ||
                key == "continue_when_ahead" || key == "banner_for_all_only" ||
                (key == "guarded_by_strength" && std::string_view(entry.section) == "attack.force") || key == "heart_ring" ||
                key == "combat_pit_heal" || key == "heal_imps" || // the battle step heals fighters of the Pit and Imps natively
                key == "library_layout_first"; // a detail of [hard_strategy.rooms] elite_layouts, which is off natively
            if (entry.kind == behavior::Kind::PolicySwitch && entry.stock != (onNatively ? 1 : 0)) return false;
            // An entry of [creatures.expel.if_rooms_exist] is a room list that carries its creature type
            // in the room field; the type is one the creature lists may name.
            const bool expelRule = std::string_view(entry.section) == "creatures.expel.if_rooms_exist";
            if (expelRule && (entry.kind != behavior::Kind::RoomList || behavior::creatureName(entry.room) == nullptr ||
                              std::string_view(behavior::creatureName(entry.room)) != entry.key || entry.stock != 0))
                return false;
            // So does a population limit.
            const bool expelLimit = std::string_view(entry.section) == "creatures.expel.maximum" ||
                std::string_view(entry.section) == "creatures.expel.keep" ||
                std::string_view(entry.section) == "creatures.sacrifice.maximum"; // 0.9.7
            if (expelLimit && (entry.kind != behavior::Kind::PolicyValue || behavior::creatureName(entry.room) == nullptr ||
                               std::string_view(behavior::creatureName(entry.room)) != entry.key || entry.stock != 0 ||
                               entry.minimum != 1 || entry.maximum > 255))
                return false;
            // A prisoner list carries its name table (1) there.
            const bool prisonerTable = entry.kind == behavior::Kind::CreatureList &&
                std::string_view(entry.section).starts_with("prisoners.");
            if (prisonerTable && entry.room != 1) return false;
            // The researcher list carries its name table (2) there.
            const bool researcherTable = entry.kind == behavior::Kind::CreatureList &&
                std::string_view(entry.section) == "training.research";
            if (researcherTable && entry.room != 2) return false;
            // [hard_strategy]: the rewards of exchanges carry the table with the heroes (1), the wanted recruits their own (3).
            const bool recruitTable = entry.id == behavior::HsRecruits;
            const bool hardTable = recruitTable || entry.id == behavior::HsKeepManaFor;
            if (hardTable && entry.room != (recruitTable ? 3 : 1)) return false;
            // 0.9.5: a recipe is a switch, off natively, carrying the type of the creature it gives, one of the
            // recipe table.
            const bool recipe = std::string_view(entry.section) == "creatures.sacrifice.recipes";
            if (recipe) {
                bool listed = false;
                for (const auto &known : behavior::sacrificeRecipes)
                    listed |= known.reward == entry.room && std::string_view(known.key) == entry.key;
                if (entry.kind != behavior::Kind::PolicySwitch || entry.stock != 0 || !listed) return false;
            }
            // An elite creature's rank carries its type (32 to 44) and is not set natively.
            const bool eliteRank = std::string_view(entry.section) == "creatures.elite.priority";
            if (eliteRank && (entry.kind != behavior::Kind::PolicyValue || entry.minimum != 1 || entry.maximum != 13 ||
                              entry.stock != 0 || entry.room < 32 || entry.room > 44 ||
                              std::string_view(behavior::creatureName(entry.room)) != "elite_" + std::string(entry.key)))
                return false;
            // A choice names its values from the table its room byte numbers (0: the first table).
            const bool choiceTable = entry.kind == behavior::Kind::PolicyChoice && entry.room != 0;
            if (entry.id == behavior::HsCgPolicy && entry.room != 1) return false;
            if (entry.id == behavior::HsOffRecoveryMode && entry.room != 2) return false;
            if ((entry.kind == behavior::Kind::RoomArea || expelRule || expelLimit || prisonerTable || researcherTable ||
                 hardTable || recipe || eliteRank || choiceTable) !=
                (entry.room != 0))
                return false;
            if (entry.kind == behavior::Kind::RoomArea && !behavior::roomAreaApplies(entry.room)) return false;
            // A room sequence (the rooms of a Portal stage) and a creature list may be empty; not set,
            // they are empty.
            if (entry.kind == behavior::Kind::RoomSequence &&
                (entry.minimum != 0 || entry.stock != 0 ||
                 entry.maximum != (entry.id == behavior::HsTargetOrder ? behavior::hardTargetRooms : behavior::selectableRooms) ||
                 (!std::string_view(entry.section).starts_with("expansion.portal_requirements.owned_") &&
                  !std::string_view(entry.section).starts_with("expansion.requirements") &&
                  std::string_view(entry.section) != "hard_strategy.rooms" && // its primary rooms, in their order
                  std::string_view(entry.section) != "expansion.guarded_objectives")))
                return false;
            // A rank of [expansion.priority] is not set natively (0: the position in the list), and may be one more
            // than there are objectives, for the attack planner among them. Two ranks name no objective of the list:
            // the attack planner's, and that of a trap that threatens the keeper's land ([expansion.devices] clear_threats).
            if (std::string_view(entry.section) == "expansion.priority" &&
                (entry.kind != behavior::Kind::PolicyValue || entry.minimum != 1 ||
                 entry.maximum != int(std::size(behavior::objectiveNames)) || entry.stock != 0 ||
                 (behavior::objectiveByName(entry.key) == 0 && key != "attack" && key != "trap")))
                return false;
            if (entry.kind == behavior::Kind::CreatureList &&
                (entry.minimum != 0 || entry.stock != 0 ||
                 entry.maximum != int(recruitTable ? behavior::recruitNameCount : std::size(behavior::creatureNames))))
                return false;
            if (entry.kind == behavior::Kind::Switch && (entry.minimum != 0 || entry.maximum != 1 || entry.stock != 1))
                return false;
            // A reconstruction entry is the original machine code unless it is set.
            if (entry.kind == behavior::Kind::Reconstruction &&
                (entry.minimum != 0 || entry.maximum != 1 || entry.stock != 0 ||
                 std::string_view(entry.section) != "reconstruction"))
                return false;
            if (behavior::find(entry.section, entry.key) != &entry) return false;
            for (unsigned j = 0; j < i && !prisonerTable && !hardTable; ++j) // a name table, not a type
                if (entry.room && behavior::descriptors[j].room == entry.room && behavior::descriptors[j].kind == entry.kind &&
                    (!(expelLimit || eliteRank) || std::string_view(behavior::descriptors[j].section) == entry.section))
                    return false;
        }
        // Up to 120 tiles, below the 121 at which the native plan's signed bytes overflow; the manager
        // offers up to the verified 100.
        return behavior::areaMinimum == 9 && behavior::areaMaximum == 120 && behavior::areaSafeMaximum == 100;
    }

    // The native policy of every policy branch of the reconstructions.
    bool nativePolicy(const aao::recon::Use &use) {
        return !use.goldRouteFailure && !use.goldSeamAccessCheck && !use.failedGoldSites && !use.reportPriceBlock &&
            use.initialTilesPercent == 100 && use.freeRoomTiles && !use.storageRecovery &&
            use.creatureRequestRooms == aao::recon::allRooms &&
            use.expansionRequestRooms == aao::recon::allRooms && use.basicRooms == 0 &&
            use.capacityUntagRooms == aao::recon::allRooms && !use.combatPitFirst && use.memory == nullptr &&
            // The scattered gold and the expansion step.
            use.goldMarkBatchTiles == 0 && use.depositSizeWeight == 0 && use.miningRadius == 3 &&
            use.seamTilesPerAction == 1 && use.connectingEarthTiles == 0 && use.routeDigAhead == 1 && !use.expansion &&
            // No stage, no guard rule, no local Treasury, the original placement, Guard Rooms, nobody expelled.
            !use.stagedPortals && !use.guardedObjectives && !use.localTreasury && !use.heartCentred &&
            use.guardRoomConstruction && use.expelAlwaysCount == 0 && use.expelIfRoomsCount == 0 &&
            // No rank, no retreat, no device rule.
            !use.retreat && !use.devicesAvoid && !use.devicesSuspendMining && !use.devicesRemoval &&
            use.routeCosts.threatened == 0 &&
            // The fight flag alone chooses between the fight branch and the Imp creation.
            !use.sparringIsNoFight &&
            // No removal confirmation, the native readiness test, route and budget.
            use.callToArmsConfirmTicks == 0 && !use.attackReadinessCount && !use.attackRoutePlanner && !use.attackRefund &&
            // [rooms.captured]: no captured room is sold.
            !use.sellCapturedEnemy && !use.sellCapturedNeutral &&
            // No army, no rescue, no requirement, no limit; the native wounded retreat and creature care;
            // the attack response's original tests.
            !use.army && !use.rescue && use.attackRank == 0 && !use.expelLimits && use.capturedTreasuryGemTiles == 0 &&
            use.evacuateWounded && use.makeHappy && !use.responseOnOwnLand && !use.responseSkipsBlocked &&
            // Hostile walls closed, no turn, no plot check or further site, no kept readiness, the native
            // party.
            use.routeCosts.hostileWall == 0 && !use.attackHeroLand && use.expansionYieldTicks == 0 && !use.validatePlots &&
            use.plotStallTicks == 0 && use.extendedConnectionTiles == 0 && use.nearGoldDistance == 0 &&
            !use.remarkInfiniteGold && !use.guardedKeepReady && use.guardedRetryTicks == 0 && !use.breachFullParty &&
            use.breachMilitaryWaitTicks == 0 &&
            // No attack by hand, no open route, no resumed tunnel and no guarded route cost.
            !use.armyWithoutCall && use.armyHandRedeployTicks == 120 && !use.attackOpenRoute && !use.attackPlanResumed &&
            !use.attackResumeFirst && use.routeCosts.guarded == 0 &&
            // No contact limit of an attack by hand.
            use.armyContactLimitTicks == 0 && use.armyContactRetryTicks == 0 &&
            // No evacuation level of the Combat Pit; its fighters are healed as natively.
            use.pitEvacuateBelowPercent == 0 && use.pitHeal &&
            // Fighters are dropped without the sight rule.
            !use.deviceDropInSight && !use.armyDropInSight &&
            use.routeCosts.guardReach == 4 && use.routeCosts.tileLength == 0 && use.breachIdleRedropTicks == 0 && !use.breachWaitWhenShort &&
            use.guardedKeepPercent == 0 && !use.deviceBridge && !use.openHeartRing && !use.passageHeroLand &&
            !use.yieldAfterWall && !use.treasuryFirst && !use.goldMarksByDemand &&
            // No wall is left for a passage; no required research, hero rule or Guard Room step.
            use.routeCosts.passageDetour == 0 && !use.research && !use.heroCombat && !use.guardRooms && !use.guardInOrder &&
            // No prisoner policy; every type unlisted.
            !use.elite && // no room pattern for an elite creature
            !use.prisonerPriorities && !use.prisonerHealing && use.healBelowPercent == 0 && use.healManaReserve == 0 &&
            std::all_of(std::begin(use.heroCategory), std::end(use.heroCategory), [](uint8_t c) { return c == 0; }) &&
            std::all_of(std::begin(use.keeperCategory), std::end(use.keeperCategory), [](uint8_t c) { return c == 0; });
    }

    // An absent or empty file, and a file of "native" entries, is the original computer player.
    bool behaviorNativeDefaultsTest() {
        const auto empty = behavior::parse("");
        if (!empty.ok() || empty.entries || empty.config.overrides()) return false;
        std::string all;
        const char *section = "";
        for (const auto &entry : behavior::descriptors) {
            if (std::string_view(section) != entry.section) {
                section = entry.section;
                all += std::string("[") + section + "]\r\n";
            }
            all += std::string(entry.key) + " = \"native\"   # comment\r\n";
        }
        const auto native = behavior::parse("\xEF\xBB\xBF# header\r\n\r\n" + all);
        if (!native.ok() || native.entries != behavior::Count || native.config.overrides()) return false;
        for (const auto &entry : behavior::descriptors) {
            if (native.config[entry.id].set) return false;
            if (entry.kind == behavior::Kind::Switch && !native.config.enabled(entry.id)) return false;
            if (native.config.reconstructed(entry.id) || empty.config.reconstructed(entry.id)) return false;
            if (native.config.valueOr(entry.id, 77) != 77) return false;
            // A native policy switch is its stock value.
            if (entry.kind == behavior::Kind::PolicySwitch &&
                (native.config.policySwitch(entry.id) != (entry.stock != 0) ||
                 empty.config.policySwitch(entry.id) != (entry.stock != 0)))
                return false;
            // A correction that is native does nothing.
            if (native.config.corrected(entry.id) || empty.config.corrected(entry.id) ||
                native.config.correctionTicks(entry.id) != 0)
                return false;
        }
        for (unsigned token = 0; token < 256; ++token)
            if (behavior::effectiveRoomArea(native.config, token, 25) != 25) return false;
        // The stock tick policy holds the literals of the original tick 00500C20 and makes every original call.
        const aao::TickPolicy stock;
        return stock.taskTimeoutTicks == 1680 && stock.trainingReviewChance == 50 &&
            stock.defensiveReviewChance == 10 && stock.roomPlanning && stock.goldSearch && stock.impCreation &&
            stock.readinessAndTraining && stock.specials && stock.prisoners && stock.research &&
            stock.offensivePlanning && stock.defensivePlacement && stock.sightOfEvil &&
            // The stock policy runs the original machine code of every pilot function.
            !stock.reconstruction.roomSelection && !stock.reconstruction.roomPlanning &&
            !stock.reconstruction.roomSiteSelection && !stock.reconstruction.goldSearch &&
            // And of both construction phases of batch C1.
            !stock.reconstruction.roomPlotDig && !stock.reconstruction.roomTileBuild &&
            // And of the route dig and its enemy-land test of batch E2.
            !stock.reconstruction.routeDig && !stock.reconstruction.enemyLandTest &&
            // And of the army readiness test and the training moves of batch D1, whose level grant
            // switch makes the grant by default.
            !stock.reconstruction.armyReadiness && !stock.reconstruction.trainingMoves && stock.reconstruction.levelGrant &&
            // And of the job moves, the two job tests and the researcher room of batch D2.
            !stock.reconstruction.jobMoves && !stock.reconstruction.researchJobTest &&
            !stock.reconstruction.trainingJobTest && !stock.reconstruction.researcherRoom &&
            // And makes none of the [economy] corrections.
            !stock.economy.any() && !stock.economy.failedGoldRoute && stock.economy.stallReleaseTicks == 0 &&
            stock.economy.failedDepositRetryTicks == 0 && !stock.economy.seamAccessCheck &&
            // And every policy branch of the gold, construction and room priority policies is the native policy.
            nativePolicy(stock.reconstruction) &&
            native.config.roomList(behavior::PriAllowedCreatureRequests, aao::recon::allRooms) == aao::recon::allRooms &&
            native.config.roomList(behavior::PriBasicRooms, 0) == 0;
    }

    // [economy], the corrections of the native gold economy. A switch and two tick parameters; "native"
    // (and false) leave the original behaviour, and a tick value below its minimum is refused rather than read as off.
    bool economyCorrectionsTest() {
        const auto parsed = behavior::parse("[economy]\nfailed_gold_route_handling = true\n"
            "gold_stall_release_ticks = 600\nfailed_deposit_retry_ticks = 6000\n");
        if (!parsed.ok() || parsed.entries != 3 || parsed.config.overrides() != 3) return false;
        if (!parsed.config.corrected(behavior::EcoFailedGoldRoute) ||
            parsed.config.correctionTicks(behavior::EcoGoldStallReleaseTicks) != 600 ||
            parsed.config.correctionTicks(behavior::EcoFailedDepositRetryTicks) != 6000)
            return false;
        const auto off = behavior::parse("[economy]\nfailed_gold_route_handling = false\n"
            "gold_stall_release_ticks = \"native\"\n");
        if (!off.ok() || off.config.corrected(behavior::EcoFailedGoldRoute) ||
            off.config.correctionTicks(behavior::EcoGoldStallReleaseTicks) != 0 ||
            off.config.correctionTicks(behavior::EcoFailedDepositRetryTicks) != 0)
            return false;
        for (const char *invalid : {"[economy]\nfailed_gold_route_handling = 1\n", "[economy]\ngold_stall_release_ticks = 0\n",
                 "[economy]\ngold_stall_release_ticks = 119\n", "[economy]\ngold_stall_release_ticks = true\n",
                 "[economy]\nfailed_deposit_retry_ticks = 239\n", "[economy]\nfailed_deposit_retry_ticks = 1000001\n",
                 "[economy]\ngold_search = true\n", "[functions]\ngold_stall_release_ticks = 600\n"})
            if (behavior::parse(invalid).ok()) return false;
        // The lowest and highest accepted values.
        const auto edges = behavior::parse("[economy]\ngold_stall_release_ticks = 120\nfailed_deposit_retry_ticks = 1000000\n");
        if (!edges.ok() || edges.config.correctionTicks(behavior::EcoGoldStallReleaseTicks) != 120 ||
            edges.config.correctionTicks(behavior::EcoFailedDepositRetryTicks) != 1000000)
            return false;
        // -Reconstruction NATIVE does not touch the corrections.
        auto kept = behavior::parse("[reconstruction]\ngold_untag = true\n[economy]\ngold_stall_release_ticks = 600\n");
        if (!kept.ok() || kept.config.clearReconstruction() != 1 ||
            kept.config.correctionTicks(behavior::EcoGoldStallReleaseTicks) != 600)
            return false;
        // The seam access check and the rooms whose expansion request untags the gold marks.
        const auto access = behavior::parse("[economy]\ngold_seam_access_check = true\n"
            "capacity_request_gold_untag = [\"treasury\"]\n");
        if (!access.ok() || !access.config.corrected(behavior::EcoGoldSeamAccessCheck) ||
            access.config.roomList(behavior::EcoCapacityRequestGoldUntag, aao::recon::allRooms) != (1u << 1))
            return false;
        const auto none = behavior::parse("[economy]\ncapacity_request_gold_untag = []\n");
        return none.ok() && none.config.roomList(behavior::EcoCapacityRequestGoldUntag, aao::recon::allRooms) == 0 &&
            !behavior::parse("[economy]\ngold_seam_access_check = 1\n").ok() &&
            !behavior::parse("[economy]\ncapacity_request_gold_untag = [\"portal\"]\n").ok();
    }

    // [construction] and [rooms.priority]. Room lists are one-line arrays of room names;
    // an unknown, repeated or not permitted name, or any other syntax, rejects the file.
    bool constructionAndPriorityTest() {
        const auto parsed = behavior::parse("[construction]\ninitial_tiles_percent = 50\nfree_room_tiles = true\n"
            "storage_recovery = true\n"
            "[rooms.priority]\norder = [\"treasury\", \"hatchery\", \"lair\"]\n"
            "basic_rooms = [\"treasury\", \"lair\", \"hatchery\"]  # comment\n"
            "allowed_creature_requests = [\"lair\", \"hatchery\"]\n"
            "allowed_expansion_requests = [\"treasury\",\"lair\",\"hatchery\",\"guard_room\"]\n");
        if (!parsed.ok() || parsed.entries != 7) return false;
        const auto &config = parsed.config;
        const auto &order = config[behavior::PriOrder];
        // The recovery from gold storage deadlocks: off natively and when the file leaves it out.
        if (!config.policySwitch(behavior::ConStorageRecovery) ||
            behavior::parse("[construction]\nstorage_recovery = \"native\"\n").config.policySwitch(behavior::ConStorageRecovery) ||
            behavior::parse("[construction]\nstorage_recovery = false\n").config.policySwitch(behavior::ConStorageRecovery) ||
            behavior::parse("[construction]\nfree_room_tiles = true\n").config.policySwitch(behavior::ConStorageRecovery))
            return false;
        if (config.valueOr(behavior::ConInitialTilesPercent, 100) != 50 || !config.enabled(behavior::ConFreeRoomTiles) ||
            !order.set || order.value != 3 || order.rooms[0] != 1 || order.rooms[1] != 4 || order.rooms[2] != 2 ||
            config.roomList(behavior::PriBasicRooms, 0) != ((1u << 1) | (1u << 2) | (1u << 4)) ||
            config.roomList(behavior::PriAllowedCreatureRequests, 0) != ((1u << 2) | (1u << 4)) ||
            config.roomList(behavior::PriAllowedExpansionRequests, 0) != ((1u << 1) | (1u << 2) | (1u << 4) | (1u << 9)))
            return false;
        const auto off = behavior::parse("[construction]\nfree_room_tiles = false\ninitial_tiles_percent = 1\n");
        if (!off.ok() || off.config.enabled(behavior::ConFreeRoomTiles) ||
            off.config.valueOr(behavior::ConInitialTilesPercent, 100) != 1)
            return false;
        for (const char *invalid : {"[construction]\ninitial_tiles_percent = 0\n",
                 "[construction]\ninitial_tiles_percent = 101\n", "[construction]\nfree_room_tiles = 1\n",
                 "[construction]\nstorage_recovery = 1\n", "[construction]\nstorage_recovery = \"on\"\n",
                 "[rooms.priority]\norder = []\n", "[rooms.priority]\norder = [\"portal\"]\n",
                 "[rooms.priority]\norder = [\"lair\", \"lair\"]\n", "[rooms.priority]\norder = [\"Lair\"]\n",
                 "[rooms.priority]\nbasic_rooms = [\"guard_room\"]\n",
                 "[rooms.priority]\nallowed_creature_requests = [\"portal\"]\n",
                 "[rooms.priority]\nallowed_creature_requests = [lair]\n",
                 "[rooms.priority]\nallowed_creature_requests = [\"lair\",]\n",
                 "[rooms.priority]\nallowed_creature_requests = \"lair\"\n",
                 "[rooms.priority]\nallowed_creature_requests = [\"lair\"\n",
                 "[rooms.priority]\nallowed_creature_requests = true\n", "[rooms]\norder = [\"lair\"]\n"})
            if (behavior::parse(invalid).ok()) return false;
        // The order may name the Guard Room, like any room.
        const auto guard = behavior::parse("[rooms.priority]\norder = [\"guard_room\", \"lair\"]\n");
        if (!guard.ok() || guard.config[behavior::PriOrder].value != 2 || guard.config[behavior::PriOrder].rooms[0] != 9)
            return false;
        // An empty request list permits no request; "native" keeps every room.
        const auto empty = behavior::parse("[rooms.priority]\nallowed_creature_requests = []\n"
            "allowed_expansion_requests = \"native\"\n");
        return empty.ok() && empty.config.roomList(behavior::PriAllowedCreatureRequests, aao::recon::allRooms) == 0 &&
            empty.config.roomList(behavior::PriAllowedExpansionRequests, aao::recon::allRooms) == aao::recon::allRooms;
    }

    // Correction entries of several sections, and the parts of a rejection (line, entry, value, reason), which the
    // log, the message at the match start and aao_config_check show.
    bool gameplayCorrectionsTest() {
        const auto set = behavior::parse("[expansion]\nyield_ticks = 600\n[expansion.route]\nhostile_wall = 30\n"
            "[attack]\nroute_hero_land = true\n[rooms.placement]\nvalidate_plots = true\nplot_stall_ticks = 900\n"
            "extended_connection_tiles = 12\n[economy]\nremark_infinite_gold = true\n[economy.local_treasury]\n"
            "near_heart_distance = 15\n[expansion.guarded_objectives]\nkeep_ready = true\nretry_ticks = 300\n"
            "[expansion.door_breach]\nfull_party = true\nmilitary_wait_ticks = 240\n");
        if (!set.ok() || set.entries != 12 || set.rejections || !set.problems.empty()) return false;
        const behavior::Config stock{};
        const std::pair<behavior::Id, int> values[] = {{behavior::ExpYieldTicks, 600}, {behavior::RtHostileWall, 30},
            {behavior::PlcPlotStallTicks, 900}, {behavior::PlcExtendedConnectionTiles, 12},
            {behavior::LtNearHeartDistance, 15}, {behavior::GpRetryTicks, 300}, {behavior::DbMilitaryWaitTicks, 240}};
        for (const auto &[id, value] : values)
            if (set.config.policyValue(id) != value || stock.policyValue(id) != 0) return false;
        for (const auto id : {behavior::AtkRouteHeroLand, behavior::PlcValidatePlots, behavior::EcoRemarkInfiniteGold,
                 behavior::GpKeepReady, behavior::DbFullParty})
            if (!set.config.policySwitch(id) || stock.policySwitch(id)) return false;
        for (const char *invalid : {"[expansion]\nyield_ticks = 119\n", "[expansion.route]\nhostile_wall = 0\n",
                 "[expansion.route]\nhostile_wall = 1001\n", "[expansion.route]\ntile_length = 0\n",
                 "[expansion.route]\ntile_length = 101\n", "[attack]\nroute_hero_land = 1\n",
                 "[rooms.placement]\nplot_stall_ticks = 100001\n", "[rooms.placement]\nextended_connection_tiles = 61\n",
                 "[economy.local_treasury]\nnear_heart_distance = 0\n",
                 "[expansion.guarded_objectives]\nretry_ticks = 59\n", "[expansion.door_breach]\nfull_party = \"yes\"\n"})
            if (behavior::parse(invalid).ok()) return false;
        // The length of a route.
        const auto route = behavior::parse("[expansion.route]\ntile_length = 5\nhostile_wall = 45\n");
        if (!route.ok() || route.entries != 2 || route.config.policyValue(behavior::RtTileLength) != 5 ||
            route.config.policyValue(behavior::RtHostileWall) != 45 || stock.policyValue(behavior::RtTileLength) != 0)
            return false;
        // Each mistake with its line, entry, value and reason; the file is rejected as a whole.
        const auto bad = behavior::parse("[profile]\ngold_search_threshold = lots\n[expansion.route]\nhostile_wall = 0\n"
            "yield_ticks = 600\n[no.such.section]\n");
        if (bad.ok() || bad.rejections != 4 || bad.problems.size() != 4 || bad.errors.size() != 4) return false;
        const auto is = [&bad](size_t index, unsigned line, const char *entry, const char *value, const char *reason) {
            const auto &problem = bad.problems[index];
            return problem.line == line && problem.entry == entry && problem.value == value &&
                problem.reason.find(reason) != std::string::npos &&
                bad.errors[index].find("line " + std::to_string(line)) == 0;
        };
        if (!is(0, 2, "profile.gold_search_threshold", "lots", "0..65535") ||
            !is(1, 4, "expansion.route.hostile_wall", "0", "1..1000") ||
            !is(2, 5, "expansion.route.yield_ticks", "600", "belongs to [expansion]") ||
            bad.problems[3].line != 6 || bad.problems[3].entry != "[no.such.section]")
            return false;
        // More mistakes than are kept are still counted.
        std::string many = "[profile]\n";
        for (int i = 0; i < 200; ++i) many += "x" + std::to_string(i) + " = 1\n";
        const auto flood = behavior::parse(many);
        return flood.rejections == 200 && flood.errors.size() == flood.problems.size() && flood.errors.size() < 200;
    }

    // [training] combat_pit_first, the Combat Pit preference of the training moves 004FF5C0. Native
    // (absent, "native") is off; true and false are accepted; any other value rejects the file.
    bool trainingPreferenceTest() {
        const auto on = behavior::parse("[training]\ncombat_pit_first = true\n");
        const auto off = behavior::parse("[training]\ncombat_pit_first = false\n");
        const auto native = behavior::parse("[training]\ncombat_pit_first = \"native\"\n");
        if (!on.ok() || on.entries != 1 || !on.config.policySwitch(behavior::TrnCombatPitFirst)) return false;
        if (!off.ok() || off.config.policySwitch(behavior::TrnCombatPitFirst) || !off.config[behavior::TrnCombatPitFirst].set)
            return false;
        if (!native.ok() || native.config.policySwitch(behavior::TrnCombatPitFirst) ||
            native.config[behavior::TrnCombatPitFirst].set || behavior::Config{}.policySwitch(behavior::TrnCombatPitFirst))
            return false;
        for (const char *invalid : {"[training]\ncombat_pit_first = 1\n", "[training]\ncombat_pit_first = \"yes\"\n",
                 "[training]\ncombat_pit = true\n", "[training]\ncombat_pit_first = true\ncombat_pit_first = true\n",
                 "[creatures]\ncombat_pit_first = true\n"})
            if (behavior::parse(invalid).ok()) return false;
        // The Combat Pit's evacuation level (1..90 percent; native is none) and its Heal (native is on).
        {
            const auto set = behavior::parse("[training]\ncombat_pit_evacuate_below_percent = 10\ncombat_pit_heal = false\n");
            const auto none = behavior::parse("[training]\ncombat_pit_evacuate_below_percent = \"native\"\n"
                                              "combat_pit_heal = \"native\"\n");
            if (!set.ok() || set.entries != 2 || set.config.policyValue(behavior::TrnPitEvacuateBelowPercent) != 10 ||
                set.config.policySwitch(behavior::TrnPitHeal) || !set.config[behavior::TrnPitHeal].set)
                return false;
            if (!none.ok() || none.config.policyValue(behavior::TrnPitEvacuateBelowPercent) != 0 ||
                !none.config.policySwitch(behavior::TrnPitHeal) || !behavior::Config{}.policySwitch(behavior::TrnPitHeal) ||
                behavior::Config{}.policyValue(behavior::TrnPitEvacuateBelowPercent) != 0)
                return false;
            for (const char *invalid : {"[training]\ncombat_pit_evacuate_below_percent = 0\n",
                     "[training]\ncombat_pit_evacuate_below_percent = 91\n",
                     "[training]\ncombat_pit_evacuate_below_percent = true\n", "[training]\ncombat_pit_heal = 1\n"})
                if (behavior::parse(invalid).ok()) return false;
        }
        // 0.9.0: the rooms a growth waits for ([rooms.upkeep] required_rooms, either training room among them), the
        // Combat Pit preference and the longest wait; natively none, off and 2400 ticks.
        {
            const auto set = behavior::parse("[rooms.upkeep]\nrequired_rooms = [\"treasury\", \"training_room_or_combat_pit\"]\n"
                                              "prefer_combat_pit = true\nrequired_rooms_wait_ticks = 60\n");
            const auto empty = behavior::parse("[rooms.upkeep]\nrequired_rooms = []\n");
            if (!set.ok() || set.entries != 3 ||
                set.config.roomList(behavior::UpRequiredRooms, 0) != ((1u << 1) | (1u << behavior::trainingOrPit)) ||
                !set.config.policySwitch(behavior::UpPreferCombatPit) ||
                set.config.policyValue(behavior::UpRequiredWaitTicks) != 60)
                return false;
            if (!empty.ok() || empty.config.roomList(behavior::UpRequiredRooms, 7) != 0) return false;
            const behavior::Config stock{};
            if (stock.roomList(behavior::UpRequiredRooms, 0) != 0 || stock.policySwitch(behavior::UpPreferCombatPit) ||
                stock.policyValue(behavior::UpRequiredWaitTicks) != 2400)
                return false;
            for (const char *invalid : {"[rooms.upkeep]\nrequired_rooms = [\"portal\"]\n",
                     "[rooms.upkeep]\nrequired_rooms = [\"guard_room\"]\n",
                     "[rooms.upkeep]\nrequired_rooms_wait_ticks = 59\n",
                     "[rooms.upkeep]\nrequired_rooms_wait_ticks = 1000001\n", "[rooms.upkeep]\nprefer_combat_pit = 1\n",
                     "[rooms.priority]\nbasic_rooms = [\"training_room_or_combat_pit\"]\n",
                     "[training.research]\nrequired_rooms = [\"training_room_or_combat_pit\"]\n"})
                if (behavior::parse(invalid).ok()) return false;
        }
        // The entry's descriptor: a policy switch of [training] whose native value is off.
        const auto *entry = behavior::find("training", "combat_pit_first");
        return entry && entry->id == behavior::TrnCombatPitFirst && entry->kind == behavior::Kind::PolicySwitch &&
            entry->stock == 0;
    }

    // The scattered gold entries of [economy]. Native (absent, "native") is the stock value, the native policy; a value
    // outside the range rejects the file.
    bool scatteredGoldTest() {
        const auto set = behavior::parse("[economy]\ngold_mark_batch_tiles = 6\ndeposit_size_weight = 100\n"
            "mining_area_radius = 5\nseam_tiles_per_action = 8\nconnecting_earth_tiles = 3\nroute_dig_ahead = 4\n");
        if (!set.ok() || set.entries != 6 || set.config.policyValue(behavior::EcoGoldMarkBatchTiles) != 6 ||
            set.config.policyValue(behavior::EcoDepositSizeWeight) != 100 ||
            set.config.policyValue(behavior::EcoMiningAreaRadius) != 5 ||
            set.config.policyValue(behavior::EcoSeamTilesPerAction) != 8 ||
            set.config.policyValue(behavior::EcoConnectingEarthTiles) != 3 ||
            set.config.policyValue(behavior::EcoRouteDigAhead) != 4)
            return false;
        const behavior::Config stock{};
        if (stock.policyValue(behavior::EcoGoldMarkBatchTiles) != 0 || stock.policyValue(behavior::EcoDepositSizeWeight) != 0 ||
            stock.policyValue(behavior::EcoMiningAreaRadius) != 3 || stock.policyValue(behavior::EcoSeamTilesPerAction) != 1 ||
            stock.policyValue(behavior::EcoConnectingEarthTiles) != 0 || stock.policyValue(behavior::EcoRouteDigAhead) != 1)
            return false;
        for (const char *invalid : {"[economy]\ngold_mark_batch_tiles = 0\n", "[economy]\nmining_area_radius = 2\n",
                 "[economy]\nmining_area_radius = 9\n", "[economy]\nseam_tiles_per_action = 17\n",
                 "[economy]\nconnecting_earth_tiles = 9\n", "[economy]\nroute_dig_ahead = 0\n",
                 "[economy]\ndeposit_size_weight = true\n", "[economy]\nroute_dig_ahead = \"all\"\n"})
            if (behavior::parse(invalid).ok()) return false;
        return true;
    }

    // [expansion]. The objective list keeps its order; "all" is a count of 0; an empty list,
    // an unknown or repeated objective and a room name reject the file; "native" leaves the list unset (no step).
    bool expansionObjectivesTest() {
        const auto set = behavior::parse("[expansion]\nobjectives = [\"mana_vault\", \"portal\", \"finite_gold\"]\n"
            "infinite_gold_deposits = \"all\"\ncheck_interval_ticks = 120\nstall_ticks = 600\n");
        if (!set.ok() || set.entries != 4) return false;
        const auto &objectives = set.config[behavior::ExpObjectives];
        if (!objectives.set || objectives.value != 3 || objectives.rooms[0] != 4 || objectives.rooms[1] != 1 ||
            objectives.rooms[2] != 3)
            return false;
        if (set.config.policyValue(behavior::ExpInfiniteGoldDeposits) != 0 ||
            !set.config[behavior::ExpInfiniteGoldDeposits].set ||
            set.config.policyValue(behavior::ExpCheckIntervalTicks) != 120 ||
            set.config.policyValue(behavior::ExpStallTicks) != 600 ||
            set.config.policyValue(behavior::ExpRetryTicks) != 2400 || set.config.policyValue(behavior::ExpPortalMaxDistance) != 60)
            return false;
        const auto count = behavior::parse("[expansion]\ninfinite_gold_deposits = 2\n");
        if (!count.ok() || count.config.policyValue(behavior::ExpInfiniteGoldDeposits) != 2) return false;
        const auto native = behavior::parse("[expansion]\nobjectives = \"native\"\n");
        if (!native.ok() || native.config[behavior::ExpObjectives].set || behavior::Config{}[behavior::ExpObjectives].set)
            return false;
        for (const char *invalid : {"[expansion]\nobjectives = []\n", "[expansion]\nobjectives = [\"gold\"]\n",
                 "[expansion]\nobjectives = [\"portal\", \"portal\"]\n", "[expansion]\nobjectives = [\"treasury\"]\n",
                 "[expansion]\nobjectives = portal\n", "[expansion]\ninfinite_gold_deposits = 0\n",
                 "[expansion]\ninfinite_gold_deposits = 65\n", "[expansion]\ncheck_interval_ticks = 29\n",
                 "[expansion]\nportal_max_distance = 256\n", "[expansion]\nretry_ticks = 59\n",
                 "[economy]\nobjectives = [\"portal\"]\n"})
            if (behavior::parse(invalid).ok()) return false;
        return true;
    }

    // The route planner and the door breach. A cost and a rule of the breach have their default value while not set;
    // the two switches are off while not set, so a file without the sections is the native
    // route dig. The Call to Arms choice is a quoted name.
    bool routePlannerTest() {
        const auto set = behavior::parse(
            "[expansion.route]\nplanner = true\nearth = 9\nbend = 0\n"
            "[expansion.door_breach]\nenabled = true\nfighters_max = 5\ncall_to_arms = \"after_escalation\"\n");
        if (!set.ok() || set.entries != 6) return false;
        const auto &config = set.config;
        if (!config.policySwitch(behavior::RtPlanner) || config.policyValue(behavior::RtEarth) != 9 ||
            config.policyValue(behavior::RtBend) != 0 || config.policyValue(behavior::RtOpenGround) != 2 ||
            config.policyValue(behavior::RtGold) != 5 || config.policyValue(behavior::RtWaterBridge) != 8 ||
            config.policyValue(behavior::RtLavaBridge) != 14 || config.policyValue(behavior::RtHostileFloor) != 6 ||
            config.policyValue(behavior::RtHostileDoor) != 24 || config.policyValue(behavior::RtBesideOwnFloor) != 4)
            return false;
        if (!config.policySwitch(behavior::DbEnabled) || config.policyValue(behavior::DbFightersMax) != 5 ||
            config.policyValue(behavior::DbFightersUndefended) != 1 || config.policyValue(behavior::DbFightersDefended) != 2 ||
            config.policyValue(behavior::DbSuperiorityPercent) != 125 || config.policyValue(behavior::DbDefenceSteps) != 12 ||
            config.policyValue(behavior::DbMinimumHealthPercent) != 50 || config.policyValue(behavior::DbEngageTicks) != 480 ||
            config.policyValue(behavior::DbEscalations) != 3 || config.policyValue(behavior::DbLimitTicks) != 2880 ||
            config.policyValue(behavior::DbCallToArms) != 1)
            return false;
        const behavior::Config native;
        if (native.policySwitch(behavior::RtPlanner) || native.policySwitch(behavior::DbEnabled) ||
            native.policyValue(behavior::DbCallToArms) != 0 || native[behavior::DbCallToArms].set)
            return false;
        const auto never = behavior::parse("[expansion.door_breach]\ncall_to_arms = \"never\"\n");
        if (!never.ok() || !never.config[behavior::DbCallToArms].set || never.config.policyValue(behavior::DbCallToArms) != 0)
            return false;
        const auto named = behavior::parse("[expansion.route]\nplanner = \"native\"\n[expansion.door_breach]\n"
            "enabled = \"native\"\ncall_to_arms = \"native\"\n");
        if (!named.ok() || named.entries != 3 || named.config.overrides() != 0) return false;
        for (const char *invalid : {"[expansion.route]\nearth = 0\n", "[expansion.route]\nearth = 101\n",
                 "[expansion.route]\nplanner = 1\n", "[expansion.route]\nrock = 5\n",
                 "[expansion.door_breach]\ncall_to_arms = \"always\"\n", "[expansion.door_breach]\ncall_to_arms = true\n",
                 "[expansion.door_breach]\ncall_to_arms = after_escalation\n", "[expansion.door_breach]\nfighters_max = 17\n",
                 "[expansion.door_breach]\nengage_ticks = 59\n", "[expansion.door_breach]\nenabled = \"never\"\n",
                 "[expansion]\nplanner = true\n"})
            if (behavior::parse(invalid).ok()) return false;
        return true;
    }

    // Staged Portals, guarded Portals, local Treasuries, Heart-centred placement, the Guard Room switch
    // and creature expulsion. A list keeps its order and may be empty; an entry that is not set is the native behaviour
    // (no stage, no guard rule, no local Treasury, the original placement, Guard Rooms built, nobody expelled).
    bool controlledExpansionTest() {
        const auto set = behavior::parse(
            "[expansion]\nstaged_portals = true\n"
            "[expansion.portal_requirements.owned_1]\nrequired_rooms = [\"treasury\", \"lair\", \"hatchery\"]\n"
            "required_rooms2 = [\"combat_pit\", \"training_room\"]\nrequired_rooms3 = []\n"
            "[expansion.guarded_objectives]\nenabled = true\nminimum_creatures = 7\n"
            "[economy.local_treasury]\nenabled = true\nmax_tiles = 6\n"
            "[rooms.placement]\nheart_centred = true\n"
            "[rooms.construction]\nguard_room = false\n"
            "[creatures]\n[creatures.expel]\nalways = [\"firefly\", \"goblin\"]\n"
            "[creatures.expel.if_rooms_exist]\ngoblin = [\"temple\", \"combat_pit\"]\ntroll = []\n");
        if (!set.ok() || set.entries != 13) return false;
        const auto &config = set.config;
        const auto &all = config[behavior::ExpStage1All], &any2 = config[behavior::ExpStage1Any2];
        const auto &any3 = config[behavior::ExpStage1Any3];
        if (!config.policySwitch(behavior::ExpStagedPortals) || !all.set || all.value != 3 || all.rooms[0] != 1 ||
            all.rooms[1] != 2 || all.rooms[2] != 4 || !any2.set || any2.value != 2 || any2.rooms[0] != 16 ||
            any2.rooms[1] != 7 || !any3.set || any3.value != 0 || config[behavior::ExpStage2All].set)
            return false;
        if (!config.policySwitch(behavior::ExpGuardedObjectives) || config.policyValue(behavior::ExpGuardedMinCreatures) != 7 ||
            config.policyValue(behavior::ExpGuardedMinAverageLevel) != 4 || config.policyValue(behavior::ExpGuardWalkTiles) != 12)
            return false;
        if (!config.policySwitch(behavior::LtEnabled) || config.policyValue(behavior::LtMaxTiles) != 6 ||
            config.policyValue(behavior::LtMinDistance) != 25 || config.policyValue(behavior::LtMinTiles) != 4 ||
            config.policyValue(behavior::LtMinDepositTiles) != 4)
            return false;
        if (!config.policySwitch(behavior::PlcHeartCentred) || config.policySwitch(behavior::ConGuardRoom)) return false;
        const auto &always = config[behavior::ExpelAlways], &goblin = config[behavior::ExpelGoblin];
        const auto &troll = config[behavior::ExpelTroll];
        if (!always.set || always.value != 2 || always.rooms[0] != 12 || always.rooms[1] != 7 || !goblin.set ||
            goblin.value != int((1u << 13) | (1u << 16)) || !troll.set || troll.value != 0 ||
            config[behavior::ExpelSalamander].set || config.policyValue(behavior::ExpelCheckIntervalTicks) != 30)
            return false;
        // Not set: native.
        const behavior::Config native;
        if (native.policySwitch(behavior::ExpStagedPortals) || native.policySwitch(behavior::ExpGuardedObjectives) ||
            native.policySwitch(behavior::LtEnabled) || native.policySwitch(behavior::PlcHeartCentred) ||
            !native.policySwitch(behavior::ConGuardRoom) || native[behavior::ExpelAlways].set)
            return false;
        const auto named = behavior::parse("[rooms.construction]\nguard_room = \"native\"\n[creatures.expel]\nalways = \"native\"\n"
            "[expansion.portal_requirements.owned_3]\nrequired_rooms = \"native\"\n");
        if (!named.ok() || named.entries != 3 || named.config.overrides() != 0 ||
            !named.config.policySwitch(behavior::ConGuardRoom))
            return false;
        for (const char *invalid : {"[expansion.portal_requirements.owned_4]\nrequired_rooms = []\n",
                 "[expansion.portal_requirements.owned_1]\nrequired_rooms = [\"portal\"]\n",
                 "[expansion.portal_requirements.owned_1]\nrequired_rooms = [\"lair\", \"lair\"]\n",
                 "[expansion.portal_requirements.owned_1]\nrequired_rooms = lair\n",
                 "[expansion.portal_requirements]\nrequired_rooms = []\n",
                 "[creatures.expel]\nalways = [\"imp\"]\n", "[creatures.expel]\nalways = [\"treasury\"]\n",
                 "[creatures.expel.if_rooms_exist]\nimp = [\"temple\"]\n",
                 "[creatures.expel.if_rooms_exist]\ngoblin = [\"firefly\"]\n", "[creatures]\nalways = []\n",
                 "[creatures.expel]\ncheck_interval_ticks = 9\n",
                 "[expansion.guarded_objectives]\nminimum_creatures = 0\n",
                 "[expansion.guarded_objectives]\nminimum_average_level = 11\n",
                 "[expansion.guarded_objectives]\nguard_walk_tiles = 33\n",
                 // [expansion.guarded_portals] is no section, and these keys are refused.
                 "[expansion.guarded_portals]\nenabled = true\n", "[economy.local_treasury]\nmin_distance = 4\n",
                 "[economy.local_treasury]\nmax_tiles = 26\n", "[rooms.placement]\nheart_centred = 1\n",
                 "[rooms.construction]\nguard_room = \"off\"\n"})
            if (behavior::parse(invalid).ok()) return false;
        return true;
    }

    // The separated levels ([training] train_to_level, [advantages] level_grant_to_level; not
    // set, each is 0: the profile's creature level is read in place), and the creature names of [creatures.expel]: every
    // keeper creature of DK2 1.7 by its type id in Creatures.kwd, the elite variants and the Maiden Of The Nest included;
    // no hero, no Imp, no Horny, no Jack.
    bool creatureDevelopmentTest() {
        const auto levels = behavior::parse("[attack]\nminimum_creature_level = 3\n[training]\ntrain_to_level = 8\n"
            "[advantages]\nlevel_grant_to_level = 7\n");
        if (!levels.ok() || levels.entries != 3 || levels.config.policyValue(behavior::TrnTrainToLevel) != 8 ||
            levels.config.policyValue(behavior::AdvLevelGrantToLevel) != 7 ||
            !levels.config[behavior::AttackMinimumCreatureLevel].set ||
            levels.config[behavior::AttackMinimumCreatureLevel].value != 3)
            return false;
        const behavior::Config native;
        if (native.policyValue(behavior::TrnTrainToLevel) != 0 || native.policyValue(behavior::AdvLevelGrantToLevel) != 0)
            return false;
        const auto named = behavior::parse("[training]\ntrain_to_level = \"native\"\n[advantages]\nlevel_grant_to_level = \"native\"\n");
        if (!named.ok() || named.entries != 2 || named.config.overrides() != 0) return false;
        for (const char *invalid : {"[training]\ntrain_to_level = 0\n", "[training]\ntrain_to_level = 11\n",
                 "[training]\ntrain_to_level = true\n", "[advantages]\nlevel_grant_to_level = 0\n",
                 "[advantages]\nlevel_grant_to_level = 11\n", "[attack]\ntrain_to_level = 8\n"})
            if (behavior::parse(invalid).ok()) return false;

        // The names: exactly these types, each once, each with its rule entry.
        static constexpr uint8_t keeperTypes[] = {3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 22, 23, 24,
            32, 33, 34, 35, 36, 37, 38, 39, 40, 41, 42, 43, 44, 45};
        if (std::size(behavior::creatureNames) != std::size(keeperTypes)) return false;
        std::string every = "[creatures.expel]\nalways = [";
        for (size_t i = 0; i < std::size(keeperTypes); ++i) {
            const auto &creature = behavior::creatureNames[i];
            if (creature.type != keeperTypes[i] || behavior::creatureByName(creature.name) != creature.type ||
                std::string_view(behavior::creatureName(creature.type)) != creature.name)
                return false;
            unsigned rules = 0;
            for (const auto &entry : behavior::descriptors)
                rules += std::string_view(entry.section) == "creatures.expel.if_rooms_exist" &&
                    std::string_view(entry.key) == creature.name && entry.room == creature.type;
            if (rules != 1) return false;
            every += std::string(i ? ", \"" : "\"") + creature.name + "\"";
        }
        every += "]\n";
        const auto all = behavior::parse(every);
        if (!all.ok() || all.config[behavior::ExpelAlways].value != int(std::size(keeperTypes))) return false;
        for (size_t i = 0; i < std::size(keeperTypes); ++i)
            if (all.config[behavior::ExpelAlways].rooms[i] != keeperTypes[i]) return false;
        const auto rules = behavior::parse("[creatures.expel]\nalways = [\"maiden_of_the_nest\", \"elite_goblin\"]\n"
            "[creatures.expel.if_rooms_exist]\nmaiden_of_the_nest = [\"temple\"]\nelite_dark_angel = []\n");
        if (!rules.ok() || rules.config[behavior::ExpelAlways].value != 2 || rules.config[behavior::ExpelAlways].rooms[0] != 45 ||
            rules.config[behavior::ExpelAlways].rooms[1] != 33 ||
            rules.config[behavior::ExpelMaidenOfTheNest].value != int(1u << 13) ||
            !rules.config[behavior::ExpelEliteDarkAngel].set || rules.config[behavior::ExpelEliteDarkAngel].value != 0 ||
            rules.config[behavior::ExpelGoblin].set || rules.config[behavior::ExpelEliteGoblin].set)
            return false;
        for (const char *excluded : {"imp", "horny", "reaper", "knight", "dwarf", "giant", "wizard", "elven_archer", "thief",
                 "monk", "fairy", "guard", "royal_guard", "stone_knight", "lord_of_the_land", "king_reginald",
                 "prince_felix", "prince_tristran", "prince_balder", "jack", "maiden", "unique_goblin"}) {
            if (behavior::creatureByName(excluded) != 0) return false;
            if (behavior::parse(std::string("[creatures.expel]\nalways = [\"") + excluded + "\"]\n").ok()) return false;
            if (behavior::parse(std::string("[creatures.expel.if_rooms_exist]\n") + excluded + " = []\n").ok()) return false;
        }
        return true;
    }

    // The two objectives neutral_creature and magic_item and their distances, [expansion.priority], the room
    // groups of [expansion.guarded_objectives], [operations.retreat] and [expansion.devices]. Not set, a rank is 0 (the
    // objective's position in the list), a switch is off and a value is its default.
    bool universalExpansionTest() {
        const auto set = behavior::parse(
            "[expansion]\nobjectives = [\"portal\", \"infinite_gold\", \"neutral_creature\", \"finite_gold\", "
            "\"mana_vault\", \"magic_item\"]\nneutral_creature_max_distance = 40\n"
            "[expansion.priority]\nportal = 1\ninfinite_gold = 2\nneutral_creature = 3\nfinite_gold = 4\n"
            "mana_vault = 4\nmagic_item = 4\n"
            "[expansion.guarded_objectives]\nenabled = true\nrequired_rooms = [\"treasury\", \"lair\", \"hatchery\"]\n"
            "required_rooms2 = [\"combat_pit\", \"training_room\"]\nrequired_rooms3 = []\n"
            "[operations.retreat]\nretreat = true\nretreat_after_losses = 2\n"
            "[expansion.devices]\navoid = true\nsuspend_mining = true\nremoval = true\ndrop_steps = 0\n"
            "[tick]\nsparring_is_no_fight = true\n");
        if (!set.ok() || set.entries != 19) return false;
        const auto &config = set.config;
        const auto &objectives = config[behavior::ExpObjectives];
        static constexpr uint8_t listed[6] = {1, 2, 5, 3, 4, 6};
        if (!objectives.set || objectives.value != 6) return false;
        for (int i = 0; i < 6; ++i)
            if (objectives.rooms[size_t(i)] != listed[i]) return false;
        if (config.policyValue(behavior::ExpNeutralCreatureMaxDistance) != 40 ||
            config.policyValue(behavior::ExpMagicItemMaxDistance) != 50)
            return false;
        if (config.policyValue(behavior::PrPortal) != 1 || config.policyValue(behavior::PrInfiniteGold) != 2 ||
            config.policyValue(behavior::PrNeutralCreature) != 3 || config.policyValue(behavior::PrFiniteGold) != 4 ||
            config.policyValue(behavior::PrManaVault) != 4 || config.policyValue(behavior::PrMagicItem) != 4)
            return false;
        const auto &all = config[behavior::ExpGuardedRoomsAll], &any2 = config[behavior::ExpGuardedRoomsAny2];
        const auto &any3 = config[behavior::ExpGuardedRoomsAny3];
        if (!config.policySwitch(behavior::ExpGuardedObjectives) || !all.set || all.value != 3 || all.rooms[0] != 1 ||
            all.rooms[1] != 2 || all.rooms[2] != 4 || !any2.set || any2.value != 2 || any2.rooms[0] != 16 ||
            any2.rooms[1] != 7 || !any3.set || any3.value != 0)
            return false;
        if (!config.policySwitch(behavior::RetEnabled) || config.policyValue(behavior::RetAfterLosses) != 2 ||
            config.policyValue(behavior::RetLimitTicks) != 480 || config.policyValue(behavior::RetHoldTicks) != 2880)
            return false;
        if (!config.policySwitch(behavior::DevAvoid) || !config.policySwitch(behavior::DevSuspendMining) ||
            !config.policySwitch(behavior::DevRemoval) || config.policyValue(behavior::DevThreatenedTile) != 10 ||
            config.policyValue(behavior::DevDropSteps) != 0 || !config[behavior::DevDropSteps].set)
            return false;
        // A policy switch of [tick]; "native" and false are the original.
        if (!config.policySwitch(behavior::TickSparringIsNoFight)) return false;
        for (const char *original : {"[tick]\nsparring_is_no_fight = \"native\"\n", "[tick]\nsparring_is_no_fight = false\n"}) {
            const auto parsed = behavior::parse(original);
            if (!parsed.ok() || parsed.entries != 1 || parsed.config.policySwitch(behavior::TickSparringIsNoFight)) return false;
        }
        if (behavior::parse("[tick]\nsparring_is_no_fight = 2\n").ok()) return false;
        const behavior::Config native;
        if (native.policySwitch(behavior::TickSparringIsNoFight)) return false;
        if (native.policyValue(behavior::PrPortal) != 0 || native.policyValue(behavior::PrMagicItem) != 0 ||
            native.policySwitch(behavior::RetEnabled) || native.policySwitch(behavior::DevAvoid) ||
            native.policySwitch(behavior::DevSuspendMining) || native.policySwitch(behavior::DevRemoval) ||
            native[behavior::ExpGuardedRoomsAll].set || native.policyValue(behavior::DevDropSteps) != 3 ||
            native.policyValue(behavior::RetAfterLosses) != 1)
            return false;
        const auto named = behavior::parse("[expansion.priority]\nportal = \"native\"\n[operations.retreat]\nretreat = \"native\"\n"
            "[expansion.devices]\nremoval = \"native\"\n[expansion.guarded_objectives]\nrequired_rooms = \"native\"\n");
        if (!named.ok() || named.entries != 4 || named.config.overrides() != 0) return false;
        for (const char *invalid : {"[expansion.priority]\nportal = 0\n", "[expansion.priority]\nportal = 8\n",
                 "[expansion.priority]\ntreasury = 1\n", "[expansion.priority]\nportal = true\n",
                 "[expansion]\nneutral_creature_max_distance = 0\n", "[expansion]\nmagic_item_max_distance = 256\n",
                 "[expansion]\nobjectives = [\"magic_item\", \"magic_item\"]\n", "[expansion]\nobjectives = [\"artefact\"]\n",
                 "[expansion.guarded_objectives]\nrequired_rooms = [\"portal\"]\n",
                 "[expansion.guarded_objectives]\nrequired_rooms4 = []\n",
                 "[operations.retreat]\nretreat = 1\n", "[operations.retreat]\nretreat_after_losses = 0\n",
                 "[operations.retreat]\nretreat_limit_ticks = 59\n", "[operations.retreat]\nretreat_hold_ticks = 59\n",
                 "[operations]\nretreat = true\n", "[expansion.devices]\ndrop_steps = 9\n",
                 "[expansion.devices]\nthreatened_tile = 201\n", "[expansion.devices]\navoid = \"yes\"\n",
                 "[attack]\nsquad_size = 6\n", "[expansion.door_breach]\nretreat = true\n"})
            if (behavior::parse(invalid).ok()) return false;
        return true;
    }

    // The native offence and defence fields, [attack.army], [expansion.requirements], the population limits,
    // [creatures.rescue] and the switches.
    bool gameplayStabilizationTest() {
        const auto set = behavior::parse(
            "[defence]\nremove_call_to_arms_own = 3\nremove_call_to_arms_range = 0\nevacuate_wounded_in_combat = false\n"
            "recall_when_outnumbered = false\nresponse_to_threat_fix = false\n"
            "[attack]\nbreach_points = 8\ntarget_room = 3\nonly_attackers = true\n"
            "[attack.army]\nenabled = true\nminimum_level = 2\nmuster_limit_ticks = 0\nreinforce = false\n"
            "[expansion.priority]\nattack = 7\n"
            "[expansion.requirements]\nrequired_rooms = [\"treasury\"]\nminimum_creatures = 4\n"
            "[expansion.requirements.neutral_creature]\nrequired_rooms = []\ntake_guarded = false\n"
            "available_after_ticks = 9000\n"
            "[creatures.expel.keep]\ngoblin = 4\n[creatures.expel.maximum]\ngoblin = 10\nelite_goblin = 200\n"
            "[rooms.captured]\nkeep_gold_treasury = false\n[creatures.rescue]\nenabled = true\nkeep_imps = 0\n"
            "[functions]\nslap = false\nmake_happy = false\n[reconstruction]\nattack_response = true\n");
        if (!set.ok() || set.entries != 27 || set.config.overrides() != 27) return false;
        const auto &config = set.config;
        if (config.valueOr(behavior::RemoveCallToArmsOwn, 10) != 3 || config.valueOr(behavior::RemoveCallToArmsRange, 5) != 0 ||
            config.policySwitch(behavior::DefEvacuateWounded) || config.valueOr(behavior::DefRecallUnreinforced, 1) != 0 ||
            config.policySwitch(behavior::DefResponseFix) || !config.policySwitch(behavior::DefBlockingResponseFix) ||
            config.valueOr(behavior::AttackBreachPoints, 2) != 8 || config.valueOr(behavior::AttackTargetRoom, 0) != 3 ||
            config.valueOr(behavior::AttackOnlyAttackers, 0) != 1 || config[behavior::AttackAfterResearch].set)
            return false;
        if (!config.policySwitch(behavior::ArmyEnabled) || config.policyValue(behavior::ArmyMinimumLevel) != 2 ||
            config.policyValue(behavior::ArmyMusterLimitTicks) != 0 || config.policySwitch(behavior::ArmyReinforce) ||
            !config.policySwitch(behavior::ArmyReturn) || config.policyValue(behavior::ArmyMusterPercent) != 70 ||
            config.policyValue(behavior::PrAttack) != 7)
            return false;
        if (config[behavior::ReqRoomsAll].value != 1 || config[behavior::ReqRoomsAll].rooms[0] != 1 ||
            !config[behavior::ReqNeutralCreatureRoomsAll].set || config[behavior::ReqNeutralCreatureRoomsAll].value != 0 ||
            config[behavior::ReqInfiniteGoldRoomsAll].set || config.policySwitch(behavior::ReqNeutralCreatureTakeGuarded) ||
            !config.policySwitch(behavior::ReqPortalTakeGuarded) ||
            config.policyValue(behavior::ReqNeutralCreatureAfterTicks) != 9000)
            return false;
        if (config[behavior::KeepGoblin].value != 4 || config[behavior::MaxGoblin].value != 10 ||
            config[behavior::MaxEliteGoblin].value != 200 || config[behavior::KeepTroll].set ||
            config.policySwitch(behavior::CapKeepGoldTreasury) || !config.policySwitch(behavior::RescueEnabled) ||
            config.policyValue(behavior::RescueKeepImps) != 0 || config.enabled(behavior::FnSlap) ||
            config.enabled(behavior::FnMakeHappy) || !config.reconstructed(behavior::ReAttackResponse))
            return false;
        const behavior::Config native;
        if (native.policySwitch(behavior::ArmyEnabled) || native.policySwitch(behavior::RescueEnabled) ||
            !native.policySwitch(behavior::DefEvacuateWounded) || !native.policySwitch(behavior::DefResponseFix) ||
            !native.policySwitch(behavior::CapKeepGoldTreasury) || native.policyValue(behavior::PrAttack) != 0 ||
            native.policyValue(behavior::ReqMinCreatures) != 0 || !native.enabled(behavior::FnSlap) ||
            !native.enabled(behavior::FnMakeHappy) || native.reconstructed(behavior::ReAttackResponse))
            return false;
        // Every creature the rules may name has both limits.
        for (const auto &creature : behavior::creatureNames)
            for (const char *section : {"creatures.expel.keep", "creatures.expel.maximum"}) {
                const auto *entry = behavior::find(section, creature.name);
                if (!entry || entry->room != creature.type) return false;
            }
        for (const char *invalid : {"[attack.army]\nminimum_level = 0\n", "[attack.army]\nmuster_percent = 101\n",
                 "[attack.army]\nenabled = 1\n", "[attack]\nbreach_points = 9\n", "[attack]\nbreach_points = 0\n",
                 "[attack]\ntarget_room = 4\n", "[attack]\nafter_research = 1\n", "[expansion.priority]\nattack = 8\n",
                 "[expansion.requirements.finite_gold]\nminimum_creatures = 1\n",
                 "[expansion.requirements.portal]\nrequired_rooms = []\n",
                 "[expansion.requirements]\nrequired_rooms = [\"portal\"]\n",
                 "[expansion.requirements]\ntake_guarded = false\n", "[creatures.expel.keep]\ngoblin = 0\n",
                 "[creatures.expel.maximum]\nimp = 5\n", "[creatures.expel.maximum]\ngoblin = 201\n",
                 "[creatures.rescue]\nretry_ticks = 29\n", "[defence]\nresponse_to_threat_fix = 1\n",
                 "[functions]\nattack_response = true\n"})
            if (behavior::parse(invalid).ok()) return false;
        return true;
    }

    // [reconstruction]: true selects the C++ reconstruction of a function; false and "native" its original code.
    bool reconstructionSwitchTest() {
        const auto parsed = behavior::parse(
            "[reconstruction]\nroom_selection = true\nroom_planning = false\ngold_search = \"native\"\n");
        if (!parsed.ok() || parsed.entries != 3 || parsed.config.overrides() != 2) return false;
        const auto &config = parsed.config;
        if (!config.reconstructed(behavior::ReRoomSelection) || config.reconstructed(behavior::ReRoomPlanning) ||
            config.reconstructed(behavior::ReRoomSiteSelection) || config.reconstructed(behavior::ReGoldSearch))
            return false;
        // It changes no behaviour parameter: every profile field, room area, tick constant and call stays native.
        for (const auto &entry : behavior::descriptors) {
            if (entry.kind == behavior::Kind::Reconstruction) continue;
            if (config[entry.id].set || !config.enabled(entry.id)) return false;
        }
        for (const char *invalid : {"[reconstruction]\nroom_selection = 1\n", "[reconstruction]\nimp_creation = true\n",
                 "[reconstruction]\nroom_selection = \"reconstructed\"\n", "[functions]\nroom_site_selection = true\n"})
            if (behavior::parse(invalid).ok()) return false;
        // The two construction phases of batch C1.
        const auto construction = behavior::parse("[reconstruction]\nroom_plot_dig = true\nroom_tile_build = \"native\"\n");
        if (!construction.ok() || !construction.config.reconstructed(behavior::ReRoomPlotDig) ||
            construction.config.reconstructed(behavior::ReRoomTileBuild))
            return false;
        // The two callees of room planning of batch C2.
        const auto callees = behavior::parse("[reconstruction]\nroom_expansion = true\nclaim_route_tile = \"native\"\n");
        if (!callees.ok() || callees.entries != 2 || !callees.config.reconstructed(behavior::ReRoomExpansion) ||
            callees.config.reconstructed(behavior::ReClaimRouteTile))
            return false;
        // The message handler and its gold untag of batch C3.
        const auto messages = behavior::parse("[reconstruction]\nmessage_handling = true\ngold_untag = \"native\"\n");
        if (!messages.ok() || messages.entries != 2 || !messages.config.reconstructed(behavior::ReMessageHandling) ||
            messages.config.reconstructed(behavior::ReGoldUntag))
            return false;
        // The two gold task phases and the deposit scan of batch E1.
        const auto gold = behavior::parse(
            "[reconstruction]\ngold_route_start = true\ngold_seam_dig = \"native\"\ngold_deposit_scan = true\n");
        if (!gold.ok() || gold.entries != 3 || !gold.config.reconstructed(behavior::ReGoldRouteStart) ||
            gold.config.reconstructed(behavior::ReGoldSeamDig) || !gold.config.reconstructed(behavior::ReGoldDepositScan))
            return false;
        // Task phase 7 and its enemy-land test of batch E2.
        const auto route = behavior::parse("[reconstruction]\nroute_dig = true\nenemy_land_test = \"native\"\n");
        if (!route.ok() || route.entries != 2 || !route.config.reconstructed(behavior::ReRouteDig) ||
            route.config.reconstructed(behavior::ReEnemyLandTest))
            return false;
        // The army readiness test and the training moves of batch D1.
        const auto creatures = behavior::parse("[reconstruction]\narmy_readiness = true\ntraining_moves = \"native\"\n");
        if (!creatures.ok() || creatures.entries != 2 || !creatures.config.reconstructed(behavior::ReArmyReadiness) ||
            creatures.config.reconstructed(behavior::ReTrainingMoves) || !creatures.config.enabled(behavior::AdvLevelGrant))
            return false;
        // The job moves, the two job tests and the researcher room of batch D2.
        const auto jobs = behavior::parse("[reconstruction]\njob_moves = true\nresearch_job_test = \"native\"\n"
            "training_job_test = false\nresearcher_room = true\n");
        if (!jobs.ok() || jobs.entries != 4 || !jobs.config.reconstructed(behavior::ReJobMoves) ||
            jobs.config.reconstructed(behavior::ReResearchJobTest) || jobs.config.reconstructed(behavior::ReTrainingJobTest) ||
            !jobs.config.reconstructed(behavior::ReResearcherRoom))
            return false;
        // The disposal of an angry creature, the specials and the prisoner moves of batch D3.
        const auto development = behavior::parse("[reconstruction]\nangry_creature_disposal = true\n"
            "special_activation = \"native\"\nprisoner_moves = true\n");
        if (!development.ok() || development.entries != 3 ||
            !development.config.reconstructed(behavior::ReAngryCreatureDisposal) ||
            development.config.reconstructed(behavior::ReSpecialActivation) ||
            !development.config.reconstructed(behavior::RePrisonerMoves))
            return false;
        // The retreat of the wounded of batch D4.
        const auto retreat = behavior::parse("[reconstruction]\nwounded_retreat = true\n");
        const auto retreatNative = behavior::parse("[reconstruction]\nwounded_retreat = \"native\"\n");
        if (!retreat.ok() || retreat.entries != 1 || !retreat.config.reconstructed(behavior::ReWoundedRetreat) ||
            !retreatNative.ok() || retreatNative.config.reconstructed(behavior::ReWoundedRetreat))
            return false;
        // The attack management, the attack front and the Call to Arms removal test of batch O1.
        const auto offence = behavior::parse("[reconstruction]\nattack_management = true\n"
            "attack_front = \"native\"\ncall_to_arms_removal = true\n");
        if (!offence.ok() || offence.entries != 3 ||
            !offence.config.reconstructed(behavior::ReAttackManagement) ||
            offence.config.reconstructed(behavior::ReAttackFront) ||
            !offence.config.reconstructed(behavior::ReCallToArmsRemoval))
            return false;
        // The attack planner and its four helpers of batch O2.
        const auto planner = behavior::parse("[reconstruction]\nattack_planning = true\nfurthest_room = true\n"
            "tile_position = \"native\"\nlevel_threat = true\nlocal_strength = false\n");
        if (!planner.ok() || planner.entries != 5 ||
            !planner.config.reconstructed(behavior::ReAttackPlanning) ||
            !planner.config.reconstructed(behavior::ReFurthestRoom) ||
            planner.config.reconstructed(behavior::ReTilePosition) ||
            !planner.config.reconstructed(behavior::ReLevelThreat) ||
            planner.config.reconstructed(behavior::ReLocalStrength))
            return false;
        // The two threat readers of batch DF1.
        const auto threat = behavior::parse("[reconstruction]\nposition_threat = true\nroom_threat = \"native\"\n");
        const auto threatOff = behavior::parse("[reconstruction]\nposition_threat = false\nroom_threat = true\n");
        if (!threat.ok() || threat.entries != 2 ||
            !threat.config.reconstructed(behavior::RePositionThreat) ||
            threat.config.reconstructed(behavior::ReRoomThreat) ||
            !threatOff.ok() || threatOff.entries != 2 ||
            threatOff.config.reconstructed(behavior::RePositionThreat) ||
            !threatOff.config.reconstructed(behavior::ReRoomThreat))
            return false;
        // The battle step of batch DF2.
        const auto battle = behavior::parse("[reconstruction]\nbattle_step = true\n");
        const auto battleNative = behavior::parse("[reconstruction]\nbattle_step = \"native\"\n");
        if (!battle.ok() || battle.entries != 1 || !battle.config.reconstructed(behavior::ReBattleStep) ||
            !battleNative.ok() || battleNative.config.reconstructed(behavior::ReBattleStep))
            return false;
        // -Reconstruction NATIVE (DK2_AAO_RECONSTRUCTION=NATIVE): every [reconstruction] entry is treated as not set,
        // every other entry keeps its value.
        auto all = behavior::parse("[profile]\nmax_imps = 12\n[rooms.size]\nlair = 16\n[functions]\nresearch = false\n"
            "[reconstruction]\nroom_selection = true\nroom_planning = true\nroom_site_selection = false\n"
            "gold_search = true\nroom_plot_dig = true\nroom_tile_build = true\nroom_expansion = true\n"
            "claim_route_tile = true\nmessage_handling = true\ngold_untag = true\ngold_route_start = true\n"
            "gold_seam_dig = true\ngold_deposit_scan = true\nroute_dig = true\nenemy_land_test = true\n"
            "army_readiness = true\ntraining_moves = true\njob_moves = true\nresearch_job_test = true\n"
            "training_job_test = true\nresearcher_room = true\nangry_creature_disposal = true\n"
            "special_activation = true\nprisoner_moves = true\nwounded_retreat = true\n"
            "attack_management = true\nattack_front = true\ncall_to_arms_removal = true\n"
            "attack_planning = true\nfurthest_room = true\ntile_position = true\nlevel_threat = true\n"
            "local_strength = true\nposition_threat = true\nroom_threat = true\nbattle_step = true\n"
            "attack_response = true\n");
        if (!all.ok() || all.config.overrides() != 40) return false;
        if (all.config.clearReconstruction() != 37 || all.config.overrides() != 3) return false;
        for (const auto &entry : behavior::descriptors)
            if (entry.kind == behavior::Kind::Reconstruction &&
                (all.config[entry.id].set || all.config.reconstructed(entry.id)))
                return false;
        if (all.config.valueOr(behavior::MaxImps, 0) != 12 || all.config.roomArea(2) != 16 ||
            all.config.enabled(behavior::FnResearch) || all.config.clearReconstruction() != 0)
            return false;
        return true;
    }

    // Batch D1: the first behaviour controls inside reconstructed code. The creature skill level is a
    // four-bit profile field (+0x4B2 bits 19 to 22); writing it keeps every other bit of the dword. The level grant
    // switch is on unless it is false.
    bool creatureControlsTest() {
        const auto parsed = behavior::parse("[attack]\nminimum_creature_level = 10\n[advantages]\nlevel_grant = false\n");
        if (!parsed.ok() || parsed.entries != 2 || parsed.config.overrides() != 2) return false;
        if (parsed.config[behavior::AttackMinimumCreatureLevel].value != 10 || parsed.config.enabled(behavior::AdvLevelGrant))
            return false;
        const auto lowest = behavior::parse("[attack]\nminimum_creature_level = 0\n[advantages]\nlevel_grant = true\n");
        if (!lowest.ok() || !lowest.config[behavior::AttackMinimumCreatureLevel].set ||
            lowest.config[behavior::AttackMinimumCreatureLevel].value != 0 || !lowest.config.enabled(behavior::AdvLevelGrant))
            return false;
        const auto native = behavior::parse("[attack]\nminimum_creature_level = \"native\"\n[advantages]\nlevel_grant = \"native\"\n");
        if (!native.ok() || native.config.overrides() || !native.config.enabled(behavior::AdvLevelGrant)) return false;
        for (const char *invalid : {"[attack]\nminimum_creature_level = 11\n", "[attack]\nminimum_creature_level = -1\n",
                 "[attack]\nminimum_creature_level = true\n", "[advantages]\nlevel_grant = 0\n",
                 "[functions]\nlevel_grant = false\n", "[advantages]\nminimum_creature_level = 8\n"})
            if (behavior::parse(invalid).ok()) return false;
        // The bit field against dwords with every other bit set, clear and mixed.
        namespace field = behavior::skillLevelField;
        for (const uint32_t flags : {0u, 0xFFFFFFFFu, 0x12345678u, 0x00780000u, 0xFF87FFFFu, 0x80000001u}) {
            for (unsigned level = 0; level <= 10; ++level) {
                const uint32_t written = field::write(flags, level);
                if (field::read(written) != level || (written & ~field::mask) != (flags & ~field::mask)) return false;
            }
        }
        if (field::read(0x00400000u) != 8 || field::write(0, 8) != 0x00400000u) return false;
        // Batch D3: the prisoner handling, a two-bit profile field (+0x4B6 bits 28 and 29), 0 to 3.
        const auto prisoners = behavior::parse("[profile]\nprisoner_action = 3\n");
        if (!prisoners.ok() || prisoners.config[behavior::PrisonerAction].value != 3) return false;
        const auto prisonersNative = behavior::parse("[profile]\nprisoner_action = \"native\"\n");
        if (!prisonersNative.ok() || prisonersNative.config.overrides()) return false;
        for (const char *invalid : {"[profile]\nprisoner_action = 4\n", "[profile]\nprisoner_action = -1\n",
                 "[profile]\nprisoner_action = true\n", "[creatures]\nprisoner_action = 0\n"})
            if (behavior::parse(invalid).ok()) return false;
        namespace prisoner = behavior::prisonerActionField;
        for (const uint32_t flags : {0u, 0xFFFFFFFFu, 0x12345678u, 0x30000000u, 0xCFFFFFFFu, 0x80000001u}) {
            for (unsigned action = 0; action <= 3; ++action) {
                const uint32_t written = prisoner::write(flags, action);
                if (prisoner::read(written) != action || (written & ~prisoner::mask) != (flags & ~prisoner::mask)) return false;
            }
        }
        return prisoner::read(0x20000000u) == 2 && prisoner::write(0, 3) == 0x30000000u;
    }

    bool behaviorValuesTest() {
        const auto parsed = behavior::parse(
            "[profile]\n"
            "gold_search_threshold = 6000\n"
            "max_imps=12\n"
            "tiles_per_imp = 1\n"
            "[attack]\n"
            "threat_superiority = 65535\n"
            "[rooms]\n"
            "[rooms.size]\n"
            "library = 16   # 4x4\n"
            "treasury = 9\n"
            "temple = 25\n"
            "lair = \"native\"\n"
            "[tick]\n"
            "task_timeout_ticks = 100\n"
            "training_review_chance_percent = 0\n"
            "[functions]\n"
            "sight_of_evil = false\n"
            "room_planning = true\n");
        if (!parsed.ok() || parsed.entries != 12 || parsed.config.overrides() != 11) return false;
        const auto &config = parsed.config;
        return config[behavior::GoldSearchThreshold].value == 6000 && config[behavior::MaxImps].value == 12 &&
            config[behavior::TilesPerImp].value == 1 && config[behavior::AttackThreatSuperiority].value == 65535 &&
            config.roomArea(6) == 16 && config.roomArea(1) == 9 && config.roomArea(13) == 25 &&
            config.roomArea(2) == 0 && config.roomArea(16) == 0 && !config[behavior::AreaLair].set &&
            config.valueOr(behavior::TaskTimeoutTicks, 1680) == 100 &&
            config.valueOr(behavior::TrainingReviewChance, 50) == 0 &&
            config.valueOr(behavior::DefensiveReviewChance, 10) == 10 &&
            !config.enabled(behavior::FnSightOfEvil) && config.enabled(behavior::FnRoomPlanning) &&
            config.enabled(behavior::FnGoldSearch);
    }

    // One error rejects the whole file: nothing of it is applied.
    bool behaviorRejectionTest() {
        const char *invalid[] = {
            "[profile]\nmax_imps = 12\nunknown_key = 1\n",
            "[nonsense]\nvalue = 1\n",
            "[rooms.size]\nlibrary = 8\n",              // below the smallest stock preset area
            "[rooms.size]\nlibrary = 121\n",            // above 120 tiles, past the native plan's bytes
            "[rooms.size]\nguard_post = 9\n",           // never chosen by the native room selection
            "[rooms]\nlibrary = 16\n",
            "[profile]\ntiles_per_imp = 0\n",           // the native tick divides by this field
            "[profile]\nactions_per_tick = 0\n",
            "[profile]\nmax_imps = 12\nmax_imps = 13\n",
            "[profile]\nmax_imps = -1\n",
            "[profile]\nmax_imps = 12.5\n",
            "[profile]\nmax_imps = \"twelve\"\n",
            "[profile]\nmax_imps\n",
            "max_imps = 12\n",
            "[profile\nmax_imps = 12\n",
            "[functions]\nroom_planning = 1\n",
            "[functions]\nroom_planning = yes\n",
            "[tick]\ntask_timeout_ticks = 99\n",
            "[tick]\ntraining_review_chance_percent = 101\n",
            "[profile]\ngold_search_threshold = 65536\n",
            "[profile]\ngold_search_threshold = 99999999999\n",
        };
        for (const char *text : invalid) {
            const auto parsed = behavior::parse(text);
            if (parsed.ok() || parsed.errors.empty() || parsed.config.overrides()) {
                std::fprintf(stderr, "accepted invalid configuration: %s\n", text);
                return false;
            }
        }
        // A valid entry beside an invalid one is not applied either.
        const auto mixed = behavior::parse("[rooms.size]\nlibrary = 16\n[profile]\nbogus = 1\n");
        return !mixed.ok() && mixed.config.roomArea(6) == 0 && mixed.errors.size() == 1 &&
            mixed.errors[0].rfind("line 4:", 0) == 0;
    }

    // The room a native build token names and the area the two native readers see for it.
    bool roomAreaResolutionTest() {
        using behavior::tokenRoomType;
        if (tokenRoomType(0) || tokenRoomType(0xE5) || tokenRoomType(3) || tokenRoomType(0x19) || tokenRoomType(5) ||
            tokenRoomType(8) || tokenRoomType(17) || tokenRoomType(22) || tokenRoomType(0x83))
            return false;
        if (tokenRoomType(6) != 6 || tokenRoomType(0x86) != 6 || tokenRoomType(1) != 1 || tokenRoomType(16) != 16)
            return false;
        // The Guard Room has an area of [rooms.size] too.
        if (tokenRoomType(9) != 9 || tokenRoomType(0x89) != 9) return false;
        const auto parsed = behavior::parse("[rooms.size]\nlibrary = 16\ntreasury = 16\ncombat_pit = 25\nguard_room = 12\n");
        if (!parsed.ok()) return false;
        const auto &config = parsed.config;
        using behavior::effectiveRoomArea;
        return effectiveRoomArea(config, 6, 25) == 16 &&     // new Library
            effectiveRoomArea(config, 0x86, 25) == 16 &&     // native expansion of a Library
            effectiveRoomArea(config, 1, 25) == 16 &&
            effectiveRoomArea(config, 2, 25) == 25 &&        // Lair keeps the loaded area
            effectiveRoomArea(config, 16, 12) == 25 &&       // an explicit area also applies above a smaller preset
            effectiveRoomArea(config, 2, 12) == 12 &&        // "native" follows whatever preset the map loaded
            effectiveRoomArea(config, 0xE5, 25) == 25 && effectiveRoomArea(config, 0, 25) == 25 &&
            effectiveRoomArea(config, 3, 25) == 25 && effectiveRoomArea(config, 0x19, 25) == 25 &&
            effectiveRoomArea(config, 9, 25) == 12 && effectiveRoomArea(config, 0x89, 25) == 12;
    }

    // --behavior-config <file>: validates a configuration file exactly as the game reads it and prints what every
    // entry resolves to. Exit 0: accepted; 2: rejected or unreadable.
    enum class FileCheck { None, Shipped, NativeEquivalent };

    int reportBehaviorFile(const wchar_t *path, FileCheck check) {
        std::string text;
        if (!behavior::readFile(path, text)) {
            std::puts("status=unreadable");
            return 2;
        }
        const auto parsed = behavior::parse(text);
        std::printf("status=%s entries=%u overrides=%u errors=%u\n", parsed.ok() ? "loaded" : "rejected",
            parsed.entries, parsed.config.overrides(), unsigned(parsed.errors.size()));
        for (const auto &error : parsed.errors) std::printf("error: %s\n", error.c_str());
        if (!parsed.ok()) return 2;
        for (const auto &entry : behavior::descriptors) {
            const auto &setting = parsed.config[entry.id];
            if (setting.set) std::printf("%s.%s = %d\n", entry.section, entry.key, setting.value);
            else std::printf("%s.%s = native\n", entry.section, entry.key);
        }
        if (check == FileCheck::None) return 0;
        // Both shipped files name every parameter and run every function of [reconstruction] as its reconstruction
        // (the two behaviour controls of batch D1 and the behaviour entry of batch D3 are "native" in both files). The
        // shipped configuration differs from the original Master Keeper in room areas (tuning values, which this check
        // does not pin), in the [economy] corrections, in the policy branches and in the suspended trap and door
        // placement (profile.trap_and_door_usage = 0); the native-equivalent file differs in nothing.
        bool expected = parsed.entries == behavior::Count;
        unsigned areas = 0, corrections = 0;
        for (const auto &entry : behavior::descriptors) {
            const auto &setting = parsed.config[entry.id];
            const auto kind = entry.kind;
            if (kind == behavior::Kind::Reconstruction) expected &= setting.set && setting.value == 1;
            else if (kind == behavior::Kind::RoomArea) areas += setting.set;
            else if (kind == behavior::Kind::Correction || kind == behavior::Kind::CorrectionTicks ||
                     kind == behavior::Kind::PolicyValue || kind == behavior::Kind::PolicySwitch ||
                     kind == behavior::Kind::RoomList || kind == behavior::Kind::RoomOrder ||
                     kind == behavior::Kind::ObjectiveList || kind == behavior::Kind::PolicyCount ||
                     kind == behavior::Kind::RoomSequence || kind == behavior::Kind::CreatureList ||
                     kind == behavior::Kind::PolicyChoice || kind == behavior::Kind::SpellList)
                corrections += setting.set; // with [expansion], its lists and the choice of
                                            // [expansion.door_breach]
            else if (entry.id == behavior::TrapAndDoorUsage && check == FileCheck::Shipped)
                expected &= setting.set && setting.value == 0;
            // The shipped attack level is set (3 as shipped; a tuning value, not pinned), separated from [training]
            // train_to_level and [advantages]
            // level_grant_to_level, which are policy values counted above.
            else if (entry.id == behavior::AttackMinimumCreatureLevel && check == FileCheck::Shipped)
                expected &= setting.set;
            // 0.9.0: the release defaults set the attack's creature count and the retreat
            // health (tuning values, not pinned), and AAO - Normal takes two actions per game turn.
            // 0.9.8: the release defaults also set the number of breach points (a tuning value, not pinned).
            else if ((entry.id == behavior::MaxImps || entry.id == behavior::AttackMinimumCreatures || entry.id == behavior::DefenceRetreatHealth ||
                      entry.id == behavior::ActionsPerTick || entry.id == behavior::AttackBreachPoints) &&
                     check == FileCheck::Shipped) {
                // Not pinned: set or "native" in either profile; the loader has checked the range.
            }
            // The Call to Arms of a small army is kept, and defenders are not recalled (as they never were
            // before the radius of Flame's attack response was corrected).
            else if (entry.id == behavior::RemoveCallToArmsOwn && check == FileCheck::Shipped)
                expected &= setting.set;
            else if (entry.id == behavior::DefRecallUnreinforced && check == FileCheck::Shipped)
                expected &= setting.set && setting.value == 0;
            // No Sight of Evil in an AAO profile.
            else if (entry.id == behavior::FnSightOfEvil && check == FileCheck::Shipped)
                expected &= setting.set && setting.value == 0;
            else expected &= !setting.set;
        }
        if (check == FileCheck::NativeEquivalent) expected &= corrections == 0;
        unsigned reconstructionEntries = 0;
        for (const auto &entry : behavior::descriptors) reconstructionEntries += entry.kind == behavior::Kind::Reconstruction;
        if (check == FileCheck::NativeEquivalent)
            expected &= areas == 0 && parsed.config.overrides() == reconstructionEntries && reconstructionEntries == 37;
        std::printf("%s configuration: %s\n", check == FileCheck::Shipped ? "shipped" : "native-equivalent",
            expected ? "passed" : "failed");
        return expected ? 0 : 2;
    }
}

#include "observer_hud_test.inc"
// The Skirmish lobby's colours and teams, and the Strategy Inspector's panel: test groups that also build alone.
#define AAO_TEST_GROUP
#include "lobby_teams_test.inc"
#include "memory_file_test.inc"
#include "strategy_panel_test.inc"
#if defined(AAO_INTERNAL_INSTRUMENTATION)
#include "internal/instrumentation_tests.inc"  // a development build's own rule tests; not part of the public source
#endif
#undef AAO_TEST_GROUP

int wmain(int argc, wchar_t **argv) {
    if (argc == 3 && std::wstring_view(argv[1]) == L"--hud-preview") return hudtest::preview(argv[2]);
    if (argc == 3 && std::wstring_view(argv[1]) == L"--behavior-config")
        return reportBehaviorFile(argv[2], FileCheck::None);
    if (argc == 3 && std::wstring_view(argv[1]) == L"--shipped-behavior-config")
        return reportBehaviorFile(argv[2], FileCheck::Shipped);
    if (argc == 3 && std::wstring_view(argv[1]) == L"--native-equivalent-config")
        return reportBehaviorFile(argv[2], FileCheck::NativeEquivalent);
    struct Group { const char *name; bool (*run)(); };
    const Group groups[] = {
        {"behaviour configuration table", [] { return bool(behaviorTableTest()); }},
        {"native defaults and stock tick policy", [] { return bool(behaviorNativeDefaultsTest()); }},
        {"behaviour configuration values", [] { return bool(behaviorValuesTest()); }},
        {"behaviour configuration rejection", [] { return bool(behaviorRejectionTest()); }},
        {"reconstruction switches", [] { return bool(reconstructionSwitchTest()); }},
        {"creature controls", [] { return bool(creatureControlsTest()); }},
        {"economy corrections", [] { return bool(economyCorrectionsTest()); }},
        {"construction and room priority", [] { return bool(constructionAndPriorityTest()); }},
        {"training preference", [] { return bool(trainingPreferenceTest()); }},
        {"scattered gold", [] { return bool(scatteredGoldTest()); }},
        {"expansion objectives", [] { return bool(expansionObjectivesTest()); }},
        {"controlled expansion", [] { return bool(controlledExpansionTest()); }},
        {"route planner and door breach", [] { return bool(routePlannerTest()); }},
        {"creature development and creature names", [] { return bool(creatureDevelopmentTest()); }},
        {"universal expansion, retreat and devices", [] { return bool(universalExpansionTest()); }},
        {"army, requirements, limits and rescue", [] { return bool(gameplayStabilizationTest()); }},
        {"gameplay corrections and rejection details", [] { return bool(gameplayCorrectionsTest()); }},
        {"room area resolution", [] { return bool(roomAreaResolutionTest()); }},
        {"Observer mode", [] { return bool(observerModeRegression()); }},
        {"Observer HUD", [] { return bool(observerHudTest()); }},
        {"Action budget", [] { return bool(actionBudgetRegression()); }},
        {"Background mode", [] { return bool(backgroundModeRegression()); }},
        {"TOML tables", [] { return bool(tomlTablesRegression()); }},
        {"Match log names", [] { return bool(matchLogRegression()); }},
        {"gold block trace", [] { return bool(goldTraceTest()); }},
        {"creature observation ids", [] { return bool(creatureIdTest()); }},
        {"diagnostic modes", [] { return bool(diagnosticModesTest()); }},
        {"spell and prisoner rules", [] { return bool(spellPrisonerRulesTest()); }},
        {"research, hero combat and Guard Room entries", [] { return bool(researchAndDefenceEntriesTest()); }},
        {"stabilization entries of Test 24", [] { return bool(stabilizationEntriesTest()); }},
        {"prisoner conversion and healing entries", [] { return bool(prisonerPolicyEntriesTest()); }},
        {"elite creature entries", [] { return bool(eliteEntriesTest()); }},
        {"scheduler and Imp logistics entries", [] { return bool(schedulerEntriesTest()); }},
        {"prepared ground entries", [] { return bool(preparedGroundEntriesTest()); }},
        {"hard strategy entries", [] { return bool(hardStrategyEntriesTest()); }},
        {"army force and narrow room entries", [] { return bool(armyForceAndNarrowRoomEntriesTest()); }},
        {"lobby and AAO profiles", [] { return bool(lobbyProfilesTest()); }},
        {"lobby colours and teams", [] { return lobbyteamstest::run() == 0; }},
        {"memory file", [] { return memoryfiletest::run() == 0; }},
        {"Strategy Inspector", [] { return strategypaneltest::run() == 0; }},
#if defined(AAO_INTERNAL_INSTRUMENTATION)
        AAO_INTERNAL_INSTRUMENTATION_TEST_GROUPS
#endif
        {"game window size", [] { return bool(windowSizeTest()); }},
        {"Cheats and Sandbox", [] { return bool(cheatsTest()); }},
    };
    if (argc == 4 && std::wstring_view(argv[1]) == L"--standard-view") return standardView(argv[2], argv[3]);
    if (argc == 2 && std::wstring_view(argv[1]) == L"--native-foundation") {
        bool passed = true;
        for (const auto &group : groups) {
            const bool ok = group.run();
            std::printf("%s: %s\n", group.name, ok ? "passed" : "failed");
            passed &= ok;
        }
        return passed ? 0 : 2;
    }
    if (argc != 8) return 2;
    // The transport fixture runs the groups first; a failing one is named on stderr.
    for (const auto &group : groups)
        if (!group.run()) {
            std::fprintf(stderr, "regression group failed: %s\n", group.name);
            return 2;
        }
    const std::filesystem::path path = argv[1];
    const std::filesystem::path archive = argv[2];
    const std::filesystem::path fallback = argv[3];
    const std::wstring id = argv[4];
    const auto limit = std::wcstoull(argv[5], nullptr, 10);
    const auto records = std::wcstoul(argv[6], nullptr, 10);
    const std::wstring mode = argv[7];
    std::string session;
    for (wchar_t character : id) {
        if (character > 127) return 2;
        session.push_back(static_cast<char>(character));
    }

    if (mode.starts_with(L"match")) {
        // Match logs: `path` is the session directory, `limit` the match logs retained and `records` the
        // number of map loads. Each load writes its records to the session log and to its own match log.
        aao::SessionLog own;
        if (!own.openSession(path, aao::sessionLogFileName(id, "test"))) return 3;
        const std::string context = " session=" + session + " version=test match=0";
        if (!own.append("event=SESSION_BEGIN" + context + " log_route=session\n", true)) return 4;
        const auto matches = path / L"matches";
        aao::SessionLog invalid;
        if (invalid.openMatch(matches, aao::matchLogFileName(id, 0, "test"))) return 11;
        for (unsigned load = 1; load <= records; ++load) {
            aao::SessionLog matchLog;
            const auto name = aao::matchLogFileName(id, load, "test");
            if (!matchLog.openMatch(matches, name)) return 9;
            const auto pruned = aao::pruneMatchLogs(matches, name, unsigned(limit));
            std::printf("load=%u found=%u removed=%u active=%u\n", load, pruned.found, pruned.removed, pruned.active);
            std::fflush(stdout);
            // Names are unique: the same map load name is never opened twice.
            aao::SessionLog duplicate;
            if (duplicate.openMatch(matches, name)) return 10;
            const std::string fields = context + " map_load=" + std::to_string(load);
            const auto both = [&](const std::string &row, bool flush) {
                return own.append(row, flush) && matchLog.append(row, flush);
            };
            if (!both("event=MATCH_LOG_BEGIN" + fields + "\n", true)) return 5;
            if (mode == L"match_wait" && load == 1) {
                std::puts("ready");
                std::fflush(stdout);
                if (std::getchar() == EOF) return 7;
            }
            if (!both("event=MATCH_SLOT" + fields + " keeper=4\n", false) ||
                !both("event=MATCH_LOG_END" + fields + "\n", true)) return 5;
            matchLog.close();
            if (!own.append("event=SAMPLE" + context + " after_load=" + std::to_string(load) + "\n")) return 5;
        }
        return own.append("event=SESSION_END" + context + "\n", true) ? 0 : 6;
    }

    if (mode.starts_with(L"session")) {
        // Per-session logs: `path` is the session directory, `limit` the number of logs retained.
        aao::SessionLog own;
        const auto name = aao::sessionLogFileName(id, "test");
        if (!aao::sessionLogName(name) || !own.openSession(path, name)) return 3;
        const auto pruned = aao::pruneSessionLogs(path, name, unsigned(limit));
        const std::string context = " session=" + session + " version=test match=0";
        if (!own.append("event=SESSION_BEGIN" + context + " log_route=session\n", true)) return 4;
        std::printf("found=%u removed=%u active=%u\n", pruned.found, pruned.removed, pruned.active);
        std::fflush(stdout);
        if (mode == L"session_wait") {
            std::puts("ready");
            std::fflush(stdout);
            if (std::getchar() == EOF) return 7;
        }
        if (mode == L"session_abort") TerminateProcess(GetCurrentProcess(), 17);
        for (unsigned i = 0; i < records; ++i)
            if (!own.append("event=SAMPLE" + context + " seq=" + std::to_string(i) + "\n")) return 5;
        return own.append("event=SESSION_END" + context + "\n", true) ? 0 : 6;
    }

    aao::SessionLog log;
    const bool shared = log.openShared(path, archive, id.c_str(), limit);
    if (!shared && !log.openLocal(fallback)) return 3;
    const std::string context = " session=" + session + " version=test match=0";
    if (!log.append("event=SESSION_BEGIN" + context + (shared ? " log_route=shared\n" : " log_route=fallback\n"),
                    true)) return 4;
    if (mode == L"wait") {
        std::puts("ready");
        std::fflush(stdout);
        if (std::getchar() == EOF) return 7;
    }
    if (mode == L"abort") TerminateProcess(GetCurrentProcess(), 17);
    if (mode == L"probe" && (!shared || !probeContention(log, path))) return 8;
    if ((mode == L"bench" || mode == L"bench_off") && records) {
        measure(log, records, mode == L"bench", context);
        return log.append("event=SESSION_END" + context + "\n", true) ? 0 : 6;
    }
    for (unsigned i = 0; i < records; ++i) {
        const auto row = "event=SAMPLE" + context + " seq=" + std::to_string(i) + "\n";
        // The lossless test fixture retries. The live telemetry caller reports loss.
        const auto start = GetTickCount64();
        while (!log.append(row)) {
            if (GetTickCount64() - start >= 1000) return 5;
            Sleep(1);
        }
    }
    return log.append("event=SESSION_END" + context + "\n", true) ? 0 : 6;
}

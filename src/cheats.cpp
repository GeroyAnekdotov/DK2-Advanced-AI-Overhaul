// Created and maintained by GeroyAnekdotov.
// Copyright (c) 2026 GeroyAnekdotov.
// Cheats & Sandbox (0.9.2): the original DK2 cheats on request (src/cheats.h).
//
// Contract. A cheat is applied only by the original CDefaultPlayerInterface::applyCheatCode (0040A760) on the local
// player interface, the call the original makes when a code is typed after Ctrl+Alt+C, followed by the original's
// confirmation sound. That function submits the cheat's synchronized player action, and the world's own action
// handlers apply it on a later tick; nothing here writes gold, mana, map tiles, creatures or player records. What this
// module adds is when the call is made (a hotkey, a launcher request, the start of a match), the admission of
// src/cheats.h (single player, a human local keeper, no replay), an on-screen line, and a CHEAT record that measures
// the outcome (it reads the player's state before the call and a few game ticks later). No AI module includes this
// file, and the AAO keepers' configuration is never read or changed here.
#include "cheats.h"
#include "cheats_runtime.h"
#include "ai_diagnostics.h"
#include "diagnostic_scene_objects.h"

#include <cstddef>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <iterator>
#include <Windows.h>
#include <sddl.h>
#include <dk2/CDefaultPlayerInterface.h>
#include <dk2/CWorld.h>
#include <dk2/entities/CCreature.h>
#include <dk2/entities/CPlayer.h>
#include <dk2/network/MyChatMessage.h>
#include <dk2/resources/MyResources.h>
#include <dk2/sound/CSoundSystem.h>
#include <dk2/world/map/MyMapElement.h>
#include <dk2_functions.h>
#include <dk2_globals.h>

namespace {
    namespace c = aao::cheats;

    enum class Source { Hotkey, Launcher, MatchStart };
    const char *sourceName(Source source) {
        return source == Source::Hotkey ? "hotkey" : source == Source::Launcher ? "launcher" : "match_start";
    }

    struct Request {
        c::Cheat cheat = c::Cheat::Count;
        Source source = Source::Hotkey;
    };

    // The player state a cheat can change, read before the call and after it.
    struct Snapshot {
        int money = 0, mana = 0, maxMana = 0;
        int rooms = 0, roomTypes = 0, doors = 0, doorTypes = 0, traps = 0, trapTypes = 0, spells = 0, spellTypes = 0;
        int creatures = 0, maxLevel = 0;
        int revealed = 0, tiles = 0;
        int status = 0;
    };

    struct Pending {
        bool active = false;
        Request request;
        unsigned issuedTick = 0;
        unsigned player = 0;
        Snapshot before;
    };

    // Ticks after the call when the outcome is read: the action is queued on the call's tick and handled on a later
    // one (the queue of a local game is processed every tick).
    constexpr unsigned outcomeDelay = 3;
    constexpr int readyLevel = 10; // the level "feel the power" gives (GameActionHandler_N4E)
    constexpr unsigned confirmationSound = 0x133; // onWmChar 0040A6F3: a recognised code
    constexpr uintptr_t soundBankRva = 0x2ACA14;  // DAT_006ACA14, the bank onWmChar passes with it

    c::Config config;
    bool configured = false;
    HANDLE mailslot = INVALID_HANDLE_VALUE;
    DWORD mailslotError = 0;
    c::Keyboard keyboard;

    SRWLOCK lock = SRWLOCK_INIT;
    Request queue[16];
    unsigned queued = 0;

    bool inMatch = false;
    bool startPending = false;
    unsigned lastIssueTick = ~0u;
    Pending pending;

    void ensureConfigured() {
        if (configured) return;
        configured = true;
        const auto variable = [](const wchar_t *name) {
            wchar_t value[256]{};
            const DWORD length = GetEnvironmentVariableW(name, value, DWORD(std::size(value)));
            std::string text;
            if (length && length < std::size(value))
                for (const wchar_t *p = value; *p; ++p) text += *p < 128 ? char(*p) : '?';
            return text;
        };
        config = c::parseConfig(variable(L"DK2_AAO_CHEATS"), variable(L"DK2_AAO_CHEAT_START"),
                                variable(L"DK2_AAO_CHEAT_KEYS"));
        if (!config.enabled) return;
        // The launcher's requests. A second game started with cheats finds the name taken and takes no requests.
        SECURITY_ATTRIBUTES security{sizeof(security)};
        const bool described = ConvertStringSecurityDescriptorToSecurityDescriptorW(
            c::mailslotSecurity, SDDL_REVISION_1, &security.lpSecurityDescriptor, nullptr);
        mailslot = CreateMailslotW(c::mailslotName, DWORD(c::messageLimit), 0, described ? &security : nullptr);
        if (mailslot == INVALID_HANDLE_VALUE) mailslotError = GetLastError();
        if (described) LocalFree(security.lpSecurityDescriptor);
    }

    void enqueue(c::Cheat cheat, Source source) {
        if (cheat == c::Cheat::Count) return;
        AcquireSRWLockExclusive(&lock);
        if (queued < std::size(queue)) queue[queued++] = {cheat, source};
        ReleaseSRWLockExclusive(&lock);
    }

    bool dequeue(Request &request) {
        AcquireSRWLockExclusive(&lock);
        const bool any = queued != 0;
        if (any) {
            request = queue[0];
            std::memmove(queue, queue + 1, sizeof(Request) * --queued);
        }
        ReleaseSRWLockExclusive(&lock);
        return any;
    }

    void emitRefusal(const Request &request, c::Refusal refusal, unsigned player);

    // The launcher's messages waiting in the mailslot; each well-formed one is a request. Outside a match (keep false)
    // a request is refused and recorded, never carried into the next match.
    void readMailslot(bool keep) {
        if (mailslot == INVALID_HANDLE_VALUE) return;
        for (int guard = 0; guard < 32; ++guard) {
            DWORD next = 0, waiting = 0;
            if (!GetMailslotInfo(mailslot, nullptr, &next, &waiting, nullptr) || next == MAILSLOT_NO_MESSAGE) return;
            char buffer[c::messageLimit + 1]{};
            DWORD read = 0;
            if (next > c::messageLimit) {
                // Too long to be a request: read and dropped.
                char discard[512];
                ReadFile(mailslot, discard, sizeof(discard), &read, nullptr);
                continue;
            }
            if (!ReadFile(mailslot, buffer, c::messageLimit, &read, nullptr)) return;
            const c::Cheat cheat = c::parseMessage(std::string_view(buffer, read));
            if (keep) enqueue(cheat, Source::Launcher);
            else if (cheat != c::Cheat::Count) emitRefusal({cheat, Source::Launcher}, c::Refusal::NoMatch, 0);
        }
    }

    bool gameInFront() {
        DWORD process = 0;
        const HWND window = GetForegroundWindow();
        return window && GetWindowThreadProcessId(window, &process) && process == GetCurrentProcessId();
    }

    const dk2::CPlayer *localPlayer() {
        auto &world = dk2::CWorld_instance;
        const auto *player = aao::sceneObject<dk2::CPlayer>(world.v_getMEPlayerTagId());
        return player && player->plist == &world.playerList ? player : nullptr;
    }

    // Records of 9 bytes: the type, then its state (int, unaligned); state 3 is available (CPlayer::sub_4BAAD0).
    void countAvailable(int pointer, int records, int &available, int &total) {
        available = total = 0;
        if (!pointer || records <= 0 || records > 256) return;
        const auto *record = reinterpret_cast<const uint8_t *>(uintptr_t(pointer));
        for (int i = 0; i < records; ++i) {
            int state = 0;
            std::memcpy(&state, record + 9 * i + 1, sizeof(state));
            ++total;
            available += state == 3;
        }
    }

    Snapshot snapshot(const dk2::CPlayer &player) {
        Snapshot s;
        s.money = player.money;
        s.mana = player.mana;
        s.maxMana = player.maxMana;
        countAvailable(player.roomInfos, player.roomInfos_count, s.rooms, s.roomTypes);
        countAvailable(player.doorInfos, player.doorInfos_count, s.doors, s.doorTypes);
        countAvailable(player.trapInfos, player.trapInfos_count, s.traps, s.trapTypes);
        countAvailable(player.keeperSpellInfos, player.keeperSpellInfos_count, s.spells, s.spellTypes);
        aao::SceneTags visited;
        for (unsigned tag = player.ownedCreature_first; tag;) {
            const auto *creature = aao::sceneObject<dk2::CCreature>(tag, visited);
            if (!creature || creature->f24_playerId != player.f0_tagId) break;
            ++s.creatures;
            s.maxLevel += creature->level >= readyLevel;
            tag = creature->fC_playerNodeY;
        }
        const auto &map = dk2::CWorld_instance.cmap;
        if (map.opened && map.mapElements && map.width > 0 && map.width <= 256 && map.height > 0 && map.height <= 256) {
            s.tiles = map.width * map.height;
            // The local player's "revealed" bit of a tile (docs/NATIVE_ENGINE_RESEARCH.md, map knowledge).
            for (int i = 0; i < s.tiles; ++i) s.revealed += (map.mapElements[i]._playerIdFFF & 0x2000) != 0;
        }
        s.status = player.status;
        return s;
    }

    // Mirrors CDefaultPlayerInterface_chatCallback, as the Observer indicator does: a local history line for 15
    // seconds, never sent over the network.
    void showLine(dk2::CDefaultPlayerInterface &ui, const wchar_t *text) {
        dk2::MyChatMessage *history = ui.chatHistory;
        for (int i = 0; i < 2; ++i) std::memcpy(&history[i], &history[i + 1], sizeof(dk2::MyChatMessage));
        constexpr size_t capacity = (sizeof(dk2::MyChatMessage) - offsetof(dk2::MyChatMessage, sendTarget)) / sizeof(wchar_t);
        auto *line = reinterpret_cast<wchar_t *>(&history[2].sendTarget);
        std::memset(line, 0, capacity * sizeof(wchar_t));
        wcsncpy_s(line, capacity, text, _TRUNCATE);
        history[2].expireTime = int(dk2::getTimeMs() + 15000);
        ui.chatUpdated = 1;
    }

    std::wstring wide(const char *text) {
        std::wstring result;
        for (; *text; ++text) result += wchar_t(uint8_t(*text));
        return result;
    }

    unsigned currentTick() { return dk2::CWorld_instance.getGameTick(); }

    void emitRefusal(const Request &request, c::Refusal refusal, unsigned player) {
        char fields[256];
        std::snprintf(fields, sizeof(fields), "reason=REFUSED cheat=%s source=%s refusal=%s play_mode=%d",
            c::table[unsigned(request.cheat)].key, sourceName(request.source),
            c::refusalName(refusal), int(dk2::MyResources_instance.gameCfg.useFe_playMode));
        aao::emitCheatEvent(player, currentTick(), fields);
    }

    c::Situation situation() {
        const auto &game = dk2::MyResources_instance.gameCfg;
        const auto *player = localPlayer();
        c::Situation s;
        s.enabled = config.enabled;
        s.match = inMatch;
        s.playMode = int(game.useFe_playMode);
        s.replay = dk2::MyResources_instance.packetRecord.state == 2;
        s.localPlayer = player != nullptr;
        s.localComputer = player && player->computerPlayerOn;
        return s;
    }

    void issue(dk2::CDefaultPlayerInterface &ui, const Request &request) {
        const c::Refusal refusal = c::admit(situation());
        const auto *player = localPlayer();
        const unsigned tag = player ? player->f0_tagId : 0;
        if (refusal != c::Refusal::None) {
            emitRefusal(request, refusal, tag);
            wchar_t text[128];
            std::swprintf(text, std::size(text), L"AAO cheat refused: %ls (%ls)",
                wide(c::table[unsigned(request.cheat)].key).c_str(), wide(c::refusalName(refusal)).c_str());
            if (refusal != c::Refusal::NoMatch) showLine(ui, text);
            return;
        }
        const unsigned index = unsigned(request.cheat);
        pending.active = true;
        pending.request = request;
        pending.issuedTick = currentTick();
        pending.player = tag;
        pending.before = snapshot(*player);
        lastIssueTick = pending.issuedTick;
        // The original call, with its index of the code table; it submits the action(s) of src/cheats.h.
        ui.applyCheatCode(BOOL(index));
        if (dk2::CSoundSystem *sound = dk2::g_MySound_ptr) {
            const int bank = *reinterpret_cast<const int *>(
                reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr)) + soundBankRva);
            sound->v_fun_567810(0, bank, int(confirmationSound));
        }
        wchar_t text[128];
        std::swprintf(text, std::size(text), L"AAO cheat: %ls", wide(c::table[index].code).c_str());
        showLine(ui, text);
        char actions[24];
        if (c::table[index].actions[1])
            std::snprintf(actions, sizeof(actions), "0x%X+0x%X", c::table[index].actions[0], c::table[index].actions[1]);
        else
            std::snprintf(actions, sizeof(actions), "0x%X", c::table[index].actions[0]);
        char fields[256];
        std::snprintf(fields, sizeof(fields),
            "reason=ISSUED cheat=%s source=%s native_index=%u actions=%s play_mode=%d",
            c::table[index].key, sourceName(request.source), index, actions,
            int(dk2::MyResources_instance.gameCfg.useFe_playMode));
        aao::emitCheatEvent(tag, pending.issuedTick, fields);
    }

    // The outcome, read from the player's state: what the cheat's native handler changed.
    void reportOutcome(bool matchEnded) {
        if (!pending.active) return;
        const auto *player = matchEnded ? nullptr : aao::sceneObject<dk2::CPlayer>(pending.player);
        const unsigned index = unsigned(pending.request.cheat);
        char fields[768];
        if (!player) {
            std::snprintf(fields, sizeof(fields), "reason=OUTCOME_NOT_OBSERVED cheat=%s source=%s issued_tick=%u",
                c::table[index].key, sourceName(pending.request.source), pending.issuedTick);
        } else {
            const Snapshot &b = pending.before;
            const Snapshot a = snapshot(*player);
            bool changed = false;
            switch (pending.request.cheat) {
                case c::Cheat::Gold: changed = a.money != b.money; break;
                case c::Cheat::Mana: changed = a.mana != b.mana; break;
                case c::Cheat::Reveal: changed = a.revealed != b.revealed; break;
                case c::Cheat::Level: changed = a.maxLevel != b.maxLevel; break;
                case c::Cheat::Rooms: changed = a.rooms != b.rooms; break;
                case c::Cheat::TrapsDoors: changed = a.traps != b.traps || a.doors != b.doors; break;
                case c::Cheat::Spells: changed = a.spells != b.spells; break;
                case c::Cheat::Win: changed = a.status != b.status; break;
                default: break;
            }
            std::snprintf(fields, sizeof(fields),
                "reason=OUTCOME cheat=%s source=%s issued_tick=%u effect=%s money=%d->%d mana=%d->%d max_mana=%d "
                "rooms_available=%d->%d/%d doors_available=%d->%d/%d traps_available=%d->%d/%d "
                "spells_available=%d->%d/%d creatures=%d->%d level10=%d->%d revealed_tiles=%d->%d/%d status=%d->%d",
                c::table[index].key, sourceName(pending.request.source), pending.issuedTick,
                changed ? "changed" : "unchanged", b.money, a.money, b.mana, a.mana, a.maxMana, b.rooms, a.rooms,
                a.roomTypes, b.doors, a.doors, a.doorTypes, b.traps, a.traps, a.trapTypes, b.spells, a.spells,
                a.spellTypes, b.creatures, a.creatures, b.maxLevel, a.maxLevel, b.revealed, a.revealed, a.tiles,
                b.status, a.status);
        }
        aao::emitCheatEvent(pending.player, currentTick(), fields);
        pending = {};
    }
}

void aao::cheatsWorldReloaded() {
    if (!inMatch) return;
    reportOutcome(true);
    startPending = false;
    lastIssueTick = ~0u;
    keyboard.reset();
    AcquireSRWLockExclusive(&lock);
    queued = 0;
    ReleaseSRWLockExclusive(&lock);
    aao::emitCheatEvent(0, currentTick(), "reason=WORLD_RELOADED pending_requests_dropped=1");
}

bool aao::cheatKeyboard(unsigned dik, bool pressed) {
    ensureConfigured();
    if (!config.enabled || dik > 0xFF) return false;
    const auto result = keyboard.event(config, uint8_t(dik), pressed, inMatch && gameInFront());
    if (result.cheat != c::Cheat::Count) enqueue(result.cheat, Source::Hotkey);
    return result.swallow;
}

void aao::beginCheatMatch(bool loadedFromSave) {
    ensureConfigured();
    if (!config.enabled) return;
    // Requests made outside a match (in the menus) are not carried into it.
    AcquireSRWLockExclusive(&lock);
    queued = 0;
    ReleaseSRWLockExclusive(&lock);
    readMailslot(false);
    keyboard.reset();
    pending = {};
    lastIssueTick = ~0u;
    inMatch = true;
    startPending = !loadedFromSave;
    char fields[384];
    std::snprintf(fields, sizeof(fields),
        "reason=MATCH_BEGIN enabled=1 start=%s keys=%s modifiers=%s launcher_requests=%s mailslot_error=%lu "
        "loaded_from_save=%u play_mode=%d configuration_problem=%s",
        c::startText(config.atStart).c_str(), c::keysText(config.key).c_str(), c::modifierName,
        mailslot != INVALID_HANDLE_VALUE ? "on" : "off", mailslotError, unsigned(loadedFromSave),
        int(dk2::MyResources_instance.gameCfg.useFe_playMode), config.problem.empty() ? "-" : config.problem.c_str());
    aao::emitCheatEvent(0, currentTick(), fields);
}

void aao::endCheatMatch() {
    if (!inMatch) return;
    reportOutcome(true);
    inMatch = false;
    startPending = false;
    AcquireSRWLockExclusive(&lock);
    queued = 0;
    ReleaseSRWLockExclusive(&lock);
}

void aao::tickCheats(dk2::CDefaultPlayerInterface &ui) {
    if (!inMatch || !config.enabled) return;
    readMailslot(true);
    const unsigned tick = currentTick();
    if (pending.active && tick >= pending.issuedTick + outcomeDelay) reportOutcome(false);
    if (startPending && localPlayer()) {
        // The start cheats, once, when the local player exists; the order opens the rooms, traps, doors and spells
        // before the map, the creatures and the resources.
        startPending = false;
        for (const c::Cheat cheat : {c::Cheat::Rooms, c::Cheat::TrapsDoors, c::Cheat::Spells, c::Cheat::Reveal,
                                     c::Cheat::Level, c::Cheat::Mana, c::Cheat::Gold})
            if (config.atStart[unsigned(cheat)]) enqueue(cheat, Source::MatchStart);
    }
    // One cheat per game tick, and the next only once the previous outcome is recorded.
    if (pending.active || tick == lastIssueTick) return;
    Request request;
    if (dequeue(request)) issue(ui, request);
}

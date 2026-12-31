// Created and maintained by GeroyAnekdotov.
// Copyright (c) 2026 GeroyAnekdotov.
// Replacements of engine functions by their guarded forms (engine_guards.h). For every match and every player.

#include "engine_guards.h"

#include <dk2/CState.h>
#include <dk2/CWorld.h>
#include <dk2/entities/CCreature.h>
#include <dk2/entities/CRoom.h>
#include <dk2/entities/data/MyCreatureDataObj.h>
#include <dk2/entities/CPlayer.h>
#include <dk2/entities/player/MyTaskStack.h>
#include <dk2/world/map/MyMapElement.h>
#include <dk2/entities/CObject.h>
#include <dk2_functions.h>
#include <dk2_globals.h>

#include <cstdio>
#include <cstring>
#include <vector>

// 00508200. The list may be missing: `this` is what the caller read from the player.
int dk2::MyTaskStack::fun_508200(uint8_t list, uint16_t *tile, uint16_t *answer) {
    // Kept from the optimizer, which may take `this` for never null.
    const uint8_t *const volatile tasks = reinterpret_cast<const uint8_t *>(this);
    return aao::guards::taskOfTile(tasks, list, tile, answer);
}

// 00507E40. The list may be missing, as above.
int dk2::MyTaskStack::getTaskByListHeadIdx(uint8_t list, char *answer) {
    const uint8_t *const volatile tasks = reinterpret_cast<const uint8_t *>(this);
    return aao::guards::firstTask(tasks, list, reinterpret_cast<uint8_t *>(answer));
}

// 00507BB0. The list may be missing, as above.
int dk2::MyTaskStack::fun_507BB0(char list, uint16_t *tile, uint16_t *answer) {
    uint8_t *const volatile tasks = reinterpret_cast<uint8_t *>(this);
    return aao::guards::addTask(tasks, uint8_t(list), tile, answer,
        [this](uint8_t from, uint16_t *at) { this->sub_507EF0(from, at); });
}

namespace {
    // Data of the executable that Flame has no name for; it lies at its own addresses.
    template <typename T> T &data(uint32_t address) { return *reinterpret_cast<T *>(uintptr_t(address)); }

    int searchWay(int goal, int start, int *way, bool turned) {
        static std::vector<int32_t> list;
        const int32_t count = data<int32_t>(0x006ECA00);
        if (list.size() < size_t(count) + 2) list.resize(size_t(count) + 2);
        const aao::guards::Navigation nav{count, data<const uint8_t *>(0x006ECA0C), data<const int16_t *>(0x006ECA10),
            data<uint8_t *>(0x006ECA14), data<int32_t *>(0x006ECA18), data<int32_t *>(0x006ECA1C), &data<uint8_t>(0x006A11E8),
            &data<const int32_t>(0x006E86F0), data<int32_t>(0x006ECA4C), data<const int32_t *>(0x006E5474),
            &data<const uint32_t>(0x0066DA28), data<int32_t>(0x006E5B00), data<int32_t>(0x006E5B04)};
        const auto step = data<int(__cdecl *)(int, int)>(0x006A11D0);
        return aao::guards::findWay(nav, goal, start, way, list.data(),
            [&](int from, int to) { return turned ? step(to, from) : step(from, to); });
    }

    struct Leaving {
        dk2::CState &state;
        dk2::MyMapElement *tile() const { return state.world->v_getMapElem_2(&state.creature->f16_pos); }
        bool ownPortal(dk2::MyMapElement *tile) const { return tile->sub_4539B0(3, state.creature->f24_playerId, 0) != 0; }
        uint32_t stateFlags() const { return state.creature->stateFlags; }
        const uint8_t *roomOf(dk2::MyMapElement *tile) const { return reinterpret_cast<const uint8_t *>(tile->getRoom()); }
        int32_t positionY() const { return state.creature->f16_pos.y; }
        bool walk(int32_t x, int32_t y) const {
            dk2::Vec3i point{x, y, 0};
            return state.gotoLoc(&point, 0xC4, 0x6E) != 0;
        }
    };

    struct Torture {
        dk2::CState &state;
        dk2::CCreature &creature() const { return *state.creature; }
        const uint8_t *kind() const { return reinterpret_cast<const uint8_t *>(creature().creatureData); }
        template <typename T> T kindAt(uint32_t offset) const { return *reinterpret_cast<const T *>(kind() + offset); }
        uint8_t wait() const { return uint8_t(state.fAC); }
        void setWait(uint8_t ticks) const { state.fAC = char(ticks); }
        dk2::MyMapElement *tile() const { return state.world->v_getMapElem_2(&creature().f16_pos); }
        uint16_t interval() const { return data<uint16_t>(0x006F2590); }
        uint16_t duration() const { return creature().torturedDuration; }
        void setDuration(uint16_t ticks) const { creature().torturedDuration = ticks; }
        void damage() const { creature().processTakeDamage(kindAt<int16_t>(0x79F), creature().f24_playerId, 0); }
        const uint8_t *home() const { return reinterpret_cast<const uint8_t *>(dk2::sceneObjects[creature().roomId]); }
        uint16_t owner() const { return creature().f24_playerId; }
        void calm() const { state.fun_478B80(5, kindAt<int16_t>(0x7A1), 8); }
        bool hasRoom(const dk2::MyMapElement *tile) const { return (reinterpret_cast<const uint16_t *>(tile)[1] & 0xFFF) != 0; }
        const uint8_t *roomOf(dk2::MyMapElement *tile) const { return reinterpret_cast<const uint8_t *>(tile->getRoom()); }
        bool noHealth() const { return creature().v_f28_hasNoHealth() != 0; }
        void died(const uint8_t *room) const { // 004F2370, a function on the room without a class in Flame
            reinterpret_cast<void *(__thiscall *)(const uint8_t *, dk2::CCreature *)>(uintptr_t(0x004F2370))(room, &creature());
        }
        int32_t enough() const {
            const int32_t ticks = kindAt<int32_t>(0x76C);
            const uint8_t level = creature().level;
            if (level == 1) return ticks;
            const int16_t percent = *reinterpret_cast<const int16_t *>(data<const uint8_t *>(0x006E4154) + level * 2 + 0x27F);
            return int32_t(uint32_t(percent) * uint32_t(ticks)) / 100;
        }
        uint32_t draw() const {
            return dk2::randomInt(100, reinterpret_cast<uint32_t *>(reinterpret_cast<uint8_t *>(state.world) + 0x15A0),
                reinterpret_cast<const char *>(uintptr_t(0x00699E88)), 0x326);
        }
        uint32_t deathPercent() const { return data<uint8_t>(0x006F29ED); }
        void kill() const { creature().v_f20_setHealth0(); }
        void convert(const uint8_t *room) const {
            reinterpret_cast<dk2::CRoom *>(const_cast<uint8_t *>(room))->sub_4F2800(&creature());
        }
    };
}

namespace aao { void reportError(const char *text); } // ai_diagnostics.h

namespace {
    template <typename Call> Call virtualOf(void *object, uint32_t offset) { return (*reinterpret_cast<Call **>(object))[offset / 4]; }

    struct Capture {
        static dk2::CWorld *world() { return dk2::g_CWorld_ptr; }
        uint8_t *thing(uint16_t tag) const { return reinterpret_cast<uint8_t *>(dk2::sceneObjects[tag]); }
        uint8_t *tile(uint8_t x, uint8_t y) const {
            const auto &map = world()->cmap;
            return reinterpret_cast<uint8_t *>(map.mapElements) + (map.width * y + x) * 16;
        }
        const uint8_t *kindOf(const uint8_t *room) const {
            const uint8_t *kind;
            std::memcpy(&kind, room + 0x19, sizeof(kind));
            return kind;
        }
        void leaveOwner(uint8_t *room) const { reinterpret_cast<dk2::CRoom *>(room)->sub_4E3E30(); }
        uint32_t sound(uint32_t handle, uint32_t kind, uint32_t what) const {
            using Call = uint32_t(__thiscall *)(void *, uint32_t, uint32_t, uint32_t);
            return virtualOf<Call>(dk2::g_MySound_ptr, 0x24)(dk2::g_MySound_ptr, handle, kind, what);
        }
        void setTileOwner(uint8_t *tile, uint32_t owner) const { reinterpret_cast<dk2::MyMapElement *>(tile)->fun_4559D0(int16_t(owner)); }
        uint16_t worldWord() const {
            using Call = uint32_t(__thiscall *)(void *);
            return uint16_t(virtualOf<Call>(world(), 0x264)(world()));
        }
        void tileOfMine(uint8_t *tile) const { reinterpret_cast<dk2::MyMapElement *>(tile)->sub_454B80(); }
        void tileChanged(uint8_t *tile) const { reinterpret_cast<dk2::MyMapElement *>(tile)->sub_455030(); }
        void mapTile(uint8_t x, uint8_t y) const { world()->cmap.sub_451C60(x, y); }
        void tileEvent(uint32_t owner, uint8_t x, uint8_t y) const {
            using Call = void(__thiscall *)(void *, int, uint32_t, const int32_t *, uint16_t *, uint32_t *);
            const int32_t where[3] = {(int32_t(x) << 12) + 0x800, (int32_t(y) << 12) + 0x800, 0};
            uint16_t none = 0;
            uint32_t spare = 0; // the original hands over a place of its frame that it never writes
            virtualOf<Call>(world(), 0x38C)(world(), 8, owner, where, &none, &spare);
        }
        void handOver(uint8_t *piece, uint32_t owner) const {
            using Call = void(__thiscall *)(void *, uint32_t);
            virtualOf<Call>(piece, 0x24)(piece, owner);
        }
        void takeOut(uint8_t *room, uint8_t *piece) const {
            reinterpret_cast<dk2::CRoom *>(room)->unlinkObject(reinterpret_cast<dk2::CObject *>(piece));
        }
        void file(uint8_t *room, uint8_t *thing) const {
            reinterpret_cast<dk2::CRoom *>(room)->fun_4E6220(int(reinterpret_cast<intptr_t>(thing)));
        }
        void kindCaptured(uint8_t kind, uint8_t *room) const { // the table of the room types, 41 bytes each
            using Call = void(__thiscall *)(void *);
            Call call;
            std::memcpy(&call, reinterpret_cast<const uint8_t *>(uintptr_t(0x006A1E9F)) + kind * 41u + 0xD, sizeof(call));
            if (call) call(room);
        }
        void message(uint32_t code, uint32_t player, uint32_t kind, uint32_t room) const {
            world()->playerMessageQueue.fun_4C4600(int(code), uint16_t(player), int(kind), int(room), 1);
        }
        void roomTile(uint8_t x, uint8_t y) const { world()->rooms.fun_4EDC10(x, y); }
        uint16_t neutral() const { return dk2::g_neutralPlayerId; }
        // A list that would have held the original for ever: said in every diagnostic mode, a few times.
        void repaired(const uint8_t *room, uint16_t piece, int how) const {
            static unsigned said = 0;
            if (said >= 16) return;
            ++said;
            char text[200];
            const uint8_t *const thing = this->thing(piece);
            std::snprintf(text, sizeof(text), "ROOM_CAPTURE_REPAIRED room=%u room_type=%u new_owner=%u piece=%u piece_type=%u "
                "piece_owner=%u how=%s", unsigned(aao::guards::word16(room, 4)), unsigned(room[0x18]),
                unsigned(aao::guards::word16(room, 0x1D)), unsigned(piece), thing ? unsigned(thing[0x12C]) : 0u,
                thing ? unsigned(aao::guards::word16(thing, 0x28)) : 0u, how == 0 ? "taken_out" : how == 1 ? "moved_on" : "cut");
            aao::reportError(text);
        }
    };
}

// 004E5650. Nobody reads the answer.
char dk2::CRoom::sub_4E5650(uint16_t owner) {
    Capture engine;
    aao::guards::captureRoom(engine, reinterpret_cast<uint8_t *>(this), owner);
    return 0;
}

// 00507A30, called when a world begins and when the game starts.
int dk2::resetSceneObjectCount() {
    static bool counted = false;
    int32_t left = sceneObjectsLeft;
    aao::guards::countFreeTags(left, counted);
    sceneObjectsLeft = left;
    sceneObjectCount = 1; // where the search for a free tag begins
    return 1;
}

BOOL __cdecl dk2::sub_4CFFD0(int *line, int x0, int y0, int x1, int y1) {
    return aao::guards::crossing(reinterpret_cast<int32_t *>(line), x0, y0, x1, y1);
}

int __cdecl dk2::MyGlobNav_workWithTriangles1(int goal, int start, int *way) {
    return searchWay(goal, start, way, true);
}
int __cdecl dk2::MyGlobNav_workWithTriangles2(int goal, int start, int *way) {
    return searchWay(goal, start, way, false);
}

BOOL dk2::CState::leavingDungeon_195_45A000() {
    Leaving engine{*this};
    return aao::guards::leaveDungeon(engine);
}

// 0047B590 takes the state in ecx and nothing else. C++ has no name for such a free function; __fastcall is the same call, and
// the linker gives it the engine's name.
namespace aao::guards {
    int __fastcall tortureTick(dk2::CState *state) {
        Torture engine{*state};
        return sufferTorture(engine);
    }
}
#pragma comment(linker, "/ALTERNATENAME:?StateGroup_cpp_47B590@dk2@@YEHPAUCState@1@@Z=?tortureTick@guards@aao@@YIHPAUCState@dk2@@@Z")

// 004539B0. `this` may lie outside the map's table: 004F00F0 asks for the tiles two beside a room tile.
BOOL dk2::MyMapElement::sub_4539B0(char room, uint16_t player, int allies) {
    const uint8_t *const volatile tile = reinterpret_cast<const uint8_t *>(this);
    const auto &map = CWorld_instance.cmap;
    if (!aao::guards::tileInTable({map.mapElements, map.width, map.height}, tile)) return 0;
    return aao::guards::tileOfRoom(tile, uint8_t(room), player, allies,
        [player](uint16_t owner) { return static_cast<CPlayer *>(sceneObjects[owner])->isAlly(player) != 0; },
        [](uint16_t id) { return reinterpret_cast<const uint8_t *>(sceneObjects[id])[0x18]; });
}

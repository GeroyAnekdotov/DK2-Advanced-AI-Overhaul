// Created and maintained by GeroyAnekdotov.
// Copyright (c) 2026 GeroyAnekdotov.
#pragma once

// Guards of original engine code that faults on input the game itself produces. Pure rules, tested against the machine
// code by tests/native_ai_equivalence.cpp; the replacements that use them are in the Flame tree and in engine_guards.cpp.

#include <cstdint>

namespace aao::guards {

    // 005090C0 (CWorld::fun_5090C0, vtable +0x20C): does the tile under a position carry the solid bit (0x08) of the
    // map's navigation byte. The original reads the byte without testing the position: an effect whose child is spawned
    // beyond the map's edge (CEffect::fun_434E80 at 004352A6) reads outside the array and faults when that memory is not
    // there (seen on Bottleneck, row -1: access violation at 005090E4). A position outside the map is solid here,
    // like the map's own border; inside the map the answer is the original one.
    struct NavigationBytes {
        const uint8_t *bytes;
        int32_t stride;        // bytes of one row
        uint32_t width, height; // the map's size in tiles
    };

    inline uint32_t tileSolid(const NavigationBytes &map, int32_t positionX, int32_t positionY) {
        const int32_t x = positionX >> 12, y = positionY >> 12;
        if (uint32_t(x) >= map.width || uint32_t(y) >= map.height || x >= map.stride || !map.bytes) return 1;
        return (uint32_t(map.bytes[y * map.stride + x]) >> 3) & 1;
    }

    // 00508200 (MyTaskStack::fun_508200): the number of the thing a list of a keeper's tasks names for a tile (its word +0x21),
    // or no answer. The Imps' search for work (00468D10) asks the task list of the player a worker belongs to; a worker of a
    // player without one (the heroes' Dwarfs, on Onslaught) makes the original read through a null pointer: access violation at
    // 00508210. No task list holds no task: the answer is 0, as for a list without one. With a list the answer is the original's.
    //   `tasks`: 500 tasks of 0x24 bytes (+0 the tile, two words, +4 the list, +0x1F the next task, +0x21 the word), then
    //   +0x4656 the first task of each list and +0x4678 the number of tasks in it.
    inline int taskOfTile(const uint8_t *tasks, uint8_t list, const uint16_t *tile, uint16_t *answer) {
        if (!tasks) return 0;
        const auto word = [&](uint32_t at) { return uint16_t(tasks[at] | tasks[at + 1] << 8); };
        if (!word(0x4678 + list * 2u)) return 0;
        for (uint16_t task = word(0x4656 + list * 2u);;) {
            const uint32_t at = task * 0x24u;
            if (tasks[at + 4] == list && word(at) == tile[0] && word(at + 2) == tile[1]) {
                *answer = word(at + 0x21);
                return 1;
            }
            task = word(at + 0x1F);
            if (!task) return 0;
        }
    }

    // 00507E40 (MyTaskStack::getTaskByListHeadIdx): a copy of the first task of a list (0x24 bytes), or no answer. The sibling of
    // 00508200: a worker looking for something to dig (00469AF0) or to reach (0046C720) asks it without testing the list of its
    // player. The heroes and the neutral player have none (004B87B5): access violation at 00507E4A, seen on TrapTime. Both
    // callers take 0 for "nothing to do".
    inline int firstTask(const uint8_t *tasks, uint8_t list, uint8_t *answer) {
        if (!tasks) return 0;
        const auto word = [&](uint32_t at) { return uint16_t(tasks[at] | tasks[at + 1] << 8); };
        if (!word(0x4678 + list * 2u)) return 0;
        const uint32_t at = word(0x4656 + list * 2u) * 0x24u;
        for (uint32_t i = 0; i < 0x24; ++i) answer[i] = tasks[at + i];
        return 1;
    }

    // 00507BB0 (MyTaskStack::fun_507BB0): a new task of a list for a tile; its number goes to `answer`. The third function by which a
    // worker asks for its player's tasks (beside 00508200 and 00507E40), called from 27 places without a test of the list. The heroes
    // and the neutral player have none (004B87B5): access violation at 00507BBB, seen on TrapTime. No list takes no task: 0, as a
    // full one. With a list the original, step by step:
    //   - no free place (+0x4650): 0;
    //   - the list has a task for the tile already: 0, with that task's number;
    //   - a task of list 6 or 16 is not made beside one of list 1; one of list 1 takes those of the lists 6 and 16 away (`remove`,
    //     00507EF0: the list and the tile);
    //   - else the first free place becomes the first task of the list: its tile, its list, the mark +0x23, no worker (+5 to +0x1C),
    //     and the count of numbers at +0x4652 goes on (1 to 0x1F3).
    template <typename Remove> int addTask(uint8_t *tasks, uint8_t list, const uint16_t *tile, uint16_t *answer, Remove &&remove) {
        if (!tasks) return 0;
        const auto word = [&](uint32_t at) { return uint16_t(tasks[at] | tasks[at + 1] << 8); };
        const auto put = [&](uint32_t at, uint32_t value) {
            tasks[at] = uint8_t(value);
            tasks[at + 1] = uint8_t(value >> 8);
        };
        if (!word(0x4650)) return 0;
        uint16_t number = 0;
        if (taskOfTile(tasks, list, tile, &number)) {
            if (answer) *answer = number;
            return 0;
        }
        if ((list == 6 || list == 16) && taskOfTile(tasks, 1, tile, &number)) return 0;
        for (const uint8_t other : {uint8_t(6), uint8_t(16)}) {
            if (list != 1 || !taskOfTile(tasks, other, tile, &number)) continue;
            const uint32_t at = number * 0x24u;
            if (tasks[at + 0x23] && word(at + 0x21) == number) remove(tasks[at + 4], reinterpret_cast<uint16_t *>(tasks + at));
        }
        const uint32_t at = word(0x4654) * 0x24u;
        put(0x4654, word(at + 0x1F));
        for (uint32_t i = 0; i < 4; ++i) tasks[at + i] = reinterpret_cast<const uint8_t *>(tile)[i];
        tasks[at + 4] = list;
        tasks[at + 0x23] = 1;
        put(0x4652, word(0x4652) + 1u);
        if (word(0x4652) > 0x1F3) put(0x4652, 1);
        for (uint32_t i = 5; i < 0x1D; ++i) tasks[at + i] = 0;
        put(at + 0x1F, word(0x4656 + list * 2u));
        put(0x4656 + list * 2u, word(at + 0x21));
        put(0x4678 + list * 2u, word(0x4678 + list * 2u) + 1u);
        put(0x4650, word(0x4650) - 1u);
        if (answer) *answer = word(at + 0x21);
        return 1;
    }

    // 00507A30 (resetSceneObjectCount). Things have the tags 1 to 0xFFE; the search for a free one (00507850) passes 0xFFF over.
    // The count of free tags (006A4818) starts at 0xFFF all the same, one too high. Every maker of a thing asks it and makes
    // none at 0. With the last tag taken it still says 1: the next thing gets no tag and no place in the table, and its first
    // use faults (004B4A6D, 004B4C5C). Counted right, the makers' own refusal comes in time. Once in the life of the process.
    inline void countFreeTags(int32_t &left, bool &counted) {
        if (!counted) --left;
        counted = true;
    }

    // 004CFFD0: where does the line from (x0, y0) to (x1, y1) cross the segment `line` (two points; the crossing is written
    // behind them), in fixed point. The original divides 64 by 32 bits, and the processor refuses a quotient beyond 32 bits:
    // nearly parallel lines (seen on Antwerp, integer overflow at 004D0084). The original takes only a quotient within
    // -0x4000 to 0x4000, so one that does not fit is no crossing.
    inline int crossing(int32_t *line, int32_t x0, int32_t y0, int32_t x1, int32_t y1) {
        const auto scaled = [](int32_t a, int32_t b) { return int32_t((uint32_t(a) - uint32_t(b)) << 6); };
        const auto times = [](int32_t a, int32_t b) { return int32_t(uint32_t(uint64_t(int64_t(a) * b) >> 14)); };
        const int32_t alongX = scaled(line[2], line[0]), alongY = scaled(line[3], line[1]);
        const int32_t otherX = scaled(x0, x1), otherY = scaled(y0, y1);
        int32_t above = int32_t(uint32_t(times(otherY, scaled(line[0], x0))) - uint32_t(times(otherX, scaled(line[1], y0))));
        int32_t below = int32_t(uint32_t(times(alongY, otherX)) - uint32_t(times(alongX, otherY)));
        if (!below) return 0;
        if (above < 0) {
            above = int32_t(0u - uint32_t(above));
            below = int32_t(0u - uint32_t(below));
        }
        const int64_t part = int64_t(uint64_t(uint32_t(above)) << 14) / below;
        if (part < -0x4000 || part > 0x4000) return 0;
        const int32_t x = line[4] = int32_t(uint32_t(times(int32_t(part), alongX) >> 6) + uint32_t(line[0]));
        const int32_t y = line[5] = int32_t(uint32_t(times(int32_t(part), alongY) >> 6) + uint32_t(line[1]));
        const auto within = [](int32_t value, int32_t a, int32_t b) { return value >= (a < b ? a : b) && value <= (a > b ? a : b); };
        return within(x, line[0], line[2]) && within(y, line[1], line[3]) ? 1 : 0;
    }

    // 004CD000 and 004CD490: the way over the navigation's triangles from `start` to `goal`, best first. The original keeps its
    // open list in 1024 places (006EB9A0) and only writes two debug files when that is full; it goes on beyond the end, over
    // its own count of the list (006EC9B4): seen on LavaIsles, access violations at 004CD858 and 004CCFC2. Here the list has a
    // place for every triangle, and none enters it twice. While the original's list is large enough the answer, the way and
    // every mark left behind are the original's.
    struct Navigation {
        int32_t triangles;
        const uint8_t *triangle; // 16 bytes each: +0 three corners, +6 three neighbours, +0xC the ground, +0xE its passages
        const int16_t *corner;   // x and y
        uint8_t *seen;           // the number of the search that saw a triangle
        int32_t *from, *cost;    // `cost` has one place more
        uint8_t *search;         // the number of this search
        const int32_t *closed;   // triangles this search may not enter
        int32_t closedCount;
        const int32_t *open;     // by passages: may it be left
        const uint32_t *side;    // the three masks of 0066DA28
        int32_t towardsX, towardsY;
    };

    // `list`: room for triangles + 2 entries. `step`: the cost class of a step from one ground to the other (0: none).
    template <typename Step>
    int findWay(const Navigation &nav, int32_t goal, int32_t start, int32_t *way, int32_t *list, Step &&step) {
        int32_t count = 0;
        const int32_t last = nav.triangles;
        const auto rise = [&](int32_t at) { // 004CCF00
            nav.cost[last] = -1;
            list[0] = last;
            const int32_t one = list[at];
            for (; at && nav.cost[one] <= nav.cost[list[at >> 1]]; at >>= 1) list[at] = list[at >> 1];
            list[at] = one;
        };
        const auto takeFirst = [&] { // the last one to the front, 004CCF70
            list[1] = list[count--];
            nav.cost[last] = 0x7FFFFFFF;
            list[count + 1] = last;
            const int32_t one = list[1], half = count >> 1;
            int32_t at = 1;
            while (at <= half) {
                int32_t next = at * 2;
                if (nav.cost[list[next + 1]] < nav.cost[list[next]]) ++next;
                if (nav.cost[one] < nav.cost[list[next]]) break;
                list[at] = list[next];
                at = next;
            }
            list[at] = one;
        };
        if (!++*nav.search) {
            for (int32_t i = 0; i < nav.triangles; ++i) nav.seen[i] = 0;
            *nav.search = 1;
        }
        const uint8_t search = *nav.search;
        for (int32_t i = 0; i < nav.closedCount; ++i) nav.seen[nav.closed[i]] = search;
        nav.cost[start] = 1;
        nav.from[start] = start;
        nav.seen[start] = search;
        list[++count] = start;
        rise(count);
        while (list[1] != goal && count) {
            int32_t one = list[1], next = -1;
            takeFirst();
            if (count) {
                next = list[1];
                if (next == goal) break;
                takeFirst();
            }
            for (;; one = next, next = -1) {
                const uint8_t *const here = nav.triangle + one * 16;
                for (int side = 0; side < 3; ++side) {
                    const int32_t beside = int16_t(here[6 + side * 2] | here[7 + side * 2] << 8);
                    if (nav.seen[beside] == search) continue;
                    if (!nav.open[(here[0xE] & 0x3F) | nav.side[side]]) continue;
                    const uint8_t *const there = nav.triangle + beside * 16;
                    const int kind = step(int(int8_t(here[0xC])), int(int8_t(there[0xC])));
                    if (!kind) continue;
                    int32_t nearest = 0xFFFFFF;
                    for (int i = 0; i < 3; ++i) {
                        const int16_t *const at = nav.corner + (there[i * 2] | there[i * 2 + 1] << 8) * 2;
                        const int32_t x = (nav.towardsX >> 8) - at[0], y = (nav.towardsY >> 8) - at[1];
                        const int32_t distance = int32_t(uint32_t(x) * uint32_t(x) + uint32_t(y) * uint32_t(y));
                        if (distance < nearest) nearest = distance;
                    }
                    nav.cost[beside] = int32_t(uint32_t(nearest) << ((kind * 2 - 2) & 31));
                    nav.seen[beside] = search;
                    nav.from[beside] = one;
                    list[++count] = beside;
                    rise(count);
                }
                if (next == -1) break;
            }
        }
        if (!count) return -1;
        int steps = 0;
        way[0] = goal;
        for (int32_t at = goal; at != start;) way[++steps] = at = nav.from[at];
        return steps;
    }

    // 0045A000 (CState::leavingDungeon_195): a creature that is on a Portal of its own or has the leaving flag walks on to the
    // middle of the room it stands in. With the flag on a tile without a room the original reads through a null pointer (seen
    // on Deep Caverns, 0045A059; also reported by players). There is nowhere to walk to: the answer is that of a walk that
    // cannot begin, and the creature chooses again. `Engine` names what the original calls.
    template <typename Engine>
    int leaveDungeon(Engine &engine) {
        const auto tile = engine.tile();
        if (!engine.ownPortal(tile) && !(engine.stateFlags() & 0x4000)) return 0;
        const uint8_t *const room = engine.roomOf(tile);
        if (!room) return 0;
        const int32_t x = ((room[0x27] | room[0x28] << 8) << 12) + 0x800, y = ((room[0x29] | room[0x2A] << 8) << 12) + 0x800;
        return engine.walk(x, y > engine.positionY() ? y - 0x400 : y + 0x400) ? 1 : 0;
    }

    // 0047B590: a tick of a creature under torture. After the damage of the tick the original compares its owner with that of
    // the room it belongs to; when it belongs to none any more it reads through a null pointer (seen on Faults, 0047B5FD). No
    // room is no room of its own, as another player's is.
    template <typename Engine>
    int sufferTorture(Engine &engine) {
        if (engine.wait()) {
            engine.setWait(uint8_t(engine.wait() - 1));
            return 1;
        }
        const auto tile = engine.tile();
        engine.setDuration(uint16_t(engine.duration() + engine.interval()));
        engine.damage();
        const uint8_t *const home = engine.home();
        const auto owner = [](const uint8_t *room) { return uint16_t(room[0x1D] | room[0x1E] << 8); };
        if (home && owner(home) == engine.owner()) engine.calm();
        if (!engine.hasRoom(tile)) return 1;
        const uint8_t *const room = engine.roomOf(tile);
        if (engine.owner() != owner(room) && engine.noHealth()) {
            engine.died(room);
            return 1;
        }
        engine.setWait(uint8_t(engine.interval()));
        if (uint32_t(engine.duration()) <= uint32_t(engine.enough())) return 1;
        engine.setDuration(0);
        if (engine.owner() == owner(room)) return 1;
        if (engine.draw() < engine.deathPercent()) engine.kill();
        else engine.convert(room);
        return 1;
    }

    // 004E5650 (CRoom::sub_4E5650): a room gets a new owner, and 004E59B0, its collection of the furniture.
    // The capture hands the furniture of the room (the list at +0x0E) to the new owner piece by piece until the list is empty.
    // It ends only because the handover (the piece's virtual +0x24, 0049C850) takes a piece out of the list; a piece that is the
    // new owner's already is not touched by it (0049C85C), and the original stays in that loop for ever (004E581D..004E5836;
    // seen on Circlet). Such a piece comes into a list through the collection, which files every marked thing without a room on
    // the room's tiles under the room, whoever owns it: the leftover of a defeated keeper's room that keeper A captured lies at
    // the dead Heart; keeper B captures the Heart and gets A's thing into its list; then A captures the Heart.
    // Two changes, the rest is the original's, call for call:
    //   - the collection files only things of the room's owner, so no thing of another player comes into a list this way;
    //   - a piece the handover leaves in the list is taken out as the handover does it for every other piece (004E62D0), so the
    //     loop ends also when a list holds such a piece already (a game saved before). The collection then files it like the
    //     others when it lies on the room's tiles. A list that still does not move (it names nothing, or its first piece has
    //     one before it) is moved on by hand, and no list is walked more often than there are things.
    // Things as the engine's bytes: +4 the tag, +0xC the next thing on its tile, +0x12 the class, +0x28 the owner, +0x128 and
    // +0x12A the pieces before and after it in the room's list, +0x133 the mark, +0x138 the room. `Engine` names what the
    // original calls.
    inline uint16_t word16(const uint8_t *bytes, uint32_t at) { return uint16_t(bytes[at] | bytes[at + 1] << 8); }
    inline uint32_t word32(const uint8_t *bytes, uint32_t at) { return uint32_t(word16(bytes, at)) | uint32_t(word16(bytes, at + 2)) << 16; }
    inline void setWord16(uint8_t *bytes, uint32_t at, uint16_t value) {
        bytes[at] = uint8_t(value);
        bytes[at + 1] = uint8_t(value >> 8);
    }
    inline void setWord32(uint8_t *bytes, uint32_t at, uint32_t value) {
        setWord16(bytes, at, uint16_t(value));
        setWord16(bytes, at + 2, uint16_t(value >> 16));
    }

    template <typename Engine>
    void collectFurniture(Engine &engine, uint8_t *room) {
        const uint16_t owner = word16(room, 0x1D);
        for (uint8_t x = room[0x2D], y = room[0x2E]; x || y;) {
            const uint8_t *const tile = engine.tile(x, y);
            for (uint8_t *thing = engine.thing(word16(tile, 0)); thing; thing = engine.thing(word16(thing, 0xC)))
                if (word32(thing, 0x12) == 2 && word32(thing, 0x133) && !word16(thing, 0x138) && word16(thing, 0x28) == owner)
                    engine.file(room, thing);
            x = tile[4];
            y = tile[5];
        }
    }

    template <typename Engine>
    void captureRoom(Engine &engine, uint8_t *room, uint32_t newOwner) {
        const uint16_t oldOwner = word16(room, 0x1D), owner = uint16_t(newOwner), tag = word16(room, 4);
        --engine.thing(oldOwner)[0x10F9];
        engine.leaveOwner(room); // 004E3E30: out of its owner's list of rooms, and without an owner
        engine.leaveOwner(room); // twice, as the original
        uint8_t *const player = engine.thing(owner);
        const uint16_t first = word16(player, 0x36);
        setWord16(engine.thing(tag), 8, first);
        if (first) setWord16(engine.thing(first), 6, tag);
        setWord16(player, 0x36, tag);
        setWord16(room, 0x1D, owner);
        ++player[0x10F9];
        setWord32(room, 0x14, engine.sound(word32(room, 0x14), word32(engine.kindOf(room), 0x449), 0xF7));
        for (uint8_t x = room[0x2D], y = room[0x2E]; x || y;) {
            uint8_t *const tile = engine.tile(x, y);
            engine.setTileOwner(tile, newOwner);
            const uint16_t mine = engine.worldWord();
            if ((word16(tile, 8) & 0xFFF) == mine) engine.tileOfMine(tile);
            engine.tileChanged(tile);
            engine.mapTile(x, y);
            const uint8_t nextX = tile[4], nextY = tile[5];
            engine.tileEvent(newOwner, x, y);
            x = nextX;
            y = nextY;
        }
        for (uint32_t rounds = 0;; ++rounds) {
            const uint16_t head = word16(room, 0xE);
            if (!head) break;
            uint8_t *const piece = engine.thing(head);
            if (!piece || rounds >= 0x1000) { // a list that names nothing, or one without an end
                setWord16(room, 0xE, 0);
                engine.repaired(room, head, 2);
                break;
            }
            const uint16_t next = word16(piece, 0x12A);
            engine.handOver(piece, newOwner);
            if (word16(room, 0xE) != head) continue; // the original's every round
            // The handover left the piece where it was.
            if (word16(piece, 0x138) == tag && !word16(piece, 0x128) && word32(piece, 0x133)) {
                engine.takeOut(room, piece); // as the handover does
                engine.repaired(room, head, 0);
            }
            if (word16(room, 0xE) == head) { // a list the engine's own step does not move
                setWord16(room, 0xE, next != head ? next : uint16_t(0));
                if (next && next != head)
                    if (uint8_t *const after = engine.thing(next)) setWord16(after, 0x128, 0);
                engine.repaired(room, head, 1);
            }
        }
        collectFurniture(engine, room);
        const uint8_t before = room[0x18];
        if (before >= 1 && before <= 0x1A) engine.kindCaptured(before, room);
        const uint8_t kind = room[0x18];
        uint8_t *const now = engine.thing(word16(room, 0x1D));
        if (kind != 8 && kind != 0x16 && kind != 0x11) setWord32(now, 0x14E, word32(now, 0x14E) + 1);
        setWord32(now, 0x152, word32(now, 0x152) + uint32_t(word16(room, 0xA7)) * word16(engine.kindOf(room), 0x43F) / 100);
        engine.message(0x23, oldOwner, room[0x18], word16(room, 4));
        engine.message(oldOwner == engine.neutral() ? 0x21 : 0x20, newOwner, room[0x18], word16(room, 4));
        for (uint8_t x = room[0x2D], y = room[0x2E]; x || y;) {
            const uint8_t *const tile = engine.tile(x, y);
            engine.roomTile(x, y);
            x = tile[4];
            y = tile[5];
        }
    }

    // 004539B0 (MyMapElement::sub_4539B0): is the tile a tile of a room of type `room` on the land of `player`, or with
    // `allies` on the land of a player allied with it. The furniture of a room (004F00F0) asks it for the tiles two beside a
    // room tile and tests no bound: for a room in the map's second row or column that tile lies outside the map's table
    // (seen on a custom map, row -1: access violation at 004539B7 when no memory is there). A tile outside the table is no
    // tile of a room; inside the table the answer is the original one.
    struct TileTable {
        const void *first; // 16 bytes a tile, row after row
        int32_t width, height;
    };

    inline bool tileInTable(const TileTable &table, const void *tile) {
        if (!table.first || table.width <= 0 || table.height <= 0) return false;
        // Unsigned: a tile before the table gives a number beyond every table.
        const uintptr_t offset = reinterpret_cast<uintptr_t>(tile) - reinterpret_cast<uintptr_t>(table.first);
        return offset % 16u == 0 && offset / 16u < uintptr_t(table.width) * uintptr_t(table.height);
    }

    // The rule on the tile's bytes: +2 the room word and +8 the owner word, of which 12 bits name the thing. `allied`
    // answers for the owner's number, `roomType` for the room's.
    template <typename Allied, typename RoomType>
    int tileOfRoom(const uint8_t *tile, uint8_t room, uint16_t player, int allies, Allied &&allied, RoomType &&roomType) {
        const uint16_t owner = uint16_t((tile[8] | tile[9] << 8) & 0xFFF);
        if (owner != player && (!allies || !allied(owner))) return 0;
        const uint16_t id = uint16_t((tile[2] | tile[3] << 8) & 0xFFF);
        return id && roomType(id) == room ? 1 : 0;
    }
}

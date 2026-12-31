// Created and maintained by GeroyAnekdotov.
// Copyright (c) 2026 GeroyAnekdotov.
// M0: the shared creature, hand and room model of the native AI equivalence test.
//
// Included twice by native_ai_equivalence.cpp:
//   EQ_MODEL_STUBS  at file scope, after the stubs of the earlier batches: the model of the engine functions the
//                   creature functions of the computer player call (batches D1 to D4), and their stubs;
//   EQ_MODEL_CASES  inside the test's namespace, before prepare(): the generated state, the contract and probe
//                   phases and the self check of the accessor layer src/native_ai_model.h.
//
// What is modelled, and how each part is verified:
//   - Engine LEAF functions (no call into unmodelled engine code): written here as "mirrors" on top of the accessor
//     layer and compared with the ORIGINAL MACHINE CODE of the function by a contract phase (the engine function is a
//     function under test there: every block executed, no difference). Their stubs answer with the mirror, so a stub
//     of this kind is the engine's behaviour, not a scripted answer.
//   - Engine functions that call unmodelled engine code (pick-up, drop, the state change before a pick-up, the room
//     slot search, the level grant): stubs written from the listings. They keep the documented results, arguments and
//     state changes; the parts of the engine they cannot run are answered from the script and say so. They are models.
//   - The data: the job table and the creature state table are the ORIGINAL ones, written by the original static
//     initialisers 004F8180 and 0047BBE0, which the test runs once at start. The level tables, the hand, creatures,
//     creature definitions, objects and the keeper spell table are generated per case with the offsets of the listings.
//   - The functions of batches D1 to D4 run on the model as probes (the original against itself): no fault, no call
//     without a stub, the same result twice. Their block coverage is reported, not required.
//
// Listings: logs/native-research/m0-callees. Register: docs/NATIVE_AI_ENGINE_CONTRACTS.md.

#if defined(EQ_MODEL_STUBS)

namespace {
    namespace model = aao::model;

    constexpr uint16_t enemyId = otherId; // the second keeper of the model; the map's foreign tiles are its
    constexpr uint16_t creatureIdBase = 0x300, objectIdBase = 0x380;

    enum : uint32_t {
        vaWorldPointerA = 0x006E5050, vaWorldPointerB = 0x006E5054, vaWorldPointerC = 0x006ED484, // three CWorld *
        vaLevelTablesPointer = 0x006E4154, vaLevelTables = 0x006F2550,   // g_pObj6F2550 and the Obj6F2550 instance
        vaJobSlotDummy = 0x006E4134, vaJobSlotGuard = 0x006E415C,        // function statics of 004944D0
        vaStateEntries = 0x006DA8B0, vaStateGroups = 0x00699688, vaJobRooms = 0x006ED490,
        vaPlayerRoomsFile = 0x006A10D0, vaRoomFile = 0x006A2348,
        vaJobTableInit = 0x004F8180, vaStateTableInit = 0x0047BBE0,
        vaHandHolds = 0x004BCAE0, vaHandItem = 0x004BCAB0, vaTake = 0x004BC500, vaDrop = 0x004BC710,
        vaPrepareLift = 0x004BFBD0, vaRoomSlot = 0x004E8210, vaLevelUp = 0x0048B120, vaStateInSet = 0x0048F350,
        vaStateGroup = 0x00478050, vaStateIdle = 0x00485210, vaJobClass = 0x00478A20, vaPortalCapacity = 0x004DC760,
        vaCountedCreatures = 0x004DCCE0, vaGameTick = 0x00517490, vaWorldSlot114 = 0x00508F10,
        vaElementAt = 0x00508FE0, vaObjectSlot74 = 0x004B7250, vaHasNoHealth = 0x004B5C30, vaCanBePicked = 0x0048E6A0,
        vaJobSlot = 0x004944D0, vaThreatAtLevel = 0x004FBDB0, vaTileCentre = 0x004FBD80, vaAtExit = 0x00634840,
        vaFindRoomOfType = 0x004C6460, vaSpellState = 0x004BAFA0, vaHeartPosition = 0x004C5F50,
    };

    enum : uint32_t {
        idHandHolds = 0xA1000001, idHandItem, idTake, idDrop, idPrepareLift, idRoomSlot, idLevelUp, idStateInSet,
        idStateGroup, idStateIdle, idJobClass, idPortalCapacity, idCountedCreatures, idGameTick, idWorldSlot114,
        idElementAt, idObjectSlot74, idCanBePicked, idJobSlot, idThreatAtLevel, idTileCentre, idAtExit,
    };

    template <class T> const uint8_t *raw(const T *object) { return reinterpret_cast<const uint8_t *>(object); }
    template <class T> uint8_t *raw(T *object) { return reinterpret_cast<uint8_t *>(object); }

    template <size_t Count, size_t Size> int slotIndex(const uint8_t (&slots)[Count][Size], const void *object) {
        const auto *address = static_cast<const uint8_t *>(object);
        if (address < slots[0] || address >= slots[0] + Count * Size) return -1;
        return int((address - slots[0]) / Size);
    }
    uint32_t creatureIndex(const void *creature) { return uint32_t(slotIndex(arena.creatures, creature)); }
    uint32_t playerIndex(const void *player) {
        const auto *address = static_cast<const uint8_t *>(player);
        return address == arena.player ? 0u : address == arena.neutral ? 1u : address == arena.enemy ? 2u : 3u;
    }
    // Batch O1: also the attacked players of the arena (4 + their slot).
    uint32_t anyPlayerIndex(const void *player) {
        const auto *address = static_cast<const uint8_t *>(player);
        if (address >= arena.attacked && address < arena.attacked + sizeof(arena.attacked))
            return 4u + uint32_t((address - arena.attacked) / attackedPlayerSize) * 0x100u +
                   uint32_t((address - arena.attacked) % attackedPlayerSize);
        return playerIndex(player);
    }

    // What the stubs that change state record: the keeper, the hand and the creatures' pick-up fields.
    uint32_t modelDigest() {
        uint32_t h = stateDigest();
        for (size_t i = 0xB2; i < 0x1C1; ++i) h = (h ^ arena.player[i]) * 0x01000193u;
        for (const auto &creature : arena.creatures) {
            h = (h ^ get<uint32_t>(creature, 0x25E)) * 0x01000193u;
            h = (h ^ get<uint32_t>(creature, 0x3E6)) * 0x01000193u;
            h = (h ^ creature[0x403]) * 0x01000193u;
        }
        return h;
    }

    uint8_t *modelWorld() { return *at<uint8_t *>(vaWorldPointerA); }
    uint32_t modelTick() { return get<uint32_t>(get<const uint8_t *>(arena.world, 4), 4); }
    void mutateForCreatures(uint8_t *creature); // batch D1, below
    void mutateForJobs();                       // batch D2, below
    void mutateForJobSlot(uint8_t *definition); // batch D2, below

    // -----------------------------------------------------------------------------------------------------------
    // Mirrors of the engine's leaf functions. Each is compared with the original machine code by its contract phase.

    int mirrorHandHolds(const dk2::CPlayer &player, uint16_t tag) { return model::handHolds(player, tag) ? 1 : 0; } // 004BCAE0
    int mirrorHandItem(const dk2::CPlayer &player, uint32_t index, uint16_t *out) {                              // 004BCAB0
        return model::handItem(player, index, out) ? 1 : 0;
    }
    int mirrorStateInSet(const dk2::CCreature &creature) { // 0048F350
        const uint32_t state = model::stateId(creature);
        return state == 0xD1 || state == 0xFF || state == 0x100 || state == 0x101;
    }
    int mirrorStateGroup(const dk2::CState &state) { return int(model::stateGroup(state)); } // 00478050
    int mirrorStateIdle(dk2::CCreature &creature) { // 00485210: state 0x88, or the state group (through 00478050) is 0xF
        if (model::stateId(creature) == 0x88) return 1;
        return model::state(creature).fun_478050() == 0xF;
    }
    // 00478A20, a thiscall of the creature's CState. +0x3C 1 -> 0x1A, 2 -> 0x19. A worker (definition flag 1): 5 when
    // the creature's +0x3D1 is not 0 or the state's byte +0x98 is 6, else 4 for state group 0x16 and 6 for any other.
    // Any other creature: the dword at +0x3C of its state group's entry in g_stateGroups (64 bytes each).
    int mirrorJobClass(const dk2::CState &state) {
        const uint8_t *const bytes = raw(&state);
        const int32_t mood = get<int32_t>(bytes, 0x3C);
        if (mood == 1) return 0x1A;
        if (mood == 2) return 0x19;
        const auto *const creature = get<const dk2::CCreature *>(bytes, 8);
        if (model::isWorker(*model::definition(*creature))) {
            if (get<uint32_t>(raw(creature), 0x3D1) != 0 || bytes[0x98] == 6) return 5;
            return model::stateGroup(model::state(*creature)) == 0x16 ? 4 : 6;
        }
        return get<int32_t>(at<uint8_t>(vaStateGroups), model::stateGroup(state) * 64u + 0x3C);
    }
    // 004DC760: (rooms of type 3 + rooms of type 0x19 - 1) * byte[006F28B5] + byte[006F28B4], 0 without such a room.
    // It counts destroyed rooms too.
    int mirrorPortalCapacity(const dk2::CPlayer &player) {
        int count = 0;
        for (const dk2::CRoom *room = model::firstRoom(player); room; room = model::nextRoom(*room))
            count += model::roomType(*room) == 3;
        for (const dk2::CRoom *room = model::firstRoom(player); room; room = model::nextRoom(*room))
            count += model::roomType(*room) == 0x19;
        if (!count) return 0;
        const uint8_t *const tables = at<uint8_t>(vaLevelTables);
        return (count - 1) * int(tables[0x365]) + int(tables[0x364]);
    }
    int mirrorCountedCreatures(const dk2::CPlayer &player) { // 004DCCE0
        int count = 0;
        for (const dk2::CCreature *creature = model::firstCreature(player); creature; creature = model::nextOwned(*creature))
            count += (model::stateFlags(*creature) & model::flagCounted) != 0;
        return count;
    }
    // 004BF390: 0 for the player's own tag; else whether the byte of this player's table at +0x1AE for the other
    // player's number (+0x10FC of the object the tag names) is 0.
    int mirrorHostile(const dk2::CPlayer &player, uint16_t tag) {
        if (tag == model::tag(player)) return 0;
        const uint8_t number = get<uint8_t>(sceneObject(tag), 0x10FC);
        return raw(&player)[0x1AE + number] == 0;
    }
    // 004BAFA0: the keeper spell table (+0x6E count, +0x72 entries of 17 bytes sorted by the spell id at +0) is
    // searched downwards from entry min(spell, count) - 1; found: the dword at +1 of the entry, else 1.
    int mirrorSpellState(const dk2::CPlayer &player, uint8_t spell) {
        const uint8_t *const bytes = raw(&player);
        int32_t index = int32_t(spell) - 1;
        const int32_t last = get<int32_t>(bytes, 0x6E) - 1;
        if (index >= last) index = last;
        const uint8_t *const table = get<const uint8_t *>(bytes, 0x72);
        for (; index >= 0; --index) {
            const uint8_t *const entry = table + index * 17;
            if (spell == entry[0]) return get<int32_t>(entry, 1);
            if (spell > entry[0]) break;
        }
        return 1;
    }
    uint32_t mirrorGameTick(const dk2::CWorld &world) { return get<uint32_t>(get<const uint8_t *>(raw(&world), 4), 4); } // 00517490
    int32_t mirrorWorldSlot114(const uint8_t *world) { return get<int32_t>(world, 0x160C); }                       // 00508F10
    // 00508FE0, world slot 0x1D4: the map element of a 20.12 fixed-point position (no bounds test).
    uint8_t *mirrorElementAt(const uint8_t *world, const dk2::Vec3i *position) {
        const int32_t index = get<int32_t>(world, 0x9E6) * (position->y >> 12) + (position->x >> 12);
        return get<uint8_t *>(world, 0x9EE) + index * 16;
    }
    int mirrorObjectSlot74(const uint8_t *object) { return int((get<uint32_t>(object, 0x146) >> 1) & 1); } // 004B7250
    int mirrorHasNoHealth(const dk2::CCreature &creature) { return model::health(creature) <= 0; }       // 004B5C30

    using ElementAt = uint8_t *(__fastcall *)(uint8_t *, void *, const dk2::Vec3i *);

    // 0048E6A0 CCreature::_belongsTo(tag): may the player of the tag pick the creature up.
    int mirrorCanBePicked(const dk2::CCreature &creature, uint16_t tag) {
        const uint8_t *const bytes = raw(&creature);
        if (model::stateFlags(creature) & (model::flagNeverPicked | model::flagInHand)) return 0;
        if (get<uint32_t>(bytes, 0x4B3) != 0) return 0;
        if (!(model::definitionFlags(*model::definition(creature)) & model::definitionPickable)) return 0;
        // 0048E6DE: the map element of the creature's position, through slot 0x1D4 of the world at 006E5050.
        uint8_t *const world = modelWorld();
        const uint8_t *const tile =
            reinterpret_cast<ElementAt>(get<void **>(world, 0)[0x1D4 / 4])(world, nullptr, &model::position(creature));
        const uint32_t state = model::stateId(creature);
        if (state == model::stateDropped || state == 0xC1) return 0;
        const uint16_t owner = model::owner(creature);
        if (tag == owner) {
            if (model::stateFlags(creature) & model::flag8000) return (get<uint16_t>(tile, 8) & 0xFFF) == owner;
            if (state == 0x33 || state == 0x34) return 0;
            if (get<uint16_t>(bytes, 0x453) != 0) return 0;
            if (model::isWorker(*model::definition(creature)) && !(bytes[0x46F] & 9)) return 0;
            const uint16_t room = model::roomTag(creature);
            if (!room) return 1;
            return get<uint16_t>(sceneObject(room), 0x1D) == owner;
        }
        if (get<uint32_t>(bytes, 0x3EA) & 0x100) return 1;
        const uint16_t taker = get<uint16_t>(bytes, 0x4A3);
        if (taker && taker == tag) return 1;
        const uint16_t converter = get<uint16_t>(bytes, 0x3CB);
        return converter && converter == tag;
    }

    int __cdecl atExitStub(void *) { // 00634840 _atexit, called once by 004944D0 for its static entry
        note(idAtExit);
        return 0;
    }
    // 004944D0 (a thiscall of the creature definition): the job slot of an index, or a static empty slot (006E4134,
    // zeroed at the first call, guard bit 0 of 006E415C) for an index at or above the definition's count.
    const uint8_t *mirrorJobSlot(const dk2::MyCreatureDataObj &definition, uint32_t index) {
        uint8_t *const guard = at<uint8_t>(vaJobSlotGuard);
        if (!(*guard & 1)) {
            *guard |= 1;
            std::memset(at<uint8_t>(vaJobSlotDummy), 0, 6);
            atExitStub(nullptr);
        }
        return index < model::jobSlots(definition) ? model::jobSlot(definition, index) : at<uint8_t>(vaJobSlotDummy);
    }
    int32_t mirrorThreatAtLevel(const dk2::MyCreatureDataObj &definition, uint32_t level) { // 004FBDB0: the low byte
        return model::threatAtLevel(definition, uint8_t(level));
    }
    // 004C6460 as the engine does it, with its random draw (PlayerRooms.cpp line 0x284, the seed of the world at
    // 006E5054). The stub of the earlier batches draws the same number without recording the draw.
    int mirrorFindRoomOfType(const dk2::CPlayer &player, uint8_t type, dk2::CRoom **out) {
        uint32_t count = 0;
        for (dk2::CRoom *room = model::firstRoom(player); room; room = model::nextRoom(*room))
            count += model::roomType(*room) == type && !model::roomDestroyed(*room);
        if (!count) return 0;
        uint32_t pick = dk2::randomInt(count, reinterpret_cast<uint32_t *>(*at<uint8_t *>(vaWorldPointerB) + 0x15A0),
            at<char>(vaPlayerRoomsFile), 0x284);
        for (dk2::CRoom *room = model::firstRoom(player); room; room = model::nextRoom(*room)) {
            if (model::roomType(*room) != type || model::roomDestroyed(*room)) continue;
            if (pick == 0) {
                *out = room;
                return 1;
            }
            --pick;
        }
        return 0;
    }

    // -----------------------------------------------------------------------------------------------------------
    // Stubs entered through virtual tables and at addresses without a C++ declaration in Flame's headers.

    void *thingVtable[0x80], *objectVtable[0x80];
    void __fastcall thingUnexpected(void *, void *) { fatal(3, "an unexpected virtual function of a thing was called"); }

    int __fastcall worldSlot114Stub(uint8_t *world, void *) { // slot 0x114, 00508F10
        note(idWorldSlot114); note(world == arena.world);
        const int count = mirrorWorldSlot114(world);
        if (arena.script.battleMutate) mutateForBattle(); // batch DF2: a test device of its phases, after the answer
        return count;
    }
    uint8_t *__fastcall worldElementAtStub(uint8_t *world, void *, const dk2::Vec3i *position) { // slot 0x1D4, 00508FE0
        note(idElementAt); note(world == arena.world); note(uint32_t(position->x)); note(uint32_t(position->y));
        uint8_t *const element = mirrorElementAt(world, position);
        if (arena.script.responseMutate) mutateForResponse(); // a test device of its phase
        if (arena.script.prisonMutate) mutateForPrisoners(); // batch D3: a test device of its phases
        return element;
    }
    int __fastcall objectSlot74Stub(uint8_t *object, void *) { // CObject slot 0x74, 004B7250
        note(idObjectSlot74); note(uint32_t(slotIndex(arena.objects, object)));
        const int answer = mirrorObjectSlot74(object);
        if (arena.script.prisonMutate) mutateForPrisoners(); // batch D3: a test device of its phases
        return answer;
    }
    const uint8_t *__fastcall jobSlotStub(dk2::MyCreatureDataObj *definition, void *, uint32_t index) { // 004944D0
        note(idJobSlot); note(uint32_t(slotIndex(arena.definitions, definition))); note(index);
        const uint8_t *const slot = mirrorJobSlot(*definition, index);
        if (arena.script.jobMutate) mutateForJobSlot(raw(definition)); // batch D2: a test device of its phases
        return slot;
    }
    int32_t __fastcall threatAtLevelStub(dk2::MyCreatureDataObj *definition, void *, uint32_t level) { // 004FBDB0
        note(idThreatAtLevel); note(uint32_t(slotIndex(arena.definitions, definition))); note(level & 0xFF);
        const int32_t threat = mirrorThreatAtLevel(*definition, level);
        if (arena.script.plannerMutate) mutateForPlanner(); // batch O2: a test device of its phases, after the answer
        return threat;
    }
    void __fastcall tileCentreStub(dk2::Vec3i *out, void *, uint32_t x, uint32_t y) { // 004FBD80
        note(idTileCentre); note(x); note(y);
        model::tileCentre(*out, x, y);
        if (arena.script.plannerMutate) mutateForPlanner(); // batch O2: a test device of its phases
    }

    // 004E8210 (a thiscall of the room, four stack arguments): a random slab of the room that one of two engine
    // predicates accepts (00454110 when the first argument is not 0, else 00454230 when the second is not 0). The
    // engine walks the room's slabs through world slot 0x1D8, counts the accepted ones, draws one (Room.cpp line
    // 0xF42), writes the centre of its tile to the third argument and, when the second predicate answered, a byte to
    // the fourth. MODEL: which slab is accepted is the stub's hash of the tile (the predicates are engine code the test
    // does not run), and the byte is the tile's hash. The slab chain is the map's link chain (+4, +5 of an element)
    // from the room's first slab (+0x2D, +0x2E), as 004FBE00 walks it.
    int __fastcall roomSlotStub(uint8_t *room, void *, int first, int second, dk2::Vec3i *out, uint8_t *outByte) {
        note(idRoomSlot); note(uint32_t(roomIndex(room))); note(uint32_t(first)); note(uint32_t(second));
        note(modelDigest());
        const uint32_t stream = first ? 11 : 12;
        std::vector<uint32_t> accepted;
        if (first || second) {
            int x = room[0x2D], y = room[0x2E];
            for (int step = 0; step < 48 && inMap(x, y); ++step) {
                const uint8_t *const tile = element(x, y);
                if (!(get<uint16_t>(tile, 2) & 0xFFF)) break;
                if ((tileHash(x, y, stream) & 0xFF) < arena.script.slotDensity) accepted.push_back(uint32_t(x) | uint32_t(y) << 16);
                x = tile[4];
                y = tile[5];
            }
        }
        if (arena.script.creatureMutate) mutateForCreatures(nullptr); // batch D1: a test device of its phases
        if (arena.script.prisonMutate) mutateForPrisoners(); // batch D3: a test device of its phases
        if (accepted.empty()) return 0;
        const uint32_t pick = dk2::randomInt(uint32_t(accepted.size()),
            reinterpret_cast<uint32_t *>(*at<uint8_t *>(vaWorldPointerC) + 0x15A0), at<char>(vaRoomFile), 0xF42);
        const uint32_t x = accepted[pick] & 0xFFFF, y = accepted[pick] >> 16;
        model::tileCentre(*out, x, y);
        if (!first) *outByte = uint8_t(tileHash(int(x), int(y), 13));
        return 1;
    }

    // -----------------------------------------------------------------------------------------------------------
    // Batch D1. Test devices, not models of the engine: they act only in the phases that set their flags.

    // The level grant in the property phase of the level grant switch: inert (records nothing, changes nothing) and
    // counted outside the compared state, so the original with this grant and the reconstruction without any grant
    // must leave the same record, state and result.
    bool inertLevelGrant = false;
    uint32_t inertLevelGrantCalls = 0;
    uint64_t grantOffCases = 0, grantOffCasesWithGrant = 0, grantOffGrantsSkipped = 0;

    // A tag later in the owner chain (+0x10) after the thing, or 0. A link changed to it keeps every chain acyclic.
    uint16_t laterOwned(const uint8_t *thing) {
        std::vector<uint16_t> later;
        for (uint16_t tag = get<uint16_t>(thing, 0x10); tag && later.size() < 64;) {
            const uint8_t *const next = sceneObject(tag);
            if (!next) break;
            later.push_back(tag);
            tag = get<uint16_t>(next, 0x10);
        }
        const uint32_t pick = scripted(uint32_t(later.size()) + 1);
        return pick < later.size() ? later[pick] : 0;
    }

    // What the creature functions of D1 read again after an engine call: the skill level (+0x4B2 bits 19 to 22), the
    // room being built (+0x98), the creature's next link and the player's first creature. With the phase's flag the
    // stubs below change them, so a value the reconstruction keeps where the original reads memory again (or reads
    // too early) becomes a difference. The first creature and the links only move forward along their chain.
    void mutateForCreatures(uint8_t *creature) {
        uint8_t *const computer = arena.computer;
        if (scripted(3) == 0)
            put<uint32_t>(computer, 0x4B2, (get<uint32_t>(computer, 0x4B2) & ~(0xFu << 19)) | scripted(16) << 19);
        if (creature && scripted(3) == 0) put<uint16_t>(creature, 0x10, laterOwned(creature));
        if (scripted(6) == 0) {
            const uint16_t head = get<uint16_t>(arena.player, 6);
            uint8_t *const first = head ? sceneObject(head) : nullptr;
            put<uint16_t>(arena.player, 6, first && scripted(2) ? laterOwned(first) : 0);
        }
        if (scripted(4) == 0) {
            static const uint8_t tokens[] = {0, 7, 0x10, 0x87, 0x90, 0x0B};
            computer[0x98] = tokens[scripted(6)];
        }
    }
    void mutateForCreatures(dk2::CCreature *creature) { mutateForCreatures(raw(creature)); }

    // -----------------------------------------------------------------------------------------------------------
    // Batch D2. Test devices, not models of the engine: they act only in the phases that set jobMutate.

    // The property of the level grant control passed on by the training job test 00502EF0 (counted apart from the
    // property of the readiness test itself).
    uint64_t jobGrantOffCases = 0, jobGrantOffCasesWithGrant = 0, jobGrantOffGrantsSkipped = 0;
    // And through the job moves (phase job_moves_level_grant_off).
    uint64_t jobMovesGrantOffCases = 0, jobMovesGrantOffCasesWithGrant = 0, jobMovesGrantOffGrantsSkipped = 0;

    // A creature of the model that exists, or null.
    uint8_t *anyModelCreature() {
        uint8_t *const creature = arena.creatures[scripted(modelCreatures)];
        return get<uint16_t>(creature, 4) ? creature : nullptr;
    }

    // States the D2 functions test for (004FAA28 0x4C; 004FAA4A, 004FAA55 0xC5 and 0xC4; 00503877, 00503880 0x4B and
    // 0x4C; 005038CA 0xD1; 0x88 none of them).
    uint32_t jobTestState() {
        static const uint32_t states[] = {0x4B, 0x4C, 0xC4, 0xC5, 0xD1, 0x88, 0xFF};
        return states[scripted(uint32_t(std::size(states)))];
    }

    // What the D2 functions keep across a call or read again after it: the job slot count of a definition (kept by
    // both walks), the job class of a slot, the definition of a creature (kept by 00503690's second walk, read again by
    // 004FA8D0 at 004FA957), the hand count (kept by 00503690's first part between drops), a creature's state and the
    // dropped-for-a-job word, and what D1's device changes (skill level, the first creature, links, +0x98). The hand
    // count only falls, so every tag below it still names a thing.
    void mutateForJobs() {
        if (scripted(4) == 0) arena.definitions[scripted(modelDefinitions)][0x78B] = uint8_t(scripted(13));
        if (scripted(4) == 0)
            arena.definitions[scripted(modelDefinitions)][0x628 + scripted(12) * 6 + 5] = uint8_t(scripted(14));
        if (scripted(8) == 0 && arena.player[0x1BF]) --arena.player[0x1BF];
        if (scripted(5) == 0)
            if (uint8_t *const creature = anyModelCreature()) put<uint32_t>(creature, 0x25E, jobTestState());
        if (scripted(6) == 0)
            if (uint8_t *const creature = anyModelCreature())
                put<uint32_t>(creature, 0x370, uint32_t(reinterpret_cast<uintptr_t>(arena.definitions[scripted(modelDefinitions)])));
        if (scripted(8) == 0)
            if (uint8_t *const creature = anyModelCreature()) put<int32_t>(creature, 0x2BC, int32_t(scripted(2)));
        if (scripted(2) == 0) mutateForCreatures(static_cast<uint8_t *>(nullptr));
    }

    // -----------------------------------------------------------------------------------------------------------
    // Batch D3. A test device, not a model of the engine: it acts only in the phases that set prisonMutate.

    // Object types around the switch of 00500520 (index table 00500648): the types it acts on (8, 0x75 to 0x7E, 0x80,
    // 0x81), their neighbours (7, 9, 0x74, 0x7F, 0x82), the ends of the byte, and for a pick below 4 (of 20) any byte.
    uint8_t specialType(uint32_t pick, uint32_t any) {
        static const uint8_t types[] = {8, 0x75, 0x76, 0x79, 0x7C, 0x7E, 0x80, 0x81, 7, 9, 0x74, 0x7F, 0x82, 0, 0xFF, 8};
        return pick < 4 ? uint8_t(any) : types[(pick - 4) % 16];
    }
    uint8_t specialType() { return specialType(scripted(20), scripted(256)); }

    // A tag later in a chain after the thing (the link at the offset), or 0; a link changed to it keeps the chain
    // acyclic and every tag in it names a thing. Only the model's creatures and objects are followed: the creature a case
    // makes when its list is empty has random links.
    bool modelThingTag(uint16_t tag) {
        return (tag >= creatureIdBase && tag < creatureIdBase + modelCreatures) ||
               (tag >= objectIdBase && tag < objectIdBase + modelObjects);
    }
    uint16_t laterInChain(const uint8_t *thing, size_t link) {
        std::vector<uint16_t> later;
        for (uint16_t tag = get<uint16_t>(thing, link); modelThingTag(tag) && later.size() < 64;) {
            const uint8_t *const next = sceneObject(tag);
            if (!next) break;
            later.push_back(tag);
            tag = get<uint16_t>(next, link);
        }
        const uint32_t pick = scripted(uint32_t(later.size()) + 1);
        return pick < later.size() ? later[pick] : 0;
    }

    // What the D3 functions read after an engine call: the prisoner handling (+0x4B6 bits 28 and 29, read by 005006D0
    // after the hostility test), the disposal flags (+0x4B6 bits 17 and 18), a room's centre tile (+0x27, +0x29: read by
    // 004F9520 before its calls and by 005006D0 after them), a creature's state (005006D0 reads it after the hand test),
    // the next occupant of a room (+0x238) and the next thing on a tile (+0xC), read after the calls of each step, and an
    // object's type, tag and next object (+0x12C, +4, +0x10: 00500520 reads them after the object's slot 0x74). Links
    // only move forward along their chain.
    void mutateForPrisoners() {
        uint8_t *const computer = arena.computer;
        if (scripted(4) == 0) put<uint32_t>(computer, 0x4B6, (get<uint32_t>(computer, 0x4B6) & ~0x30060000u) |
            scripted(4) << 28 | scripted(4) << 17);
        if (scripted(4) == 0) {
            uint8_t *const room = arena.rooms[scripted(ownRooms)];
            put<uint16_t>(room, 0x27, uint16_t(scripted(mapWidth)));
            put<uint16_t>(room, 0x29, uint16_t(scripted(mapHeight)));
        }
        if (scripted(5) == 0)
            if (uint8_t *const creature = anyModelCreature()) put<uint32_t>(creature, 0x25E, jobTestState());
        if (scripted(4) == 0)
            if (uint8_t *const creature = anyModelCreature()) put<uint16_t>(creature, 0x238, laterInChain(creature, 0x238));
        if (scripted(4) == 0)
            if (uint8_t *const creature = anyModelCreature()) put<uint16_t>(creature, 0xC, laterInChain(creature, 0xC));
        uint8_t *const object = arena.objects[scripted(modelObjects)];
        if (get<uint32_t>(object, 0x12D)) { // an object of the case (its data record is set)
            if (scripted(4) == 0) put<uint16_t>(object, 0x10, laterInChain(object, 0x10));
            if (scripted(4) == 0) object[0x12C] = specialType();
            if (scripted(6) == 0) put<uint16_t>(object, 4, uint16_t(scripted(3) == 0 ? 0 : objectIdBase + scripted(0x100)));
        }
    }

    // 004944D0 under the device: the definition asked about (its slot count, one of its classes, a creature that has
    // it), then the general changes.
    void mutateForJobSlot(uint8_t *definition) {
        if (scripted(3) == 0) definition[0x78B] = uint8_t(scripted(13));
        if (scripted(3) == 0) definition[0x628 + scripted(12) * 6 + 5] = uint8_t(scripted(14));
        if (scripted(4) == 0) {
            std::vector<uint8_t *> users;
            for (auto &creature : arena.creatures)
                if (get<uint16_t>(creature, 4) && get<const uint8_t *>(creature, 0x370) == definition) users.push_back(creature);
            if (!users.empty())
                put<uint32_t>(users[scripted(uint32_t(users.size()))], 0x370,
                    uint32_t(reinterpret_cast<uintptr_t>(arena.definitions[scripted(modelDefinitions)])));
        }
        mutateForJobs();
    }

    // -----------------------------------------------------------------------------------------------------------
    // Batch D4. (The number of entries of g_stateEntries, used by the generator as well; moved here from the cases.)
    constexpr uint32_t modelStates = 281; // entries of g_stateEntries; the original indexes it without a bound

    // Batch D4. A test device, not a model of the engine: it acts only in the phases that set retreatMutate.

    // States around the tests of 004FF260: the state groups 6 and 0x16 (00478050; 004FF376, 004FF42A, 004FF436), the
    // dropped state 0x4C (004FF44C), the states of 0048F350 (0xD1, 0xFF, 0x100, 0x101) and one of none of them (0x88).
    // The groups come from the table the original initialiser wrote; a state of group 2 takes the group of the state
    // behind it (+0xDF of the state, creature +0x32D).
    const std::vector<uint16_t> &retreatStates() {
        static std::vector<uint16_t> pool;
        if (pool.empty()) {
            for (uint32_t state = 0; state < modelStates; ++state) {
                const uint8_t group = at<uint8_t>(vaStateEntries + state * 25)[0x17];
                if (group == 6 || group == 0x16) pool.push_back(uint16_t(state));
            }
            for (const uint16_t state : std::initializer_list<uint16_t>{0x4C, 0xD1, 0xFF, 0x100, 0x101, 0x88, 0x4C})
                pool.push_back(state);
        }
        return pool;
    }
    uint32_t retreatState() {
        const auto &pool = retreatStates();
        return pool[scripted(uint32_t(pool.size()))];
    }

    // What 004FF260 reads again after an engine call: the creature's state flags (flag 0x8000: 004FF39D, 004FF469), its
    // health, level and definition and the retreat percentage +0x4C4 (the threshold is computed again at 004FF3AC), its
    // state (004FF44C), its room tag (004FF460), the skill level (+0x4B2 bits 19 to 22, 004FF478), its next creature
    // (+0x10, 004FF594), and a Lair's centre tile (+0x27, +0x29, read after the Lair search at 004FF510). With the phase's
    // flag the stubs change them, so a value the reconstruction keeps where the original reads memory again (or reads
    // too early) becomes a difference. Links only move forward along their chain.
    // What 004FE0B0 reads again: the event tasks (which one is current, flags bits 14 to 17, and how many;
    // the tile and the threat of each) and the keeper's number of creatures.
    void mutateForResponse() {
        uint8_t *const computer = arena.computer;
        if (scripted(6) == 0)
            put<uint32_t>(computer, 0, (get<uint32_t>(computer, 0) & ~0x3FC000u) | scripted(3) << 14 | scripted(16) << 18);
        if (scripted(4) == 0) {
            const uint32_t slot = scripted(3) * 8;
            put<uint16_t>(computer, 0x5E + slot, uint16_t(scripted(mapWidth)));
            put<uint16_t>(computer, 0x60 + slot, uint16_t(scripted(mapHeight)));
        }
        if (scripted(5) == 0) put<int32_t>(computer, 0x5A + scripted(3) * 8, int32_t(scripted(4000)) - 2000);
        if (scripted(12) == 0) put<int32_t>(arena.player, 0x16, int32_t(scripted(4)));
    }

    void mutateForRetreat(uint8_t *creature) {
        if (arena.script.responseMutate) mutateForResponse();
        uint8_t *const computer = arena.computer;
        if (scripted(5) == 0) computer[0x4C4] = uint8_t(scripted(4) == 0 ? scripted(256) : scripted(101));
        if (scripted(5) == 0)
            put<uint32_t>(computer, 0x4B2, (get<uint32_t>(computer, 0x4B2) & ~(0xFu << 19)) | scripted(16) << 19);
        if (scripted(5) == 0) {
            uint8_t *const room = arena.rooms[scripted(ownRooms)];
            put<uint16_t>(room, 0x27, uint16_t(scripted(mapWidth)));
            put<uint16_t>(room, 0x29, uint16_t(scripted(mapHeight)));
        }
        if (!creature || slotIndex(arena.creatures, creature) < 0) return;
        if (scripted(4) == 0) put<uint32_t>(creature, 0x3E6, get<uint32_t>(creature, 0x3E6) ^ model::flag8000);
        if (scripted(4) == 0) {
            const int32_t health = get<int32_t>(creature, 0x40);
            put<int32_t>(creature, 0x40, scripted(3) == 0 ? int32_t(scripted(4000)) - 100 : health / 2 - 1 + int32_t(scripted(3)));
        }
        if (scripted(6) == 0) creature[0x403] = uint8_t(1 + scripted(10));
        if (scripted(8) == 0)
            put<uint32_t>(creature, 0x370, uint32_t(reinterpret_cast<uintptr_t>(arena.definitions[scripted(modelDefinitions)])));
        if (scripted(6) == 0) put<uint32_t>(creature, 0x25E, retreatState());
        // The room tag of a room that exists (0048E6A0 reads the room's owner word), or 0.
        if (scripted(6) == 0) put<uint16_t>(creature, 0x3B9, scripted(2) ? 0 : get<uint16_t>(arena.rooms[scripted(ownRooms)], 4));
        if (scripted(4) == 0) put<uint16_t>(creature, 0x10, laterInChain(creature, 0x10)); // model tags only (pitfall of D3)
    }

    // -----------------------------------------------------------------------------------------------------------
    // Batch O1. Test devices, not models of the engine: they act only in the phases that set attackMutate (and in the
    // two callee stubs of the last O1 phase).

    constexpr uint16_t attackedIdBase = 0x070; // the tags of the arena's attacked players

    uint8_t *keeperPlayer() { return get<uint8_t *>(arena.computer, 0xE); }

    // The players of the case's player list (PlayerList +0, then CPlayer +0x3A), in order.
    std::vector<uint8_t *> listedPlayers() {
        std::vector<uint8_t *> players;
        for (uint8_t *player = sceneObject(get<uint16_t>(arena.playerList, 0)); player && players.size() < 8;
             player = sceneObject(get<uint16_t>(player, 0x3A)))
            players.push_back(player);
        return players;
    }

    // The tags of the creatures on the three players' lists (the creature a case makes when its lists are empty has
    // random links and is never one of them), and of the rooms on the keeper's and the neutral player's lists.
    std::vector<uint16_t> listedCreatureTags() {
        std::vector<uint16_t> tags;
        for (uint8_t *const player : {arena.player, arena.neutral, arena.enemy})
            for (uint16_t tag = get<uint16_t>(player, 6); modelThingTag(tag) && sceneObject(tag) && tags.size() < 64;
                 tag = get<uint16_t>(sceneObject(tag), 0x10))
                tags.push_back(tag);
        return tags;
    }
    std::vector<uint16_t> listedRoomTags() {
        std::vector<uint16_t> tags;
        for (int i = 0; i < roomSlots; ++i)
            if (const uint16_t tag = get<uint16_t>(arena.rooms[i], 4)) tags.push_back(tag);
        return tags;
    }

    // A Call to Arms coordinate (20.12): mostly a point of a tile from 4 tiles before the map to 8 behind it.
    int32_t attackCoordinate() {
        if (scripted(10) == 0) return int32_t(scripted(0x10000) << 16 | scripted(0x10000));
        return (int32_t(scripted(44)) - 4) * 4096 + int32_t(scripted(4096));
    }

    // What 004FECE0, 004FE9C0 and 004FEFC0 read again after an engine call: the keeper's flags (0x80, the event task
    // nibbles), the use bits of +0x4B6, the Call to Arms position +0x4E, the profile fields +0x4E9 to +0x4EE, the
    // counters +0x4EF and +0x4F3, the attacked players +0x9B (within the case's window), the keeper's player (+0xE: the
    // keeper or the second keeper), the Call to Arms tag (CPlayer +0x138), the links of the player list (moved forward
    // only, so the chain stays acyclic), the attacked players' creature and room lists, the creatures' links (forward
    // only), +0x16, definitions, levels and positions, the definitions' flags, the rooms' centres, types and destroyed
    // bits, and the owners of map tiles.
    void mutateForAttack() {
        uint8_t *const computer = arena.computer;
        if (scripted(6) == 0) {
            const uint32_t pick = scripted(4);
            const uint32_t change = pick == 0 ? 0x80u : pick == 1 ? scripted(16) << 18 : pick == 2 ? scripted(16) << 14
                : scripted(0x10000) << (scripted(3) * 8);
            put<uint32_t>(computer, 0, get<uint32_t>(computer, 0) ^ change);
        }
        if (scripted(8) == 0) put<uint32_t>(computer, 0x4B6, get<uint32_t>(computer, 0x4B6) ^ scripted(4) << 26);
        if (scripted(6) == 0) put<int32_t>(computer, 0x4E + 4 * scripted(3), attackCoordinate());
        if (scripted(10) == 0) put<uint16_t>(computer, 0x4E9, uint16_t(scripted(2) ? scripted(600) : scripted(0x10000)));
        if (scripted(6) == 0) computer[0x4EB + scripted(4)] = uint8_t(scripted(3) ? scripted(16) : scripted(256));
        if (scripted(10) == 0) put<int32_t>(computer, 0x4EF, scripted(2) ? 0 : int32_t(scripted(1000)));
        if (scripted(10) == 0) put<int32_t>(computer, 0x4F3, scripted(2) ? 0 : int32_t(scripted(1000)));
        if (arena.script.attackWindowBits && scripted(8) == 0)
            put<uint16_t>(computer, 0x9B, uint16_t(get<uint16_t>(computer, 0x9B) ^
                (1u << (arena.script.attackWindow + scripted(arena.script.attackWindowBits)))));
        if (scripted(16) == 0)
            put<uint32_t>(computer, 0xE, uint32_t(reinterpret_cast<uintptr_t>(keeperPlayer() == arena.player ? arena.enemy
                                                                                                         : arena.player)));
        if (scripted(8) == 0) put<uint16_t>(keeperPlayer(), 0x138, uint16_t(scripted(0x10000)));
        const auto players = listedPlayers();
        if (!players.empty() && scripted(8) == 0) {
            const uint32_t index = scripted(uint32_t(players.size()));
            const uint32_t later = index + 1 + scripted(uint32_t(players.size()) - index);
            put<uint16_t>(players[index], 0x3A, later < players.size() ? get<uint16_t>(players[later], 4) : 0);
        }
        if (scripted(10) == 0) {
            uint8_t *const slot = arena.attacked + scripted(attackedSlots) * attackedPlayerSize;
            if (scripted(2)) {
                const auto creatures = listedCreatureTags();
                const uint32_t pick = scripted(uint32_t(creatures.size()) + 1);
                put<uint16_t>(slot, 6, pick < creatures.size() ? creatures[pick] : 0);
            } else {
                const auto rooms = listedRoomTags();
                const uint32_t pick = scripted(uint32_t(rooms.size()) + 1);
                put<uint16_t>(slot, 0x36, pick < rooms.size() ? rooms[pick] : 0);
            }
        }
        if (uint8_t *const creature = anyModelCreature()) {
            if (scripted(4) == 0) put<uint16_t>(creature, 0x10, laterInChain(creature, 0x10));
            if (scripted(4) == 0) put<uint32_t>(creature, 0x16, scripted(2) ? 2u : scripted(4));
            if (scripted(6) == 0)
                put<uint32_t>(creature, 0x370, uint32_t(reinterpret_cast<uintptr_t>(arena.definitions[scripted(modelDefinitions)])));
            if (scripted(6) == 0) creature[0x403] = uint8_t(scripted(8) ? 1 + scripted(10) : scripted(256));
            if (scripted(4) == 0) put<int32_t>(creature, 0x1A + 4 * scripted(2), attackCoordinate());
        }
        if (scripted(8) == 0) {
            static const uint8_t bits[] = {model::definitionWorker, 0x10, 0x20};
            arena.definitions[scripted(modelDefinitions)][0x686] ^= bits[scripted(3)];
        }
        if (scripted(6) == 0) {
            uint8_t *const room = arena.rooms[scripted(roomSlots)];
            if (get<uint16_t>(room, 4)) {
                const uint32_t pick = scripted(4);
                if (pick == 0) put<uint16_t>(room, 0x27, uint16_t(scripted(mapWidth + 8)));
                else if (pick == 1) put<uint16_t>(room, 0x29, uint16_t(scripted(mapHeight + 8)));
                else if (pick == 2) room[0x18] = room[0x18] == 5 ? uint8_t(scripted(27)) : 5;
                else room[0x9A] ^= 1;
            }
        }
        if (scripted(8) == 0) {
            uint8_t *const tile = element(int(scripted(mapWidth)), int(scripted(mapHeight)));
            put<uint16_t>(tile, 8, uint16_t((get<uint16_t>(tile, 8) & 0xF000) | (scripted(2) ? ownId : enemyId)));
        }
    }

    // A route point of 004D0E10's record (1/256 tile), mostly on or near the map.
    int32_t routePoint() {
        if (scripted(12) == 0) return int32_t(scripted(0x10000) << 16 | scripted(0x10000));
        return (int32_t(scripted(44)) - 4) * 256 + int32_t(scripted(256));
    }

    enum : uint32_t { idRouteTest = 0xA2000001, idRouteQuery, idAttackFrontStub, idRemovalStub };

    // The two callees of 004FECE0 in the phase that replaces them on both sides (attack_management_with_stubbed_callees).
    // Each records the keeper's state, changes it as mutateForAttack does and answers 0, 1 or a value whose low byte is
    // 0 (004FECE0 tests the whole answer of 004FE9C0 and ignores that of 004FEFC0).
    int __fastcall attackFrontStub(uint8_t *computer, void *) {
        note(idAttackFrontStub); note(computer == arena.computer); note(stateDigest());
        mutateForAttack();
        const uint32_t pick = scripted(8);
        return pick < 3 ? 0 : pick == 3 ? 0x100 : pick == 4 ? 0x10000 : 1;
    }
    int __fastcall callToArmsRemovalStub(uint8_t *computer, void *) {
        note(idRemovalStub); note(computer == arena.computer); note(stateDigest());
        mutateForAttack();
        return int(scripted(4));
    }

    // -----------------------------------------------------------------------------------------------------------
    // Batch O2: the attack planner 004FAEF0. Listings: logs/native-research/o2-callees.

    enum : uint32_t { idNearestRoomStub = 0xA3000001, idLocalStrengthStub, idFurthestRoomStub };

    // The players of the planner's cases: the keeper, the neutral player, the second keeper, the attacked players.
    std::vector<uint8_t *> plannerPlayers() {
        std::vector<uint8_t *> players = {arena.player, arena.neutral, arena.enemy};
        for (uint32_t slot = 0; slot < attackedSlots; ++slot) players.push_back(arena.attacked + slot * attackedPlayerSize);
        return players;
    }

    // The 32-bit absolute value of the listings (cdq, xor, sub: 0x80000000 stays) and the 20.12 square (imul, then
    // shrd by 12: bits 12 to 43 of the signed product).
    int32_t listingAbs(int32_t value) { return value < 0 ? int32_t(0u - uint32_t(value)) : value; }
    uint32_t listingSquare(int32_t value) { return uint32_t(uint64_t(int64_t(value) * int64_t(value)) >> 12); }

    // 004C6010 (a thiscall of the player, two stack arguments, ret 8): over the player's rooms (+0x36, then +8),
    // bridges (types 8, 0x11, 0x16) passed over, the squared 20.12 distance of the room's first slab's centre (+0x2D,
    // +0x2E) from the point (x and y read again for every room), compared unsigned from 0xFFFFFFFF; each nearer room is
    // written to the output at once. Answers whether one was found.
    int mirrorNearestRoom(const dk2::CPlayer &player, const dk2::Vec3i *point, dk2::CRoom **out) {
        uint32_t best = 0xFFFFFFFFu;
        int found = 0;
        for (dk2::CRoom *room = model::firstRoom(player); room; room = model::nextRoom(*room)) {
            const uint8_t type = model::roomType(*room);
            if (type == 8 || type == 0x11 || type == 0x16) continue;
            const uint8_t *const bytes = raw(room);
            const int32_t dx = listingAbs(int32_t((uint32_t(bytes[0x2D]) << 12) - uint32_t(point->x) + 0x800u));
            const int32_t dy = listingAbs(int32_t((uint32_t(bytes[0x2E]) << 12) + 0x800u - uint32_t(point->y)));
            const uint32_t distance = listingSquare(dx) + listingSquare(dy);
            if (distance >= best) continue;
            best = distance;
            found = 1;
            *out = room;
        }
        return found;
    }
    // 004C63D0 (a thiscall of the player, ret 4): no room count (+0x10F9) answers 0 without a draw; else a number below
    // the count (005558D0, PlayerRooms.cpp line 0x25B, the seed of the world at 006E5054) and a walk over the player's
    // rooms in which every room passed over (a bridge always) takes one from it; the room at 0 that is no bridge is the
    // answer. The end of the list answers 0.
    int mirrorRandomRoom(const dk2::CPlayer &player, dk2::CRoom **out) {
        const uint8_t count = raw(&player)[0x10F9];
        if (!count) return 0;
        uint32_t pick = dk2::randomInt(count, reinterpret_cast<uint32_t *>(*at<uint8_t *>(vaWorldPointerB) + 0x15A0),
            at<char>(vaPlayerRoomsFile), 0x25B);
        for (dk2::CRoom *room = model::firstRoom(player); room; room = model::nextRoom(*room)) {
            const uint8_t type = model::roomType(*room);
            if (type != 8 && type != 0x11 && type != 0x16 && pick == 0) {
                *out = room;
                return 1;
            }
            --pick;
        }
        return 0;
    }

    // What 004FAEF0 reads again after an engine call, on top of what mutateForAttack changes (the keeper's flags, the
    // use bits of +0x4B6, the profile bytes +0x4EB to +0x4EE, the counter +0x4F3, the keeper's player +0xE, the links of
    // the player list, the attacked players' creature and room lists, the creatures' links, +0x16, definitions, levels
    // and positions, the definitions' walker flags, the rooms' centres and types): the profile bits of +0x4B2 (23 to
    // 25) and of +0x4B6 (3 to 6, 30), the flags 0x20 and 0x40, the attacker's tag +8 (always a player's), the bits of
    // +0x9B and +0x9D, the breach records (numbers 0 to 15), the start cursor +0x76, the percentage +0x4D8, the players'
    // numbers (0 to 15), statuses, alliances, Hearts and room counts, the rooms' first slabs, the map's slab links (to a
    // tile of smaller index, so every chain still ends at tile 0), the world's spell count and the spells' states.
    void mutateForPlanner() {
        mutateForAttack();
        uint8_t *const computer = arena.computer;
        if (scripted(8) == 0) put<uint32_t>(computer, 0x4B2, get<uint32_t>(computer, 0x4B2) ^ (1u << (23 + scripted(3))));
        if (scripted(8) == 0) put<uint32_t>(computer, 0, get<uint32_t>(computer, 0) ^ (scripted(2) ? 0x40u : 0x20u));
        const auto players = plannerPlayers();
        if (scripted(10) == 0) put<uint16_t>(computer, 8, get<uint16_t>(players[scripted(uint32_t(players.size()))], 4));
        if (scripted(8) == 0)
            put<uint32_t>(computer, 0x4B6, get<uint32_t>(computer, 0x4B6) ^ (scripted(5) == 0 ? 1u << 30 : 1u << (3 + scripted(4))));
        if (scripted(8) == 0) put<uint16_t>(computer, 0x9B, uint16_t(get<uint16_t>(computer, 0x9B) ^ (1u << scripted(16))));
        if (scripted(8) == 0) put<uint16_t>(computer, 0x9D, uint16_t(get<uint16_t>(computer, 0x9D) ^ (1u << scripted(16))));
        if (scripted(6) == 0) {
            uint8_t *const record = computer + 0x9F + scripted(16) * 0x41;
            if (scripted(2)) record[0x40] = uint8_t(scripted(3));
            else put<uint16_t>(record, scripted(8) * 8, uint16_t(scripted(2) ? 0 : 1 + scripted(0xFFFF)));
        }
        if (scripted(8) == 0) put<uint32_t>(computer, 0x76, scripted(mapWidth + 2) | scripted(mapHeight + 2) << 16);
        if (scripted(16) == 0) put<uint16_t>(computer, 0x4D8, uint16_t(scripted(300)));
        if (scripted(6) == 0) {
            uint8_t *const player = players[scripted(uint32_t(players.size()))];
            switch (scripted(6)) {
                case 0: player[0x10FC] = uint8_t(scripted(16)); break;
                case 1: put<int32_t>(player, 0x19A, int32_t(scripted(5))); break;
                case 2: put<uint16_t>(player, 0xB43, uint16_t(scripted(mapWidth))); break;
                case 3: put<uint16_t>(player, 0xB45, uint16_t(scripted(mapHeight))); break;
                case 4: player[0x10F9] = uint8_t(scripted(8)); break;
                default: player[0x1AE + scripted(16)] = scripted(2) ? 0 : 1; break;
            }
        }
        if (scripted(6) == 0) {
            uint8_t *const room = arena.rooms[scripted(roomSlots)];
            if (get<uint16_t>(room, 4)) room[0x2D + scripted(2)] = uint8_t(scripted(mapWidth));
        }
        if (scripted(6) == 0) {
            const uint32_t tile = scripted(mapWidth * mapHeight);
            const uint32_t target = tile ? scripted(tile) : 0;
            uint8_t *const entry = arena.map + tile * 16;
            entry[4] = uint8_t(target % mapWidth);
            entry[5] = uint8_t(target / mapWidth);
        }
        if (scripted(10) == 0) put<int32_t>(arena.world, 0x160C, int32_t(scripted(8)));
        const uint32_t spells = uint32_t(get<int32_t>(arena.player, 0x6E));
        if (spells && spells <= modelSpells && scripted(10) == 0)
            put<int32_t>(arena.spells[scripted(spells)], 1, int32_t(scripted(2) ? 2 : scripted(5)));
    }

    // 004C6010 in every phase (its contract phase runs the original): the player, the point, and the mirror's answer.
    int __fastcall nearestRoomStub(uint8_t *player, void *, const dk2::Vec3i *point, dk2::CRoom **out) {
        note(idNearestRoomStub); note(anyPlayerIndex(player)); note(uint32_t(point->x)); note(uint32_t(point->y));
        note(uint32_t(point->z));
        const int found = mirrorNearestRoom(*reinterpret_cast<dk2::CPlayer *>(player), point, out);
        if (arena.script.plannerMutate) mutateForPlanner(); // a test device of the planner's phases, after the answer
        return found;
    }

    // 004FAC40 and 004FADF0 in the phase with stubbed helpers (attack_planning_with_stubbed_helpers): each records its
    // arguments and the keeper's state, changes it as mutateForPlanner does and answers from the script: a strength
    // (mostly small, sometimes 0, negative or the largest), a room of the keeper's player or none.
    int32_t __stdcall localStrengthStub(uint8_t *player, int32_t x, int32_t y, int32_t z, int32_t radius, int32_t traps) {
        note(idLocalStrengthStub); note(anyPlayerIndex(player)); note(uint32_t(x)); note(uint32_t(y)); note(uint32_t(z));
        note(uint32_t(radius)); note(uint32_t(traps)); note(stateDigest());
        mutateForPlanner();
        const uint32_t pick = scripted(8);
        return pick == 0 ? 0 : pick == 1 ? 0x7FFFFFFF : pick == 2 ? -int32_t(1 + scripted(100)) : int32_t(scripted(2000));
    }
    uint8_t *__fastcall furthestRoomStub(uint8_t *computer, void *) {
        note(idFurthestRoomStub); note(computer == arena.computer); note(stateDigest());
        mutateForPlanner();
        std::vector<uint8_t *> rooms;
        for (uint8_t *room = sceneObject(get<uint16_t>(keeperPlayer(), 0x36)); room && rooms.size() < roomSlots;
             room = sceneObject(get<uint16_t>(room, 8)))
            rooms.push_back(room);
        const uint32_t pick = scripted(uint32_t(rooms.size()) + 1);
        return pick < rooms.size() ? rooms[pick] : nullptr;
    }

    // -----------------------------------------------------------------------------------------------------------
    // Batch DF1: the threat readers 004F9B90 and 004FA000. Listings: logs/native-research/df1-callees.

    enum : uint32_t { idAllyStub = 0xA4000001, idThreatStrengthStub };

    // The entries of 004F9B90 and 004FA000 hold the original code (the phases of batch DF1): the member stubs of batch
    // C3 hand a call on to it.
    bool threatReadersOriginal = false;
    // The message of a case that calls a reader directly (null in the handler's phases): the test device changes it.
    uint8_t *threatMessage = nullptr;

    // 004BF3D0 (a thiscall of the player, one stack argument, ret 4): 1 for the player's own tag (the low word of the
    // argument); else the byte of this player's table at +0x1AE for the other player's number (+0x10FC of the object
    // the tag names, taken without a test), zero-extended.
    int mirrorAlly(const dk2::CPlayer &player, uint16_t tag) {
        if (tag == model::tag(player)) return 1;
        return raw(&player)[0x1AE + get<uint8_t>(sceneObject(tag), 0x10FC)];
    }

    // What 004F9B90 and 004FA000 read again after an engine call, on top of what mutateForPlanner changes (the keeper's
    // flags with the event task nibbles and flag 0x40, the attacker's tag +8, the keeper's player +0xE, the links of the
    // player list, the players' creature lists and numbers, the alliance tables, the creatures' links, the rooms'
    // centres, the owners of map tiles): flag bit 30 (traps), +0x4B2 bit 30, the imprisonment chance +0x4C3, the weight
    // +0x4DA, player numbers up to 18, and the message of the case: a position message gets another tile on or just
    // around the map (never 0x7FFFFFFA, with which the search of 004F9B90 does not end), a room message another room
    // of the case (004FA133 takes the object of the tag without a test).
    void mutateForThreat() {
        mutateForPlanner();
        uint8_t *const computer = arena.computer;
        if (scripted(6) == 0) put<uint32_t>(computer, 0, get<uint32_t>(computer, 0) ^ (scripted(2) ? 0x40000000u : 0x40u));
        if (scripted(8) == 0) put<uint32_t>(computer, 0x4B2, get<uint32_t>(computer, 0x4B2) ^ 0x40000000u);
        if (scripted(6) == 0) computer[0x4C3] = uint8_t(scripted(3) ? scripted(101) : scripted(256));
        if (scripted(6) == 0) put<uint16_t>(computer, 0x4DA, uint16_t(scripted(4) ? scripted(300) : scripted(0x10000)));
        if (scripted(6) == 0) {
            const auto players = plannerPlayers();
            uint8_t *const player = players[scripted(uint32_t(players.size()))];
            if (scripted(2)) player[0x10FC] = uint8_t(scripted(19));
            else player[0x1AE + scripted(17)] = scripted(2) ? 0 : uint8_t(1 + scripted(255));
        }
        if (threatMessage && scripted(5) == 0) {
            if (get<int32_t>(threatMessage, 3) == 34) {
                const auto rooms = listedRoomTags();
                if (!rooms.empty())
                    put<uint32_t>(threatMessage, 0x23, rooms[scripted(uint32_t(rooms.size()))] | scripted(0x10000) << 16);
            } else {
                put<int32_t>(threatMessage, 0x1F, int32_t(scripted(mapWidth + 12)) - 6);
                put<int32_t>(threatMessage, 0x23, int32_t(scripted(mapHeight + 12)) - 6);
            }
        }
    }

    // 004FAC40 in the two phases with a stubbed local strength: it records its arguments and the keeper's state, changes
    // the state as mutateForThreat does and answers from the script: nothing, small strengths, whole hundreds (the
    // balance's division by 100 is then exact), negative strengths, the limits of a dword and any dword.
    int32_t __stdcall threatStrengthStub(uint8_t *player, int32_t x, int32_t y, int32_t z, int32_t radius, int32_t traps) {
        note(idThreatStrengthStub); note(anyPlayerIndex(player)); note(uint32_t(x)); note(uint32_t(y)); note(uint32_t(z));
        note(uint32_t(radius)); note(uint32_t(traps)); note(stateDigest());
        mutateForThreat();
        // Small strengths with a weight of about 100 put the balance on 0 and 1 with allies near the place: the edge of
        // "balance > 0" without a tile, which the wide answers below hardly ever reach (found by the survey of DF1). The
        // weight is put back after the device above, which would otherwise change it in most cases of several calls.
        if (arena.script.threatSmall) {
            put<uint16_t>(arena.computer, 0x4DA, uint16_t(50 * arena.script.threatSmall));
            return int32_t(scripted(4)); // every answer of the case: one wide answer would take the sums off the edge
        }
        const uint32_t pick = scripted(16);
        if (pick < 5) return 0;
        if (pick < 9) return int32_t(1 + scripted(300));
        if (pick < 11) return int32_t(100 * scripted(30));
        if (pick == 11) return -int32_t(1 + scripted(300));
        if (pick == 12) return 0x7FFFFFFF;
        if (pick == 13) return int32_t(0x80000000u);
        if (pick == 14) return int32_t(scripted(0x10000) << 16 | scripted(0x10000));
        return int32_t(scripted(40000));
    }

    // -----------------------------------------------------------------------------------------------------------
    // Batch DF2: the battle step 00503060. Listings: logs/native-research/df2-callees.

    enum : uint32_t { idTerrainAt = 0xA5000001, idSpellData, idSpellOnThing, idSpellWait, idSpellCost, idSpellTestAt,
        idSpellTestThing, idSpellCastThing, idBattleStrengthStub,
        idResponseBusy, idResponseWilling, idResponseTile };

    // 0050DD60 (world slot 0x110, one stack argument read as its low byte, ret 4): the data of a keeper spell. The
    // world's spell data (+0x1604, entries of 0x7A bytes with the spell id at +0x75, sorted by it; the count at +0x160C)
    // is searched downwards from entry min(spell, count) - 1: the entry with the id, or null at an entry with a smaller
    // id, below entry 0 and for a count or a spell of 0.
    uint8_t *mirrorSpellData(const uint8_t *world, uint8_t spell) {
        int32_t index = int32_t(spell) - 1;
        const int32_t last = get<int32_t>(world, 0x160C) - 1;
        if (index >= last) index = last;
        if (index < 0) return nullptr;
        uint8_t *const table = get<uint8_t *>(world, 0x1604);
        for (; index >= 0; --index) {
            uint8_t *const entry = table + index * 0x7A;
            if (entry[0x75] == spell) return entry;
            if (entry[0x75] < spell) return nullptr;
        }
        return nullptr;
    }
    using SpellDataSlot = uint8_t *(__fastcall *)(uint8_t *, void *, uint32_t);

    // 004BE390 (a thiscall of the player, one stack argument, ret 4): the ticks a keeper spell still has to wait. The
    // spell's entry of the player's table (+0x6E count, +0x72 entries of 17 bytes, searched as 004BAFA0 does) holds the
    // tick of its last cast at +5: 0 answers 0. Else the game tick (00517490 of the world at 006E5054) minus that tick
    // (read again after the call) is compared, signed, with the recharge time (+0x3E of the spell's data, slot 0x110 of
    // the same world, asked with the whole argument): at or above it 0, else the difference. A spell that is not in
    // the table makes the original read address 5; the mirror is never asked for one.
    int32_t mirrorSpellWait(const dk2::CPlayer &player, uint32_t argument) {
        const uint8_t *const bytes = raw(&player);
        const uint8_t spell = uint8_t(argument);
        int32_t index = int32_t(spell) - 1;
        const int32_t last = get<int32_t>(bytes, 0x6E) - 1;
        if (index >= last) index = last;
        const uint8_t *entry = nullptr;
        if (index >= 0) {
            const uint8_t *const table = get<const uint8_t *>(bytes, 0x72);
            for (; index >= 0; --index) {
                const uint8_t *const candidate = table + index * 17;
                if (spell == candidate[0]) entry = candidate;
                if (spell >= candidate[0]) break;
            }
        }
        if (!entry) fatal(3, "the wait of spell %u, which the player's table does not hold, was asked", unsigned(spell));
        if (get<int32_t>(entry, 5) == 0) return 0;
        uint8_t *const world = *at<uint8_t *>(vaWorldPointerB);
        const uint32_t tick = reinterpret_cast<dk2::CWorld *>(world)->getGameTick();
        const int32_t elapsed = int32_t(tick - get<uint32_t>(entry, 5));
        const uint8_t *const data = reinterpret_cast<SpellDataSlot>(get<void **>(world, 0)[0x110 / 4])(world, nullptr, argument);
        const int32_t recharge = get<int32_t>(data, 0x3E);
        return elapsed >= recharge ? 0 : int32_t(uint32_t(recharge) - uint32_t(elapsed));
    }

    // The states of the fight group 0x16 (00478050; 0050309D), from the table the original initialiser wrote.
    const std::vector<uint16_t> &battleFightStates() {
        static std::vector<uint16_t> pool;
        if (pool.empty())
            for (uint32_t state = 0; state < modelStates; ++state)
                if (at<uint8_t>(vaStateEntries + state * 25)[0x17] == 0x16) pool.push_back(uint16_t(state));
        if (pool.empty()) fatal(3, "the state table holds no state of the fight group");
        return pool;
    }

    // A non-zero answer of an engine function whose caller tests the whole register, sometimes with a zero low byte.
    int battleWide() {
        const uint32_t pick = scripted(8);
        return pick == 0 ? 0x100 : pick == 1 ? 0x10000 : int(1 + scripted(3));
    }

    // The things of a case of batch DF2 a fight target may name: the creatures on the players' lists and the objects.
    std::vector<uint16_t> battleThings() {
        std::vector<uint16_t> tags = listedCreatureTags();
        for (int i = 0; i < modelObjects; ++i)
            if (get<uint16_t>(arena.objects[i], 4)) tags.push_back(uint16_t(objectIdBase + i));
        return tags;
    }
    // A fight target word (+0x502 of a creature): mostly a thing of the case; sometimes 0, the tag of a creature slot
    // the case left empty (no object, the byte of 006ED540 is 0) or a thing's tag plus 0x2000. 00503060 indexes the
    // byte table 006ED540 and the object table with the whole word; the byte of index 0x2000 + tag is a byte of the
    // object table's entry 0x400 + tag / 4, which no case sets, so such a target is absent for the original, while its
    // low 12 bits name a thing that is present.
    uint16_t battleTargetWord(uint32_t pick, uint32_t choice) {
        const auto things = battleThings();
        if (things.empty() || pick < 8) return 0;
        const uint16_t thing = things[choice % things.size()];
        if (pick < 14) return uint16_t(0x2000 + thing);
        if (pick < 20) {
            for (int i = modelCreatures - 1; i >= 0; --i)
                if (!get<uint16_t>(arena.creatures[i], 4)) return uint16_t(creatureIdBase + i);
            return 0;
        }
        return thing;
    }
    // The owner (+0x2A, a CPlayer *) of a thing: a player of the case or none.
    uint8_t *battleOwner(uint32_t pick) {
        if (pick < 4) return nullptr;
        if (pick < 10) return arena.attacked + (pick % attackedSlots) * attackedPlayerSize;
        return pick < 40 ? arena.player : pick < 50 ? arena.neutral : arena.enemy;
    }
    // The mana cost (+0x58) of a keeper spell's data: around the multiples of 2499 by which 00503060 divides it, small,
    // or (seldom) above the signed range, which the original divides unsigned.
    uint32_t battleCost(uint32_t pick, uint32_t value) {
        if (pick < 40) return 2499u * (1 + value % 4) + (value >> 8) % 3 - 1;
        if (pick < 90) return value % 12000;
        if (pick < 95) return 0x80000000u + value;
        return 0xFFFFFFFFu - value % 5000;
    }
    int32_t battleMana(uint32_t pick, uint32_t value) {
        const uint8_t *const callToArms = mirrorSpellData(arena.world, 3);
        const int32_t cost = callToArms ? get<int32_t>(callToArms, 0x58) : 0;
        if (pick < 30) return int32_t(uint32_t(cost) + value % 3 - 1);
        if (pick < 85) return int32_t(value % 200000);
        return pick < 92 ? -int32_t(value % 1000) : int32_t(value << 12 | value);
    }

    // What 00503060 reads again after an engine call, on top of what mutateForAttack changes (the keeper's flags with
    // 0x80 and any other bit, the use bits of +0x4B6, the Call to Arms position +0x4E, the profile fields +0x4E9 to
    // +0x4EE, the counters +0x4EF and +0x4F3, the keeper's player +0xE (the second keeper, which shares the first one's
    // spell table in these cases), the creatures' links (forward only), +0x16, definitions, levels and positions): the
    // fight flag 8 and the flag 0x80, the profile bits +0x4B6 0 to 2 and 23 to 25 and +0x4B2 26 to 28, the threshold
    // +0x4DC, both keepers' mana and Heart tiles, the game tick, the state and the last cast of a keeper spell, the
    // flags, cost and recharge time of a spell's data, the world's spell count (upwards only: the original asks the
    // data of every number up to the count it read and reads the answer without a test), the creatures' states, fight
    // targets, health, flag 0x200000 and owners, and the bytes of 006ED540 of things that exist (in the image, where the
    // original reads them; a case ends with the image's bytes back in the arena).
    void mutateForBattle() {
        mutateForAttack();
        uint8_t *const computer = arena.computer;
        if (scripted(6) == 0)
            put<uint32_t>(computer, 0x4B6, get<uint32_t>(computer, 0x4B6) ^ (1u << (scripted(2) ? scripted(3) : 23 + scripted(3))));
        if (scripted(8) == 0) put<uint32_t>(computer, 0x4B2, get<uint32_t>(computer, 0x4B2) ^ (1u << (26 + scripted(3))));
        if (scripted(8) == 0) put<uint16_t>(computer, 0x4DC, uint16_t(scripted(3) ? scripted(600) : scripted(0x10000)));
        if (scripted(8) == 0) put<uint32_t>(computer, 0, get<uint32_t>(computer, 0) ^ (scripted(2) ? 8u : 0x80u));
        for (uint8_t *const player : {arena.player, arena.enemy}) {
            if (scripted(8) == 0) put<int32_t>(player, 0x82, battleMana(scripted(100), scripted(0x100000)));
            if (scripted(10) == 0) {
                put<uint16_t>(player, 0xB43, uint16_t(scripted(mapWidth)));
                put<uint16_t>(player, 0xB45, uint16_t(scripted(4) ? scripted(mapHeight) : scripted(0x10000)));
            }
        }
        if (scripted(8) == 0) put<uint32_t>(arena.clock, 4, scripted(2) ? 40 * scripted(1000) : scripted(100000));
        const uint32_t spells = uint32_t(get<int32_t>(arena.player, 0x6E));
        if (spells && spells <= modelSpells && scripted(6) == 0) {
            uint8_t *const entry = arena.spells[scripted(spells)];
            if (scripted(2)) put<int32_t>(entry, 1, int32_t(scripted(3) ? 3 : scripted(5)));
            else put<uint32_t>(entry, 5, scripted(2) ? 0 : get<uint32_t>(arena.clock, 4) - scripted(400));
        }
        if (scripted(6) == 0) {
            uint8_t *const data = arena.spellData[scripted(modelSpellData)];
            const uint32_t pick = scripted(3);
            if (pick == 0) put<uint32_t>(data, 0x54, get<uint32_t>(data, 0x54) ^ (4u << scripted(3)));
            else if (pick == 1) put<uint32_t>(data, 0x58, battleCost(scripted(100), scripted(0x10000)));
            else put<int32_t>(data, 0x3E, int32_t(scripted(400)));
        }
        if (scripted(10) == 0) {
            const int32_t raised = int32_t(scripted(modelSpellData + 1));
            if (raised > get<int32_t>(arena.world, 0x160C)) put<int32_t>(arena.world, 0x160C, raised);
        }
        if (uint8_t *const creature = anyModelCreature()) {
            switch (scripted(7)) {
                case 0: {
                    const auto &fights = battleFightStates();
                    put<uint32_t>(creature, 0x25E, scripted(2) ? fights[scripted(uint32_t(fights.size()))] : scripted(modelStates));
                    break;
                }
                case 1: put<uint16_t>(creature, 0x502, battleTargetWord(scripted(100), scripted(64))); break;
                case 2: put<int32_t>(creature, 0x40, int32_t(scripted(2) ? scripted(3000) : scripted(40))); break;
                case 3: put<uint32_t>(creature, 0x3E6, get<uint32_t>(creature, 0x3E6) ^ model::flagNeverPicked); break;
                case 4: put<uint32_t>(creature, 0x2A, uint32_t(reinterpret_cast<uintptr_t>(battleOwner(scripted(100))))); break;
                default: break;
            }
        }
        if (scripted(6) == 0) {
            const auto things = battleThings();
            if (!things.empty()) {
                const uint16_t tag = things[scripted(uint32_t(things.size()))];
                *at<uint8_t>(vaObjectPresence + tag) = scripted(3) ? uint8_t(1 + scripted(255)) : 0;
            }
        }
    }

    // World slot 0x68, 00509480 (one stack argument: a position): the terrain data of the tile of a position. The engine
    // takes the map element of the position (slot 0x1D4) and the terrain record of its type byte (+0xA, slot 0x70).
    // MODEL: one of the arena's terrain records by the tile's hash (the map of the model's cases carries no terrain
    // types). It records the creature whose position was handed in (00503060 passes the address of the fighter's +0x1A).
    uint8_t *__fastcall worldTerrainAtStub(uint8_t *world, void *, const dk2::Vec3i *position) {
        const int index = slotIndex(arena.creatures, position);
        note(idTerrainAt); note(world == arena.world); note(uint32_t(index));
        note(index < 0 ? 0u : uint32_t(raw(position) - arena.creatures[index]));
        note(uint32_t(position->x)); note(uint32_t(position->y));
        uint8_t *const terrain = arena.terrain[tileHash(position->x >> 12, position->y >> 12, 21) & 7];
        if (arena.script.battleMutate) mutateForBattle(); // a test device of the phases of batch DF2, after the answer
        return terrain;
    }
    // World slot 0x110, 0050DD60: the engine's search (mirrorSpellData; its contract phase compares the mirror with the
    // original code). The callers push a dword; the function reads its low byte.
    uint8_t *__fastcall worldSpellDataStub(uint8_t *world, void *, uint32_t spell) {
        note(idSpellData); note(world == arena.world); note(spell & 0xFF);
        uint8_t *const data = mirrorSpellData(world, uint8_t(spell));
        note(uint32_t(slotIndex(arena.spellData, data)));
        if (arena.script.battleMutate) mutateForBattle(); // a test device of the phases of batch DF2, after the answer
        return data;
    }
    // World slot 0x250, 005177B0 (one stack argument, read as a byte by slot 0x110): is the spell cast on a thing. The
    // engine answers the byte at +0x11 of the entry of the table 006FCE40 for the cast type (+0x77) of the spell's data,
    // 0 for a type above 6; the table is filled at run time and empty in the image. MODEL: the answer is the script's,
    // 0 or a non-zero value (00503612 tests the whole register).
    int __fastcall worldSpellOnThingStub(uint8_t *world, void *, uint32_t spell) {
        note(idSpellOnThing); note(world == arena.world); note(spell & 0xFF);
        const int answer = scripted(256) < arena.script.battleThingCast ? battleWide() : 0;
        if (arena.script.battleMutate) mutateForBattle(); // a test device of the phases of batch DF2
        return answer;
    }

    // 004FAC40 in the phase with a stubbed local strength: it records its arguments and the keeper's state, changes the
    // state as mutateForBattle does and answers from the script, mostly on and around the threshold +0x4DC as it is
    // after the device (00503119 reads the word, zero-extended, after the call and compares signed).
    int32_t __stdcall battleStrengthStub(uint8_t *player, int32_t x, int32_t y, int32_t z, int32_t radius, int32_t traps) {
        note(idBattleStrengthStub); note(anyPlayerIndex(player)); note(uint32_t(x)); note(uint32_t(y)); note(uint32_t(z));
        note(uint32_t(radius)); note(uint32_t(traps)); note(stateDigest());
        mutateForBattle();
        const int32_t threshold = int32_t(get<uint16_t>(arena.computer, 0x4DC));
        switch (scripted(10)) {
            case 0: return threshold;
            case 1: case 2: case 3: return threshold + 1;
            case 4: return threshold - 1;
            case 5: return 0;
            case 6: return -int32_t(1 + scripted(100));
            case 7: return 0x7FFFFFFF;
            case 8: return int32_t(0x80000000u);
            default: return int32_t(scripted(70000));
        }
    }
}

// Batch DF1. 004BF3D0: is the player of the tag an ally of this player. The stub answers as the engine's function does
// (mirrorAlly; its contract phase compares the mirror with the original code). The original pushes the tag as a dword;
// the function reads its low word.
int dk2::CPlayer::isAlly(uint16_t tag) {
    note(idAllyStub); note(anyPlayerIndex(this)); note(tag);
    const int ally = mirrorAlly(*this, tag);
    if (arena.script.threatMutate) mutateForThreat(); // a test device of the phases of batch DF1, after the answer
    return ally;
}

// Batch DF2. The keeper spell interface of 00503060 (every function a thiscall of the keeper's player). The spell
// argument is recorded as its low byte: the original pushes a dword whose upper bytes it never wrote (00503606), and
// the real functions read the byte (world slots 0x10C and 0x110, "cmp bl, 4").
//
// 004BE390: the ticks the spell still has to wait, as the engine's function answers (mirrorSpellWait; its contract
// phase compares the mirror with the original code).
int dk2::CPlayer::sub_4BE390(int spell) {
    note(idSpellWait); note(anyPlayerIndex(this)); note(uint32_t(spell) & 0xFF);
    const int wait = mirrorSpellWait(*this, uint32_t(spell));
    if (arena.script.battleMutate) mutateForBattle(); // a test device of the phases of batch DF2, after the answer
    return wait;
}

// 004BE560: the mana cost of a keeper spell. From the listing: the cost (+0x58) of the spell's data (slot 0x110 of the
// world at 006E5054); only for spell 4 it is multiplied by a count of the player's creatures. MODEL: the cost of the
// data, for any spell; from the script when the world has no data of the spell (the real function would read address
// 0x58). 00503060 asks for spell 3.
int dk2::CPlayer::GetNumberOfCreaturesOfType_SpellShot(int spell) {
    note(idSpellCost); note(anyPlayerIndex(this)); note(uint32_t(spell) & 0xFF);
    const uint8_t *const data = mirrorSpellData(arena.world, uint8_t(spell));
    const int cost = data ? get<int32_t>(data, 0x58) : int(scripted(3000));
    if (arena.script.battleMutate) mutateForBattle(); // a test device of the phases of batch DF2, after the answer
    return cost;
}

// 004BB8A0 (three stack arguments: the spell, a position, a flag): may the player cast the spell at the position.
// MODEL: the answer is the script's (the test is engine code the test does not run): 0 or a non-zero value. In the
// phases with the test device it sometimes changes the position, which 00503060 hands to the cast as the same object.
// A property may give a rule of its own for the places (spellPlaceForTest).
namespace { bool (*spellPlaceForTest)(int x, int y) = nullptr; }
int dk2::CPlayer::sub_4BB8A0(int spell, int position, int flag) {
    auto *const at = reinterpret_cast<dk2::Vec3i *>(intptr_t(position));
    if (spellPlaceForTest) return spellPlaceForTest(at->x >> 12, at->y >> 12);
    note(idSpellTestAt); note(anyPlayerIndex(this)); note(uint32_t(spell) & 0xFF); note(uint32_t(at->x));
    note(uint32_t(at->y)); note(uint32_t(at->z)); note(uint32_t(flag)); note(stateDigest());
    const bool refused = scripted(256) < arena.script.battleRefuse;
    if (arena.script.battleMutate) {
        if (scripted(2) == 0) {
            at->x += int32_t(scripted(0x3000));
            at->z ^= int32_t(scripted(0x100));
        }
        mutateForBattle();
    }
    return refused ? 0 : battleWide();
}

// 004BBA40 (three stack arguments: the spell, a thing's tag, a flag): may the player cast the spell on the thing.
// MODEL: the answer is the script's, as above. The original pushes the tag as a dword with a zero upper word.
int dk2::CPlayer::sub_4BBA40(int spell, uint16_t target, int flag) {
    note(idSpellTestThing); note(anyPlayerIndex(this)); note(uint32_t(spell) & 0xFF); note(target); note(uint32_t(flag));
    note(stateDigest());
    const bool refused = scripted(256) < arena.script.battleRefuse;
    if (arena.script.battleMutate) mutateForBattle(); // a test device of the phases of batch DF2
    return refused ? 0 : battleWide();
}

// 004BBF90 (three stack arguments: the spell, a thing's tag, a flag): the player casts the spell on the thing. MODEL:
// the cast is engine code the test does not run; the stub takes mana from the player, as a cast does, so both sides'
// state is compared after it, and answers from the script (00503060 does not read the answer).
int dk2::CPlayer::sub_4BBF90(int spell, uint16_t target, int flag) {
    note(idSpellCastThing); note(anyPlayerIndex(this)); note(uint32_t(spell) & 0xFF); note(target); note(uint32_t(flag));
    note(stateDigest());
    uint8_t *const player = reinterpret_cast<uint8_t *>(this);
    put<int32_t>(player, 0x82, int32_t(get<uint32_t>(player, 0x82) - scripted(800)));
    if (arena.script.battleMutate) mutateForBattle(); // a test device of the phases of batch DF2
    return int(scripted(3));
}

// Batch O1. 004D0E60 (stdcall: creature, target, flags), the route test of the attack front 004FE9C0. From the listing:
// it writes bits 17 to 19 of the creature's +0x3E6 from the flags ((flags & 6) << 16 | (flags & 0x80) << 12, the other
// bits kept), sets the navigation globals 006EC9D0 to 006EC9E4 from the creature, its player and its definition, asks
// 004D0E10 for a route from the creature to the target (both shifted right by 4, mode -2) into a record of its own and
// answers 1 when the record's +0x10 is not 0, else 0. MODEL: the answer is the script's (the navigation is engine code
// the test does not run); the navigation globals are not written (image data, which the test requires unchanged).
BOOL dk2::CCreature_route2_4D0E60(CCreature *creature, Vec3i *target, char flags) {
    note(idRouteTest); note(creatureIndex(creature)); note(uint32_t(target->x)); note(uint32_t(target->y));
    note(uint32_t(target->z)); note(uint8_t(flags)); note(stateDigest());
    if (!creature) fatal(3, "the route test was called without a creature");
    uint8_t *const bytes = raw(creature);
    const uint32_t bits = uint8_t(flags);
    put<uint32_t>(bytes, 0x3E6, (get<uint32_t>(bytes, 0x3E6) & 0xFFF1FFFFu) | ((((bits & 6) << 4) | (bits & 0x80)) << 12));
    if (arena.script.plannerRecord) note(reinterpret_cast<uint8_t *>(target) == arena.computer + 0x4E); // batch O2
    const bool found = scripted(256) < arena.script.routeTestDensity;
    if (arena.script.attackMutate) mutateForAttack();
    if (arena.script.plannerMutate) mutateForPlanner(); // batch O2: a test device of its phases
    return found ? TRUE : FALSE;
}

// Batch O1. 004D0E10 (cdecl, six arguments), the route query of the attack front. From the listing: it hands its six
// arguments and the byte 006A11F0 minus 1 to 004D0320, which writes the four coordinates to the record's +0 to +0xC and
// 0 to +0x10, then the navigation's answer to +0x10; the navigation writes the route's next point to +0x14 and +0x18.
// The record is a stack object of the caller, so only whether it is given is recorded. MODEL: the answer and the point
// are the script's; the answer is sometimes a value whose low byte is 0 (004FE9C0 tests the whole dword).
int __cdecl dk2::MyGlobNav_route2_4D0E10(int *record, int fromX, int fromY, int toX, int toY, int mode) {
    note(idRouteQuery); note(record != nullptr); note(uint32_t(fromX)); note(uint32_t(fromY)); note(uint32_t(toX));
    note(uint32_t(toY)); note(uint32_t(mode)); note(stateDigest());
    record[0] = fromX;
    record[1] = fromY;
    record[2] = toX;
    record[3] = toY;
    record[4] = 0;
    if (scripted(256) < arena.script.routeQueryDensity) {
        const uint32_t pick = scripted(8);
        record[4] = pick == 0 ? 0x100 : pick == 1 ? 0x10000 : pick == 2 ? int(1 + scripted(1000)) : 1;
        record[5] = routePoint();
        record[6] = routePoint();
    }
    if (arena.script.attackMutate) mutateForAttack();
    return record[4];
}

// -----------------------------------------------------------------------------------------------------------------
// Stubs with a declaration in Flame's headers. The original code reaches them through hook(), a reconstruction by an
// ordinary call.

int dk2::CPlayer::hasThingInHand(int16_t tag) { // 004BCAE0: reads the low word of its argument
    note(idHandHolds); note(playerIndex(this)); note(uint16_t(tag));
    const int holds = mirrorHandHolds(*this, uint16_t(tag));
    if (arena.script.prisonMutate) mutateForPrisoners(); // batch D3: a test device of its phases
    if (arena.script.retreatMutate) mutateForRetreat(sceneObject(uint16_t(tag))); // batch D4 likewise
    return holds;
}

int dk2::CPlayer::fun_4BCAB0(uint32_t index, uint16_t *out) { // 004BCAB0: the output is a stack word of the caller
    note(idHandItem); note(playerIndex(this)); note(index);
    return mirrorHandItem(*this, index, out);
}

// 004BC500 CPlayer::takeThingInHand(tag). From the listing: refuses (0) a thing already in the hand, a tag without an
// object, a full hand and a thing without health (virtual slot 0x28); a creature also when another player holds it
// captive (+0x4A3 not 0 and its owner is not this player; the engine then calls 0048EE90), when it is never picked up
// (flag 0x200000), in state 0x33 or 0x34, or when the change to state 0x4E fails. Success: flag 1 set, flag 0x8000
// cleared, +0x4BF = game tick, +0x64, +0x66 and +0x68 cleared, the tag appended to the hand; returns 1.
// MODEL: whether the state change fails is the script's answer; the engine's other effects of the state change are not
// modelled.
int dk2::CPlayer::takeThingInHand(uint16_t tag) {
    uint8_t *const player = raw(this);
    note(idTake); note(playerIndex(this)); note(tag); note(modelDigest());
    if (arena.script.creatureMutate) mutateForCreatures(sceneObject(tag)); // batch D1: a test device of its phases
    if (arena.script.prisonMutate) mutateForPrisoners(); // batch D3: a test device of its phases
    if (arena.script.retreatMutate) mutateForRetreat(sceneObject(tag)); // batch D4: a test device of its phases
    if (mirrorHandHolds(*this, tag)) return 0;
    uint8_t *const thing = sceneObject(tag);
    if (!thing) return 0;
    if (player[0x1BF] >= player[0x1C0]) return 0;
    if (get<int32_t>(thing, 0x40) <= 0) return 0;
    if (get<uint32_t>(thing, 0x12) == model::thingIsObject) {
        // 004BC575: an object whose data record has flag 0x30 at +0xF4 loses its word +0xF4. (The engine's further
        // handling by object type, 004BC597 to 004BC5E0, is not modelled.)
        if (get<const uint8_t *>(thing, 0x12D)[0xF4] & 0x30) put<uint16_t>(thing, 0xF4, 0);
    } else if (get<uint32_t>(thing, 0x12) == model::thingIsCreature) {
        if (get<uint16_t>(thing, 0x4A3) != 0 && get<uint16_t>(thing, 0x28) != get<uint16_t>(player, 4)) return 0;
        const uint32_t flags = get<uint32_t>(thing, 0x3E6);
        if (flags & model::flagNeverPicked) return 0;
        const uint32_t state = get<uint32_t>(thing, 0x25E);
        if (state == 0x33 || state == 0x34) return 0;
        if (scripted(256) < arena.script.refuseDensity) return 0;
        put<uint32_t>(thing, 0x25E, model::stateInHand);
        put<uint32_t>(thing, 0x3E6, (flags | model::flagInHand) & ~model::flag8000);
        put<uint32_t>(thing, 0x4BF, modelTick());
        put<uint16_t>(thing, 0x64, 0);
        put<uint16_t>(thing, 0x66, 0);
        put<uint16_t>(thing, 0x68, 0);
    }
    put<uint16_t>(player, 0xB2 + player[0x1BF] * 2u, tag);
    ++player[0x1BF];
    return 1;
}

// 004BC710 CPlayer::dropThingFromHand(position, angle). From the listing: 0 only for an empty hand; else the last tag
// leaves the hand; a creature gets flag 1 cleared, +0x4BF = game tick, state 0x4C, the position at +0xF6 (three
// dwords) and the angle word at +0xF4 and +0x102; returns 1. Both arguments are recorded by value (they are stack
// objects of the caller). MODEL: where the creature lands and what the engine links it to is not modelled.
int dk2::CPlayer::dropThingFromHand(Vec3i *position, uint16_t *angle) {
    uint8_t *const player = raw(this);
    note(idDrop); note(playerIndex(this)); note(uint32_t(position->x)); note(uint32_t(position->y));
    note(uint32_t(position->z)); note(*angle); note(modelDigest());
    if (arena.script.creatureMutate) // batch D1: a test device of its phases (the creature leaving the hand)
        mutateForCreatures(player[0x1BF] ? sceneObject(get<uint16_t>(player, 0xB2 + (player[0x1BF] - 1) * 2u)) : nullptr);
    if (arena.script.prisonMutate) mutateForPrisoners(); // batch D3: a test device of its phases
    if (arena.script.retreatMutate) // batch D4: a test device of its phases (the creature leaving the hand)
        mutateForRetreat(player[0x1BF] ? sceneObject(get<uint16_t>(player, 0xB2 + (player[0x1BF] - 1) * 2u)) : nullptr);
    if (!player[0x1BF]) return 0;
    --player[0x1BF];
    uint8_t *const thing = sceneObject(get<uint16_t>(player, 0xB2 + player[0x1BF] * 2u));
    if (thing && slotIndex(arena.creatures, thing) >= 0) {
        put<uint32_t>(thing, 0x3E6, get<uint32_t>(thing, 0x3E6) & ~model::flagInHand);
        put<uint32_t>(thing, 0x4BF, modelTick());
        put<uint32_t>(thing, 0x25E, model::stateDropped);
        put<int32_t>(thing, 0xF6, position->x);
        put<int32_t>(thing, 0xFA, position->y);
        put<int32_t>(thing, 0xFE, position->z);
        put<uint16_t>(thing, 0xF4, *angle);
        put<uint16_t>(thing, 0x102, *angle);
    }
    return 1;
}

// 004BFBD0 CPlayer::fun_4BFBD0(creature): prepares a creature for a pick-up. From the listing: puts it into state 0x4B
// (unless its job class, 00478A20, already is 0x4B), clears +0x66 and +0x68, sets +0x2CC to the game tick; returns 1,
// or 0 when the state change fails twice. MODEL: the failure is the script's answer; the engine's other effects of the
// state change are not modelled.
int dk2::CPlayer::fun_4BFBD0(CCreature *creature) {
    uint8_t *const thing = raw(creature);
    note(idPrepareLift); note(playerIndex(this)); note(creatureIndex(creature)); note(modelDigest());
    if (arena.script.creatureMutate) mutateForCreatures(creature); // batch D1: a test device of its phases
    if (arena.script.prisonMutate) mutateForPrisoners(); // batch D3: a test device of its phases
    if (arena.script.retreatMutate) mutateForRetreat(thing); // batch D4: a test device of its phases
    if (scripted(256) < arena.script.refuseDensity) return 0;
    put<uint32_t>(thing, 0x25E, model::stateBeforePickUp);
    put<uint16_t>(thing, 0x66, 0);
    put<uint16_t>(thing, 0x68, 0);
    put<uint32_t>(thing, 0x2CC, modelTick());
    return 1;
}

int dk2::CPlayer::fun_4DC760() { // 004DC760
    note(idPortalCapacity); note(playerIndex(this));
    const int capacity = mirrorPortalCapacity(*this);
    if (arena.script.jobMutate) mutateForJobs(); // batch D2: a test device of its phases, after the answer
    return capacity;
}

int dk2::CPlayer::fun_4DCCE0() { // 004DCCE0
    note(idCountedCreatures); note(playerIndex(this));
    const int counted = mirrorCountedCreatures(*this);
    if (arena.script.jobMutate) mutateForJobs(); // batch D2: a test device of its phases, after the answer
    return counted;
}

// 0048B120 CCreature::fun_48B120: grants a level. From the listing: nothing at level 10 and for a creature without
// health; else the level rises by one; returns the level in al. MODEL: the engine's recalculation of health and of
// the creature's other values is not modelled.
// Batch D1 adds two test devices: inert in the property phase of the level grant switch (nothing recorded, nothing
// changed, the call counted outside the compared state), and mutating in the phase with the grant changing state.
uint8_t dk2::CCreature::fun_48B120() {
    uint8_t *const thing = raw(this);
    if (inertLevelGrant) {
        ++inertLevelGrantCalls;
        return thing[0x403];
    }
    note(idLevelUp); note(creatureIndex(this)); note(modelDigest());
    if (thing[0x403] != 10 && get<int32_t>(thing, 0x40) > 0) ++thing[0x403];
    if (arena.script.grantMutate) mutateForCreatures(thing);
    return thing[0x403];
}

BOOL dk2::CCreature::_belongsTo(int16_t tag) { // 0048E6A0: reads the low word of its argument
    note(idCanBePicked); note(creatureIndex(this)); note(uint16_t(tag));
    const BOOL may = mirrorCanBePicked(*this, uint16_t(tag));
    if (arena.script.jobMutate) mutateForJobs(); // batch D2: a test device of its phases, after the answer
    if (arena.script.prisonMutate) mutateForPrisoners(); // batch D3: a test device of its phases
    if (arena.script.retreatMutate) mutateForRetreat(raw(this)); // batch D4: a test device of its phases
    return may;
}

// Three answers of the engine the attack response asks for, from the script. They stand for code the test
// does not run; the first two are asked for a creature, the third for a map tile.
BOOL dk2::CCreature::fun_4888C0_checkState() { // 004888C0
    note(idResponseBusy); note(creatureIndex(this));
    const bool busy = scripted(256) < arena.script.responseBusy;
    if (arena.script.responseMutate) mutateForRetreat(raw(this));
    return busy ? battleWide() : 0;
}
BOOL dk2::CCreature::fun_45A6D0(int32_t argument) { // 0045A6D0
    note(idResponseWilling); note(creatureIndex(this)); note(uint32_t(argument));
    const bool unwilling = scripted(256) < arena.script.responseUnwilling;
    if (arena.script.responseMutate) mutateForRetreat(raw(this));
    return unwilling ? 0 : battleWide();
}
BOOL dk2::MyMapElement::sub_454110() { // 00454110
    note(idResponseTile); note(uint32_t(raw(this) - arena.map));
    if (arena.script.responseMutate && scripted(8) == 0) mutateForResponse();
    return scripted(256) < arena.script.responseBlocked ? battleWide() : 0;
}

BOOL dk2::CCreature::fun_48F350() { // 0048F350
    note(idStateInSet); note(creatureIndex(this));
    const BOOL inSet = mirrorStateInSet(*this);
    // Batch D2: a test device of its phases. 004FA8D0 reads this creature's state again after the call (004FAA44).
    if (arena.script.jobMutate && scripted(3) == 0) put<uint32_t>(raw(this), 0x25E, jobTestState());
    if (arena.script.prisonMutate) mutateForPrisoners(); // batch D3: a test device of its phases
    if (arena.script.retreatMutate) mutateForRetreat(raw(this)); // batch D4: a test device of its phases
    return inSet;
}

BOOL dk2::CCreature::fun_485210() { // 00485210
    note(idStateIdle); note(creatureIndex(this));
    const BOOL idle = mirrorStateIdle(*this);
    // Batch D3: a test device of its phases. 005006D0 reads the next thing on the tile after the call (00500AA0).
    if (arena.script.prisonMutate) mutateForPrisoners();
    return idle;
}

int dk2::CState::fun_478050() { // 00478050
    note(idStateGroup); note(creatureIndex(raw(this) - 0x24E));
    const int group = mirrorStateGroup(*this);
    // Batch D4: a test device of its phases. 004FF260 reads the creature again after the call (004FF37F onward).
    if (arena.script.retreatMutate) mutateForRetreat(raw(this) - 0x24E);
    if (arena.script.battleMutate) mutateForBattle(); // batch DF2 likewise (00503060 reads the flags after the call)
    return group;
}

int dk2::CState::sub_478A20() { // 00478A20
    note(idJobClass); note(creatureIndex(raw(this) - 0x24E));
    return mirrorJobClass(*this);
}

uint32_t dk2::CWorld::getGameTick() { // 00517490
    note(idGameTick); note(raw(this) == arena.world);
    const uint32_t tick = mirrorGameTick(*this);
    // Batch D2: a test device of its phases. The tick is asked only for a creature whose dropped counter is at most
    // 0x12C, and 00503690 reads that creature's state again after the call (005038B3): such creatures change state.
    if (arena.script.jobMutate)
        for (auto &creature : arena.creatures)
            if (get<uint16_t>(creature, 4) && get<uint16_t>(creature, 0x46D) <= model::droppedCounterLimit && scripted(3) == 0)
                put<uint32_t>(creature, 0x25E, jobTestState());
    if (arena.script.prisonMutate) mutateForPrisoners(); // batch D3: a test device of its phases
    // Batch D4: a test device of its phases. 004FF260 asks the tick only for a creature whose dropped counter is at
    // most 0x12C, and reads that creature again after the call (004FF39D, 004FF469).
    if (arena.script.retreatMutate)
        for (auto &creature : arena.creatures)
            if (get<uint16_t>(creature, 4) && get<uint16_t>(creature, 0x46D) <= model::droppedCounterLimit && scripted(2) == 0)
                mutateForRetreat(creature);
    if (arena.script.battleMutate) mutateForBattle(); // batch DF2: a test device of its phases, after the answer
    return tick;
}

#elif defined(EQ_MODEL_CASES)

    // -----------------------------------------------------------------------------------------------------------
    // The accessor layer against the offsets, widths and signedness of the listings.
    bool modelAccessorsMatch() {
        static uint8_t block[0x1200];
        for (size_t i = 0; i < sizeof(block); ++i) block[i] = uint8_t(0x80 ^ (i * 167u + (i >> 8) * 29u + 13u));
        const auto &thing = *reinterpret_cast<const dk2::CCreature *>(block);
        const auto &definition = *reinterpret_cast<const dk2::MyCreatureDataObj *>(block);
        const auto &player = *reinterpret_cast<const dk2::CPlayer *>(block);
        const auto &room = *reinterpret_cast<const dk2::CRoom *>(block);
        const auto &computer = *reinterpret_cast<const dk2::MyComputerPlayer *>(block);
        bool ok = true;
        const auto check = [&ok](const char *name, int64_t value, int64_t expected) {
            if (value == expected) return;
            std::fprintf(stderr, "model accessor %s: %lld, the listing's field holds %lld\n", name, value, expected);
            ok = false;
        };
        check("tag", model::tag(thing), get<uint16_t>(block, 0x04));
        check("thingType", model::thingType(thing), get<uint32_t>(block, 0x12));
        check("mapWhoType", model::mapWhoType(thing), get<uint32_t>(block, 0x16)); // batch O1
        check("owner", model::owner(thing), get<uint16_t>(block, 0x28));
        check("position", reinterpret_cast<const uint8_t *>(&model::position(thing)) - block, 0x1A);
        check("level", model::level(thing), block[0x403]);
        check("health", model::health(thing), get<int32_t>(block, 0x40));
        check("experience", model::experience(thing), get<uint32_t>(block, 0x3FF));
        check("stateFlags", model::stateFlags(thing), get<uint32_t>(block, 0x3E6));
        check("droppedCounter", model::droppedCounter(thing), get<uint16_t>(block, 0x46D));
        check("roomTag", model::roomTag(thing), get<uint16_t>(block, 0x3B9));
        check("state", reinterpret_cast<const uint8_t *>(&model::state(thing)) - block, 0x24E);
        check("stateId", model::stateId(thing), get<uint32_t>(block, 0x25E));
        check("droppedToDoJob", model::droppedToDoJob(thing), get<int32_t>(block, 0x2BC));
        check("definition", int64_t(reinterpret_cast<uintptr_t>(model::definition(thing))), get<uint32_t>(block, 0x370));
        check("definitionFlags", model::definitionFlags(definition), block[0x686]);
        check("isWorker", model::isWorker(definition), block[0x686] & 1);
        check("baseHealth", model::baseHealth(definition), get<uint16_t>(block, 0x692));
        check("baseThreat", model::baseThreat(definition), get<uint16_t>(block, 0x698));
        check("baseExperience", model::baseExperience(definition), get<uint16_t>(block, 0x6B5));
        check("field787", model::field787(definition), block[0x787]);
        check("jobSlots", model::jobSlots(definition), block[0x78B]);
        check("jobSlot", model::jobSlot(definition, 3) - block, 0x628 + 18);
        check("jobClass", model::jobClass(model::jobSlot(definition, 3)), block[0x628 + 18 + 5]);
        check("handCount", model::handCount(player), block[0x1BF]);
        check("handCapacity", model::handCapacity(player), block[0x1C0]);
        check("hand", reinterpret_cast<const uint8_t *>(&player.thingsInHand[0]) - block, 0xB2);
        check("roomType", model::roomType(room), block[0x18]);
        check("roomDestroyed", model::roomDestroyed(room), block[0x9A] & 1);
        check("skillLevel", model::skillLevel(computer), (get<uint32_t>(block, 0x4B2) >> 19) & 0xF);
        check("prisonerHandling", model::prisonerHandling(computer), (get<uint32_t>(block, 0x4B6) >> 28) & 3);
        // Batch DF1: the imprisonment marks, the word +0x3F7 of a creature (004F9C5E, 004F9C87).
        check("imprisonMarks", raw(&model::imprisonMarks(const_cast<dk2::CCreature &>(thing))) - block, 0x3F7);
        // The chains: the accessor must read the listing's link word. Each link is given an object of its own.
        static uint8_t targets[8][8];
        const auto link = [&](size_t offset, int target) {
            const uint16_t id = uint16_t(0xF00 + target);
            put<uint16_t>(block, offset, id);
            *at<uint8_t *>(vaSceneObjects + uint32_t(id) * 4) = targets[target];
        };
        link(0x06, 0); link(0x0A, 1); link(0x0C, 2); link(0x10, 3); link(0x36, 4); link(0x238, 5); link(0x08, 6);
        check("firstCreature", raw(model::firstCreature(player)) - targets[0], 0);
        check("firstObject", raw(model::firstObject(player)) - targets[0], 8);
        check("firstOccupant", raw(model::firstOccupant(room)) - targets[0], 8);
        check("nextOnTile", raw(model::nextOnTile(thing)) - targets[0], 16);
        check("nextOwned", raw(model::nextOwned(thing)) - targets[0], 24);
        check("firstRoom", raw(model::firstRoom(player)) - targets[0], 32);
        check("nextOccupant", raw(model::nextOccupant(thing)) - targets[0], 40);
        check("nextRoom", raw(model::nextRoom(room)) - targets[0], 48);
        // Batch D3: the next object of the same owner (+0x10, the link of target 3) and the head of a tile's thing list
        // (the word at MyMapElement +0, given target 7).
        check("nextOwnedObject", raw(model::nextOwnedObject(thing)) - targets[0], 24);
        static uint8_t tile[16];
        for (size_t i = 0; i < sizeof(tile); ++i) tile[i] = uint8_t(0xA5 ^ (i * 59u));
        const auto &element = *reinterpret_cast<const dk2::MyMapElement *>(tile);
        check("tileOwner", model::tileOwner(element), get<uint16_t>(tile, 8) & 0xFFF);
        put<uint16_t>(tile, 0, 0xF07);
        *at<uint8_t *>(vaSceneObjects + 0xF07u * 4) = targets[7];
        check("firstOnTile", raw(model::firstOnTile(element)) - targets[0], 56);
        for (int target = 0; target < 8; ++target) *at<uint8_t *>(vaSceneObjects + uint32_t(0xF00 + target) * 4) = nullptr;
        // Batch D3: an object's type byte (+0x12C), its data record (+0x12D, unaligned) and the byte +0xF4 of the record.
        static uint8_t object[0x160], data[0x100];
        for (size_t i = 0; i < sizeof(object); ++i) object[i] = uint8_t(0x3C ^ (i * 101u));
        for (size_t i = 0; i < sizeof(data); ++i) data[i] = uint8_t(0x5A ^ (i * 37u));
        put<uint32_t>(object, 0x12D, uint32_t(reinterpret_cast<uintptr_t>(data)));
        const auto &objectThing = *reinterpret_cast<const dk2::CObject *>(object);
        check("objectType", model::objectType(objectThing), object[0x12C]);
        check("objectData", model::objectData(objectThing) - data, 0);
        check("objectDataFlags", model::objectDataFlags(objectThing), data[0xF4]);
        // The level tables: signed words at the displacement of the instruction plus twice the level, the product
        // with the zero-extended base divided by 100 toward zero. Checked against the arithmetic of 004FBDC4.
        uint8_t *const tables = at<uint8_t>(vaLevelTables);
        static const int16_t words[] = {100, 150, -150, 32767, -32768, 0, 1, -1, 99, 101};
        static const uint16_t bases[] = {0, 1, 99, 100, 1000, 0x7FFF, 0x8000, 0xFFFF};
        for (const unsigned table : {model::healthByLevel, model::threatByLevel, model::experienceByLevel})
            for (const int16_t word : words)
                for (const uint16_t base : bases)
                    for (const unsigned level : {0u, 1u, 2u, 10u, 0x7Fu, 0x80u, 0xFFu}) {
                        put<int16_t>(tables, table + level * 2, word);
                        const int64_t product = int64_t(word) * int64_t(base);
                        const int64_t expected = level == 1 ? int64_t(base) : product / 100;
                        check("scaledByLevel", model::scaledByLevel(table, uint8_t(level), base), expected);
                        put<int16_t>(tables, table + level * 2, 0);
                    }
        // The job table as the original initialiser wrote it: the room type and the test function of each job.
        struct Job { uint8_t room; uint32_t test; };
        static const Job jobs[model::jobCount] = {{0, 0}, {0, 0}, {0, 0}, {6, 0x00502E90}, {7, 0x00502EF0},
            {0x0A, 0x004B4C20}, {0, 0}, {0x0C, 0x00484940}, {0, 0}, {0, 0}};
        for (unsigned job = 0; job < model::jobCount; ++job) {
            const uint32_t test = get<uint32_t>(model::jobEntry(job), 1);
            check("jobRoomType", model::jobRoomType(job), jobs[job].room);
            check("job test function", test ? test - aao::recon::imageDelta : 0, jobs[job].test);
        }
        check("jobRoomType above the table", model::jobRoomType(model::jobCount), 0);
        check("jobEntry", model::jobEntry(0) - at<uint8_t>(vaJobRooms), 0);
        check("stateKind", reinterpret_cast<const uint8_t *>(&dk2::g_stateEntries[7].f16) - at<uint8_t>(vaStateEntries), 7 * 25 + 0x16);
        check("stateGroupOf", reinterpret_cast<const uint8_t *>(&dk2::g_stateEntries[7].stateGroupIdx) - at<uint8_t>(vaStateEntries), 7 * 25 + 0x17);
        return ok;
    }

    // -----------------------------------------------------------------------------------------------------------
    // The generated state. prepare() has built the keeper, the players, the rooms and the map as for every phase;
    // this adds what the creature functions read. Offsets are those of the listings.

    // States by what the original table says about them, filled once from the table the original initialiser wrote:
    // group 2 (the group is then the one of the state behind it), group 0xF (00485210), group 0x16 (00478A8B) and
    // kind 7 (skipped by every pick-up routine).
    std::vector<uint16_t> statePools[4];

    uint32_t modelState(Rng &rng) {
        static const uint16_t special[] = {0x33, 0x34, 0x4B, 0x4C, 0x4E, 0x88, 0xC1, 0xD1, 0xFF, 0x100, 0x101};
        const uint32_t pick = rng.below(100);
        if (pick < 30) return special[rng.below(uint32_t(std::size(special)))];
        if (pick < 50) {
            const auto &pool = statePools[rng.below(4)];
            if (!pool.empty()) return pool[rng.below(uint32_t(pool.size()))];
        }
        return rng.below(modelStates);
    }

    // A word a level table, a base value or a counter may hold: mostly ordinary, sometimes at the limits of the
    // operand (0x7FFF, 0x8000, 0xFFFF), so a sign extension read as a zero extension is a difference.
    uint16_t modelWord(Rng &rng, uint32_t ordinary) {
        static const uint16_t limits[] = {0, 1, 0x7FFF, 0x8000, 0x8001, 0xFFFF, 0xFF00, 0x00FF};
        return rng.chance(85) ? uint16_t(rng.below(ordinary)) : limits[rng.below(uint32_t(std::size(limits)))];
    }
    uint8_t modelLevel(Rng &rng) {
        static const uint8_t limits[] = {0, 11, 0x7F, 0x80, 0xFF};
        return rng.chance(92) ? uint8_t(1 + rng.below(10)) : limits[rng.below(uint32_t(std::size(limits)))];
    }

    void modelPush() {
        std::memcpy(at<uint8_t>(vaLevelTables), arena.levelTables, sizeof(arena.levelTables));
        std::memcpy(at<uint8_t>(vaJobSlotDummy), arena.jobStatic, 6);
        *at<uint8_t>(vaJobSlotGuard) = arena.jobStatic[6];
        // Batch DF2: the byte table 006ED540 of a case of 00503060 (the test device changes it in the image).
        if (arena.script.battleRecord) std::memcpy(at<uint8_t>(vaObjectPresence), arena.presence, sizeof(arena.presence));
    }
    void modelPull() {
        std::memcpy(arena.jobStatic, at<uint8_t>(vaJobSlotDummy), 6);
        arena.jobStatic[6] = *at<uint8_t>(vaJobSlotGuard);
        if (arena.script.battleRecord) std::memcpy(arena.presence, at<uint8_t>(vaObjectPresence), sizeof(arena.presence));
    }
    // After a model phase the image's data is as the engine's was before it (the image data check follows).
    void modelRestoreImage() {
        const auto restore = [](uint32_t address, size_t size) {
            std::memcpy(at<uint8_t>(address), pristine.data() + (address - imageBase), size);
        };
        restore(vaLevelTables, sizeof(arena.levelTables));
        restore(vaJobSlotDummy, 6);
        restore(vaJobSlotGuard, 1);
        restore(vaObjectPresence, sizeof(arena.presence)); // batch DF2
    }

    void linkOnTile(uint8_t *thing, uint16_t tag) {
        uint8_t *const tile = element(get<int32_t>(thing, 0x1A) >> 12, get<int32_t>(thing, 0x1E) >> 12);
        put<uint16_t>(thing, 0xC, get<uint16_t>(tile, 0));
        put<uint16_t>(tile, 0, tag);
    }

    void prepareModel(Rng &rng) {
        Script &script = arena.script;
        uint8_t *const computer = arena.computer;
        uint8_t *const world = arena.world;
        script.modelCallees = 1;
        static const uint8_t refusal[] = {0, 0, 0, 20, 90};
        script.refuseDensity = refusal[rng.below(5)];
        static const uint8_t slots[] = {0, 40, 160, 255, 255};
        script.slotDensity = slots[rng.below(5)];

        // The game tick (CWorld +4 -> +4), around the limit 0x12C of the anti-thrash rule and far above it.
        static const uint32_t ticks[] = {0, 1, 0x12B, 0x12C, 0x12D, 0x7FFFFFFF, 0x80000000u, 0xFFFFFFFFu};
        const uint32_t tick = rng.chance(60) ? 0x200 + rng.below(100000) : rng.chance(50) ? rng.below(0x260) : ticks[rng.below(8)];
        put<uint32_t>(world, 4, uint32_t(reinterpret_cast<uintptr_t>(arena.clock)));
        put<uint32_t>(arena.clock, 4, tick);
        // World slot 0x114 answers this dword; 00502E90 asks the spell state of every number from 1 up to it, so it is
        // a small count as in the game (0 and below: no spell).
        static const int32_t counts[] = {0, 0, 1, -1, int32_t(0x80000000u)};
        put<int32_t>(world, 0x160C, rng.chance(80) ? int32_t(rng.below(24)) : counts[rng.below(5)]);

        // The level tables and the portal capacity bytes of Obj6F2550.
        rng.fill(arena.levelTables, sizeof(arena.levelTables));
        const bool wildTables = rng.chance(15);
        for (size_t offset = 0xE1; offset + 2 <= 0x3BB; offset += 2)
            put<uint16_t>(arena.levelTables, offset, wildTables ? modelWord(rng, 600) : uint16_t(50 + rng.below(450)));
        arena.levelTables[0x364] = rng.chance(70) ? uint8_t(rng.below(20)) : rng.byte();
        arena.levelTables[0x365] = rng.chance(70) ? uint8_t(rng.below(8)) : rng.byte();
        arena.jobStatic[6] = rng.chance(50) ? 1 : uint8_t(rng.byte() & 0xFE);
        if (!(arena.jobStatic[6] & 1)) rng.fill(arena.jobStatic, 6);

        // The players: a second keeper, the player numbers and the alliance tables, the keeper spell tables.
        uint8_t *const players[] = {arena.player, arena.neutral, arena.enemy};
        put<uint32_t>(arena.enemy, 0, 0xDEAD3000u);
        put<uint16_t>(arena.enemy, 4, enemyId);
        setObject(enemyId, arena.enemy);
        const uint32_t firstNumber = rng.below(6);
        for (int i = 0; i < 3; ++i) {
            players[i][0x10FC] = uint8_t((firstNumber + uint32_t(i) * (1 + rng.below(2))) % 6);
            for (int other = 0; other < 6; ++other) players[i][0x1AE + other] = rng.chance(50) ? 0 : uint8_t(1 + rng.below(3));
        }
        const uint32_t spellCount = rng.chance(10) ? 0 : 1 + rng.below(modelSpells);
        uint8_t spellId = 0;
        for (uint32_t i = 0; i < spellCount; ++i) {
            spellId = uint8_t(spellId + 1 + rng.below(3));
            arena.spells[i][0] = spellId;
            put<int32_t>(arena.spells[i], 1, rng.chance(70) ? int32_t(rng.below(5)) : int32_t(rng.next32() ^ (rng.next32() << 16)));
        }
        put<int32_t>(arena.player, 0x6E, int32_t(spellCount));
        put<uint32_t>(arena.player, 0x72, uint32_t(reinterpret_cast<uintptr_t>(arena.spells)));
        put<int32_t>(arena.neutral, 0x6E, 0);
        put<int32_t>(arena.enemy, 0x6E, 0);

        // Rooms: the owner word (+0x1D) every room has in the game.
        std::vector<uint16_t> roomTags;
        for (int i = 0; i < roomSlots; ++i) {
            uint8_t *const room = arena.rooms[i];
            if (!get<uint16_t>(room, 4)) continue;
            put<uint16_t>(room, 0x1D, rng.chance(92) ? (i < ownRooms ? ownId : neutralId) : enemyId);
            roomTags.push_back(get<uint16_t>(room, 4));
            // The room's first slab (+0x2D, +0x2E) is a tile of a room, as in the game: the room slot search starts
            // there and follows the map's slab links.
            uint8_t *const slab = element(room[0x2D], room[0x2E]);
            if (!(get<uint16_t>(slab, 2) & 0xFFF) && rng.chance(90))
                put<uint16_t>(slab, 2, uint16_t(get<uint16_t>(slab, 2) | (get<uint16_t>(room, 4) & 0xFFF)));
        }

        // Creature definitions. Definition 0 is mostly a worker; every definition is mostly one that can be picked up.
        for (int i = 0; i < modelDefinitions; ++i) {
            uint8_t *const definition = arena.definitions[i];
            rng.fill(definition, sizeof(arena.definitions[0]));
            uint8_t flags = uint8_t(rng.byte() & 0xFC);
            if (rng.chance(i == 0 ? 85 : 8)) flags |= model::definitionWorker;
            if (rng.chance(90)) flags |= model::definitionPickable;
            definition[0x686] = flags;
            put<uint16_t>(definition, 0x692, modelWord(rng, 4000));
            put<uint16_t>(definition, 0x698, modelWord(rng, 400));
            put<uint16_t>(definition, 0x6B5, modelWord(rng, 3000));
            definition[0x787] = rng.chance(80) ? uint8_t(rng.below(6)) : rng.byte();
            definition[0x78B] = uint8_t(rng.below(13));
            for (int slot = 0; slot < 12; ++slot)
                definition[0x628 + slot * 6 + 5] = rng.chance(75) ? uint8_t(3 + rng.below(5)) : uint8_t(rng.below(14));
        }

        // The map's thing lists (the word at +0 of an element) start empty; every thing below is linked on its tile.
        for (int tile = 0; tile < mapWidth * mapHeight; ++tile) put<uint16_t>(arena.map + tile * 16, 0, 0);

        // Creatures. Most are the keeper's; the lists are chains of tags (+0x10) from the player's +6.
        const int creatures = rng.chance(8) ? 0 : 1 + int(rng.below(modelCreatures));
        uint16_t heads[3] = {0, 0, 0};
        std::vector<uint16_t> own;
        for (int i = creatures - 1; i >= 0; --i) {
            uint8_t *const creature = arena.creatures[i];
            const uint16_t tag = uint16_t(creatureIdBase + i);
            const uint32_t pick = rng.below(100);
            const int side = pick < 70 ? 0 : pick < 85 ? 2 : 1;
            const uint16_t owner = get<uint16_t>(players[side], 4);
            rng.fill(creature, modelCreatureFill);
            put<uint32_t>(creature, 0, uint32_t(reinterpret_cast<uintptr_t>(thingVtable)));
            put<uint16_t>(creature, 4, tag);
            put<uint16_t>(creature, 0x10, heads[side]);
            heads[side] = tag;
            put<uint32_t>(creature, 0x12, model::thingIsCreature);
            // Anywhere on the map, or on the first slab of a room (where a drop of 005006D0 looks for creatures).
            uint32_t tileX = rng.below(mapWidth), tileY = rng.below(mapHeight);
            if (!roomTags.empty() && rng.chance(25)) {
                const uint8_t *const room = sceneObject(roomTags[rng.below(uint32_t(roomTags.size()))]);
                tileX = room[0x2D];
                tileY = room[0x2E];
            }
            put<int32_t>(creature, 0x1A, int32_t(tileX << 12 | rng.below(0x1000)));
            put<int32_t>(creature, 0x1E, int32_t(tileY << 12 | rng.below(0x1000)));
            put<int32_t>(creature, 0x22, int32_t(rng.below(0x2000)));
            put<uint16_t>(creature, 0x28, owner);
            uint8_t *const definition = arena.definitions[rng.chance(30) ? 0 : rng.below(modelDefinitions)];
            put<uint32_t>(creature, 0x370, uint32_t(reinterpret_cast<uintptr_t>(definition)));
            const uint8_t level = modelLevel(rng);
            creature[0x403] = level;
            // Health: none, a share of the full health at the level (the retreat and training rules compare with a
            // percentage of it), or any value.
            const int32_t full = level == 1 ? int32_t(get<uint16_t>(definition, 0x692))
                : int32_t(get<int16_t>(arena.levelTables, 0xE1 + level * 2u)) * int32_t(get<uint16_t>(definition, 0x692)) / 100;
            const uint32_t healthPick = rng.below(100);
            put<int32_t>(creature, 0x40, healthPick < 8 ? -int32_t(rng.below(3))
                : healthPick < 70 ? int32_t(int64_t(full) * int64_t(rng.below(121)) / 100)
                : healthPick < 90 ? int32_t(1 + rng.below(5000)) : int32_t(rng.next32() ^ (rng.next32() << 16)));
            // The state object: its creature (+8), the state (+0x10), the mood (+0x3C), the job it was dropped for
            // (+0x6E), the byte the worker's job class reads (+0x98) and the state behind a group 2 state (+0xDF).
            put<uint32_t>(creature, 0x24E + 8, uint32_t(reinterpret_cast<uintptr_t>(creature)));
            put<uint32_t>(creature, 0x25E, modelState(rng));
            put<int32_t>(creature, 0x28A, rng.chance(80) ? 0 : int32_t(rng.below(4)));
            put<int32_t>(creature, 0x2BC, rng.chance(85) ? 0 : int32_t(1 + rng.below(9)));
            creature[0x2E6] = rng.chance(85) ? uint8_t(rng.below(6)) : 6;
            put<uint32_t>(creature, 0x32D, modelState(rng));
            put<uint16_t>(creature, 0x238, 0);
            put<uint16_t>(creature, 0x3B9, roomTags.empty() || rng.chance(55) ? 0 : roomTags[rng.below(uint32_t(roomTags.size()))]);
            put<uint16_t>(creature, 0x3CB, rng.chance(85) ? 0 : get<uint16_t>(players[rng.below(3)], 4));
            put<uint32_t>(creature, 0x3D1, rng.chance(85) ? 0 : 1 + rng.below(3));
            uint32_t flags = (rng.next32() ^ (rng.next32() << 16)) & ~(model::flagInHand | model::flag8000 | model::flagNeverPicked);
            if (rng.chance(8)) flags |= model::flag8000;
            if (rng.chance(4)) flags |= model::flagNeverPicked;
            put<uint32_t>(creature, 0x3E6, flags);
            uint32_t flags2 = rng.next32() ^ (rng.next32() << 16);
            if (rng.chance(90)) flags2 &= ~0x100u;
            put<uint32_t>(creature, 0x3EA, flags2);
            const uint32_t required = level == 1 ? uint32_t(get<uint16_t>(definition, 0x6B5)) : 1000;
            put<uint32_t>(creature, 0x3FF, rng.chance(70) ? rng.below(required * 2 + 2) : rng.chance(50) ? required
                : rng.next32() ^ (rng.next32() << 16));
            put<uint16_t>(creature, 0x453, rng.chance(92) ? 0 : uint16_t(1 + rng.below(3)));
            put<uint16_t>(creature, 0x46D, rng.chance(50) ? uint16_t(0x128 + rng.below(10)) : modelWord(rng, 0x400));
            creature[0x46F] = rng.chance(50) ? rng.byte() : uint8_t(rng.byte() & ~9);
            put<uint16_t>(creature, 0x4A3, rng.chance(88) ? 0 : get<uint16_t>(players[rng.below(3)], 4));
            put<uint32_t>(creature, 0x4B3, rng.chance(92) ? 0 : rng.chance(50) ? 1 + rng.below(3) : 0x80000000u);
            setObject(tag, creature);
            linkOnTile(creature, tag);
            if (side == 0) own.push_back(tag);
        }
        for (int i = 0; i < 3; ++i) put<uint16_t>(players[i], 6, heads[i]);

        // The creatures of the keeper's rooms (+0xA of a room, then +0x238 of a creature): each creature is in the
        // list of at most one room. A creature of the keeper may be in any of the keeper's rooms; a creature of another
        // player only in a prison (type 0xB), where it is mostly the keeper's captive: +0x3CB then holds the keeper's
        // tag, which is one of the conditions under which 0048E6A0 lets the keeper pick it up.
        std::vector<uint16_t> ownRoomTags, prisons;
        for (int i = 0; i < ownRooms; ++i)
            if (const uint16_t tag = get<uint16_t>(arena.rooms[i], 4)) {
                ownRoomTags.push_back(tag);
                if (arena.rooms[i][0x18] == 0xB) prisons.push_back(tag);
            }
        for (int i = 0; i < creatures; ++i) {
            uint8_t *const creature = arena.creatures[i];
            const bool mine = get<uint16_t>(creature, 0x28) == ownId;
            const auto &candidates = mine ? ownRoomTags : prisons;
            if (candidates.empty() || !rng.chance(mine ? 40 : 70)) continue;
            uint8_t *const room = sceneObject(candidates[rng.below(uint32_t(candidates.size()))]);
            put<uint16_t>(creature, 0x238, get<uint16_t>(room, 0xA));
            put<uint16_t>(room, 0xA, get<uint16_t>(creature, 4));
            if (!mine && rng.chance(75)) {
                put<uint16_t>(creature, 0x3CB, ownId);
                put<uint16_t>(creature, 0x4A3, rng.chance(20) ? ownId : 0);
            }
        }

        // Objects of the keeper (+0xA of the player, then +0x10): the type byte, the data record and the flags the
        // specials routine reads.
        const int objects = rng.chance(30) ? 0 : 1 + int(rng.below(modelObjects));
        uint16_t objectHead = 0;
        for (int i = objects - 1; i >= 0; --i) {
            uint8_t *const object = arena.objects[i];
            const uint16_t tag = uint16_t(objectIdBase + i);
            rng.fill(object, sizeof(arena.objects[0]));
            rng.fill(arena.objectData[i], sizeof(arena.objectData[0]));
            put<uint32_t>(object, 0, uint32_t(reinterpret_cast<uintptr_t>(objectVtable)));
            put<uint16_t>(object, 4, tag);
            put<uint16_t>(object, 0x10, objectHead);
            objectHead = tag;
            put<uint32_t>(object, 0x12, model::thingIsObject);
            put<int32_t>(object, 0x1A, int32_t(rng.below(mapWidth) << 12 | rng.below(0x1000)));
            put<int32_t>(object, 0x1E, int32_t(rng.below(mapHeight) << 12 | rng.below(0x1000)));
            put<uint16_t>(object, 0x28, ownId);
            put<int32_t>(object, 0x40, rng.chance(90) ? int32_t(1 + rng.below(1000)) : 0);
            object[0x12C] = rng.chance(60) ? uint8_t(rng.below(130)) : rng.byte();
            put<uint32_t>(object, 0x12D, uint32_t(reinterpret_cast<uintptr_t>(arena.objectData[i])));
            setObject(tag, object);
            linkOnTile(object, tag);
        }
        put<uint16_t>(arena.player, 0xA, objectHead);

        // The hand: up to the capacity, holding creatures of the keeper (flagged and in state 0x4E, as a pick-up
        // leaves them) and objects. Every tag in the hand has an object: 005036F3 reads it without a test.
        uint8_t *const player = arena.player;
        const uint32_t capacity = rng.chance(10) ? 0 : rng.chance(70) ? 1 + rng.below(8) : 64;
        uint32_t held = rng.chance(45) ? 0 : rng.below(std::min<uint32_t>(capacity, 6) + 1);
        if (rng.chance(5)) held = std::min<uint32_t>(capacity + 1, 64);
        if (own.empty() && !objectHead) held = 0;
        for (uint32_t i = 0; i < held; ++i) {
            uint16_t tag = objectHead;
            if (!own.empty() && (!objectHead || rng.chance(80))) {
                tag = own[rng.below(uint32_t(own.size()))];
                uint8_t *const creature = sceneObject(tag);
                put<uint32_t>(creature, 0x3E6, get<uint32_t>(creature, 0x3E6) | model::flagInHand);
                put<uint32_t>(creature, 0x25E, model::stateInHand);
            }
            put<uint16_t>(player, 0xB2 + i * 2, tag);
        }
        player[0x1BF] = uint8_t(held);
        player[0x1C0] = uint8_t(capacity);

        // The keeper's task byte, retreat percentage and minimum army (profile fields the creature functions read).
        computer[0x4C4] = rng.chance(80) ? uint8_t(rng.below(101)) : rng.byte();
        computer[0x4D7] = rng.chance(80) ? uint8_t(rng.below(12)) : rng.byte();
    }

    // The mode's own argument, drawn after the model.
    uint8_t *modelCreature(Rng &rng) { return arena.creatures[rng.below(modelCreatures)]; }

    bool isContract(Mode mode) {
        return (mode >= Mode::ContractHandHolds && mode <= Mode::ContractFindRoomOfType) ||
               mode == Mode::ContractNearestRoom || mode == Mode::ContractRandomRoom || // batch O2
               mode == Mode::ContractIsAlly ||                                         // batch DF1
               mode == Mode::ContractSpellData || mode == Mode::ContractSpellWait;     // batch DF2
    }
    // Batch D1: the functions under test on the model, and their phases with test devices.
    bool isArmyReadiness(Mode mode) {
        return mode == Mode::ArmyReadiness || mode == Mode::ArmyReadinessMutatingGrant || mode == Mode::ArmyReadinessGrantOff;
    }
    bool isTrainingMoves(Mode mode) { return mode == Mode::TrainingMoves || mode == Mode::TrainingMovesMutating; }
    // Batch D2.
    bool isResearcherRoom(Mode mode) { return mode == Mode::ResearcherRoom || mode == Mode::ResearcherRoomMutating; }
    bool isResearchJobTest(Mode mode) { return mode == Mode::ResearchJobTest || mode == Mode::ResearchJobTestNativeRoom; }
    bool isTrainingJobTest(Mode mode) {
        return mode == Mode::TrainingJobTest || mode == Mode::TrainingJobTestNativeReadiness ||
               mode == Mode::TrainingJobTestGrantOff;
    }
    bool isJobMoves(Mode mode) {
        return mode == Mode::JobMoves || mode == Mode::JobMovesNativeTests || mode == Mode::JobMovesMutating ||
               mode == Mode::JobMovesGrantOff;
    }
    bool isBatchD2(Mode mode) {
        return isResearcherRoom(mode) || isResearchJobTest(mode) || isTrainingJobTest(mode) || isJobMoves(mode);
    }
    // Batch D3.
    bool isAngryCreatureDisposal(Mode mode) {
        return mode == Mode::AngryCreatureDisposal || mode == Mode::AngryCreatureDisposalMutating;
    }
    bool isSpecialActivation(Mode mode) { return mode == Mode::SpecialActivation || mode == Mode::SpecialActivationMutating; }
    bool isPrisonerMoves(Mode mode) { return mode == Mode::PrisonerMoves || mode == Mode::PrisonerMovesMutating; }
    bool isBatchD3(Mode mode) {
        return isAngryCreatureDisposal(mode) || isSpecialActivation(mode) || isPrisonerMoves(mode) ||
               mode == Mode::MessagesWithDisposal;
    }
    // Batch D4 (it replaced the last probe, probe_retreat).
    bool isWoundedRetreat(Mode mode) { return mode == Mode::WoundedRetreat || mode == Mode::WoundedRetreatMutating; }
    // Batch O1.
    bool isAttackFront(Mode mode) { return mode == Mode::AttackFront || mode == Mode::AttackFrontMutating; }
    bool isCallToArmsRemoval(Mode mode) { return mode == Mode::CallToArmsRemoval || mode == Mode::CallToArmsRemovalMutating; }
    bool isAttackManagement(Mode mode) {
        return mode == Mode::AttackManagement || mode == Mode::AttackManagementNativeCallees ||
               mode == Mode::AttackManagementMutating || mode == Mode::AttackManagementStubbedCallees;
    }
    bool isBatchO1(Mode mode) { return isAttackFront(mode) || isCallToArmsRemoval(mode) || isAttackManagement(mode); }
    // Batch O2.
    bool isPlannerMode(Mode mode) {
        return mode == Mode::AttackPlanning || mode == Mode::AttackPlanningNativeCallees ||
               mode == Mode::AttackPlanningMutating || mode == Mode::AttackPlanningTest17Policy ||
               mode == Mode::AttackPlanningStubbedHelpers;
    }
    bool isPlannerHelper(Mode mode) {
        return mode == Mode::LocalStrength || mode == Mode::FurthestRoom || mode == Mode::TilePosition ||
               mode == Mode::LevelThreat;
    }
    bool isBatchO2(Mode mode) { return isPlannerMode(mode) || isPlannerHelper(mode); } // and the two contracts
    // Batch DF1.
    bool isPositionThreat(Mode mode) {
        return mode == Mode::PositionThreat || mode == Mode::PositionThreatNativeStrength ||
               mode == Mode::PositionThreatMutating || mode == Mode::PositionThreatStubbedStrength;
    }
    bool isRoomThreat(Mode mode) {
        return mode == Mode::RoomThreat || mode == Mode::RoomThreatNativeStrength || mode == Mode::RoomThreatMutating ||
               mode == Mode::RoomThreatStubbedStrength;
    }
    bool isThreatHandler(Mode mode) {
        return mode == Mode::MessagesThreatReaders || mode == Mode::MessagesNativeThreatReaders;
    }
    bool isBatchDF1(Mode mode) { return isPositionThreat(mode) || isRoomThreat(mode) || isThreatHandler(mode); } // and the contract
    // Batch DF2.
    bool isBattleStep(Mode mode) {
        return mode == Mode::BattleStep || mode == Mode::BattleStepNativeStrength || mode == Mode::BattleStepMutating ||
               mode == Mode::BattleStepStubbedStrength;
    }
    bool isAttackResponse(Mode mode) { return mode == Mode::AttackResponse || mode == Mode::AttackResponseMutating; }
    bool isModelMode(Mode mode) {
        return isContract(mode) || isArmyReadiness(mode) || isTrainingMoves(mode) || isBatchD2(mode) ||
               isBatchD3(mode) || isWoundedRetreat(mode) || isBatchO1(mode) || isBatchO2(mode) || isBatchDF1(mode) ||
               isBattleStep(mode) || isAttackResponse(mode);
    }

    // Batch D1. The skill level (+0x4B2 bits 19 to 22) and the creatures' levels around it.
    uint32_t prepareSkill(Rng &rng) {
        const uint32_t skill = rng.chance(85) ? rng.below(11) : rng.below(16);
        put<uint32_t>(arena.computer, 0x4B2, (get<uint32_t>(arena.computer, 0x4B2) & ~(0xFu << 19)) | skill << 19);
        return skill;
    }
    std::vector<uint8_t *> ownCreatures() {
        std::vector<uint8_t *> list;
        for (uint8_t *creature = sceneObject(get<uint16_t>(arena.player, 6)); creature && list.size() < modelCreatures;
             creature = sceneObject(get<uint16_t>(creature, 0x10)))
            list.push_back(creature);
        return list;
    }
    bool modelWorker(const uint8_t *creature) {
        return (get<const uint8_t *>(creature, 0x370)[0x686] & model::definitionWorker) != 0;
    }
    // Held by a captor, as the policies mean it: the word +0x3CB names somebody else than the creature's owner. In its
    // own keeper's Combat Pit a fighter carries its own keeper's tag there and is nobody's captive.
    bool modelHeld(const uint8_t *creature) {
        const uint16_t word = get<uint16_t>(creature, 0x3CB);
        return word != 0 && word != get<uint16_t>(creature, 0x28);
    }
    // A creature with its own keeper's tag in the word: a fighter of the own Pit, or one the hand has taken out of it.
    bool modelOwnPitWord(const uint8_t *creature) {
        return get<uint16_t>(creature, 0x3CB) != 0 && !modelHeld(creature);
    }
    uint8_t levelAround(Rng &rng, uint32_t skill) {
        if (rng.chance(10)) return modelLevel(rng);
        const int level = int(skill) - 3 + int(rng.below(5));
        return uint8_t(std::clamp(level, 0, 10));
    }

    // 004FAB10: the number of non-workers around the minimum army; levels around the skill level, sometimes all
    // below it (the grant walk's two conditions on the number below it), sometimes none.
    void prepareArmyReadiness(Mode mode, Rng &rng) {
        const uint32_t skill = prepareSkill(rng);
        const auto own = ownCreatures();
        const uint32_t shape = rng.below(100);
        int fighters = 0;
        for (uint8_t *creature : own) {
            if (modelWorker(creature)) continue;
            ++fighters;
            if (shape < 15) creature[0x403] = skill ? uint8_t(rng.below(skill)) : 0;  // every one below
            else if (shape < 25) creature[0x403] = uint8_t(skill + rng.below(3));    // none below
            else creature[0x403] = levelAround(rng, skill);
        }
        arena.computer[0x4D7] = rng.chance(80) ? uint8_t(std::max(0, fighters - 2 + int(rng.below(3)))) : rng.byte();
        arena.script.grantMutate = mode == Mode::ArmyReadinessMutatingGrant;
    }

    // States 00478050 answers 0xD or 0x10 for (the groups that keep a creature where it is on each path of 004FF5C0),
    // from the table the original initialiser wrote.
    const std::vector<uint16_t> &stayStates() {
        static std::vector<uint16_t> pool;
        if (pool.empty())
            for (uint32_t state = 0; state < modelStates; ++state) {
                const uint8_t group = at<uint8_t>(vaStateEntries + state * 25)[0x17];
                if (group == 0xD || group == 0x10) pool.push_back(uint16_t(state));
            }
        return pool;
    }

    // 004FF5C0: Training Rooms and Combat Pits of the keeper, the room being built, the level limit 006F28FC (the level
    // tables +0x3AC), and creatures at the boundaries of its tests (three quarters of the experience a level needs and
    // of the full health).
    void prepareTrainingMoves(Mode mode, Rng &rng) {
        uint8_t *const computer = arena.computer;
        prepareSkill(rng);
        for (int i = 0; i < ownRooms; ++i) {
            uint8_t *const room = arena.rooms[i];
            if (!get<uint16_t>(room, 4)) continue;
            if (rng.chance(80)) room[0x9A] = uint8_t(room[0x9A] & ~1);
        }
        static const uint8_t tokens[] = {0, 7, 0x10, 0x87, 0x90, 0x0B, 0x8B};
        computer[0x98] = rng.chance(85) ? tokens[rng.below(uint32_t(std::size(tokens)))] : rng.byte();
        arena.levelTables[0x3AC] = rng.chance(80) ? uint8_t(1 + rng.below(10)) : rng.byte();
        const auto &stay = stayStates();
        for (uint8_t *creature : ownCreatures()) {
            const uint8_t *const definition = get<const uint8_t *>(creature, 0x370);
            const uint8_t level = creature[0x403];
            if (rng.chance(50)) {
                int32_t needed = get<uint16_t>(definition, 0x6B5);
                if (level != 1) {
                    needed = int32_t(get<int16_t>(arena.levelTables, 0x1B9 + level * 2u)) * needed / 100;
                    needed = std::clamp(needed, 0, 0xFFFE);
                }
                const int32_t quarters = int32_t((uint32_t(needed) & 0xFFFF) * 3u) / 4;
                put<int32_t>(creature, 0x3FF, quarters - 1 + int32_t(rng.below(3)));
            }
            if (rng.chance(35)) {
                const int32_t base = get<uint16_t>(definition, 0x692);
                const uint32_t full = uint32_t(level == 1 ? base : int32_t(get<int16_t>(arena.levelTables, 0xE1 + level * 2u)) * base / 100);
                put<int32_t>(creature, 0x40, int32_t((full * 3u) >> 2) - 1 + int32_t(rng.below(3)));
            }
            if (!stay.empty() && rng.chance(25)) put<uint32_t>(creature, 0x25E, stay[rng.below(uint32_t(stay.size()))]);
            if (rng.chance(40)) put<uint16_t>(creature, 0x46D, uint16_t(0x12B + rng.below(3)));
        }
        arena.script.creatureMutate = mode == Mode::TrainingMovesMutating;
    }

    // Batch D2. 004FA8D0: researchers (job class 3 in a slot) from none to several, so that "fewer than two" sits on
    // its boundary; the portal capacity around the number of creatures with state flag 2 (equal included); the states
    // the function tests for; dropped counters around the anti-thrash limit.
    void prepareResearcherRoom(Rng &rng) {
        for (auto &definition : arena.definitions)
            if (rng.chance(55))
                for (int slot = 0; slot < 12; ++slot)
                    if (definition[0x628 + slot * 6 + 5] == 3 || rng.chance(10))
                        definition[0x628 + slot * 6 + 5] = uint8_t(rng.chance(80) ? 4 + rng.below(4) : rng.below(3));
        uint32_t counted = 0;
        for (uint8_t *creature : ownCreatures()) {
            if (rng.chance(15)) {
                static const uint32_t states[] = {0x4C, 0xC4, 0xC5, 0xD1, 0xFF, 0x4B};
                put<uint32_t>(creature, 0x25E, states[rng.below(uint32_t(std::size(states)))]);
            }
            if (rng.chance(30)) put<uint16_t>(creature, 0x46D, uint16_t(0x12B + rng.below(3)));
            counted += (get<uint32_t>(creature, 0x3E6) & model::flagCounted) != 0;
        }
        if (rng.chance(60)) {
            arena.levelTables[0x364] = uint8_t(std::max(0, int(counted) - 1 + int(rng.below(3))));
            arena.levelTables[0x365] = rng.chance(60) ? 0 : uint8_t(rng.below(3));
        }
    }

    // 00502E90: the world's spell count on the boundary of the loop (the id of a spell awaiting research, or one
    // below it), and Libraries.
    void prepareResearchJobTest(Rng &rng) {
        const uint32_t count = uint32_t(get<int32_t>(arena.player, 0x6E));
        if (count && rng.chance(45)) {
            uint8_t *const spell = arena.spells[rng.below(count)];
            put<int32_t>(spell, 1, 2);
            put<int32_t>(arena.world, 0x160C, int32_t(spell[0]) - int32_t(rng.below(2)));
        }
        prepareResearcherRoom(rng);
    }

    // A world seed whose first draw of 100 (005558D0) is below 10: the second part of 00503690 runs when nothing draws
    // before it.
    void seedForWorkerMoves(Rng &rng) {
        for (int attempt = 0; attempt < 1000; ++attempt) {
            uint32_t seed = rng.next32(), copy = seed;
            if (draw(100, &copy) < 10) {
                worldSeed() = seed;
                return;
            }
        }
    }

    // 00503690: rooms of the job table's types, workers of job class 5 (00478A20: +0x3D1 or the state's byte +0x98),
    // the hand on and around its capacity, the second part reached often (an empty hand and a passing draw), spells
    // awaiting research and an army around readiness for the two job tests it reaches.
    void prepareJobMoves(Mode mode, Rng &rng) {
        uint8_t *const player = arena.player;
        for (uint8_t *creature : ownCreatures())
            if (modelWorker(creature) && rng.chance(50)) {
                if (rng.chance(50)) put<uint32_t>(creature, 0x3D1, 1 + rng.below(3));
                else creature[0x2E6] = 6;
            }
        const uint32_t shape = rng.below(100);
        if (shape < 35) {
            player[0x1BF] = 0;
            seedForWorkerMoves(rng);
        } else if (shape < 50) {
            seedForWorkerMoves(rng);
        }
        if (rng.chance(15)) player[0x1C0] = uint8_t(player[0x1BF] + rng.below(2));
        if (rng.chance(50)) prepareResearchJobTest(rng);
        if (rng.chance(50)) prepareArmyReadiness(Mode::ArmyReadiness, rng);
        arena.script.creatureMutate = arena.script.jobMutate = mode == Mode::JobMovesMutating;
    }

    // Batch D3. A creature made one the keeper may lift (0048E6A0 with the keeper's tag, 004BC500): the refusing flags,
    // the captive and pick-up words cleared, a state none of the tests of the D3 functions refuses, health, and a
    // dropped counter above the anti-thrash limit. A creature of another player stays the keeper's captive (+0x3CB).
    void makeLiftable(Rng &rng, uint8_t *creature) {
        put<uint32_t>(creature, 0x3E6, get<uint32_t>(creature, 0x3E6) & ~(model::flagInHand | model::flagNeverPicked | model::flag8000));
        put<uint32_t>(creature, 0x4B3, 0);
        put<uint16_t>(creature, 0x4A3, 0);
        put<uint16_t>(creature, 0x453, 0);
        creature[0x46F] = uint8_t(creature[0x46F] | 9);
        if (get<uint16_t>(creature, 0x28) != ownId) put<uint16_t>(creature, 0x3CB, ownId);
        else put<uint16_t>(creature, 0x3B9, 0), put<uint16_t>(creature, 0x3CB, 0);
        uint8_t *const definition = get<uint8_t *>(creature, 0x370);
        definition[0x686] = uint8_t(definition[0x686] | model::definitionPickable);
        static const uint32_t states[] = {0x88, 0x10, 0x20, 0x40, 0x90};
        put<uint32_t>(creature, 0x25E, states[rng.below(uint32_t(std::size(states)))]);
        if (get<int32_t>(creature, 0x40) <= 0) put<int32_t>(creature, 0x40, int32_t(1 + rng.below(500)));
        put<uint16_t>(creature, 0x46D, uint16_t(0x12D + rng.below(0x100)));
    }

    // Moves a thing to another tile: out of its tile's list (+0 of the element, then +0xC), onto the new tile's list.
    void moveToTile(uint8_t *thing, int x, int y) {
        const uint16_t tag = get<uint16_t>(thing, 4);
        uint8_t *const old = element(get<int32_t>(thing, 0x1A) >> 12, get<int32_t>(thing, 0x1E) >> 12);
        if (get<uint16_t>(old, 0) == tag) {
            put<uint16_t>(old, 0, get<uint16_t>(thing, 0xC));
        } else {
            for (uint8_t *at = sceneObject(get<uint16_t>(old, 0)); at; at = sceneObject(get<uint16_t>(at, 0xC)))
                if (get<uint16_t>(at, 0xC) == tag) {
                    put<uint16_t>(at, 0xC, get<uint16_t>(thing, 0xC));
                    break;
                }
        }
        put<int32_t>(thing, 0x1A, int32_t(uint32_t(x) << 12 | (get<uint32_t>(thing, 0x1A) & 0xFFF)));
        put<int32_t>(thing, 0x1E, int32_t(uint32_t(y) << 12 | (get<uint32_t>(thing, 0x1E) & 0xFFF)));
        linkOnTile(thing, tag);
    }

    // The tiles of a room's slab chain as the room slot stub walks it (from +0x2D, +0x2E along +4, +5 of the elements).
    std::vector<std::pair<int, int>> slabTiles(const uint8_t *room) {
        std::vector<std::pair<int, int>> tiles;
        int x = room[0x2D], y = room[0x2E];
        for (int step = 0; step < 48 && inMap(x, y); ++step) {
            const uint8_t *const tile = element(x, y);
            if (!(get<uint16_t>(tile, 2) & 0xFFF)) break;
            tiles.emplace_back(x, y);
            x = tile[4];
            y = tile[5];
        }
        return tiles;
    }

    // 004F9520: the disposal flag 0x40000 half the time, the creature of the argument mostly one the keeper may lift
    // (the room types, Temples 0xD, Portals 3 and Hero Portals 0x19, are set before the model). For the message handler
    // phase, the reaction flag 0x20000 mostly set, and every message of type 18 names a creature of the model in its
    // second datum (004F9533 takes the object without a test).
    void prepareDisposal(Mode mode, Rng &rng, uint8_t *creature) {
        uint32_t flags = get<uint32_t>(arena.computer, 0x4B6);
        flags = rng.chance(50) ? flags | 0x40000u : flags & ~0x40000u;
        if (mode == Mode::MessagesWithDisposal) flags = rng.chance(80) ? flags | 0x20000u : flags & ~0x20000u;
        put<uint32_t>(arena.computer, 0x4B6, flags);
        if (creature && rng.chance(60)) makeLiftable(rng, creature);
        if (mode != Mode::MessagesWithDisposal) return;
        std::vector<uint8_t *> creatures;
        for (auto &candidate : arena.creatures)
            if (get<uint16_t>(candidate, 4)) creatures.push_back(candidate);
        for (uint8_t *message = messageQueueHead(); message; message = get<uint8_t *>(message, 0x30)) {
            if (get<int32_t>(message, 3) != 18) continue;
            if (creatures.empty()) {
                put<uint32_t>(arena.computer, 0x4B6, get<uint32_t>(arena.computer, 0x4B6) & ~0x20000u);
                continue;
            }
            uint8_t *const named = creatures[rng.below(uint32_t(creatures.size()))];
            put<uint32_t>(message, 0x23, get<uint16_t>(named, 4) | rng.next32() << 16);
            if (rng.chance(60)) makeLiftable(rng, named);
        }
    }

    // 00500520: the keeper's objects mostly with the data flag 4 at +0xF4, types around the switch, mostly on the
    // keeper's land (the tile owner word +8), slot 0x74 answering 0 or 1 (bit 1 of +0x146), and now
    // and then a tag word (+4) of 0 or above 0x7FFF (the action takes it zero-extended).
    void prepareSpecials(Rng &rng) {
        for (int i = 0; i < modelObjects; ++i) {
            uint8_t *const object = arena.objects[i];
            if (!get<uint32_t>(object, 0x12D)) continue;
            uint8_t *const data = arena.objectData[i];
            data[0xF4] = uint8_t(rng.chance(65) ? data[0xF4] | 4 : data[0xF4] & ~4);
            if (rng.chance(80)) object[0x12C] = specialType(rng.below(20), rng.byte());
            uint8_t *const tile = element(get<int32_t>(object, 0x1A) >> 12, get<int32_t>(object, 0x1E) >> 12);
            const uint16_t word = get<uint16_t>(tile, 8);
            if (rng.chance(75)) put<uint16_t>(tile, 8, uint16_t((word & 0xF000) | ownId));
            else if (rng.chance(20)) put<uint16_t>(tile, 8, uint16_t((word & 0xF000) | (ownId ^ (rng.chance(50) ? 0x1000 : 1))));
            put<uint32_t>(object, 0x146, rng.chance(70) ? get<uint32_t>(object, 0x146) & ~2u : get<uint32_t>(object, 0x146) | 2u);
            const uint32_t pick = rng.below(100);
            if (pick < 4) put<uint16_t>(object, 4, 0);
            else if (pick < 10) put<uint16_t>(object, 4, uint16_t(0x8000 | rng.below(0x8000)));
        }
    }

    // A world seed with which 005006D0 chooses a hostile prisoner: the room search's draw (004C6460) picks a prison
    // whose occupants up to the chosen one are hostile, and the draw of 100 for the chosen one is below 5.
    void seedForHostilePrisoner(Rng &rng) {
        std::vector<uint8_t *> prisons;
        for (uint8_t *room : roomsOf(arena.player))
            if (room[0x18] == 0xB && !(room[0x9A] & 1)) prisons.push_back(room);
        if (prisons.empty()) return;
        const auto &player = *reinterpret_cast<const dk2::CPlayer *>(arena.player);
        for (int attempt = 0; attempt < 400; ++attempt) {
            uint32_t seed = rng.next32(), copy = seed;
            const uint8_t *const prison = prisons[draw(uint32_t(prisons.size()), &copy)];
            for (uint8_t *occupant = sceneObject(get<uint16_t>(prison, 0xA)); occupant;
                 occupant = sceneObject(get<uint16_t>(occupant, 0x238))) {
                if (!mirrorHostile(player, get<uint16_t>(occupant, 0x28))) break;
                if (draw(100, &copy) < 5) {
                    worldSeed() = seed;
                    return;
                }
            }
        }
    }

    // 005006D0: the prisoner handling of the profile (+0x4B6 bits 28 and 29), prisoners the keeper may lift, a hostile
    // prisoner chosen in most cases, and on the Torture Chamber's slabs creatures in the idle state (00485210), other
    // creatures and objects (the rooms, prisons 0xB, Lairs 2, Torture Chambers 0xC, Temples 0xD and Combat Pits 0x10,
    // are set before the model).
    void preparePrisoners(Mode mode, Rng &rng) {
        uint8_t *const computer = arena.computer;
        const uint32_t handling = rng.chance(40) ? 0 : rng.below(4);
        put<uint32_t>(computer, 0x4B6, (get<uint32_t>(computer, 0x4B6) & ~0x30000000u) | handling << 28);
        bool tagOneUsed = false;
        for (uint8_t *room : roomsOf(arena.player)) {
            // A head word of 1: tag 1 names a thing like any other tag, so the test of 005006FD ("head is 0") must see
            // a head that differs from 0 by one bit (the survey found it untested otherwise). The first occupant gets
            // the second tag 1 in the scene object table; its own tag word stays.
            if (room[0x18] == 0xB && !tagOneUsed && get<uint16_t>(room, 0xA) && rng.chance(10)) {
                setObject(1, sceneObject(get<uint16_t>(room, 0xA)));
                put<uint16_t>(room, 0xA, 1);
                tagOneUsed = true;
            }
            if (room[0x18] == 0xB)
                for (uint8_t *occupant = sceneObject(get<uint16_t>(room, 0xA)); occupant;
                     occupant = sceneObject(get<uint16_t>(occupant, 0x238)))
                    if (rng.chance(60)) makeLiftable(rng, occupant);
            if (room[0x18] != 0xC) continue;
            const auto tiles = slabTiles(room);
            if (tiles.empty()) continue;
            for (auto &creature : arena.creatures) {
                if (!get<uint16_t>(creature, 4) || !rng.chance(25)) continue;
                const auto &tile = tiles[rng.below(uint32_t(tiles.size()))];
                moveToTile(creature, tile.first, tile.second);
                if (rng.chance(50)) {
                    const auto &idle = statePools[1];
                    put<uint32_t>(creature, 0x25E, idle.empty() || rng.chance(50) ? 0x88 : idle[rng.below(uint32_t(idle.size()))]);
                }
            }
            for (int i = 0; i < modelObjects; ++i)
                if (get<uint32_t>(arena.objects[i], 0x12D) && rng.chance(20)) {
                    const auto &tile = tiles[rng.below(uint32_t(tiles.size()))];
                    moveToTile(arena.objects[i], tile.first, tile.second);
                }
        }
        if (rng.chance(70)) seedForHostilePrisoner(rng);
        if (rng.chance(20)) arena.player[0x1BF] = 0;
        arena.script.prisonMutate = mode == Mode::PrisonerMovesMutating;
    }

    // Batch D4. 004FF260: the keeper's creatures around each test of chosenToRetreat. Flag 0x8000 more often than the
    // model draws it, with levels around the skill level; health on the two boundaries (half the full health, "shr 1";
    // the retreat percentage of the full health, divided by 100 unsigned), each from one below to one above; states of
    // the groups 6 and 0x16, 0x4C and those of 0048F350; dropped counters around the anti-thrash limit; creatures in no
    // room; and the conditions of the pick-up permission (0048E6A0) cleared for some, so the lift is reached.
    void prepareWoundedRetreat(Mode mode, Rng &rng) {
        const uint32_t skill = prepareSkill(rng);
        const auto &states = retreatStates();
        for (uint8_t *creature : ownCreatures()) {
            uint32_t flags = get<uint32_t>(creature, 0x3E6);
            if (rng.chance(30)) flags |= model::flag8000;
            if (flags & model::flag8000 && rng.chance(60)) creature[0x403] = levelAround(rng, skill);
            if (rng.chance(35)) {
                flags &= ~model::flagNeverPicked;
                if (!(flags & model::flagInHand)) put<uint32_t>(creature, 0x4B3, 0);
                put<uint16_t>(creature, 0x453, 0);
                creature[0x46F] = uint8_t(creature[0x46F] | 9);
                uint8_t *const definition = get<uint8_t *>(creature, 0x370);
                definition[0x686] = uint8_t(definition[0x686] | model::definitionPickable);
            }
            put<uint32_t>(creature, 0x3E6, flags);
            const uint8_t *const definition = get<const uint8_t *>(creature, 0x370);
            const uint8_t level = creature[0x403];
            const int32_t base = get<uint16_t>(definition, 0x692);
            const uint32_t full = uint32_t(level == 1 ? base : int32_t(get<int16_t>(arena.levelTables, 0xE1 + level * 2u)) * base / 100);
            const uint32_t pick = rng.below(100);
            if (pick < 30) put<int32_t>(creature, 0x40, int32_t(full >> 1) - 1 + int32_t(rng.below(3)));
            else if (pick < 70)
                put<int32_t>(creature, 0x40, int32_t(uint32_t(arena.computer[0x4C4]) * full / 100u) - 1 + int32_t(rng.below(3)));
            if (!(flags & model::flagInHand) && !states.empty() && rng.chance(40))
                put<uint32_t>(creature, 0x25E, states[rng.below(uint32_t(states.size()))]);
            if (rng.chance(40)) put<uint16_t>(creature, 0x46D, uint16_t(0x12B + rng.below(3)));
            if (rng.chance(40)) put<uint16_t>(creature, 0x3B9, 0);
        }
        arena.script.retreatMutate = mode == Mode::WoundedRetreatMutating;
    }

    // 004FE0B0: up to three event tasks, most of them within the map near a creature, the threat mostly a
    // few creatures' strength of either sign, sometimes 0 or any dword. Land: some tiles near the event are the keeper's;
    // the navigation byte closes some tiles and 00454110 others. The creatures' health lies around the two limits (a
    // quarter and half of the full health), their states mostly free.
    void prepareResponse(Mode mode, Rng &rng) {
        Script &script = arena.script;
        uint8_t *const computer = arena.computer;
        static const int32_t sizes[][2] = {{mapWidth, mapHeight}, {mapHeight, mapWidth}, {40, 8}, {8, 40}, {3, 3}, {1, 0},
            {0, 2}, {5, 2}};
        const auto &size = sizes[rng.below(uint32_t(std::size(sizes)))];
        script.mapSizeAnswer[0] = size[0];
        script.mapSizeAnswer[1] = size[1];
        script.mapSizeJitter = rng.chance(30);
        static const uint8_t densities[] = {0, 0, 40, 128, 240};
        script.responseBusy = densities[rng.below(5)];
        script.responseUnwilling = densities[rng.below(5)];
        script.responseBlocked = densities[rng.below(5)];
        put<int32_t>(arena.world, 0x9DA + 0xC, mapWidth);
        put<uint32_t>(arena.world, 0x9F2, uint32_t(reinterpret_cast<uintptr_t>(arena.navigationHolder)));
        rng.fill(arena.navigationHolder, sizeof(arena.navigationHolder));
        put<int32_t>(arena.navigationHolder, 8, mapWidth);
        put<uint32_t>(arena.navigationHolder, 0x10, uint32_t(reinterpret_cast<uintptr_t>(arena.navigation)));
        const uint32_t closed = rng.below(4) * 30;
        for (uint8_t &value : arena.navigation) value = uint8_t((rng.byte() & ~8) | (rng.chance(closed) ? 8 : 0));

        const auto creatures = ownCreatures();
        const uint16_t keeper = get<uint16_t>(arena.player, 4);
        put<int32_t>(arena.player, 0x16, rng.chance(94) ? int32_t(std::max<size_t>(1, creatures.size())) : 0);
        uint32_t flags = get<uint32_t>(computer, 0) & ~0x3FC000u;
        flags |= rng.below(3) << 14 | (rng.chance(90) ? 1 + rng.below(3) : rng.below(16)) << 18;
        put<uint32_t>(computer, 0, flags);
        const bool recall = rng.chance(35);
        // The keeper's land: none, a few tiles or much of the map.
        const uint32_t owned = rng.chance(20) ? 0 : rng.chance(50) ? 3 : 40;
        for (int tile = 0; tile < mapWidth * mapHeight; ++tile) {
            uint8_t *const entry = arena.map + tile * 16;
            put<uint16_t>(entry, 8, uint16_t((get<uint16_t>(entry, 8) & 0xF000) | (rng.chance(owned) ? keeper : enemyId)));
        }
        for (uint32_t slot = 0; slot < 3; ++slot) {
            uint32_t x = rng.below(mapWidth), y = rng.below(mapHeight);
            if (!creatures.empty() && rng.chance(70)) {
                const uint8_t *const creature = creatures[rng.below(uint32_t(creatures.size()))];
                x = uint32_t(std::clamp(int(get<int32_t>(creature, 0x1A) >> 12) + int(rng.below(13)) - 6, 0, mapWidth - 1));
                y = uint32_t(std::clamp(int(get<int32_t>(creature, 0x1E) >> 12) + int(rng.below(13)) - 6, 0, mapHeight - 1));
            }
            if (rng.chance(15)) x = rng.below(2);
            put<uint16_t>(computer, 0x5E + slot * 8, uint16_t(x));
            put<uint16_t>(computer, 0x60 + slot * 8, uint16_t(y));
            const uint32_t pick = rng.below(100);
            int32_t threat = pick < 75 ? int32_t(1 + rng.below(3000)) : pick < 85 ? int32_t(rng.below(3))
                : pick < 92 ? int32_t(20000 + rng.below(100000)) : int32_t(rng.next32() >> 1);
            if (recall) threat = -threat;
            put<int32_t>(computer, 0x5A + slot * 8, threat);
            // The event's own tile: the keeper's or not (004FE5A6).
            uint8_t *const tile = element(int(x), int(y));
            put<uint16_t>(tile, 8, uint16_t((get<uint16_t>(tile, 8) & 0xF000) | (rng.chance(35) ? keeper : enemyId)));
        }
        const auto &states = retreatStates();
        for (uint8_t *creature : creatures) {
            uint8_t *const definition = get<uint8_t *>(creature, 0x370);
            if (rng.chance(80)) put<uint32_t>(definition, 0x686, get<uint32_t>(definition, 0x686) & ~0x4000u);
            if (rng.chance(60)) definition[0x686] = uint8_t(definition[0x686] & ~model::definitionWorker);
            const uint8_t level = creature[0x403];
            const int32_t base = get<uint16_t>(definition, 0x692);
            const uint32_t full = uint32_t(level == 1 ? base : int32_t(get<int16_t>(arena.levelTables, 0xE1 + level * 2u)) * base / 100);
            const uint32_t pick = rng.below(100);
            if (pick < 15) put<int32_t>(creature, 0x40, int32_t(full >> 2) - 1 + int32_t(rng.below(3)));
            else if (pick < 35) put<int32_t>(creature, 0x40, int32_t(full >> 1) - 1 + int32_t(rng.below(3)));
            else if (pick < 80) put<int32_t>(creature, 0x40, int32_t(full));
            if (get<uint32_t>(creature, 0x3E6) & model::flagInHand) continue;
            if (rng.chance(25)) put<uint32_t>(creature, 0x25E, states[rng.below(uint32_t(states.size()))]);
            else if (rng.chance(60)) put<uint32_t>(creature, 0x25E, 0x88);
            if (rng.chance(40)) put<uint16_t>(creature, 0x46D, uint16_t(0x12B + rng.below(3)));
            if (rng.chance(60)) { // the pick-up permission 0048E6A0
                put<uint32_t>(creature, 0x3E6, get<uint32_t>(creature, 0x3E6) & ~model::flagNeverPicked);
                put<uint32_t>(creature, 0x4B3, 0);
                put<uint16_t>(creature, 0x453, 0);
                creature[0x46F] = uint8_t(creature[0x46F] | 9);
                definition[0x686] = uint8_t(definition[0x686] | model::definitionPickable);
            }
            // Around the recall's five tiles, to the last unit of the fixed point numbers.
            if (recall && rng.chance(40)) {
                const uint32_t slot = (get<uint32_t>(computer, 0) >> 14 & 0xF) * 8;
                put<int32_t>(creature, 0x1A, (int32_t(get<uint16_t>(computer, 0x5E + slot)) << 12) + 0x800 +
                    (rng.chance(50) ? 1 : -1) * int32_t(5 * 0x1000 - 2 + rng.below(4)));
                put<int32_t>(creature, 0x1E, (int32_t(get<uint16_t>(computer, 0x60 + slot)) << 12) + 0x800 + int32_t(rng.below(0x80)) - 0x40);
            }
        }
        script.responseMutate = script.retreatMutate = mode == Mode::AttackResponseMutating;
    }

    // Batch O1. 004FECE0, 004FE9C0 and 004FEFC0 on the model:
    //   - the attacked players: four consecutive elements of a player array in the arena, named by a window of four
    //     consecutive bits of +0x9B (each bit n names element n - 1), or, in a twentieth of the cases, one bit whose
    //     element is the null pointer (004FECC3 clears it); each attacked player has a creature list and a room list
    //     taken from the model's lists, and a player number for the hostility test;
    //   - the keeper's player list (CPlayer +0x10FD): its first player and the chain +0x3A through a random selection of
    //     the keeper, the neutral player, the second keeper and the attacked players;
    //   - the keeper: flag 0x80 about half the time, the number of event tasks around the limit 3, the use bits of +0x4B6
    //     (mostly 0x4000000, the value that lets 004FECE0 add a task), the Call to Arms position on or around the map,
    //     the profile fields +0x4E9 to +0x4EE and the counters +0x4EF and +0x4F3 (often 0), the Call to Arms tag;
    //   - the keeper spell table with spell 3 (the Call to Arms) in state 3 in most cases;
    //   - the creatures: +0x16 often 2, some near the Call to Arms, some exactly 10 tiles away (004FEBDE) or exactly
    //     at the removal range (004FF0CC); a Dungeon Heart exactly at the range in some cases;
    //   - in two fifths of the cases a tall map (rows up to 255; the world's width word 1 to 4 keeps the elements inside
    //     the arena's map), with Hearts and the Call to Arms on far rows, so the distance of 004FECE0 reaches its bound.
    void prepareAttack(Mode mode, Rng &rng) {
        Script &script = arena.script;
        uint8_t *const computer = arena.computer;
        const auto pointer = [](const void *value) { return uint32_t(reinterpret_cast<uintptr_t>(value)); };
        script.attackRecord = 1;
        script.attackMutate = mode == Mode::AttackFrontMutating || mode == Mode::CallToArmsRemovalMutating ||
                              mode == Mode::AttackManagementMutating;
        static const uint8_t densities[] = {0, 64, 200, 255, 255};
        script.routeTestDensity = densities[rng.below(5)];
        script.routeQueryDensity = densities[rng.below(5)];
        script.tallMap = rng.chance(40);
        if (script.tallMap) put<int32_t>(arena.world, 0x9DA + 0xC, int32_t(1 + rng.below(4)));
        // The action handler (the removal's action 0x3F) answers from its script in most cases, so that 004FEFC0's
        // answer, the handler's, is compared; otherwise it refuses.
        script.actionLimit = rng.chance(85) ? 1000 : 0;

        // The attacked players.
        const auto creatures = listedCreatureTags();
        const auto rooms = listedRoomTags();
        for (uint32_t slot = 0; slot < attackedSlots; ++slot) {
            uint8_t *const player = arena.attacked + slot * attackedPlayerSize;
            const uint16_t tag = uint16_t(attackedIdBase + slot);
            put<uint32_t>(player, 0, 0xDEAD4000u + slot);
            put<uint16_t>(player, 4, tag);
            put<uint16_t>(player, 6, creatures.empty() || rng.chance(20) ? 0 : creatures[rng.below(uint32_t(creatures.size()))]);
            put<uint16_t>(player, 0x36, rooms.empty() || rng.chance(15) ? 0 : rooms[rng.below(uint32_t(rooms.size()))]);
            player[0x10FC] = uint8_t(rng.chance(90) ? rng.below(6) : rng.byte());
            setObject(tag, player);
        }
        uint32_t base;
        if (rng.chance(5)) { // one bit whose element is the null pointer
            const uint32_t bit = rng.below(16);
            base = (1u - bit) * attackedPlayerSize;
            put<uint16_t>(computer, 0x9B, uint16_t(1u << bit));
            script.attackWindow = uint8_t(bit);
            script.attackWindowBits = 1;
        } else {
            const uint32_t first = rng.below(16 - attackedSlots + 1);
            base = pointer(arena.attacked) - first * attackedPlayerSize + attackedPlayerSize;
            const uint32_t pick = rng.below(100);
            const uint32_t bits = pick < 8 ? 0 : pick < 45 ? 1u << rng.below(attackedSlots) : 1 + rng.below(15);
            put<uint16_t>(computer, 0x9B, uint16_t(bits << first));
            script.attackWindow = uint8_t(first);
            script.attackWindowBits = uint8_t(attackedSlots);
        }
        put<uint32_t>(arena.playerList, 0xA, base);
        put<uint32_t>(arena.player, 0x10FD, pointer(arena.playerList));
        put<uint32_t>(arena.enemy, 0x10FD, pointer(arena.playerList));

        // The player list's chain.
        std::vector<uint8_t *> chain = {arena.player, arena.neutral, arena.enemy};
        for (uint32_t slot = 0; slot < attackedSlots; ++slot) chain.push_back(arena.attacked + slot * attackedPlayerSize);
        for (size_t i = chain.size() - 1; i > 0; --i) std::swap(chain[i], chain[rng.below(uint32_t(i + 1))]);
        const uint32_t listed = rng.chance(5) ? 0 : 1 + rng.below(uint32_t(chain.size()));
        for (uint32_t i = 0; i < listed; ++i) put<uint16_t>(chain[i], 0x3A, i + 1 < listed ? get<uint16_t>(chain[i + 1], 4) : 0);
        put<uint16_t>(arena.playerList, 0, listed ? get<uint16_t>(chain[0], 4) : 0);

        // The keeper.
        uint32_t flags = get<uint32_t>(computer, 0);
        flags = rng.chance(55) ? flags | 0x80u : flags & ~0x80u;
        flags = (flags & ~0x3C0000u) | (rng.chance(85) ? rng.below(4) : rng.below(16)) << 18;
        put<uint32_t>(computer, 0, flags);
        static const uint32_t uses[] = {0, 0x4000000, 0x4000000, 0x4000000, 0x8000000, 0xC000000};
        put<uint32_t>(computer, 0x4B6, (get<uint32_t>(computer, 0x4B6) & ~0xC000000u) | uses[rng.below(6)]);
        for (int axis = 0; axis < 2; ++axis) {
            const uint32_t pick = rng.below(100);
            const int32_t tile = axis == 1 && script.tallMap ? int32_t(rng.below(262)) - 3
                : pick < 75 ? int32_t(rng.below(40)) - 4 : int32_t(rng.below(6));
            put<int32_t>(computer, 0x4E + axis * 4,
                pick < 92 ? tile * 4096 + int32_t(rng.below(4096)) : int32_t(rng.next32() ^ rng.next32() << 16));
        }
        put<int32_t>(computer, 0x56, rng.chance(70) ? 0 : int32_t(rng.below(0x3000)));
        const auto smallByte = [&rng] { return uint8_t(rng.chance(80) ? rng.below(12) : rng.byte()); };
        put<uint16_t>(computer, 0x4E9, uint16_t(rng.chance(80) ? rng.below(600) : rng.below(0x10000)));
        computer[0x4EB] = smallByte();
        computer[0x4EC] = uint8_t(rng.chance(85) ? rng.below(24) : rng.byte());
        computer[0x4ED] = smallByte();
        computer[0x4EE] = rng.byte();
        put<int32_t>(computer, 0x4EF, rng.chance(35) ? 0 : rng.chance(80) ? int32_t(rng.below(500)) : int32_t(rng.next32()));
        put<int32_t>(computer, 0x4F3, rng.chance(70) ? 0 : rng.chance(80) ? int32_t(rng.below(500)) : int32_t(rng.next32()));
        put<uint16_t>(arena.player, 0x138, uint16_t(rng.next32()));
        put<uint16_t>(arena.enemy, 0x138, uint16_t(rng.next32()));

        // The keeper spell table: spell 3 in state 3 in most cases.
        if (rng.chance(80)) {
            const uint32_t count = 3 + rng.below(4);
            for (uint32_t i = 0; i < count; ++i) {
                arena.spells[i][0] = uint8_t(i + 1);
                put<int32_t>(arena.spells[i], 1, int32_t(rng.chance(25) ? rng.below(5) : 3));
            }
            put<int32_t>(arena.player, 0x6E, int32_t(count));
        }

        // Rooms on far rows of a tall map; a Heart exactly at the removal range.
        const int32_t callX = get<int32_t>(computer, 0x4E), callY = get<int32_t>(computer, 0x52);
        const uint32_t range = computer[0x4EC];
        for (int i = 0; i < roomSlots; ++i) {
            uint8_t *const room = arena.rooms[i];
            if (!get<uint16_t>(room, 4)) continue;
            if (script.tallMap && rng.chance(60)) put<uint16_t>(room, 0x29, uint16_t(rng.below(256)));
            if (rng.chance(8)) {
                const bool alongX = rng.chance(50);
                put<uint16_t>(room, 0x27, uint16_t((callX >> 12) + int32_t(alongX ? range : 0) * (rng.chance(50) ? 1 : -1)));
                put<uint16_t>(room, 0x29, uint16_t((callY >> 12) + int32_t(alongX ? 0 : range) * (rng.chance(50) ? 1 : -1)));
            }
        }

        // Creatures: +0x16, and positions near the Call to Arms and on the two boundaries.
        for (auto &creature : arena.creatures) {
            if (!get<uint16_t>(creature, 4)) continue;
            if (rng.chance(20)) put<uint32_t>(creature, 0x16, 2);
            else if (rng.chance(15)) put<uint32_t>(creature, 0x16, rng.below(4));
            const uint32_t pick = rng.below(100);
            if (pick < 25) {
                put<int32_t>(creature, 0x1A, callX + int32_t(rng.below(0x18000)) - 0xC000);
                put<int32_t>(creature, 0x1E, callY + int32_t(rng.below(0x18000)) - 0xC000);
            } else if (pick < 35) { // exactly 10 tiles from the Call to Arms (004FEBDE), or one unit nearer
                put<int32_t>(creature, 0x1A, callX + (rng.chance(50) ? 0xA000 : -0xA000) - int32_t(rng.below(2)));
                put<int32_t>(creature, 0x1E, callY);
            } else if (pick < 45) { // exactly at the removal range from the Call to Arms tile's centre, or one unit nearer
                const int32_t centreY = ((callY >> 12) << 12) + 0x800;
                put<int32_t>(creature, 0x1A, ((callX >> 12) << 12) + 0x800);
                put<int32_t>(creature, 0x1E, centreY + (int32_t(range << 12) - int32_t(rng.below(2))) * (rng.chance(50) ? 1 : -1));
            }
        }
    }

    // Batch O2. Traps for 004FAC40 and the planner: every live object of the model becomes a trap (+0xF6 2 in a fifth of
    // them, the data pointer +0xF7, the threat word +0x8C of its data, +0x16 2 in a fifth); creatures get +0x16 too.
    void prepareTraps(Rng &rng) {
        const auto pointer = [](const void *value) { return uint32_t(reinterpret_cast<uintptr_t>(value)); };
        for (int i = 0; i < modelObjects; ++i) {
            uint8_t *const object = arena.objects[i];
            if (!get<uint16_t>(object, 4)) continue;
            object[0xF6] = rng.chance(20) ? 2 : rng.byte();
            put<uint32_t>(object, 0xF7, pointer(arena.objectData[i]));
            put<uint16_t>(arena.objectData[i], 0x8C, modelWord(rng, 400));
            put<uint32_t>(object, 0x16, rng.chance(20) ? 2 : rng.below(4));
        }
        for (auto &creature : arena.creatures)
            if (get<uint16_t>(creature, 4)) put<uint32_t>(creature, 0x16, rng.chance(20) ? 2 : rng.below(4));
    }

    // Batch O2. The attack planner 004FAEF0 on the model.
    //   - The readiness test 004FAB10 (batch D1's scene) is ready in most cases (no minimum army, every fighter at the
    //     skill level or above), so the planner gets past it; the keeper's Libraries (type 6) and a spell awaiting
    //     research (state 2) on the boundary of the world's spell count give the research gate and 004FA8D0.
    //   - The keeper's player list holds the keeper, the neutral player, the second keeper and the four attacked players
    //     in a random order. Their numbers lie from 0 to 15 (1 and 2 are passed over): the breach record of number 15
    //     ends at +0x4AF, below the profile fields from +0x4B2, so every record lies inside the keeper. Statuses (1 and 3
    //     are passed over), the keeper's alliance table (0: hostile), Hearts, room counts (+0x10F9 of 004C63D0) and room
    //     lists; the second keeper and the attacked players share the creature and room chains of the case.
    //   - The keeper's gates (+0x4B6 bit 30, +0x4F3, flag 0x80), the profile bits of +0x4B2 (23 to 25) and of +0x4B6
    //     (the room choices, bits 3 to 6, and the use bits 26 and 27), the percentage +0x4D8, the attacker (flag 0x40 and
    //     the tag +8, always a player's: 004FB7F5 takes its object without a test), the bits of +0x9B and +0x9D and the
    //     breach records (tunnels left 0, 1 or more; recorded tunnels).
    //   - Rooms of type 5 (Hearts), bridges and Libraries; the map's slab links already point to tiles of smaller index
    //     (prepare()), so every chain of the tail's slab walk ends at tile 0.
    void preparePlanner(Mode mode, Rng &rng) {
        Script &script = arena.script;
        uint8_t *const computer = arena.computer;
        const auto pointer = [](const void *value) { return uint32_t(reinterpret_cast<uintptr_t>(value)); };
        script.attackRecord = 1;
        script.plannerRecord = 1;
        script.plannerMutate = mode == Mode::AttackPlanningMutating || mode == Mode::AttackPlanningStubbedHelpers;
        script.helperAnswers = mode == Mode::AttackPlanningStubbedHelpers;
        static const uint8_t densities[] = {0, 32, 128, 220, 255};
        script.routeTestDensity = densities[rng.below(5)];

        // The readiness test.
        prepareArmyReadiness(mode, rng);
        if (rng.chance(70)) {
            const uint32_t skill = (get<uint32_t>(computer, 0x4B2) >> 19) & 0xF;
            for (uint8_t *creature : ownCreatures())
                if (!modelWorker(creature) && creature[0x403] < skill) creature[0x403] = uint8_t(skill + rng.below(2));
            computer[0x4D7] = 0;
        }

        // Rooms: Hearts, bridges and Libraries.
        static const uint8_t types[] = {5, 5, 5, 8, 0x11, 0x16, 6, 2};
        for (int i = 0; i < roomSlots; ++i)
            if (get<uint16_t>(arena.rooms[i], 4) && rng.chance(35)) arena.rooms[i][0x18] = types[rng.below(8)];
        // The research gate.
        const uint32_t spellCount = uint32_t(get<int32_t>(arena.player, 0x6E));
        if (spellCount && rng.chance(50)) {
            uint8_t *const spell = arena.spells[rng.below(spellCount)];
            if (rng.chance(60)) put<int32_t>(spell, 1, 2);
            put<int32_t>(arena.world, 0x160C, int32_t(spell[0]) - int32_t(rng.below(2)));
        }

        // The players.
        const auto creatures = listedCreatureTags();
        const auto rooms = listedRoomTags();
        for (uint32_t slot = 0; slot < attackedSlots; ++slot) {
            uint8_t *const player = arena.attacked + slot * attackedPlayerSize;
            const uint16_t tag = uint16_t(attackedIdBase + slot);
            put<uint32_t>(player, 0, 0xDEAD4000u + slot);
            put<uint16_t>(player, 4, tag);
            put<uint16_t>(player, 6, creatures.empty() || rng.chance(15) ? 0 : creatures[rng.below(uint32_t(creatures.size()))]);
            put<uint16_t>(player, 0x36, rooms.empty() || rng.chance(10) ? 0 : rooms[rng.below(uint32_t(rooms.size()))]);
            setObject(tag, player);
        }
        if (!rooms.empty() && rng.chance(70)) put<uint16_t>(arena.enemy, 0x36, rooms[rng.below(uint32_t(rooms.size()))]);
        const auto players = plannerPlayers();
        for (uint8_t *const player : players) {
            player[0x10FC] = uint8_t(rng.chance(15) ? 1 + rng.below(2) : rng.below(16));
            static const int32_t statuses[] = {0, 0, 0, 2, 1, 3, 4};
            put<int32_t>(player, 0x19A, rng.chance(95) ? statuses[rng.below(7)] : int32_t(rng.next32()));
            put<uint16_t>(player, 0xB43, uint16_t(rng.chance(92) ? rng.below(mapWidth) : rng.below(0x10000)));
            put<uint16_t>(player, 0xB45, uint16_t(rng.chance(92) ? rng.below(mapHeight) : rng.below(0x10000)));
            uint32_t count = 0;
            for (uint8_t *room = sceneObject(get<uint16_t>(player, 0x36)); room && count < 64; room = sceneObject(get<uint16_t>(room, 8)))
                ++count;
            player[0x10F9] = uint8_t(rng.chance(80) ? count : rng.below(count + 3));
            put<uint32_t>(player, 0x10FD, pointer(arena.playerList));
        }
        for (uint8_t *const keeper : {arena.player, arena.enemy})
            for (int number = 0; number < 16; ++number) keeper[0x1AE + number] = rng.chance(70) ? 0 : uint8_t(1 + rng.below(3));
        // Traps (the model's objects) near the players' rooms: the planner asks 004FAC40 without them (traps 0).
        if (rng.chance(50)) {
            prepareTraps(rng);
            const uint16_t trapHead = get<uint16_t>(arena.player, 0xA);
            for (uint8_t *const player : players) put<uint16_t>(player, 0xC, rng.chance(60) ? trapHead : 0);
        }
        std::vector<uint8_t *> chain = players;
        for (size_t i = chain.size() - 1; i > 0; --i) std::swap(chain[i], chain[rng.below(uint32_t(i + 1))]);
        const uint32_t listed = rng.chance(4) ? 0 : 1 + rng.below(uint32_t(chain.size()));
        for (uint32_t i = 0; i < listed; ++i) put<uint16_t>(chain[i], 0x3A, i + 1 < listed ? get<uint16_t>(chain[i + 1], 4) : 0);
        put<uint16_t>(arena.playerList, 0, listed ? get<uint16_t>(chain[0], 4) : 0);

        // The keeper.
        uint32_t flags = get<uint32_t>(computer, 0);
        flags = rng.chance(90) ? flags & ~0x80u : flags | 0x80u;
        flags = rng.chance(50) ? flags | 0x20u : flags & ~0x20u;
        flags = rng.chance(50) ? flags | 0x40u : flags & ~0x40u;
        put<uint32_t>(computer, 0, flags);
        put<uint16_t>(computer, 8, get<uint16_t>(players[rng.below(uint32_t(players.size()))], 4));
        uint32_t build = get<uint32_t>(computer, 0x4B2) & ~(7u << 23);
        if (rng.chance(25)) build |= 1u << 23;
        if (rng.chance(30)) build |= 1u << 24;
        if (rng.chance(40)) build |= 1u << 25;
        put<uint32_t>(computer, 0x4B2, build);
        uint32_t profile = (rng.next32() ^ rng.next32() << 16) & ~((1u << 30) | 0xC000000u);
        if (rng.chance(5)) profile |= 1u << 30;
        static const uint32_t uses[] = {0, 0, 0, 0, 0x4000000, 0x8000000, 0xC000000};
        profile |= uses[rng.below(7)];
        put<uint32_t>(computer, 0x4B6, profile);
        put<int32_t>(computer, 0x4F3, rng.chance(90) ? 0 : rng.chance(80) ? int32_t(1 + rng.below(500)) : int32_t(rng.next32()));
        static const uint16_t percents[] = {0, 1, 99, 100, 101, 0x7FFF, 0x8000, 0xFFFF};
        put<uint16_t>(computer, 0x4D8, rng.chance(85) ? uint16_t(rng.below(250)) : percents[rng.below(8)]);
        computer[0x4EE] = rng.byte();
        put<uint16_t>(computer, 0x9B, uint16_t(rng.next32()));
        put<uint16_t>(computer, 0x9D, uint16_t(rng.chance(50) ? 0 : rng.next32()));
        for (uint32_t number = 0; number < 16; ++number) {
            uint8_t *const record = computer + 0x9F + number * 0x41;
            const uint32_t pick = rng.below(100);
            record[0x40] = uint8_t(pick < 25 ? 0 : pick < 70 ? 1 : pick < 95 ? 2 + rng.below(4) : rng.byte());
            const bool none = rng.chance(30);
            for (uint32_t slot = 0; slot < 8; ++slot) {
                uint8_t *const entry = record + slot * 8;
                put<uint16_t>(entry, 0, none || !rng.chance(25) ? 0 : uint16_t(rng.chance(80) ? 1 + rng.below(mapWidth) : 1 + rng.below(0xFFFF)));
                put<uint16_t>(entry, 2, uint16_t(rng.below(mapHeight)));
                put<uint32_t>(entry, 4, rng.below(mapWidth) | rng.below(mapHeight) << 16);
            }
        }
        // The tail's route walker: in some cases every creature of the keeper has both excluding definition flags
        // (0x20 and 0x10), so the walk ends without one (004FB6CF) and the head is taken (the DEFECT of 004FB6E1).
        if (rng.chance(12))
            for (uint8_t *creature : ownCreatures()) {
                uint8_t *const definition = get<uint8_t *>(creature, 0x370);
                definition[0x686] = uint8_t(definition[0x686] | 0x30);
            }
        // Two players whose Hearts are at the same distance from the keeper's Heart with different x offsets (the
        // first one's offset mirrored in x, or its x and y offsets swapped): the search keeps the first of equals
        // (004FB20E, jge), and only such a tie shows the x term's exact rounding (004FB1C4..004FB1D1: the tile's x
        // shifted, minus the keeper's centre, plus 0x800): every distance is a multiple of 0x1000, so an x term a unit
        // off changes only the order of equal distances.
        if (rng.chance(30)) {
            const uint32_t ownX = get<uint16_t>(arena.player, 0xB43), ownY = get<uint16_t>(arena.player, 0xB45);
            std::vector<uint8_t *> others;
            for (uint8_t *const player : players)
                if (player != arena.player) others.push_back(player);
            const uint32_t pick = rng.below(uint32_t(others.size()));
            uint8_t *const first = others[pick];
            uint8_t *const second = others[(pick + 1 + rng.below(uint32_t(others.size()) - 1)) % others.size()];
            const int32_t dx = int32_t(get<uint16_t>(first, 0xB43)) - int32_t(ownX);
            const int32_t dy = int32_t(get<uint16_t>(first, 0xB45)) - int32_t(ownY);
            const bool mirror = rng.chance(50);
            put<uint16_t>(second, 0xB43, uint16_t(int32_t(ownX) + (mirror ? -dx : dy)));
            put<uint16_t>(second, 0xB45, uint16_t(int32_t(ownY) + (mirror ? dy : dx)));
        }
    }

    // Batch O2. 004FAC40: the player's creatures and traps (the model's objects, linked through +0x10 from the player's
    // +0xC, with +0xF6, +0x16 and a data record whose word +0x8C is the threat) around a point; the radius on and off
    // the shipped 0x5000, with squares that overflow; the trap switch 0, 1 or any value; no player.
    void prepareLocalStrength(Rng &rng, Arguments &arguments) {
        uint8_t *const players[] = {arena.player, arena.player, arena.player, arena.enemy, arena.neutral};
        uint8_t *const player = rng.chance(5) ? nullptr : players[rng.below(5)];
        const uint16_t trapHead = get<uint16_t>(arena.player, 0xA);
        prepareTraps(rng);
        if (player) put<uint16_t>(player, 0xC, rng.chance(85) ? trapHead : 0);
        // The point: near a creature or an object of the case (mostly within the shipped radius), anywhere, or extreme.
        std::vector<const uint8_t *> things;
        for (const auto &creature : arena.creatures)
            if (get<uint16_t>(creature, 4)) things.push_back(creature);
        for (const auto &object : arena.objects)
            if (get<uint16_t>(object, 4)) things.push_back(object);
        int32_t x = int32_t(rng.below(mapWidth << 12)), y = int32_t(rng.below(mapHeight << 12));
        const uint32_t pick = rng.below(100);
        if (pick < 60 && !things.empty()) {
            const uint8_t *const thing = things[rng.below(uint32_t(things.size()))];
            x = get<int32_t>(thing, 0x1A) + int32_t(rng.below(0xC000)) - 0x6000;
            y = get<int32_t>(thing, 0x1E) + int32_t(rng.below(0xC000)) - 0x6000;
        } else if (pick > 92) {
            x = int32_t(rng.next32() ^ rng.next32() << 16);
            y = int32_t(rng.next32() ^ rng.next32() << 16);
        }
        static const int32_t radii[] = {0, 1, 0x1000, 0xB504, 0xB505, 0x10000, -0x5000, 0x7FFFFFFF};
        const int32_t radius = rng.chance(60) ? 0x5000 : rng.chance(60) ? int32_t(rng.below(0xC000)) : radii[rng.below(8)];
        const int32_t traps = rng.chance(40) ? 0 : rng.chance(70) ? 1 : int32_t(rng.next32());
        // A creature or a trap exactly on the reach: dx is the radius and dy 0, so its squared distance equals the reach
        // for every radius whose square fits 31 bits (004FACCD and 004FADA4 skip it: jae).
        if (!things.empty() && rng.chance(15)) {
            const uint8_t *const thing = things[rng.below(uint32_t(things.size()))];
            x = get<int32_t>(thing, 0x1A) + (rng.chance(50) ? radius : -radius);
            y = get<int32_t>(thing, 0x1E);
        }
        arguments.self = player;
        arguments.a = uint32_t(x);
        arguments.b = uint32_t(y);
        arguments.c = rng.next32();
        arguments.d = uint32_t(radius);
        arguments.e = uint32_t(traps);
    }

    // Batch O2. 004FADF0: rooms at the Heart's tile (distance 0), at equal distances and far off (word centres).
    void prepareFurthestRoom(Rng &rng) {
        arena.script.plannerRecord = 1;
        uint8_t *const keeper = arena.player;
        const uint16_t heartX = get<uint16_t>(keeper, 0xB43), heartY = get<uint16_t>(keeper, 0xB45);
        if (rng.chance(10)) {
            put<uint16_t>(keeper, 0xB43, uint16_t(rng.below(0x10000)));
            put<uint16_t>(keeper, 0xB45, uint16_t(rng.below(0x10000)));
        }
        uint8_t *previous = nullptr;
        for (int i = 0; i < ownRooms; ++i) {
            uint8_t *const room = arena.rooms[i];
            if (!get<uint16_t>(room, 4)) continue;
            const uint32_t pick = rng.below(100);
            if (pick < 15) {
                put<uint16_t>(room, 0x27, heartX);
                put<uint16_t>(room, 0x29, heartY);
            } else if (pick < 30 && previous) {
                put<uint16_t>(room, 0x27, get<uint16_t>(previous, 0x27));
                put<uint16_t>(room, 0x29, get<uint16_t>(previous, 0x29));
            } else if (pick < 35) {
                put<uint16_t>(room, 0x27, uint16_t(rng.below(0x10000)));
                put<uint16_t>(room, 0x29, uint16_t(rng.below(0x10000)));
            }
            previous = room;
        }
    }

    // Batch O2. 004C6010 and 004C63D0: a player and its rooms (bridges among them), a point on and off the map, the
    // room count around the length of the list.
    void prepareNearestRoom(Rng &rng, Arguments &arguments, bool random) {
        uint8_t *const players[] = {arena.player, arena.player, arena.neutral, arena.enemy};
        uint8_t *const player = players[rng.below(4)];
        const auto rooms = listedRoomTags();
        if (player == arena.enemy && !rooms.empty() && rng.chance(80))
            put<uint16_t>(arena.enemy, 0x36, rooms[rng.below(uint32_t(rooms.size()))]);
        static const uint8_t types[] = {8, 0x11, 0x16, 5, 2};
        uint32_t count = 0;
        for (uint8_t *room = sceneObject(get<uint16_t>(player, 0x36)); room && count < 64; room = sceneObject(get<uint16_t>(room, 8))) {
            if (rng.chance(25)) room[0x18] = types[rng.below(5)];
            ++count;
        }
        rng.fill(arena.scratch, sizeof(arena.scratch));
        arguments.self = player;
        if (random) {
            const uint32_t pick = rng.below(100);
            player[0x10F9] = uint8_t(pick < 10 ? 0 : pick < 75 ? count : pick < 95 ? rng.below(count + 4) : rng.byte());
            arguments.a = uint32_t(reinterpret_cast<uintptr_t>(arena.scratch));
            return;
        }
        int32_t point[3];
        const uint32_t pick = rng.below(100);
        point[0] = pick < 85 ? int32_t(rng.below(mapWidth << 12)) : int32_t(rng.next32() ^ rng.next32() << 16);
        point[1] = pick < 85 ? int32_t(rng.below(mapHeight << 12)) : int32_t(rng.next32() ^ rng.next32() << 16);
        point[2] = int32_t(rng.next32());
        std::memcpy(arena.scratch + 4, point, sizeof(point));
        arguments.a = uint32_t(reinterpret_cast<uintptr_t>(arena.scratch + 4));
        arguments.b = uint32_t(reinterpret_cast<uintptr_t>(arena.scratch));
    }

    // Batch DF1. 004F9B90 and 004FA000 on the model, on the scene of batch O1 (the keeper's player list through the
    // keeper, the neutral player, the second keeper and the attacked players; the tall map):
    //   - the keeper: the event task count mostly below the limit 3, flag bit 30 (traps counted by 004F9B90), the
    //     imprisonment chance +0x4C3 around the draw's bound 100, the weight +0x4DA around 100 and at the limits of a
    //     word, +0x4B2 bit 30; player numbers mostly from 1 to 16 (the mark's bit is number - 1 modulo 32), sometimes 0,
    //     17, 18 or any byte, and the alliance tables of both keepers; Prisons among the keeper's rooms (set before the
    //     model); traps on the players' lists;
    //   - a position message: a tile near a thing of the case, on rows and columns 0 to 2 (the DEFECT of 004F9F09),
    //     around the map's edges, on far rows of a tall map, and the dwords around which the search's signed cursors
    //     wrap (never 0x7FFFFFFA, with which the original's loop does not end);
    //   - a room message: the low word of its second datum names a room of the case (any upper word), whose centre is
    //     as the case left it, on the tile of a thing, on row or column 0 (the DEFECT of 004FA36A), on a far row of a
    //     tall map (the score of 004FA272 then passes its bound) or any two words;
    //   - tiles of the keeper around the place, and creatures moved near it;
    //   - in the message handler's phases about half of the queued messages become position or room messages (every
    //     message of those types gets data in the same way), and the handler's gate (+0x96 bit 3) is mostly open.
    int32_t threatCoordinate(Rng &rng, bool row, int32_t near) {
        const uint32_t pick = rng.below(100);
        if (pick < 50) return near + int32_t(rng.below(13)) - 6;
        if (pick < 62) return int32_t(rng.below(3));
        if (pick < 80) return int32_t(rng.below(row && arena.script.tallMap ? 262 : 46)) - 6;
        if (pick < 90) return int32_t(rng.below(mapWidth));
        static const uint32_t extremes[] = {0x7FFFFFFBu, 0x7FFFFFFFu, 0x80000000u, 0x80000004u, 0x80000005u, 0xFFFFFFFFu,
            0xFFFFFFFBu, 0xFFFFFFFAu, 0x7FFFFFF9u, 0x10000u, 0x10005u, 0xFFFF0003u};
        return int32_t(extremes[rng.below(uint32_t(std::size(extremes)))]);
    }
    // The map element the world's bounds stub accepts for a tile, or null.
    uint8_t *threatTile(int32_t x, int32_t y) {
        if (x < 0 || y < 0 || x >= mapWidth) return nullptr;
        if (arena.script.tallMap) {
            const uint32_t index = uint32_t(get<int32_t>(arena.world, 0x9DA + 0xC)) * uint32_t(y) + uint32_t(x);
            return y < 256 && index < uint32_t(mapWidth * mapHeight) ? arena.map + index * 16 : nullptr;
        }
        return y < mapHeight ? element(x, y) : nullptr;
    }
    void threatClaimAround(Rng &rng, int32_t x, int32_t y) {
        if (!rng.chance(65)) return;
        const uint16_t keeper = get<uint16_t>(keeperPlayer(), 4);
        const uint32_t count = 1 + rng.below(14);
        for (uint32_t i = 0; i < count; ++i) {
            uint8_t *const tile = threatTile(int32_t(uint32_t(x) + rng.below(11) - 5), int32_t(uint32_t(y) + rng.below(11) - 5));
            if (!tile) continue;
            put<uint16_t>(tile, 8, uint16_t((get<uint16_t>(tile, 8) & 0xF000) | (rng.chance(75) ? keeper : enemyId)));
        }
    }
    void threatGatherAround(Rng &rng, int32_t x, int32_t y) {
        for (auto &creature : arena.creatures) {
            if (!get<uint16_t>(creature, 4) || !rng.chance(35)) continue;
            put<int32_t>(creature, 0x1A, int32_t((uint32_t(x) << 12) + rng.below(0x18000) - 0xC000));
            put<int32_t>(creature, 0x1E, int32_t((uint32_t(y) << 12) + rng.below(0x18000) - 0xC000));
        }
    }
    void threatPositionMessage(Rng &rng, uint8_t *message, const std::vector<const uint8_t *> &things, bool gather) {
        int32_t nearX = int32_t(rng.below(mapWidth));
        int32_t nearY = int32_t(rng.below(arena.script.tallMap && rng.chance(50) ? 256 : mapHeight));
        if (!things.empty() && rng.chance(60)) {
            const uint8_t *const thing = things[rng.below(uint32_t(things.size()))];
            nearX = get<int32_t>(thing, 0x1A) >> 12;
            nearY = get<int32_t>(thing, 0x1E) >> 12;
        }
        const int32_t x = threatCoordinate(rng, false, nearX), y = threatCoordinate(rng, true, nearY);
        put<int32_t>(message, 0x1F, x);
        put<int32_t>(message, 0x23, y);
        threatClaimAround(rng, x, y);
        if (gather) threatGatherAround(rng, x, y);
    }
    void threatRoomMessage(Rng &rng, uint8_t *message, const std::vector<const uint8_t *> &things, bool gather) {
        const auto rooms = listedRoomTags();
        // Without a room in the case the keeper's player stands for one: the reader takes the object of the tag without a
        // test and reads the two words at +0x27 of whatever it is.
        const uint16_t tag = rooms.empty() ? get<uint16_t>(arena.player, 4) : rooms[rng.below(uint32_t(rooms.size()))];
        put<uint32_t>(message, 0x23, tag | rng.next32() << 16);
        uint8_t *const place = sceneObject(tag);
        const uint32_t pick = rng.below(100);
        if (!rooms.empty() && pick >= 40) {
            uint32_t x = rng.below(mapWidth), y = rng.below(mapHeight);
            if (pick < 58 && !things.empty()) {
                const uint8_t *const thing = things[rng.below(uint32_t(things.size()))];
                x = uint32_t(get<int32_t>(thing, 0x1A) >> 12);
                y = uint32_t(get<int32_t>(thing, 0x1E) >> 12);
            } else if (pick < 72) {
                const uint32_t which = rng.below(10);
                if (which < 5) x = 0;
                if (which >= 4) y = 0;
            } else if (pick < 84 && arena.script.tallMap) {
                x = rng.below(9);
                y = 140 + rng.below(116);
            } else if (pick < 90) {
                x = rng.below(0x10000);
                y = rng.below(0x10000);
            }
            put<uint16_t>(place, 0x27, uint16_t(x));
            put<uint16_t>(place, 0x29, uint16_t(y));
        }
        const int32_t x = get<uint16_t>(place, 0x27), y = get<uint16_t>(place, 0x29);
        threatClaimAround(rng, x, y);
        if (gather) threatGatherAround(rng, x, y);
    }
    void prepareThreat(Mode mode, Rng &rng, Arguments &arguments) {
        Script &script = arena.script;
        uint8_t *const computer = arena.computer;
        prepareAttack(mode, rng);
        script.threatMutate = mode == Mode::PositionThreatMutating || mode == Mode::RoomThreatMutating ||
                              mode == Mode::PositionThreatStubbedStrength || mode == Mode::RoomThreatStubbedStrength;
        threatMessage = nullptr;

        uint32_t flags = get<uint32_t>(computer, 0);
        flags = (flags & ~0x3C0000u) | (rng.chance(88) ? rng.below(3) : rng.below(16)) << 18;
        flags = rng.chance(50) ? flags | 0x40000000u : flags & ~0x40000000u;
        put<uint32_t>(computer, 0, flags);
        static const uint8_t chances[] = {0, 1, 50, 99, 100, 101, 255};
        computer[0x4C3] = rng.chance(60) ? uint8_t(rng.below(101)) : chances[rng.below(7)];
        static const uint16_t weights[] = {0, 1, 99, 100, 101, 0x7FFF, 0x8000, 0xFFFF};
        put<uint16_t>(computer, 0x4DA, rng.chance(80) ? uint16_t(rng.below(300)) : weights[rng.below(8)]);
        const uint32_t profile = get<uint32_t>(computer, 0x4B2);
        put<uint32_t>(computer, 0x4B2, rng.chance(60) ? profile | 0x40000000u : profile & ~0x40000000u);
        script.threatSmall = 0;
        if ((mode == Mode::PositionThreatStubbedStrength || mode == Mode::RoomThreatStubbedStrength) && rng.chance(30)) {
            script.threatSmall = uint8_t(rng.chance(70) ? 2 : 1 + rng.below(4));
            put<uint16_t>(computer, 0x4DA, uint16_t(50 * script.threatSmall));
        }

        const auto players = plannerPlayers();
        for (uint8_t *const player : players)
            player[0x10FC] = uint8_t(rng.chance(85) ? 1 + rng.below(16) : rng.chance(60) ? rng.below(19) : rng.byte());
        for (uint8_t *const keeper : {arena.player, arena.enemy})
            for (int number = 0; number < 17; ++number)
                keeper[0x1AE + number] = rng.chance(55) ? 0 : rng.chance(80) ? uint8_t(1 + rng.below(3)) : rng.byte();
        prepareTraps(rng);
        const uint16_t trapHead = get<uint16_t>(arena.player, 0xA);
        for (uint8_t *const player : players) put<uint16_t>(player, 0xC, rng.chance(60) ? trapHead : 0);

        std::vector<const uint8_t *> things;
        for (const auto &creature : arena.creatures)
            if (get<uint16_t>(creature, 4)) things.push_back(creature);
        for (const auto &object : arena.objects)
            if (get<uint16_t>(object, 4)) things.push_back(object);

        if (isThreatHandler(mode)) {
            computer[0x96] = rng.chance(85) ? uint8_t(computer[0x96] | 8) : uint8_t(computer[0x96] & ~8);
            static const int32_t types[] = {1, 6, 12, 47, 34, 34, 1, 34};
            bool gather = rng.chance(60);
            for (uint8_t *message = messageQueueHead(); message; message = get<uint8_t *>(message, 0x30)) {
                int32_t type = get<int32_t>(message, 3);
                if (rng.chance(55)) type = types[rng.below(8)];
                put<int32_t>(message, 3, type);
                if (type == 34) threatRoomMessage(rng, message, things, gather);
                else if (type == 1 || type == 6 || type == 12 || type == 47) threatPositionMessage(rng, message, things, gather);
                else continue;
                gather = false;
                if (rng.chance(85)) put<uint16_t>(message, 0x28, uint16_t(get<uint16_t>(message, 0x28) & ~1u));
            }
            return;
        }
        uint8_t *const message = arena.messages[rng.below(messageSlots)];
        rng.fill(message, 0x38);
        put<uint32_t>(message, 0x30, 0);
        if (isRoomThreat(mode)) {
            put<int32_t>(message, 3, 34);
            threatRoomMessage(rng, message, things, rng.chance(60));
        } else {
            static const int32_t types[] = {1, 6, 12, 47};
            put<int32_t>(message, 3, types[rng.below(4)]);
            threatPositionMessage(rng, message, things, rng.chance(60));
        }
        threatMessage = message;
        arguments.self = computer;
        arguments.a = uint32_t(reinterpret_cast<uintptr_t>(message));
    }

    // Batch DF2. The keeper spell data of the world (CWorld +0x1604, +0x160C): every entry of the arena's block holds a
    // spell, the ids from 1 upwards without a gap (`dense`: every number up to the count then has its data, which
    // 00503060 and 004BE390 read without a test) or with gaps of up to two; the flags (+0x54) a healing spell (8), an
    // attacking one (4), both or neither, with the bit 0x10 in a tenth; the cost (+0x58) around the multiples of 2499;
    // the recharge time (+0x3E).
    void prepareSpellData(Rng &rng, bool dense) {
        uint8_t id = 0;
        for (auto &data : arena.spellData) {
            rng.fill(data, sizeof(data));
            id = uint8_t(id + 1 + (dense ? 0 : rng.below(3)));
            data[0x75] = id;
            const uint32_t pick = rng.below(100);
            uint32_t flags = (rng.next32() ^ rng.next32() << 16) & ~0x1Cu;
            flags |= pick < 38 ? 8u : pick < 76 ? 4u : pick < 88 ? 0xCu : 0u;
            if (rng.chance(10)) flags |= 0x10;
            put<uint32_t>(data, 0x54, flags);
            put<uint32_t>(data, 0x58, battleCost(rng.below(100), rng.below(0x10000)));
            put<int32_t>(data, 0x3E, rng.chance(90) ? int32_t(rng.below(400)) : int32_t(rng.next32() ^ rng.next32() << 16));
        }
        put<uint32_t>(arena.world, 0x1604, uint32_t(reinterpret_cast<uintptr_t>(arena.spellData)));
    }

    // Batch DF2. The two engine functions of the keeper spell interface with a contract.
    //   - 0050DD60: any spell number (the low byte of the argument; any upper bytes), over data with gaps between the
    //     ids, with a count from 0 to the block's 24 entries or below 0.
    //   - 004BE390: a spell of the player's table (twelve entries, ids with gaps), the tick of its last cast 0, around
    //     the game tick minus the recharge time of its data, or any; the world holds the data of every number up to 24.
    void prepareSpellContract(Rng &rng, Arguments &arguments, bool wait) {
        prepareSpellData(rng, wait || rng.chance(40));
        arguments.self = wait ? arena.player : arena.world;
        if (!wait) {
            static const int32_t counts[] = {0, 1, -1, -7, modelSpellData};
            put<int32_t>(arena.world, 0x160C, rng.chance(80) ? int32_t(rng.below(modelSpellData + 1)) : counts[rng.below(5)]);
            const uint32_t pick = rng.below(100);
            arguments.a = pick < 60 ? arena.spellData[rng.below(modelSpellData)][0x75] : pick < 90 ? rng.below(60) : rng.byte();
            arguments.a |= rng.next32() << 8;
            return;
        }
        put<int32_t>(arena.world, 0x160C, modelSpellData);
        const uint32_t tick = get<uint32_t>(arena.clock, 4);
        const uint32_t count = 1 + rng.below(modelSpells);
        uint8_t id = 0;
        for (uint32_t i = 0; i < count; ++i) {
            id = uint8_t(id + 1 + rng.below(2));
            uint8_t *const entry = arena.spells[i];
            rng.fill(entry, sizeof(arena.spells[0]));
            entry[0] = id;
            const int32_t recharge = get<int32_t>(mirrorSpellData(arena.world, id), 0x3E);
            const uint32_t pick = rng.below(100);
            put<uint32_t>(entry, 5, pick < 25 ? 0 : pick < 70 ? tick - uint32_t(recharge) + rng.below(5) - 2
                : pick < 90 ? tick - rng.below(500) : rng.next32() ^ rng.next32() << 16);
        }
        put<int32_t>(arena.player, 0x6E, int32_t(count));
        put<uint32_t>(arena.player, 0x72, uint32_t(reinterpret_cast<uintptr_t>(arena.spells)));
        arguments.a = arena.spells[rng.below(count)][0] | rng.next32() << 8;
    }

    // Batch DF2. 00503060 on the model, on the scene of batch O1 (prepareAttack: the keeper's flags, the Call to Arms
    // position and counters, the profile word +0x4E9, the attacked players):
    //   - the keeper: the fight flag 8 either way, the flag 0x80 in a quarter of the cases and the wait +0x4F3 not 0 in
    //     a seventh (each closes the Call to Arms); the threshold +0x4DC mostly below the strengths of the case, at the
    //     limits of a word in a tenth; the profile bits +0x4B6 0 to 2 (0: every fighter's draw tries a spell; 4 to 7:
    //     none does, so the walk goes through every fighter), +0x4B6 23 to 25 (the acceptance bound 4 minus the bits,
    //     wrapping for 5 to 7) and +0x4B2 26 to 28 (healing or attacking) over all their values;
    //   - both keepers: the mana around the cost of spell 3, the Heart tile on any row (rows from 16 on put a bit into
    //     the high word of the route query's tag argument, the DEFECT of 005031E3); the second keeper shares the first
    //     one's spell table, so the test device may change the keeper's player;
    //   - the game tick a multiple of 40 in most cases;
    //   - the keeper spell table: the spells 1 to n (n from 3 to 12), mostly in state 3, the tick of the last cast 0 or
    //     around the game tick minus the recharge time, seldom after the game tick with a recharge time at the top of
    //     the signed range (the wait 004BE390 answers is then negative); in a tenth of the cases the table of the model
    //     (ids with gaps);
    //   - the world's spell data without a gap (prepareSpellData) and its count: mostly 3 to 24, sometimes 1 or 2 (no
    //     data of spell 3: the cost stub answers from the script), 0 or below;
    //   - the creatures: about half of the keeper's in a fight state (group 0x16); a fight target (+0x502) for every
    //     creature (battleTargetWord: a thing of another player in most cases); the owner pointer +0x2A of every creature
    //     and object (the player of its owner word, another player of the case or none); most creatures gathered
    //     around one point, some exactly five tiles (the spells' reach, 005033C4 and 005035A9) from a creature or one unit
    //     nearer; the health of many on and around half the full health (0050341B..00503429); the flag 0x200000 in an
    //     eighth;
    //   - the byte table 006ED540: not 0 (1 or any other value) for most things that exist, 0 for every other tag;
    //   - the terrain records' flag 0x100 (+0x17B) clear in most;
    //   - the route query finds a route, the spell tests refuse and the spells are cast on a thing by the case's density;
    //   - the budget: any dword, mostly small.
    void prepareBattle(Mode mode, Rng &rng, Arguments &arguments) {
        Script &script = arena.script;
        uint8_t *const computer = arena.computer;
        const auto pointer = [](const void *value) { return uint32_t(reinterpret_cast<uintptr_t>(value)); };
        prepareAttack(mode, rng);
        script.battleRecord = 1;
        script.plannerRecord = 1; // the Heart stub records its player
        script.battleMutate = mode == Mode::BattleStepMutating || mode == Mode::BattleStepStubbedStrength;
        static const uint8_t densities[] = {0, 128, 255, 255};
        script.routeFound = densities[rng.below(4)];
        script.battleThingCast = densities[rng.below(3)];
        static const uint8_t refusals[] = {0, 0, 40, 128};
        script.battleRefuse = refusals[rng.below(4)];

        // The keeper.
        uint32_t flags = get<uint32_t>(computer, 0);
        flags = rng.chance(25) ? flags | 0x80u : flags & ~0x80u;
        flags = rng.chance(50) ? flags | 8u : flags & ~8u;
        put<uint32_t>(computer, 0, flags);
        put<int32_t>(computer, 0x4F3, rng.chance(86) ? 0 : rng.chance(70) ? int32_t(1 + rng.below(500)) : int32_t(rng.next32() << 8));
        const uint32_t thresholdPick = rng.below(100);
        put<uint16_t>(computer, 0x4DC, thresholdPick < 55 ? uint16_t(rng.below(200))
            : thresholdPick < 90 ? uint16_t(rng.below(4000)) : modelWord(rng, 0x10000));
        const auto bits = [&rng](uint32_t zero, uint32_t low) {
            const uint32_t pick = rng.below(100);
            return pick < zero ? 0u : pick < zero + low ? 1 + rng.below(3) : 4 + rng.below(4);
        };
        uint32_t profile = get<uint32_t>(computer, 0x4B6) & ~(7u | 7u << 23);
        profile |= bits(45, 30) | bits(15, 65) << 23;
        put<uint32_t>(computer, 0x4B6, profile);
        put<uint32_t>(computer, 0x4B2, (get<uint32_t>(computer, 0x4B2) & ~(7u << 26)) | bits(30, 40) << 26);

        // The world's spell data and count, the game tick, the terrain.
        prepareSpellData(rng, true);
        const uint32_t countPick = rng.below(100);
        static const int32_t emptyCounts[] = {0, -1, int32_t(0x80000000u)};
        const int32_t worldCount = countPick < 82 ? int32_t(3 + rng.below(modelSpellData - 2))
            : countPick < 91 ? int32_t(1 + rng.below(2)) : emptyCounts[rng.below(3)];
        put<int32_t>(arena.world, 0x160C, worldCount);
        const uint32_t tick = rng.chance(72) ? 40 * rng.below(5000) : get<uint32_t>(arena.clock, 4);
        put<uint32_t>(arena.clock, 4, tick);
        for (auto &terrain : arena.terrain) {
            const uint32_t terrainFlags = get<uint32_t>(terrain, 0x17B);
            put<uint32_t>(terrain, 0x17B, rng.chance(86) ? terrainFlags & ~0x100u : terrainFlags | 0x100u);
        }

        // The keeper spell table, shared by both keepers.
        if (rng.chance(90)) {
            const uint32_t count = 3 + rng.below(modelSpells - 2);
            for (uint32_t i = 0; i < count; ++i) {
                uint8_t *const entry = arena.spells[i];
                rng.fill(entry, sizeof(arena.spells[0]));
                entry[0] = uint8_t(i + 1);
                put<int32_t>(entry, 1, int32_t(rng.chance(82) ? 3 : rng.below(5)));
                const int32_t recharge = get<int32_t>(arena.spellData[i], 0x3E);
                const uint32_t pick = rng.below(100);
                put<uint32_t>(entry, 5, pick < 72 ? 0 : pick < 88 ? tick - uint32_t(recharge) + rng.below(5) - 2 : tick - rng.below(600));
                if (pick >= 97) {
                    // A wait that wraps: a last cast after the game tick and a recharge time at the top of the signed
                    // range give 004BE390 a negative answer, which 00503060 takes for "still waits" (it tests != 0).
                    put<int32_t>(arena.spellData[i], 0x3E, 0x7FFFFFFF - int32_t(rng.below(50)));
                    put<uint32_t>(entry, 5, tick + 60 + rng.below(100));
                }
            }
            put<int32_t>(arena.player, 0x6E, int32_t(count));
        }
        put<int32_t>(arena.enemy, 0x6E, get<int32_t>(arena.player, 0x6E));
        put<uint32_t>(arena.enemy, 0x72, pointer(arena.spells));

        // Both keepers: mana and Heart tile.
        for (uint8_t *const player : {arena.player, arena.enemy}) {
            put<int32_t>(player, 0x82, battleMana(rng.below(100), rng.below(0x100000)));
            put<uint16_t>(player, 0xB43, uint16_t(rng.chance(92) ? rng.below(mapWidth) : rng.below(0x10000)));
            put<uint16_t>(player, 0xB45, uint16_t(rng.chance(92) ? rng.below(mapHeight) : rng.below(0x10000)));
        }

        // The creatures and objects.
        const auto ownerOf = [](const uint8_t *thing) {
            const uint16_t owner = get<uint16_t>(thing, 0x28);
            return owner == ownId ? arena.player : owner == neutralId ? arena.neutral : arena.enemy;
        };
        std::vector<uint8_t *> creatures;
        for (auto &creature : arena.creatures)
            if (get<uint16_t>(creature, 4)) creatures.push_back(creature);
        const int32_t fieldX = int32_t(rng.below(mapWidth << 12)), fieldY = int32_t(rng.below(mapHeight << 12));
        const auto &fights = battleFightStates();
        for (uint8_t *const creature : creatures) {
            rng.fill(creature + modelCreatureFill, modelCreatureSize - modelCreatureFill);
            const bool own = get<uint16_t>(creature, 0x28) == ownId;
            if (rng.chance(own ? 50 : 30)) put<uint32_t>(creature, 0x25E, fights[rng.below(uint32_t(fights.size()))]);
            if (rng.chance(65)) {
                put<int32_t>(creature, 0x1A, fieldX + int32_t(rng.below(0xC000)) - 0x6000);
                put<int32_t>(creature, 0x1E, fieldY + int32_t(rng.below(0xC000)) - 0x6000);
            }
            const uint32_t stateFlags = get<uint32_t>(creature, 0x3E6) & ~model::flagNeverPicked;
            put<uint32_t>(creature, 0x3E6, rng.chance(12) ? stateFlags | model::flagNeverPicked : stateFlags);
        }
        for (uint8_t *const creature : creatures) {
            if (rng.chance(18)) { // exactly five tiles from another creature along one axis, or one unit nearer
                const uint8_t *const other = creatures[rng.below(uint32_t(creatures.size()))];
                const int32_t distance = (0x5000 - int32_t(rng.below(2))) * (rng.chance(50) ? 1 : -1);
                const bool alongX = rng.chance(50);
                put<int32_t>(creature, 0x1A, get<int32_t>(other, 0x1A) + (alongX ? distance : 0));
                put<int32_t>(creature, 0x1E, get<int32_t>(other, 0x1E) + (alongX ? 0 : distance));
            }
            if (rng.chance(45)) { // on and around half the full health, as 00503060 computes it
                const uint8_t *const definition = get<const uint8_t *>(creature, 0x370);
                const uint8_t level = creature[0x403];
                const int32_t full = level == 1 ? int32_t(get<uint16_t>(definition, 0x692))
                    : int32_t(get<int16_t>(arena.levelTables, 0xE1 + level * 2u)) * int32_t(get<uint16_t>(definition, 0x692)) / 100;
                put<int32_t>(creature, 0x40, int32_t((uint32_t(full) >> 1) + rng.below(3) - 1 - (rng.chance(40) ? rng.below(40) : 0)));
            }
        }
        std::vector<uint8_t *> things = creatures;
        for (auto &object : arena.objects)
            if (get<uint16_t>(object, 4)) things.push_back(object);
        const auto listed = battleThings();
        std::vector<uint16_t> foreign;
        for (const uint16_t tag : listed)
            if (get<uint16_t>(sceneObject(tag), 0x28) != ownId) foreign.push_back(tag);
        for (uint8_t *const thing : things) {
            const uint32_t pick = rng.below(100);
            put<uint32_t>(thing, 0x2A, pointer(pick < 84 ? ownerOf(thing) : battleOwner(rng.below(100))));
            arena.presence[get<uint16_t>(thing, 4)] = rng.chance(90) ? (rng.chance(75) ? 1 : uint8_t(1 + rng.below(255))) : 0;
        }
        for (uint8_t *const creature : creatures) {
            const uint32_t pick = rng.below(100);
            put<uint16_t>(creature, 0x502, pick < 60 && !foreign.empty() ? foreign[rng.below(uint32_t(foreign.size()))]
                : battleTargetWord(rng.below(100), rng.below(64)));
        }

        arguments.self = computer;
        const uint32_t budget = rng.below(100);
        arguments.a = budget < 10 ? 0 : budget < 75 ? 1 + rng.below(12) : budget < 85 ? rng.below(0x100) << 8 | rng.below(4)
            : rng.next32() ^ rng.next32() << 16;
    }

    // Rule 5 of batch O2: the test memory of the policy properties (defined with it, in native_ai_equivalence.cpp).
    aao::recon::Memory *plannerPolicyMemory();
    size_t plannerPolicyRecords();

    // The planner's Use: the planner reconstructed, its four helpers and its two callees (004FAB10, 004FA8D0) as asked.
    aao::recon::Use plannerUse(bool helpers, bool callees) {
        aao::recon::Use use;
        use.attackPlanning = true;
        use.furthestRoom = use.tilePosition = use.levelThreat = use.localStrength = helpers;
        use.armyReadiness = use.researcherRoom = callees;
        return use;
    }

    void prepareModelCase(Mode mode, Rng &rng, Arguments &arguments) {
        // Batch O1: 004FE9C0 and 004FEFC0 look for the Dungeon Heart (type 5) of other players.
        if (isBatchO1(mode) && rng.chance(85)) {
            for (int i = 0; i < roomSlots; ++i)
                if (get<uint16_t>(arena.rooms[i], 4) && rng.chance(35)) arena.rooms[i][0x18] = 5;
        }
        // Batch D4: 004FF260 needs a Dungeon Heart (type 5) and drops at a Lair (type 2).
        if (isWoundedRetreat(mode) && rng.chance(85)) {
            static const uint8_t types[] = {5, 2, 5, 2, 0xB, 7};
            for (int i = 0; i < ownRooms; ++i)
                if (get<uint16_t>(arena.rooms[i], 4) && rng.chance(50)) arena.rooms[i][0x18] = types[rng.below(6)];
        }
        // Batch D3: 005006D0 moves the occupants of a prison (type 0xB) to a room of type 2, 0xC, 0xD or 0x10; 004F9520
        // drops a creature at a Temple (0xD), a Portal (3) or a Hero Portal (0x19).
        if (isPrisonerMoves(mode) && rng.chance(90)) {
            static const uint8_t types[] = {0xB, 2, 0xC, 0xD, 0x10, 0xB, 0xC, 0x10};
            for (int i = 0; i < ownRooms; ++i)
                if (get<uint16_t>(arena.rooms[i], 4) && rng.chance(70)) arena.rooms[i][0x18] = types[rng.below(8)];
        }
        if ((isAngryCreatureDisposal(mode) || mode == Mode::MessagesWithDisposal) && rng.chance(85)) {
            static const uint8_t types[] = {0xD, 3, 0x19, 0xD, 2, 0xB};
            for (int i = 0; i < ownRooms; ++i)
                if (get<uint16_t>(arena.rooms[i], 4) && rng.chance(50)) arena.rooms[i][0x18] = types[rng.below(6)];
        }
        // Batch D1: 004FF5C0 looks for a Training Room (type 7) and a Combat Pit (type 0x10).
        if (isTrainingMoves(mode) && rng.chance(85)) {
            static const uint8_t types[] = {7, 0x10, 7, 0x10, 2, 0xB};
            for (int i = 0; i < ownRooms; ++i)
                if (get<uint16_t>(arena.rooms[i], 4) && rng.chance(60)) arena.rooms[i][0x18] = types[rng.below(6)];
        }
        // Batch D2: the rooms of the job table (6, 7, 0xA, 0xC), Portals (3) and Hero Portals (0x19).
        if (isBatchD2(mode) && rng.chance(85)) {
            static const uint8_t types[] = {6, 7, 0xA, 0xC, 3, 0x19, 6, 0xA};
            for (int i = 0; i < ownRooms; ++i)
                if (get<uint16_t>(arena.rooms[i], 4) && rng.chance(60)) arena.rooms[i][0x18] = types[rng.below(8)];
        }
        // Batch DF1: 004F9B90 draws the imprisonment marks again only when the keeper has a Prison (type 0xB).
        if (isBatchDF1(mode) && rng.chance(80)) {
            static const uint8_t types[] = {0xB, 0xB, 5, 2, 7, 0xB};
            for (int i = 0; i < ownRooms; ++i)
                if (get<uint16_t>(arena.rooms[i], 4) && rng.chance(35)) arena.rooms[i][0x18] = types[rng.below(6)];
        }
        prepareModel(rng);
        if (isArmyReadiness(mode)) prepareArmyReadiness(mode, rng);
        if (isTrainingMoves(mode)) prepareTrainingMoves(mode, rng);
        if (isResearcherRoom(mode)) {
            prepareResearcherRoom(rng);
            arena.script.creatureMutate = arena.script.jobMutate = mode == Mode::ResearcherRoomMutating;
        }
        if (isResearchJobTest(mode)) prepareResearchJobTest(rng);
        if (isTrainingJobTest(mode)) prepareArmyReadiness(mode, rng);
        if (isJobMoves(mode)) prepareJobMoves(mode, rng);
        if (isWoundedRetreat(mode)) prepareWoundedRetreat(mode, rng);
        if (isAttackResponse(mode)) prepareResponse(mode, rng);
        if (isBatchO1(mode)) prepareAttack(mode, rng);
        if (isPlannerMode(mode)) preparePlanner(mode, rng); // batch O2
        if (mode == Mode::FurthestRoom) prepareFurthestRoom(rng);
        uint8_t *const players[] = {arena.player, arena.neutral, arena.enemy};
        // A creature that exists (the engine's functions are never called for a tag without an object).
        std::vector<uint8_t *> creatures;
        for (auto &creature : arena.creatures)
            if (get<uint16_t>(creature, 4)) creatures.push_back(creature);
        if (creatures.empty()) {
            // The contracts of a creature need one: the case's list was empty, so one is made (a keeper's creature
            // of definition 1, on the map, not linked into a list).
            uint8_t *const creature = arena.creatures[0];
            rng.fill(creature, modelCreatureFill);
            put<uint16_t>(creature, 4, creatureIdBase);
            put<int32_t>(creature, 0x1A, int32_t(rng.below(mapWidth) << 12));
            put<int32_t>(creature, 0x1E, int32_t(rng.below(mapHeight) << 12));
            put<uint16_t>(creature, 0x28, ownId);
            put<uint32_t>(creature, 0x370, uint32_t(reinterpret_cast<uintptr_t>(arena.definitions[1])));
            put<uint32_t>(creature, 0x24E + 8, uint32_t(reinterpret_cast<uintptr_t>(creature)));
            put<uint32_t>(creature, 0x25E, modelState(rng));
            put<uint32_t>(creature, 0x32D, modelState(rng));
            put<uint16_t>(creature, 0x3B9, 0);
            setObject(creatureIdBase, creature);
            creatures.push_back(creature);
        }
        uint8_t *const creature = creatures[rng.below(uint32_t(creatures.size()))];
        uint8_t *const player = players[rng.below(100) < 70 ? 0 : 1 + rng.below(2)];
        arguments.self = arena.computer;
        switch (mode) {
            case Mode::ContractHandHolds: {
                arguments.self = arena.player;
                const uint32_t count = arena.player[0x1BF];
                arguments.a = count && rng.chance(60) ? get<uint16_t>(arena.player, 0xB2 + rng.below(count) * 2)
                    : get<uint16_t>(creature, 4);
                arguments.a |= rng.next32() << 16; // the callers push a dword; the function reads its low word
                break;
            }
            case Mode::ContractHandItem:
                arguments.self = arena.player;
                arguments.a = rng.chance(85) ? rng.below(uint32_t(arena.player[0x1BF]) + 2) : rng.next32() ^ (rng.next32() << 16);
                break;
            case Mode::ContractStateInSet:
            case Mode::ContractStateIdle:
            case Mode::ContractHasNoHealth:
                arguments.self = creature;
                // A fifth of the cases sit on the function's own condition.
                if (rng.chance(20)) {
                    static const uint16_t fight[] = {0xD1, 0xFF, 0x100, 0x101};
                    const auto &idle = statePools[1];
                    if (mode == Mode::ContractStateInSet) put<uint32_t>(creature, 0x25E, fight[rng.below(4)]);
                    else if (mode == Mode::ContractHasNoHealth) put<int32_t>(creature, 0x40, -int32_t(rng.below(2)));
                    else put<uint32_t>(creature, 0x25E, idle.empty() || rng.chance(40) ? 0x88 : idle[rng.below(uint32_t(idle.size()))]);
                }
                break;
            case Mode::ContractStateGroup:
            case Mode::ContractJobClass:
                arguments.self = creature + 0x24E;
                break;
            case Mode::ContractPortalCapacity:
            case Mode::ContractCountedCreatures:
            case Mode::ContractHeartPosition:
                arguments.self = player;
                break;
            case Mode::ContractHostile:
                arguments.self = player;
                arguments.a = get<uint16_t>(players[rng.below(3)], 4) | rng.next32() << 16;
                break;
            case Mode::ContractIsAlly: { // batch DF1: any player number, as the readers' cases have
                arguments.self = player;
                uint8_t *const other = players[rng.below(3)];
                if (rng.chance(30)) other[0x10FC] = rng.chance(60) ? uint8_t(rng.below(19)) : rng.byte();
                arguments.a = get<uint16_t>(other, 4) | rng.next32() << 16;
                break;
            }
            case Mode::ContractSpellState: {
                arguments.self = arena.player;
                const uint32_t count = uint32_t(get<int32_t>(arena.player, 0x6E));
                arguments.a = count && rng.chance(60) ? arena.spells[rng.below(count)][0] : rng.below(40);
                arguments.a |= rng.next32() << 8; // the function reads the low byte
                break;
            }
            case Mode::ContractGameTick:
            case Mode::ContractWorldSlot114:
                arguments.self = arena.world;
                break;
            case Mode::ContractElementAt:
                arguments.self = arena.world;
                arguments.a = uint32_t(reinterpret_cast<uintptr_t>(creature + 0x1A));
                break;
            case Mode::ContractObjectSlot74:
                arguments.self = arena.objects[rng.below(modelObjects)];
                break;
            case Mode::ContractCanBePicked: {
                arguments.self = creature;
                // Mostly the owner asks; the refusal flags are thinned out so the later tests are reached too.
                const uint16_t owner = get<uint16_t>(creature, 0x28);
                arguments.a = (rng.chance(65) ? owner : get<uint16_t>(players[rng.below(3)], 4)) | rng.next32() << 16;
                if (rng.chance(60)) {
                    put<uint32_t>(creature, 0x3E6, get<uint32_t>(creature, 0x3E6) & ~(model::flagInHand | model::flagNeverPicked));
                    put<uint32_t>(creature, 0x4B3, 0);
                    if (rng.chance(70)) put<uint32_t>(creature, 0x25E, rng.below(modelStates));
                }
                break;
            }
            case Mode::ContractJobSlot:
                arguments.self = arena.definitions[rng.below(modelDefinitions)];
                arguments.a = rng.chance(85) ? rng.below(16) : rng.next32() ^ (rng.next32() << 16);
                break;
            case Mode::ContractThreatAtLevel:
            case Mode::LevelThreat: // batch O2
                arguments.self = arena.definitions[rng.below(modelDefinitions)];
                arguments.a = modelLevel(rng) | rng.next32() << 8; // the function reads the low byte
                break;
            // Batch O2.
            case Mode::LocalStrength: prepareLocalStrength(rng, arguments); break;
            case Mode::ContractNearestRoom: prepareNearestRoom(rng, arguments, false); break;
            case Mode::ContractRandomRoom: prepareNearestRoom(rng, arguments, true); break;
            case Mode::ContractTileCentre:
            case Mode::TilePosition: // batch O2
                arguments.self = arena.scratch;
                arguments.a = rng.chance(80) ? rng.below(mapWidth) : rng.next32() ^ (rng.next32() << 16);
                arguments.b = rng.chance(80) ? rng.below(mapHeight) : rng.next32() ^ (rng.next32() << 16);
                // Batch O2: the output holds other values before the call, so each of its three stores is seen.
                if (mode == Mode::TilePosition)
                    for (int i = 0; i < 12; ++i) arena.scratch[i] = rng.byte();
                break;
            case Mode::ContractFindRoomOfType: {
                arguments.self = player;
                const auto rooms = roomsOf(player);
                arguments.a = !rooms.empty() && rng.chance(80) ? rooms[rng.below(uint32_t(rooms.size()))][0x18] : roomType(rng);
                arguments.a |= rng.next32() << 8; // the function reads the low byte
                // The destroyed byte may hold other bits; only bit 0 counts.
                for (uint8_t *room : rooms)
                    if (rng.chance(15)) room[0x9A] = uint8_t(rng.byte() & 0xFE) | (room[0x9A] & 1);
                break;
            }
            // Batch D3.
            case Mode::AngryCreatureDisposal:
            case Mode::AngryCreatureDisposalMutating:
                // The tag of the message is a creature's: 004F9533 takes its object without a test and 004F9599 calls
                // it. The function reads the low word of its argument.
                prepareDisposal(mode, rng, creature);
                arguments.a = get<uint16_t>(creature, 4) | rng.next32() << 16;
                arena.script.prisonMutate = mode == Mode::AngryCreatureDisposalMutating;
                break;
            case Mode::MessagesWithDisposal: prepareDisposal(mode, rng, nullptr); break;
            case Mode::SpecialActivation:
            case Mode::SpecialActivationMutating:
                prepareSpecials(rng);
                arena.script.prisonMutate = mode == Mode::SpecialActivationMutating;
                break;
            case Mode::PrisonerMoves:
            case Mode::PrisonerMovesMutating: preparePrisoners(mode, rng); break;
            // Batch DF2.
            case Mode::ContractSpellData: prepareSpellContract(rng, arguments, false); break;
            case Mode::ContractSpellWait: prepareSpellContract(rng, arguments, true); break;
            default:
                if (isBatchDF1(mode)) prepareThreat(mode, rng, arguments); // batch DF1
                if (isBattleStep(mode)) prepareBattle(mode, rng, arguments); // batch DF2
                break;
        }
        const uint32_t pick = rng.below(100);
        arguments.actionsLeft = char(pick < 8 ? 0 : pick < 23 ? 1 : pick < 70 ? 2 + rng.below(12) : rng.byte());
        // 005006D0 reads the low byte of its dword argument (the original tick pushes a dword).
        if (isPrisonerMoves(mode)) arguments.a = uint32_t(uint8_t(arguments.actionsLeft)) | rng.next32() << 8;
        // 004FF260 likewise (00500DDB pushes a dword; the function reads and returns the low byte).
        if (isWoundedRetreat(mode)) arguments.a = uint32_t(uint8_t(arguments.actionsLeft)) | rng.next32() << 8;
        // Batch O1: 004FECE0 likewise (00500C20 pushes a dword).
        if (isAttackManagement(mode)) arguments.a = uint32_t(uint8_t(arguments.actionsLeft)) | rng.next32() << 8;
        // 004FE0B0 likewise.
        if (isAttackResponse(mode)) arguments.a = uint32_t(uint8_t(arguments.actionsLeft)) | rng.next32() << 8;
    }

    using Model1 = uint32_t(__fastcall *)(void *, void *, uint32_t);
    using Model2 = uint32_t(__fastcall *)(void *, void *, uint32_t, uint32_t);

    uint32_t imageOffset(uint32_t pointer) { // a pointer into the image as its address in the pinned executable
        return pointer - uint32_t(reinterpret_cast<uintptr_t>(image)) + imageBase;
    }

    using Model0 = uint32_t(__fastcall *)(void *, void *);
    uint32_t callModel0(uint32_t address, void *self) { return reinterpret_cast<Model0>(at<void>(address))(self, nullptr); }
    uint32_t callModel1(uint32_t address, void *self, uint32_t a) { return reinterpret_cast<Model1>(at<void>(address))(self, nullptr, a); }
    uint32_t callModel2(uint32_t address, void *self, uint32_t a, uint32_t b) {
        return reinterpret_cast<Model2>(at<void>(address))(self, nullptr, a, b);
    }

    // The original machine code of a model mode: the engine function of a contract, the computer player's function
    // of a probe.
    uint32_t runModelOriginal(Mode mode, const Arguments &arguments) {
        void *const self = arguments.self;
        const uint32_t out = uint32_t(reinterpret_cast<uintptr_t>(arena.scratch));
        const uint32_t actions = uint32_t(uint8_t(arguments.actionsLeft));
        switch (mode) {
            case Mode::ContractHandHolds: return callModel1(vaHandHolds, self, arguments.a);
            case Mode::ContractHandItem: return callModel2(vaHandItem, self, arguments.a, out);
            case Mode::ContractStateInSet: return callModel0(vaStateInSet, self);
            case Mode::ContractStateGroup: return callModel0(vaStateGroup, self);
            case Mode::ContractStateIdle: return callModel0(vaStateIdle, self);
            case Mode::ContractJobClass: return callModel0(vaJobClass, self);
            case Mode::ContractPortalCapacity: return callModel0(vaPortalCapacity, self);
            case Mode::ContractCountedCreatures: return callModel0(vaCountedCreatures, self);
            case Mode::ContractHostile: return callModel1(vaHostile, self, arguments.a);
            case Mode::ContractSpellState: return callModel1(vaSpellState, self, arguments.a);
            case Mode::ContractHeartPosition: return callModel0(vaHeartPosition, self);
            case Mode::ContractGameTick: return callModel0(vaGameTick, self);
            case Mode::ContractWorldSlot114: return callModel0(vaWorldSlot114, self);
            case Mode::ContractElementAt: return callModel1(vaElementAt, self, arguments.a);
            case Mode::ContractObjectSlot74: return callModel0(vaObjectSlot74, self);
            case Mode::ContractHasNoHealth: return callModel0(vaHasNoHealth, self);
            case Mode::ContractCanBePicked: return callModel1(vaCanBePicked, self, arguments.a);
            case Mode::ContractJobSlot: return callModel1(vaJobSlot, self, arguments.a);
            case Mode::ContractThreatAtLevel: return callModel1(vaThreatAtLevel, self, arguments.a);
            case Mode::ContractTileCentre: callModel2(vaTileCentre, self, arguments.a, arguments.b); return 0;
            case Mode::ContractFindRoomOfType: return callModel2(vaFindRoomOfType, self, arguments.a, out);
            case Mode::ArmyReadiness:
            case Mode::ArmyReadinessMutatingGrant: return callModel0(0x004FAB10, self);
            case Mode::ArmyReadinessGrantOff: {
                // The property of the level grant switch: the original with an inert grant.
                inertLevelGrant = true;
                inertLevelGrantCalls = 0;
                const uint32_t result = callModel0(0x004FAB10, self);
                inertLevelGrant = false;
                ++grantOffCases;
                grantOffCasesWithGrant += inertLevelGrantCalls != 0;
                grantOffGrantsSkipped += inertLevelGrantCalls;
                return result;
            }
            case Mode::TrainingMoves:
            case Mode::TrainingMovesMutating: return callModel1(0x004FF5C0, self, actions) & 0xFF;
            // Batch D2. 004FA8D0 leaves in eax what its last step left there; its three callers discard it.
            case Mode::ResearcherRoom:
            case Mode::ResearcherRoomMutating: callModel0(0x004FA8D0, self); return 0;
            case Mode::ResearchJobTest:
            case Mode::ResearchJobTestNativeRoom: return callModel0(0x00502E90, self);
            case Mode::TrainingJobTest:
            case Mode::TrainingJobTestNativeReadiness: return callModel0(0x00502EF0, self);
            case Mode::TrainingJobTestGrantOff: {
                // The property of the control passed on: the original with an inert grant.
                inertLevelGrant = true;
                inertLevelGrantCalls = 0;
                const uint32_t result = callModel0(0x00502EF0, self);
                inertLevelGrant = false;
                ++jobGrantOffCases;
                jobGrantOffCasesWithGrant += inertLevelGrantCalls != 0;
                jobGrantOffGrantsSkipped += inertLevelGrantCalls;
                return result;
            }
            case Mode::JobMoves:
            case Mode::JobMovesNativeTests:
            case Mode::JobMovesMutating: return callModel1(0x00503690, self, actions);
            case Mode::JobMovesGrantOff: {
                // The property of the control through the job table: the original with an inert grant.
                inertLevelGrant = true;
                inertLevelGrantCalls = 0;
                const uint32_t result = callModel1(0x00503690, self, actions);
                inertLevelGrant = false;
                ++jobMovesGrantOffCases;
                jobMovesGrantOffCasesWithGrant += inertLevelGrantCalls != 0;
                jobMovesGrantOffGrantsSkipped += inertLevelGrantCalls;
                return result;
            }
            // Batch D3. 00500520 leaves in eax what its last step left there; the tick discards it.
            case Mode::AngryCreatureDisposal:
            case Mode::AngryCreatureDisposalMutating: return callModel1(0x004F9520, self, arguments.a);
            case Mode::SpecialActivation:
            case Mode::SpecialActivationMutating: callModel0(0x00500520, self); return 0;
            case Mode::PrisonerMoves:
            case Mode::PrisonerMovesMutating: return callModel1(0x005006D0, self, arguments.a) & 0xFF;
            case Mode::MessagesWithDisposal: return callModel0(vaMessageHandling, self);
            // Batch DF1.
            case Mode::ContractIsAlly: return callModel1(0x004BF3D0, self, arguments.a);
            case Mode::PositionThreat:
            case Mode::PositionThreatNativeStrength:
            case Mode::PositionThreatMutating:
            case Mode::PositionThreatStubbedStrength: return callModel1(0x004F9B90, self, arguments.a);
            case Mode::RoomThreat:
            case Mode::RoomThreatNativeStrength:
            case Mode::RoomThreatMutating:
            case Mode::RoomThreatStubbedStrength: return callModel1(0x004FA000, self, arguments.a);
            case Mode::MessagesThreatReaders:
            case Mode::MessagesNativeThreatReaders: return callModel0(vaMessageHandling, self);
            // Batch DF2. 00503060 takes its budget as a dword and answers one; the whole answer is compared.
            case Mode::ContractSpellData: return callModel1(0x0050DD60, self, arguments.a);
            case Mode::ContractSpellWait: return callModel1(0x004BE390, self, arguments.a);
            case Mode::BattleStep:
            case Mode::BattleStepNativeStrength:
            case Mode::BattleStepMutating:
            case Mode::BattleStepStubbedStrength: return callModel1(0x00503060, self, arguments.a);
            case Mode::AttackResponse:
            case Mode::AttackResponseMutating: return callModel1(0x004FE0B0, self, arguments.a) & 0xFF;
            // Batch D4.
            case Mode::WoundedRetreat:
            case Mode::WoundedRetreatMutating: return callModel1(0x004FF260, self, arguments.a) & 0xFF;
            // Batch O1.
            case Mode::AttackFront:
            case Mode::AttackFrontMutating: return callModel0(0x004FE9C0, self);
            case Mode::CallToArmsRemoval:
            case Mode::CallToArmsRemovalMutating: return callModel0(0x004FEFC0, self);
            case Mode::AttackManagement:
            case Mode::AttackManagementNativeCallees:
            case Mode::AttackManagementMutating:
            case Mode::AttackManagementStubbedCallees: return callModel1(0x004FECE0, self, arguments.a) & 0xFF;
            // Batch O2.
            case Mode::LocalStrength: {
                using Strength = int32_t(__stdcall *)(void *, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t);
                return uint32_t(reinterpret_cast<Strength>(at<void>(0x004FAC40))(self, arguments.a, arguments.b,
                    arguments.c, arguments.d, arguments.e));
            }
            case Mode::FurthestRoom: return callModel0(0x004FADF0, self);
            case Mode::TilePosition: callModel2(vaTileCentre, self, arguments.a, arguments.b); return 0;
            case Mode::LevelThreat: return callModel1(vaThreatAtLevel, self, arguments.a);
            case Mode::ContractNearestRoom: return callModel2(0x004C6010, self, arguments.a, arguments.b);
            case Mode::ContractRandomRoom: return callModel1(0x004C63D0, self, arguments.a);
            case Mode::AttackPlanning:
            case Mode::AttackPlanningNativeCallees:
            case Mode::AttackPlanningMutating:
            case Mode::AttackPlanningTest17Policy:
            case Mode::AttackPlanningStubbedHelpers: return callModel0(0x004FAEF0, self);
            default: break;
        }
        return 0;
    }

    // The model's side of a contract. A probe has no second implementation: the original runs again.
    uint32_t runModelMirror(Mode mode, const Arguments &arguments) {
        uint8_t *const self = arguments.self;
        auto &player = *reinterpret_cast<dk2::CPlayer *>(self);
        auto &creature = *reinterpret_cast<dk2::CCreature *>(self);
        auto &state = *reinterpret_cast<dk2::CState *>(self);
        auto &definition = *reinterpret_cast<dk2::MyCreatureDataObj *>(self);
        const auto pointer = [](const void *value) { return uint32_t(reinterpret_cast<uintptr_t>(value)); };
        switch (mode) {
            case Mode::ContractHandHolds: return uint32_t(mirrorHandHolds(player, uint16_t(arguments.a)));
            case Mode::ContractHandItem:
                return uint32_t(mirrorHandItem(player, arguments.a, reinterpret_cast<uint16_t *>(arena.scratch)));
            case Mode::ContractStateInSet: return uint32_t(mirrorStateInSet(creature));
            case Mode::ContractStateGroup: return uint32_t(mirrorStateGroup(state));
            case Mode::ContractStateIdle: return uint32_t(mirrorStateIdle(creature));
            case Mode::ContractJobClass: return uint32_t(mirrorJobClass(state));
            case Mode::ContractPortalCapacity: return uint32_t(mirrorPortalCapacity(player));
            case Mode::ContractCountedCreatures: return uint32_t(mirrorCountedCreatures(player));
            case Mode::ContractHostile: return uint32_t(mirrorHostile(player, uint16_t(arguments.a)));
            case Mode::ContractSpellState: return uint32_t(mirrorSpellState(player, uint8_t(arguments.a)));
            case Mode::ContractHeartPosition: return pointer(self + 0xB43);
            case Mode::ContractGameTick: return mirrorGameTick(*reinterpret_cast<dk2::CWorld *>(self));
            case Mode::ContractWorldSlot114: return uint32_t(mirrorWorldSlot114(self));
            case Mode::ContractElementAt:
                return pointer(mirrorElementAt(self, reinterpret_cast<const dk2::Vec3i *>(uintptr_t(arguments.a))));
            case Mode::ContractObjectSlot74: return uint32_t(mirrorObjectSlot74(self));
            case Mode::ContractHasNoHealth: return uint32_t(mirrorHasNoHealth(creature));
            case Mode::ContractCanBePicked: return uint32_t(mirrorCanBePicked(creature, uint16_t(arguments.a)));
            case Mode::ContractJobSlot: return pointer(mirrorJobSlot(definition, arguments.a));
            case Mode::ContractThreatAtLevel: return uint32_t(mirrorThreatAtLevel(definition, arguments.a));
            case Mode::ContractTileCentre:
                model::tileCentre(*reinterpret_cast<dk2::Vec3i *>(self), arguments.a, arguments.b);
                return 0;
            case Mode::ContractFindRoomOfType:
                return uint32_t(mirrorFindRoomOfType(player, uint8_t(arguments.a), reinterpret_cast<dk2::CRoom **>(arena.scratch)));
            // Batch D1: the reconstructions, through their dispatchers.
            case Mode::ArmyReadiness:
            case Mode::ArmyReadinessMutatingGrant:
            case Mode::ArmyReadinessGrantOff: {
                auto &computer = *reinterpret_cast<dk2::MyComputerPlayer *>(self);
                aao::recon::Use use;
                use.armyReadiness = true;
                use.levelGrant = mode != Mode::ArmyReadinessGrantOff;
                // With the switch off any call of the grant is a failure of the property: the grant is inert here
                // too (so the record alone would not show it) and a call changes the result.
                inertLevelGrant = mode == Mode::ArmyReadinessGrantOff;
                inertLevelGrantCalls = 0;
                uint32_t result = uint32_t(aao::recon::checkArmyReadiness(computer, use));
                if (inertLevelGrant && inertLevelGrantCalls) result ^= 0xDEAD0000u;
                inertLevelGrant = false;
                return result;
            }
            case Mode::TrainingMoves:
            case Mode::TrainingMovesMutating: {
                auto &computer = *reinterpret_cast<dk2::MyComputerPlayer *>(self);
                aao::recon::Use use;
                use.trainingMoves = true;
                return uint32_t(uint8_t(aao::recon::moveToTraining(computer, arguments.actionsLeft, use)));
            }
            // Batch D2: the reconstructions, through their dispatchers.
            case Mode::ResearcherRoom:
            case Mode::ResearcherRoomMutating: {
                auto &computer = *reinterpret_cast<dk2::MyComputerPlayer *>(self);
                aao::recon::Use use;
                use.researcherRoom = true;
                aao::recon::makeRoomForResearcher(computer, use);
                return 0;
            }
            case Mode::ResearchJobTest:
            case Mode::ResearchJobTestNativeRoom: {
                auto &computer = *reinterpret_cast<dk2::MyComputerPlayer *>(self);
                aao::recon::Use use;
                use.researchJobTest = true;
                use.researcherRoom = mode == Mode::ResearchJobTest;
                return uint32_t(aao::recon::testResearchJob(computer, use));
            }
            case Mode::TrainingJobTest:
            case Mode::TrainingJobTestNativeReadiness:
            case Mode::TrainingJobTestGrantOff: {
                auto &computer = *reinterpret_cast<dk2::MyComputerPlayer *>(self);
                aao::recon::Use use;
                use.trainingJobTest = true;
                use.armyReadiness = mode != Mode::TrainingJobTestNativeReadiness;
                use.levelGrant = mode != Mode::TrainingJobTestGrantOff;
                // With the control off any call of the grant is a failure of the property (the grant is inert here too).
                inertLevelGrant = mode == Mode::TrainingJobTestGrantOff;
                inertLevelGrantCalls = 0;
                uint32_t result = uint32_t(aao::recon::testTrainingJob(computer, use));
                if (inertLevelGrant && inertLevelGrantCalls) result ^= 0xDEAD0000u;
                inertLevelGrant = false;
                return result;
            }
            case Mode::JobMoves:
            case Mode::JobMovesNativeTests:
            case Mode::JobMovesMutating: {
                auto &computer = *reinterpret_cast<dk2::MyComputerPlayer *>(self);
                aao::recon::Use use;
                use.jobMoves = use.researcherRoom = use.armyReadiness = true;
                use.researchJobTest = use.trainingJobTest = mode != Mode::JobMovesNativeTests;
                return uint32_t(aao::recon::moveToJobs(computer, int(uint8_t(arguments.actionsLeft)), use));
            }
            case Mode::JobMovesGrantOff: {
                auto &computer = *reinterpret_cast<dk2::MyComputerPlayer *>(self);
                aao::recon::Use use;
                use.jobMoves = use.researcherRoom = use.armyReadiness = use.researchJobTest = use.trainingJobTest = true;
                use.levelGrant = false;
                // With the control off any call of the grant is a failure of the property (the grant is inert here too).
                inertLevelGrant = true;
                inertLevelGrantCalls = 0;
                uint32_t result = uint32_t(aao::recon::moveToJobs(computer, int(uint8_t(arguments.actionsLeft)), use));
                if (inertLevelGrantCalls) result ^= 0xDEAD0000u;
                inertLevelGrant = false;
                return result;
            }
            // Batch D3: the reconstructions, through their dispatchers.
            case Mode::AngryCreatureDisposal:
            case Mode::AngryCreatureDisposalMutating: {
                auto &computer = *reinterpret_cast<dk2::MyComputerPlayer *>(self);
                aao::recon::Use use;
                use.angryCreatureDisposal = true;
                return uint32_t(aao::recon::disposeOfAngryCreature(computer, uint16_t(arguments.a), use));
            }
            case Mode::SpecialActivation:
            case Mode::SpecialActivationMutating: {
                auto &computer = *reinterpret_cast<dk2::MyComputerPlayer *>(self);
                aao::recon::Use use;
                use.specialActivation = true;
                aao::recon::activateSpecials(computer, use);
                return 0;
            }
            case Mode::PrisonerMoves:
            case Mode::PrisonerMovesMutating: {
                auto &computer = *reinterpret_cast<dk2::MyComputerPlayer *>(self);
                aao::recon::Use use;
                use.prisonerMoves = true;
                return uint32_t(uint8_t(aao::recon::movePrisoners(computer, arguments.actionsLeft, use)));
            }
            // Batch D4: the reconstruction, through its dispatcher.
            case Mode::WoundedRetreat:
            case Mode::WoundedRetreatMutating: {
                auto &computer = *reinterpret_cast<dk2::MyComputerPlayer *>(self);
                aao::recon::Use use;
                use.woundedRetreat = true;
                return uint32_t(uint8_t(aao::recon::retreatWounded(computer, char(arguments.a), use)));
            }
            // Batch O1: the reconstructions, through their dispatchers.
            case Mode::AttackFront:
            case Mode::AttackFrontMutating: {
                auto &computer = *reinterpret_cast<dk2::MyComputerPlayer *>(self);
                aao::recon::Use use;
                use.attackFront = true;
                return uint32_t(aao::recon::findAttackFront(computer, use));
            }
            case Mode::CallToArmsRemoval:
            case Mode::CallToArmsRemovalMutating: {
                auto &computer = *reinterpret_cast<dk2::MyComputerPlayer *>(self);
                aao::recon::Use use;
                use.callToArmsRemoval = true;
                return uint32_t(aao::recon::testCallToArmsRemoval(computer, use));
            }
            case Mode::AttackManagement:
            case Mode::AttackManagementMutating:
            case Mode::AttackManagementNativeCallees:
            case Mode::AttackManagementStubbedCallees: {
                // With the native callees (and with their stubs) the dispatchers reach the original entries.
                auto &computer = *reinterpret_cast<dk2::MyComputerPlayer *>(self);
                aao::recon::Use use;
                use.attackManagement = true;
                use.attackFront = use.callToArmsRemoval =
                    mode == Mode::AttackManagement || mode == Mode::AttackManagementMutating;
                return uint32_t(uint8_t(aao::recon::manageAttack(computer, char(arguments.a), use)));
            }
            // Batch O2: the helpers and the planner through their dispatchers, the two engine leaves' mirrors.
            case Mode::LocalStrength: {
                aao::recon::Use use;
                use.localStrength = true;
                return uint32_t(aao::recon::measureLocalStrength(reinterpret_cast<dk2::CPlayer *>(self),
                    int32_t(arguments.a), int32_t(arguments.b), int32_t(arguments.c), int32_t(arguments.d),
                    int32_t(arguments.e), use));
            }
            case Mode::FurthestRoom: {
                aao::recon::Use use;
                use.furthestRoom = true;
                return pointer(aao::recon::findFurthestRoom(*reinterpret_cast<dk2::MyComputerPlayer *>(self), use));
            }
            case Mode::TilePosition: {
                aao::recon::Use use;
                use.tilePosition = true;
                aao::recon::positionOfTile(*reinterpret_cast<dk2::Vec3i *>(self), arguments.a, arguments.b, use);
                return 0;
            }
            case Mode::LevelThreat: {
                aao::recon::Use use;
                use.levelThreat = true;
                return uint32_t(aao::recon::threatOfLevel(definition, arguments.a, use));
            }
            case Mode::ContractNearestRoom:
                return uint32_t(mirrorNearestRoom(player, reinterpret_cast<const dk2::Vec3i *>(uintptr_t(arguments.a)),
                    reinterpret_cast<dk2::CRoom **>(uintptr_t(arguments.b))));
            case Mode::ContractRandomRoom:
                return uint32_t(mirrorRandomRoom(player, reinterpret_cast<dk2::CRoom **>(uintptr_t(arguments.a))));
            case Mode::AttackPlanning:
            case Mode::AttackPlanningMutating: {
                auto &computer = *reinterpret_cast<dk2::MyComputerPlayer *>(self);
                return uint32_t(aao::recon::planAttack(computer, plannerUse(true, true)));
            }
            case Mode::AttackPlanningNativeCallees: {
                auto &computer = *reinterpret_cast<dk2::MyComputerPlayer *>(self);
                return uint32_t(aao::recon::planAttack(computer, plannerUse(false, false)));
            }
            case Mode::AttackPlanningStubbedHelpers: {
                // The helper entries off: the dispatchers reach the stubs at the original entries, as the original does.
                auto &computer = *reinterpret_cast<dk2::MyComputerPlayer *>(self);
                return uint32_t(aao::recon::planAttack(computer, plannerUse(false, true)));
            }
            case Mode::AttackPlanningTest17Policy: {
                // Rule 5: a Use with training level 8 and the memory of the AAO mechanisms. The planner passes
                // 004FAB10 the native policy but for the level grant, so it decides as the original; a record in the
                // memory (a policy branch reached) fails the case. The two settings of the level grant, and the hold of
                // participants in the researcher room, reach the callees on purpose (property planner_callees); here
                // the grant keeps its native level and the researcher room is the original.
                auto &computer = *reinterpret_cast<dk2::MyComputerPlayer *>(self);
                aao::recon::Use use = plannerUse(true, true);
                use.trainToLevel = 8;
                use.researcherRoom = false;
                use.trainingMoves = use.woundedRetreat = use.jobMoves = true;
                use.memory = plannerPolicyMemory();
                const size_t before = plannerPolicyRecords();
                uint32_t result = uint32_t(aao::recon::planAttack(computer, use));
                if (plannerPolicyRecords() != before) result ^= 0xDEAD0000u;
                return result;
            }
            // Batch DF1. The reconstructed 004FAC40 in the plain and the mutating phases; the original code (or, in the
            // stubbed phases, the stub at its entry) in the others.
            case Mode::ContractIsAlly: return uint32_t(mirrorAlly(player, uint16_t(arguments.a)));
            case Mode::PositionThreat:
            case Mode::PositionThreatNativeStrength:
            case Mode::PositionThreatMutating:
            case Mode::PositionThreatStubbedStrength:
            case Mode::RoomThreat:
            case Mode::RoomThreatNativeStrength:
            case Mode::RoomThreatMutating:
            case Mode::RoomThreatStubbedStrength: {
                auto &computer = *reinterpret_cast<dk2::MyComputerPlayer *>(self);
                auto *const message = reinterpret_cast<dk2::MyPlayerMessage *>(uintptr_t(arguments.a));
                aao::recon::Use use;
                use.positionThreat = use.roomThreat = true;
                use.localStrength = mode == Mode::PositionThreat || mode == Mode::PositionThreatMutating ||
                                    mode == Mode::RoomThreat || mode == Mode::RoomThreatMutating;
                return uint32_t(isPositionThreat(mode) ? aao::recon::readPositionThreat(computer, message, use)
                                                       : aao::recon::readRoomThreat(computer, message, use));
            }
            case Mode::MessagesThreatReaders:
            case Mode::MessagesNativeThreatReaders: {
                // The untag 004FA7C0, the room selection 004F93B0 and the disposal 004F9520 are stubs in these phases,
                // on both sides. The second phase leaves the readers native: the reconstructed handler reaches the
                // original 004F9B90 and 004FA000 (and they the original 004FAC40).
                auto &computer = *reinterpret_cast<dk2::MyComputerPlayer *>(self);
                aao::recon::Use use;
                use.messageHandling = true;
                use.positionThreat = use.roomThreat = use.localStrength = mode == Mode::MessagesThreatReaders;
                return uint32_t(reinterpret_cast<uintptr_t>(aao::recon::handleMessages(computer, use)));
            }
            // Batch DF2. The reconstructed 004FAC40 in the plain and the mutating phase; the original code (or, in the
            // stubbed phase, the stub at its entry) in the others.
            case Mode::ContractSpellData: return pointer(mirrorSpellData(self, uint8_t(arguments.a)));
            case Mode::ContractSpellWait: return uint32_t(mirrorSpellWait(player, arguments.a));
            case Mode::BattleStep:
            case Mode::BattleStepNativeStrength:
            case Mode::BattleStepMutating:
            case Mode::BattleStepStubbedStrength: {
                auto &computer = *reinterpret_cast<dk2::MyComputerPlayer *>(self);
                aao::recon::Use use;
                use.battleStep = true;
                use.localStrength = mode == Mode::BattleStep || mode == Mode::BattleStepMutating;
                return uint32_t(aao::recon::stepBattle(computer, int(arguments.a), use));
            }
            case Mode::AttackResponse:
            case Mode::AttackResponseMutating: {
                auto &computer = *reinterpret_cast<dk2::MyComputerPlayer *>(self);
                aao::recon::Use use;
                use.attackResponse = true;
                return uint8_t(aao::recon::respondToAttack(computer, char(arguments.a), use));
            }
            case Mode::MessagesWithDisposal: {
                // The untag 004FA7C0 and the room selection 004F93B0 are stubs by this phase (installed for the last
                // message phase of batch C3 and never removed): both sides reach the same stubs.
                auto &computer = *reinterpret_cast<dk2::MyComputerPlayer *>(self);
                aao::recon::Use use;
                use.messageHandling = use.angryCreatureDisposal = true;
                return uint32_t(reinterpret_cast<uintptr_t>(aao::recon::handleMessages(computer, use)));
            }
            default: break;
        }
        return runModelOriginal(mode, arguments);
    }

    uint32_t runModel(Mode mode, const Arguments &arguments, bool original) {
        modelPush();
        const uint32_t result = original ? runModelOriginal(mode, arguments) : runModelMirror(mode, arguments);
        modelPull();
        return result;
    }

    // The engine function a contract phase runs as original code, and the stub that stands for it in every other
    // phase (null: the function is reached through a virtual table only and has no hook).
    struct Contract { Mode mode; uint32_t address; void *stub; };
    std::vector<Contract> contracts;

    void installModel() {
        contracts = {
            {Mode::ContractHandHolds, vaHandHolds, codeAddress(&dk2::CPlayer::hasThingInHand)},
            {Mode::ContractHandItem, vaHandItem, codeAddress(&dk2::CPlayer::fun_4BCAB0)},
            {Mode::ContractStateInSet, vaStateInSet, codeAddress(&dk2::CCreature::fun_48F350)},
            {Mode::ContractStateGroup, vaStateGroup, codeAddress(&dk2::CState::fun_478050)},
            {Mode::ContractStateIdle, vaStateIdle, codeAddress(&dk2::CCreature::fun_485210)},
            {Mode::ContractJobClass, vaJobClass, codeAddress(&dk2::CState::sub_478A20)},
            {Mode::ContractPortalCapacity, vaPortalCapacity, codeAddress(&dk2::CPlayer::fun_4DC760)},
            {Mode::ContractCountedCreatures, vaCountedCreatures, codeAddress(&dk2::CPlayer::fun_4DCCE0)},
            {Mode::ContractHostile, vaHostile, codeAddress(&dk2::CPlayer::fun_4BF390)},
            {Mode::ContractSpellState, vaSpellState, codeAddress(&dk2::CPlayer::fun_4BAFA0)},
            {Mode::ContractHeartPosition, vaHeartPosition, codeAddress(&dk2::CPlayer::getDungeonHeartPosition)},
            {Mode::ContractGameTick, vaGameTick, codeAddress(&dk2::CWorld::getGameTick)},
            {Mode::ContractWorldSlot114, vaWorldSlot114, nullptr},
            {Mode::ContractElementAt, vaElementAt, nullptr},
            {Mode::ContractObjectSlot74, vaObjectSlot74, nullptr},
            {Mode::ContractHasNoHealth, vaHasNoHealth, nullptr},
            {Mode::ContractCanBePicked, vaCanBePicked, codeAddress(&dk2::CCreature::_belongsTo)},
            {Mode::ContractJobSlot, vaJobSlot, reinterpret_cast<void *>(&jobSlotStub)},
            {Mode::ContractThreatAtLevel, vaThreatAtLevel, reinterpret_cast<void *>(&threatAtLevelStub)},
            {Mode::ContractTileCentre, vaTileCentre, reinterpret_cast<void *>(&tileCentreStub)},
            {Mode::ContractFindRoomOfType, vaFindRoomOfType, codeAddress(&dk2::CPlayer::findRoomOfType)},
            // Batch O2: two engine leaves of the attack planner, and two of its helpers (functions under test since
            // this batch, their stubs kept for the phases of the earlier contracts and the stubbed-helpers phase).
            {Mode::ContractNearestRoom, 0x004C6010, reinterpret_cast<void *>(&nearestRoomStub)},
            {Mode::ContractRandomRoom, 0x004C63D0, codeAddress(&dk2::CPlayer::fun_4C63D0)},
            {Mode::ContractIsAlly, 0x004BF3D0, codeAddress(&dk2::CPlayer::isAlly)}, // batch DF1
            // Batch DF2: the spell data of world slot 0x110 (reached through the virtual table only) and the spell wait.
            {Mode::ContractSpellData, 0x0050DD60, nullptr},
            {Mode::ContractSpellWait, 0x004BE390, codeAddress(&dk2::CPlayer::sub_4BE390)},
            {Mode::TilePosition, vaTileCentre, reinterpret_cast<void *>(&tileCentreStub)},
            {Mode::LevelThreat, vaThreatAtLevel, reinterpret_cast<void *>(&threatAtLevelStub)},
            // Not contracts: 004F9520 is a callee of the message handler and hooked since batch C3 (its stub stays for
            // the message phases of C3); the phases of batch D3 that run it as original code take the hook away in the
            // same way.
            {Mode::AngryCreatureDisposal, 0x004F9520, codeAddress(&dk2::MyComputerPlayer::fun_4F9520)},
            {Mode::AngryCreatureDisposalMutating, 0x004F9520, codeAddress(&dk2::MyComputerPlayer::fun_4F9520)},
            {Mode::MessagesWithDisposal, 0x004F9520, codeAddress(&dk2::MyComputerPlayer::fun_4F9520)},
            // Nor is this one: the deposit scan 00501C10 is a stub for the last gold search phase (batch E1); the
            // phase with seams at equal distances runs the function itself.
            {Mode::DepositScanEqualSeams, vaDepositScan, reinterpret_cast<void *>(&depositScanStub)},
        };
        for (auto &slot : thingVtable) slot = reinterpret_cast<void *>(&thingUnexpected);
        for (auto &slot : objectVtable) slot = reinterpret_cast<void *>(&thingUnexpected);
        objectVtable[0x74 / 4] = reinterpret_cast<void *>(&objectSlot74Stub);
        // The engine's globals the model's functions read in place: the three world pointers and the pointer to the
        // level tables. They are set once and stay; the earlier batches' functions read none of them.
        for (const uint32_t address : {uint32_t(vaWorldPointerA), uint32_t(vaWorldPointerB), uint32_t(vaWorldPointerC)})
            *at<uint8_t *>(address) = arena.world;
        *at<uint8_t *>(vaLevelTablesPointer) = at<uint8_t>(vaLevelTables);
        // The original static initialisers of the job table and of the creature state table.
        reinterpret_cast<void(__cdecl *)()>(at<void>(vaJobTableInit))();
        reinterpret_cast<void(__cdecl *)()>(at<void>(vaStateTableInit))();
        for (uint32_t state = 0; state < modelStates; ++state) {
            const uint8_t *const entry = at<uint8_t>(vaStateEntries + state * 25);
            if (entry[0x17] == 2) statePools[0].push_back(uint16_t(state));
            if (entry[0x17] == 0xF) statePools[1].push_back(uint16_t(state));
            if (entry[0x17] == 0x16) statePools[2].push_back(uint16_t(state));
            if (entry[0x16] == 7) statePools[3].push_back(uint16_t(state));
        }
    }

    // (The list also names the phases that run a function whose stub is installed by then: the phases of 004F9520 and
    // the second deposit scan phase.)
    const Contract *contractOf(Mode mode) {
        for (const auto &contract : contracts)
            if (contract.mode == mode) return &contract;
        return nullptr;
    }

#endif

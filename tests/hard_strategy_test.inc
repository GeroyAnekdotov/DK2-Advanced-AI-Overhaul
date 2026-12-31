// Created and maintained by GeroyAnekdotov.
// Copyright (c) 2026 GeroyAnekdotov.
// The properties of [hard_strategy] (src/hard_strategy.inc), included by native_ai_equivalence.cpp.
//
// hard_rooms plays whole openings on the model of the engine's rooms that elite_recruitment uses (EliteEngine): Imps dig what
// is marked and claim what is open, gold comes in, the Portal sends an elite creature when the ORIGINAL matcher 004DD130 finds
// its pattern, and things go wrong. Checked on every tick: what is ordered is paid and costs one action each, only the odd tiles
// of a pattern whose creature came or was given up are ever sold, the task slot is not touched, the rooms are begun in their
// order, a pattern is completed only while its creature can come, and growth leaves the gold that is held back. At the end no
// room that could be built is missing: nothing has come to a standstill.

    uint64_t hardRoomsSeen[37] = {}, hardRoomsWorst = 0, hardRoomsTime = 0, hardRoomsSteps = 0;
    enum HardSeen : unsigned { HardAllStand, HardPattern, HardElite, HardCorners, HardRing, HardRingJoined, HardTemple, HardLairGrew,
        HardUnavailable, HardNoSpace, HardNobodyCame, HardPortalLost, HardDrought, HardEnemy, HardTileLost, HardOff, HardCaptives,
        HardLazy, HardOnGold, HardSecondary, HardPitGrew, HardHatcheryGrew, HardHeld, HardStalled, HardMarkedGold, HardSmaller, HardLast,
        HardParallel, HardTreasury, HardOrdinary, HardHeldUp, HardRingWhole, HardPatternFirst,
        HardPatternLate, HardWayForgotten, HardEnemyShutOut, HardLibraryPattern };

    void hardRoomsProperty(PolicyProperty &property, Rng &rng) {
        if (property.cases >= 240) return; // a scene is a whole opening of some thousand ticks
        Arguments arguments;
        prepare(Mode::TrainingMoves, rng, arguments);
        quietStubs();
        t24Field(rng);
        sceneAlliances(false);
        arena.script.sceneWorld = 1;
        auto &keeper = *reinterpret_cast<dk2::MyComputerPlayer *>(arena.computer);
        const auto own = ownCreatures();
        if (own.size() < 4) return;
        const unsigned fate = rng.below(20); // 0 to 2: nothing goes wrong
        static const uint16_t prices[17] = {0, 200, 300, 0, 300, 0, 600, 500, 0, 1000, 600, 750, 1500, 3000, 2000, 750, 750};
        for (int type = 1; type < 17; ++type) {
            put<uint16_t>(arena.roomData[type], 0x43F, prices[type]);
            arena.roomData[type][0x43D] |= 0x80;
            arena.script.availability[type] = 3;
        }
        arena.script.availability[8] = arena.script.availability[0x11] = 3;
        static const uint8_t primary[] = {6, 2, 1, 16, 13, 4};
        uint8_t missing = 0;
        if (fate == 3) {
            missing = primary[rng.below(6)];
            arena.script.availability[missing] = rng.chance(50) ? 1 : 0;
            if (missing == 16 && rng.chance(50)) arena.script.availability[7] = 0;
        }
        put<uint16_t>(arena.neutral, 0x36, 0);
        put<uint16_t>(arena.enemy, 0x36, 0);
        put<uint16_t>(arena.player, 0x132, 0);

        // The ground: earth with rock, water and gold in it; the Heart with a row of own floor round it; perhaps a Portal.
        for (int y = 0; y < mapHeight; ++y)
            for (int x = 0; x < mapWidth; ++x) sceneTile(x, y, x < 1 || y < 1 || x > 30 || y > 30 ? 2 : 1, neutralId);
        const bool narrow = fate == 4 || fate > 13;
        const int heartX = 12 + int(rng.below(8)), heartY = 12 + int(rng.below(8));
        for (unsigned i = narrow ? 25 + rng.below(30) : rng.below(7); i; --i) {
            const int w = 1 + int(rng.below(narrow ? 5 : 3)), h = 1 + int(rng.below(narrow ? 5 : 3));
            const int x0 = 1 + int(rng.below(29)), y0 = 1 + int(rng.below(29));
            const uint8_t kind = rng.chance(70) ? 2 : rng.chance(50) ? 3 : 4;
            for (int y = y0; y < y0 + h && y < 31; ++y)
                for (int x = x0; x < x0 + w && x < 31; ++x) sceneTile(x, y, kind, neutralId);
        }
        if (fate >= 16) { // a small piece of ground between rock: not every room finds its place
            const int x0 = heartX - 4 - int(rng.below(5)), y0 = heartY - 8 - int(rng.below(3)), x1 = heartX + 4 + int(rng.below(5)),
                y1 = heartY + 4 + int(rng.below(5));
            for (int y = 1; y < 31; ++y)
                for (int x = 1; x < 31; ++x)
                    if (x < x0 || y < y0 || x > x1 || y > y1) sceneTile(x, y, 2, neutralId);
        }
        const bool golden = fate == 13 || (fate < 16 && rng.chance(40));
        for (unsigned i = golden ? 3 + rng.below(4) : fate < 16 ? rng.below(2) : 0u; i; --i) {
            const int x0 = 2 + int(rng.below(25)), y0 = 2 + int(rng.below(25)), w = 2 + int(rng.below(4)), h = 2 + int(rng.below(4));
            for (int y = y0; y < y0 + h; ++y)
                for (int x = x0; x < x0 + w; ++x) sceneTile(x, y, 6, neutralId);
        }
        put<uint16_t>(arena.terrain[6], 0x185, 1000);
        arena.terrain[1][0x1CB] |= 1;
        arena.terrain[0][0x1CB] |= 1;
        arena.terrain[6][0x1CB] |= 1;
        eliteScene = EliteEngine{};
        EliteEngine &engine = eliteScene;
        engine.rng = &rng;
        const auto block = [&](uint8_t type, int x, int y, int w, int h) {
            for (int ty = y; ty < y + h; ++ty)
                for (int tx = x; tx < x + w; ++tx) {
                    sceneTile(tx, ty, 0, ownId);
                    if (type) engine.set(tx, ty, type);
                }
        };
        block(0, heartX - 2, heartY - 2, 5, 5);
        block(5, heartX - 1, heartY - 1, 3, 3);
        engine.stamp[heartY][heartX] = 0; // the first tile names the room's centre in this model
        const bool gate = rng.chance(90);
        if (gate) {
            block(0, heartX, heartY - 5, 1, 4);
            block(3, heartX - 1, heartY - 7, 3, 3);
        }
        const bool workshop = rng.chance(40); // a room of no stage that stands already: it brings Bile Demons
        if (workshop) {
            block(0, heartX + 3, heartY, 2, 1);
            block(10, heartX + 5, heartY - 1, 3, 3);
        }
        for (int y = 0; y < mapHeight; ++y)
            for (int x = 0; x < mapWidth; ++x) put<uint16_t>(element(x, y), 2, 0);
        put<uint16_t>(arena.player, 0xB43, uint16_t(heartX));
        put<uint16_t>(arena.player, 0xB45, uint16_t(heartY));
        std::memcpy(engine.initial, engine.type, sizeof(engine.type));
        engine.x1 = engine.y1 = 31;

        // The creatures: Imps, then a Warlock, a Black Knight and others, some of them captives without a bed.
        for (int i = 0; i < modelDefinitions; ++i) {
            uint8_t *const definition = arena.definitions[i];
            put<uint32_t>(definition, 0x686, (get<uint32_t>(definition, 0x686) & ~0x8000001u) |
                (i == modelDefinitions - 1 ? 0x8000000u : i == 0 ? model::definitionWorker : 0u));
            definition[0x770] = i == modelDefinitions - 1 ? uint8_t(34) : uint8_t(100 + i);
            definition[0x771] = uint8_t(i != 0);
        }
        const unsigned imps = 2 + rng.below(uint32_t(std::min<size_t>(own.size() - 2, 7)));
        const unsigned captives = fate == 11 ? std::min<unsigned>(2 + rng.below(3), unsigned(own.size()) - imps) : 0;
        for (size_t i = 0; i < own.size(); ++i) {
            put<uint8_t *>(own[i], 0x370, arena.definitions[i < imps ? 0 : 1]);
            own[i][0x36F] = i < imps ? 1 : i % 2 ? 5 : 22;
            put<int32_t>(own[i], 0x40, 100);
            put<uint16_t>(own[i], 0x3B7, i < imps ? uint16_t(0) : uint16_t(0x200));
            put<uint16_t>(own[i], 0x3CB, 0);
            put<uint32_t>(own[i], 0x470, rng.chance(30) ? 100 * rng.below(10) : 0);
            own[i][0x403] = uint8_t(1 + rng.below(5));
            if (i >= imps && i < imps + captives) {
                put<uint16_t>(own[i], 0x3CB, enemyId);
                put<uint16_t>(own[i], 0x3B7, 0);
            }
        }
        for (auto &creature : arena.creatures)
            if (get<uint16_t>(creature, 4) && get<uint16_t>(creature, 0x28) != ownId) moveToTile(creature, 0, 0);
        const bool shutOut = rng.chance(50);
        bool enemyWalks = false;
        uint8_t *enemy = nullptr;
        for (dk2::CCreature *creature = model::firstCreature(*reinterpret_cast<dk2::CPlayer *>(arena.enemy)); creature && !enemy;
             creature = model::nextOwned(*creature))
            enemy = reinterpret_cast<uint8_t *>(creature);
        if (enemy) {
            put<uint8_t *>(enemy, 0x370, arena.definitions[1]);
            put<uint16_t>(enemy, 0x3CB, 0);
            put<int32_t>(enemy, 0x40, 100);
            put<uint32_t>(enemy, 0x3E6, get<uint32_t>(enemy, 0x3E6) & ~uint32_t(model::flagNeverPicked));
        }
        // The level's pool: every type but, now and then, the Black Knight.
        static uint8_t pool[13 * 5];
        for (int i = 0; i < 13; ++i) {
            pool[i * 5] = uint8_t(i < 10 ? 3 + i : 12 + i);
            put<int32_t>(pool, i * 5 + 1, pool[i * 5] == 22 && rng.chance(30) ? 0 : 20);
        }
        put<int32_t>(arena.player, 0x1109 + 4, 1);
        put<int32_t>(arena.player, 0x1109 + 0xC, 13);
        put<uint32_t>(arena.player, 0x1109 + 0x10, uint32_t(reinterpret_cast<uintptr_t>(pool)));

        uint8_t *const levelTables = reinterpret_cast<uint8_t *>(dk2::g_pObj6F2550);
        const uint32_t kept[4] = {get<uint32_t>(levelTables, 0), get<uint32_t>(levelTables, 0x40), get<uint32_t>(levelTables, 0x54),
                                  get<uint32_t>(levelTables, 0x58)};
        put<uint32_t>(levelTables, 0, 25);
        put<uint32_t>(levelTables, 0x40, 4);
        put<uint32_t>(levelTables, 0x54, 3000);
        put<uint32_t>(levelTables, 0x58, 1000);
        uint32_t tick = 100 + rng.below(1000);
        engine.portalStamp = tick;
        engine.portalCount = rng.below(4);
        for (int i = 0; i < 47; ++i) put<uint32_t>(arena.player, 0xFCE + 4 * i, 0);
        put<int32_t>(arena.world, 0x26, 100);
        put<uint32_t>(arena.clock, 4, tick);
        const uint8_t *const roomIds = at<uint8_t>(vaSceneObjects + uint32_t(roomIdBase) * 4);
        std::vector<uint8_t> roomsBefore(roomIds, roomIds + 4 * roomSlots);
        std::set<uint32_t> tasks;
        const auto finish = [&] {
            eliteEngine = nullptr;
            digTasksForTest = nullptr;
            sellTilesForTest = false;
            put<uint32_t>(levelTables, 0, kept[0]);
            put<uint32_t>(levelTables, 0x40, kept[1]);
            put<uint32_t>(levelTables, 0x54, kept[2]);
            put<uint32_t>(levelTables, 0x58, kept[3]);
            std::memcpy(at<uint8_t>(vaSceneObjects + uint32_t(roomIdBase) * 4), roomsBefore.data(), roomsBefore.size());
            boundsLimit = 3000;
            testMemory.reset();
            testMemory.developmentMemory = {};
            testMemory.routeMemory = {};
            testMemory.armyMemory = {};
            testMemory.branchEvents.clear();
            *at<uint16_t>(vaGoodPlayerId) = 0;
        };
        engine.lairUsed = rng.chance(50) ? rng.below(24) : 0;
        if (!engine.rebuild()) {
            finish();
            return;
        }

        aao::recon::Use use = reconstructedUse();
        use.memory = &testMemory;
        use.scheduler = use.heartCentred = use.validatePlots = use.routePlanner = true;
        use.roomPlanning = use.roomSelection = true;
        use.freeRoomTiles = false;
        use.openHeartRing = true;
        use.extendedConnectionTiles = 12;
        use.farConnectionTiles = 40;
        use.upkeepSafeTiles = shutOut ? 8 : 3;
        use.elite = true;
        use.elitePriority[34 - 32] = 1;
        use.elitePriority[43 - 32] = 2;
        use.eliteWaitLimitTicks = fate == 5 ? 400 : 1500;
        auto &hard = use.hard;
        hard.rooms = fate != 10;
        hard.eliteLayouts = rng.chance(85);
        hard.treasuryOnGold = rng.chance(70);
        hard.growByNeed = rng.chance(80);
        for (const uint8_t type : primary) hard.primary[hard.primaryCount++] = type;
        hard.parallelRooms = 1 + rng.below(4);
        hard.tilesPerTick = 1 + rng.below(3);
        hard.lairSpareBeds = rng.below(6);
        hard.lairMaximum = 30;
        hard.libraryTiles = 25;
        hard.combatPitTiles = rng.chance(50) ? 49 : 25;
        hard.templeTiles = rng.chance(70) ? 25 : 9;
        static const uint8_t targetRooms[] = {13, 6, 16};
        const uint8_t firstTarget = targetRooms[rng.below(3)]; // the named one, then the others as usual
        if (rng.chance(50)) hard.targets[hard.targetCount++] = firstTarget;
        std::vector<uint8_t> targetOrder(hard.targets, hard.targets + hard.targetCount);
        for (const uint8_t type : targetRooms)
            if (std::find(targetOrder.begin(), targetOrder.end(), type) == targetOrder.end()) targetOrder.push_back(type);
        hard.layoutsAfter = rng.below(4);
        hard.recruitPlaces = rng.below(12);
        hard.secondaryFighters = rng.below(4);
        hard.secondaryLevel = 1;
        hard.secondaryWaitTicks = 200 + rng.below(1500);
        hard.reserve = rng.chance(60) && fate != 7;
        if (fate == 7) hard.parallelRooms = 3 + rng.below(2); // rooms of several prices at once
        for (const uint8_t type : primary) use.roomTargetArea[type] = 9;
        use.roomTargetArea[6] = 25;
        use.roomTargetArea[2] = 16;
        use.roomTargetArea[16] = 25;
        const auto firstSize = [&](uint8_t type) { return unsigned(use.roomTargetArea[type]); };
        const int32_t income = 25 + int32_t(rng.below(60)); // gold per step: enough for every first room in the end
        put<int32_t>(arena.player, 0x7E, 3000 + int32_t(rng.below(12000)));
        sceneKeeper(0, 0, heartX, heartY, heartX, heartY);
        keeper.currentRoomToBuild = 0;
        keeper.nextRoomToBuild = 3;
        for (int i = 0; i < 16; ++i) arena.computer[0x4C6 + i] = 0;
        testMemory.reset();
        testMemory.developmentMemory = {};
        testMemory.armyMemory = {};
        testMemory.routeMemory = {};
        testMemory.held = {};
        testMemory.branchEvents.clear();
        boundsLimit = 0xFFFFFFFFu;
        eliteEngine = &engine;
        sellTilesForTest = true;
        digTasksForTest = &tasks;
        auto &state = testMemory.developmentMemory.hard;
        if (rng.chance(50)) { // a way to infinite gold is known
            state.reserve.wayKnown = true;
            state.reserve.way = 500 * rng.below(9);
        }
        // The check of the objectives judges that way again and again; in one scene in four it has stopped (the seam is gone),
        // and the gold kept for it is free 2400 ticks later.
        const bool wayJudged = property.cases % 4 != 0, wayKept = state.reserve.wayKnown;
        ++property.cases;

        const auto tilesOf = [&](uint8_t type) {
            unsigned count = 0;
            for (int y = 0; y < mapHeight; ++y)
                for (int x = 0; x < mapWidth; ++x) count += engine.type[y][x] == type;
            return count;
        };
        const auto inLayout = [&](int x, int y, bool open, unsigned id = 0) { // in the window of a pattern, awaited (`open`) or not
            for (const auto &layout : state.layouts)
                if (layout.elite && (!id || layout.elite == id) && layout.w && x >= layout.x && y >= layout.y && x < layout.x + layout.w && y < layout.y + layout.h &&
                    (open ? !layout.came && !layout.missing : layout.came || layout.missing))
                    return true;
            return false;
        };
        const auto inHand = [&](uint8_t type) { // a tile of it lies in a pattern: it does not grow there
            for (int y = 0; y < mapHeight; ++y)
                for (int x = 0; x < mapWidth; ++x)
                    if (engine.type[y][x] == type && (inLayout(x, y, true) || inLayout(x, y, false))) return true;
            return false;
        };
        bool stood = false, came = false, portalLost = false, tileLost = false, closed = false, ringSeen = false;
        uint32_t dry = 0;
        const uint32_t start = tick, troubles = 300 + rng.below(900);
        const unsigned speed = 2 + rng.below(3);
        unsigned lairFirst = 0, enemyThere = 0;
        uint32_t cheapSince = 0, holedSince = 0;
        for (unsigned step = 0; step < 4200; ++step) {
            trace.clear();
            tick += 1 + rng.below(speed);
            put<uint32_t>(arena.clock, 4, tick);
            const uint32_t age = tick - start;
            if (wayJudged) state.reserve.wayTick = tick;
            else if (wayKept && hard.reserve && age > 2700 && state.reserve.wayKnown && state.reserve.known && tick - state.reserve.tick < 100) {
                policyViolation(property, property.cases, "the gold for a way nobody judges any more is still kept");
                state.reserve.wayKnown = false;
            }
            hardRoomsSeen[HardWayForgotten] += !wayJudged && wayKept && hard.reserve && age > 2700 && !state.reserve.wayKnown;
            // The Imps.
            const bool lazy = fate == 12 && age > troubles && age < troubles + 2500;
            if (!lazy && !tasks.empty())
                for (unsigned i = 0; i < imps; ++i) {
                    if (!rng.chance(35) || tasks.empty()) continue;
                    auto which = tasks.begin();
                    std::advance(which, rng.below(uint32_t(tasks.size())));
                    const int x = int(*which & 0xFFFF), y = int(*which >> 16);
                    static constexpr int sides[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
                    bool reached = false;
                    for (const auto &side : sides)
                        reached |= !(sceneFlags(x + side[0], y + side[1]) & 0x181);
                    if (!reached) continue;
                    if (element(x, y)[0xA] == 6) put<int32_t>(arena.player, 0x7E, get<int32_t>(arena.player, 0x7E) + (dry ? 0 : 1000));
                    sceneTile(x, y, 0, neutralId);
                    tasks.erase(which);
                }
            if (!lazy)
                for (unsigned i = 0; i < imps * 12; ++i) {
                    const int x = 1 + int(rng.below(30)), y = 1 + int(rng.below(30));
                    if (sceneFlags(x, y) || sceneOwner(x, y) != neutralId) continue;
                    if (sceneOwner(x + 1, y) == ownId || sceneOwner(x - 1, y) == ownId || sceneOwner(x, y + 1) == ownId || sceneOwner(x, y - 1) == ownId)
                        put<uint16_t>(element(x, y), 8, ownId);
                }
            // What goes wrong.
            if (fate == 7 && age > troubles / 3 && age < troubles / 3 + 2400) dry = 1; else dry = 0;
            if (dry) put<int32_t>(arena.player, 0x7E, std::min<int32_t>(get<int32_t>(arena.player, 0x7E), 250));
            else put<int32_t>(arena.player, 0x7E, std::min<int32_t>(get<int32_t>(arena.player, 0x7E) + income, 60000));
            if (enemy && fate == 8) {
                const bool there = age > troubles && age < troubles + 800;
                int x = heartX, y = heartY;
                if (shutOut) // near the Heart, but inside solid ground
                    for (int dy = -7; dy <= 7 && x == heartX; ++dy)
                        for (int dx = -7; dx <= 7 && x == heartX; ++dx)
                            if (dx * dx + dy * dy > 12 && dx && dx * dx + dy * dy <= 60 && inMap(heartX + dx, heartY + dy) && (sceneFlags(heartX + dx, heartY + dy) & 1))
                                x = heartX + dx, y = heartY + dy;
                const bool behind = x != heartX;
                moveToTile(enemy, there ? x : 0, there ? y : 0);
                enemyThere = there && !behind ? enemyThere + 1 : 0;
                hardRoomsSeen[HardEnemyShutOut] += there && behind;
                enemyWalks = enemyWalks || (there && !behind);
            }
            if (fate == 6 && gate && !portalLost && age > troubles) {
                for (int y = heartY - 7; y < heartY - 4; ++y)
                    for (int x = heartX - 1; x < heartX + 2; ++x) engine.set(x, y, 0), engine.initial[y][x] = 0;
                engine.rebuild();
                portalLost = true;
                ++hardRoomsSeen[HardPortalLost];
            }
            if (fate == 9 && !tileLost && age > troubles)
                for (const auto &work : state.works) {
                    if (work.kind == 0 || tileLost) continue;
                    const int x = work.x + int(rng.below(work.w)), y = work.y + int(rng.below(work.h));
                    if (engine.type[y][x]) engine.set(x, y, 0), engine.rebuild();
                    sceneTile(x, y, rng.chance(50) ? 2 : 0, enemyId);
                    if (element(x, y)[0xA] == 2) put<uint16_t>(element(x, y), 8, neutralId);
                    tasks.erase(uint32_t(y) << 16 | uint32_t(x));
                    tileLost = true;
                    ++hardRoomsSeen[HardTileLost];
                }

            // The step.
            sceneKeeper(0, 0, heartX, heartY, heartX, heartY);
            const char budget = char(1 + rng.below(4));
            const unsigned ordersBefore = engine.orders, builtBefore = engine.built;
            const auto tasksBefore = tasks;
            uint8_t slot[0x9C];
            std::memcpy(slot, arena.computer, sizeof(slot));
            static uint8_t typesBefore[mapHeight][mapWidth];
            std::memcpy(typesBefore, engine.type, sizeof(typesBefore));
            const auto worksBefore = testMemory.developmentMemory.hard;
            const int32_t goldBefore = get<int32_t>(arena.player, 0x7E);
            const int bedsBefore = engine.freeBeds();
            LARGE_INTEGER from, to;
            QueryPerformanceCounter(&from);
            const char left = aao::recon::buildBesideSlot(keeper, budget, use);
            QueryPerformanceCounter(&to);
            hardRoomsTime += uint64_t(to.QuadPart - from.QuadPart);
            hardRoomsWorst = std::max<uint64_t>(hardRoomsWorst, uint64_t(to.QuadPart - from.QuadPart));
            ++hardRoomsSteps;
            if (unsigned(budget - left) != engine.orders - ordersBefore)
                policyViolation(property, property.cases, "an order did not cost one action");
            if (engine.orders - ordersBefore > hard.tilesPerTick)
                policyViolation(property, property.cases, "more tiles were turned in a tick than allowed");
            if (std::memcmp(slot, arena.computer, sizeof(slot)) != 0)
                policyViolation(property, property.cases, "the task slot was touched");
            if (engine.free) {
                policyViolation(property, property.cases, "a tile was built that was not paid");
                break;
            }
            if (engine.forbidden) policyViolation(property, property.cases, "a tile that must stay was sold");
            for (int y = 0; y < mapHeight; ++y)
                for (int x = 0; x < mapWidth; ++x) {
                    const uint8_t was = typesBefore[y][x], is = engine.type[y][x];
                    if (was == is) continue;
                    if (was && !((was == 2 || was == 7) && inLayout(x, y, false))) {
                        policyViolation(property, property.cases, "a tile that is no odd part of a finished pattern was sold");
                        if (std::getenv("AAO_RECON_TRACE_PROPERTIES")) {
                            std::fprintf(stderr, "sold %u at %d,%d now %u fate %u age %u\n", was, x, y, is, fate, age);
                            for (const auto &layout : state.layouts)
                                std::fprintf(stderr, "  layout %u at %u,%u %ux%u built %d came %d missing %d\n", layout.elite, layout.x, layout.y,
                                    layout.w, layout.h, layout.built, layout.came, layout.missing);
                        }
                    }
                    if (!is) continue;
                    // The room under way the tile is of: a growth leaves the gold that is held back.
                    for (const auto &work : worksBefore.works) {
                        if (!work.kind || x < work.x || y < work.y || x >= work.x + work.w || y >= work.y + work.h) continue;
                        if (work.want[(y - work.y) * work.w + x - work.x] != is)
                            policyViolation(property, property.cases, "another room was built than the one under way");
                        const uint32_t held = std::min(worksBefore.reserve.held, state.reserve.held); // it may be judged afresh
                        if (work.order >= 0xFE && hard.reserve && engine.orders - ordersBefore == 1 && !(is == 2 && bedsBefore <= 0) &&
                            goldBefore + int32_t(prices[was]) / 2 - int32_t(prices[is]) < int32_t(held)) { // `was` was sold first
                            policyViolation(property, property.cases, "a growth took the gold that is held back");
                            if (std::getenv("AAO_RECON_TRACE_PROPERTIES"))
                                std::fprintf(stderr, "growth %u was %u order %u held %u then %u gold %d beds %d owed %u orders %u\n", is, was, work.order,
                                    worksBefore.reserve.held, state.reserve.held, goldBefore, bedsBefore, state.reserve.owed, engine.orders - ordersBefore);
                            if (std::getenv("AAO_RECON_TRACE_PROPERTIES"))
                                for (const auto &other : worksBefore.works)
                                    std::fprintf(stderr, "  work kind %u type %u order %u at %u,%u %ux%u elite %u tile %d,%d\n", other.kind, other.type,
                                        other.order, other.x, other.y, other.w, other.h, other.elite, x, y);
                        }
                        hardRoomsSeen[HardHeld] += work.order >= 0xFE && worksBefore.reserve.held != 0;
                    }
                }
            for (const uint32_t task : tasks) {
                if (tasksBefore.count(task)) continue;
                const int x = int(task & 0xFFFF), y = int(task >> 16);
                if (x < 1 || y < 1 || x > 30 || y > 30 || (sceneFlags(x, y) & 0xB) != 9)
                    policyViolation(property, property.cases, "a tile was marked that cannot be dug");
            }
            // The rooms begun: the order, and how many at a time.
            unsigned active = 0;
            for (unsigned i = 0; i < std::size(state.works); ++i) {
                const auto &work = state.works[i];
                active += work.kind != 0 && !work.lastTile;
                if (work.kind && work.lastTile && tick - work.lastTick > use.eliteWaitLimitTicks + 20)
                    policyViolation(property, property.cases, "a pattern waits for ever for its last tile");
                if (!work.kind || work.startTick != tick) continue;
                if (enemyThere && work.kind != 3 && work.type != 2)
                    policyViolation(property, property.cases, "a room was begun with an enemy at the Heart");
                for (const auto &layout : state.layouts)
                    if (work.kind == 2 && layout.elite && layout.built && !layout.came && !layout.missing && work.x < layout.x + layout.w &&
                        work.y < layout.y + layout.h && layout.x < work.x + work.w && layout.y < work.y + work.h)
                        policyViolation(property, property.cases, "a pattern was built on while its creature is awaited");
                if (work.kind == 3 && work.order == 0xFF) { // a pattern round a standing room, after so many targets
                    for (unsigned j = 0; j < hard.layoutsAfter && j < targetOrder.size(); ++j) {
                        const uint8_t type = targetOrder[j];
                        const unsigned goal = type == 13 ? hard.templeTiles : type == 6 ? hard.libraryTiles : hard.combatPitTiles;
                        bool under = false;
                        for (const auto &other : worksBefore.works) under |= other.kind && other.type == type;
                        if (!under && tilesOf(type) && tilesOf(type) < goal && !state.ground[type].failed && !inHand(type))
                            policyViolation(property, property.cases, "a pattern was begun before a room had its target");
                    }
                    hardRoomsSeen[HardPatternFirst] += hard.layoutsAfter == 0;
                    hardRoomsSeen[HardPatternLate] += hard.layoutsAfter >= 2;
                }
                if (work.kind == 1 || (work.kind == 3 && work.order != 0xFF)) {
                    for (unsigned j = 0; j < work.order; ++j) {
                        const uint8_t earlier = primary[j];
                        bool under = false;
                        for (const auto &other : state.works) under |= other.kind && other.type == earlier;
                        if ((work.type != 2 || !tilesOf(2)) && !under && !tilesOf(earlier) && arena.script.availability[earlier] == 3 &&
                            !state.ground[earlier].failed)
                            policyViolation(property, property.cases, "a room was begun before an earlier one of the order");
                    }
                    if (work.kind == 1 && work.w * work.h < firstSize(work.type) && work.type != 2) ++hardRoomsSeen[HardSmaller];
                    if (work.type == 6 && work.kind == 1 && hard.eliteLayouts) ++hardRoomsSeen[HardOrdinary];
                    // The first Library, begun in the pattern of its elite creature at its place in the order.
                    hardRoomsSeen[HardLibraryPattern] += work.type == 6 && work.kind == 3 && !tilesOf(6);
                    if (work.type == 1 && work.kind == 1) {
                        unsigned gold = 0;
                        for (int y = work.y; y < work.y + work.h; ++y)
                            for (int x = work.x; x < work.x + work.w; ++x) gold += element(x, y)[0xA] == 6;
                        hardRoomsSeen[HardOnGold] += gold >= 3;
                    }
                }
                if (arena.script.availability[work.type] != 3)
                    policyViolation(property, property.cases, "a room the keeper may not build was begun");
                if (work.kind == 2) {
                    hardRoomsSeen[HardLairGrew] += work.type == 2 && tilesOf(2) >= 9;
                    hardRoomsSeen[HardPitGrew] += work.type == 16 && work.order == 0xFF;
                    hardRoomsSeen[HardTemple] += work.type == 13 && work.order == 0xFF;
                    hardRoomsSeen[HardHatcheryGrew] += work.type == 4;
                    // The Treasury that grows, the one inside the growth's rectangle, has its first size already: it grows only
                    // because it is full ([hard_strategy.rooms] full_percent). One below its first size grows to that size.
                    if (work.type == 1) {
                        unsigned its = 0;
                        for (int y = work.y; y < work.y + work.h; ++y)
                            for (int x = work.x; x < work.x + work.w; ++x) its += inMap(x, y) && engine.type[y][x] == 1;
                        hardRoomsSeen[HardTreasury] += its >= firstSize(1);
                    }
                    hardRoomsSeen[HardCorners] += work.type == 6 && came;
                    // The ring of a pattern whose creature has come goes into the Combat Pit whole.
                    for (const auto &layout : state.layouts) {
                        if (work.type != 16 || layout.elite != 43 || !layout.came || work.w * work.h < layout.w * layout.h) continue;
                        bool whole = true;
                        unsigned left = 0;
                        for (int y = layout.y; y < layout.y + layout.h; ++y)
                            for (int x = layout.x; x < layout.x + layout.w; ++x) {
                                whole = whole && (engine.type[y][x] == 7 || engine.type[y][x] == 16);
                                left += engine.type[y][x] == 7 &&
                                    !(x >= work.x && y >= work.y && x < work.x + work.w && y < work.y + work.h);
                            }
                        hardRoomsSeen[HardRingWhole] += whole;
                        if (whole && left) policyViolation(property, property.cases, "the ring was left beside the Combat Pit");
                    }
                    if (work.type == 16)
                        for (int y = work.y; y < work.y + work.h; ++y)
                            for (int x = work.x; x < work.x + work.w; ++x)
                                if (engine.type[y][x] == 7 && work.want[(y - work.y) * work.w + x - work.x] == 16) {
                                    ++hardRoomsSeen[HardRingJoined];
                                    y = 99;
                                    break;
                                }
                }
            }
            if (active > std::max(1u, hard.parallelRooms) + 1) // the Lair may be one more
                policyViolation(property, property.cases, "too many rooms are under way");
            hardRoomsSeen[HardParallel] += active > 1;

            // The patterns, judged by the machine code.
            for (const unsigned id : {34u, 43u}) {
                if (!engine.matches(id)) continue;
                if (id == 34) hardRoomsSeen[HardPattern] += !stood, stood = true;
                else hardRoomsSeen[HardRing] += !ringSeen, ringSeen = true;
                if (engine.built != builtBefore && !get<uint32_t>(arena.player, 0xFCE + 4 * id)) {
                    bool completes = false; // a tile of this step lies in the pattern
                    for (int y = 0; y < mapHeight; ++y)
                        for (int x = 0; x < mapWidth; ++x)
                            completes |= typesBefore[y][x] != engine.type[y][x] && inLayout(x, y, true, id);
                    if (completes && (portalLost || !gate)) {
                        policyViolation(property, property.cases, "a pattern was completed without a Portal");
                        if (std::getenv("AAO_RECON_TRACE_PROPERTIES")) {
                            std::fprintf(stderr, "pattern %u fate %u age %u gate %d lost %d\n", id, fate, age, gate, portalLost);
                            for (int y = 0; y < mapHeight; ++y)
                                for (int x = 0; x < mapWidth; ++x)
                                    if (typesBefore[y][x] != engine.type[y][x])
                                        std::fprintf(stderr, "  %d,%d %u to %u\n", x, y, typesBefore[y][x], engine.type[y][x]);
                            for (const auto &work : worksBefore.works)
                                std::fprintf(stderr, "  work kind %u type %u order %u at %u,%u %ux%u elite %u last %d\n", work.kind, work.type,
                                    work.order, work.x, work.y, work.w, work.h, work.elite, work.lastTile);
                            for (const auto &layout : worksBefore.layouts)
                                std::fprintf(stderr, "  layout %u at %u,%u %ux%u built %d came %d missing %d\n", layout.elite, layout.x, layout.y,
                                    layout.w, layout.h, layout.built, layout.came, layout.missing);
                        }
                    }
                    if (completes && engine.freeBeds() < 0) policyViolation(property, property.cases, "a pattern was completed without a bed");
                }
                if (fate != 5 && !portalLost && gate && engine.freeBeds() >= 0 && !get<uint32_t>(arena.player, 0xFCE + 4 * id) && rng.chance(2)) {
                    put<uint32_t>(arena.player, 0xFCE + 4 * id, 1);
                    came = came || id == 34;
                    ++hardRoomsSeen[HardElite];
                }
            }
            for (const auto &work : state.works) hardRoomsSeen[HardLast] += work.lastTile;
            if (!lairFirst && tilesOf(2) >= 9) lairFirst = tilesOf(2);

            bool cheap = false;
            for (const auto &work : state.works)
                for (unsigned cell = 0; work.kind && cell < unsigned(work.w) * work.h; ++cell) {
                    const int x = work.x + int(cell % work.w), y = work.y + int(cell / work.w);
                    cheap |= work.want[cell] && prices[work.want[cell]] <= get<int32_t>(arena.player, 0x7E) && work.order < 0xFE &&
                        !engine.type[y][x] && !(sceneFlags(x, y) & 1) && sceneOwner(x, y) == ownId && !work.lastTile;
                }
            if (!cheap || hard.reserve || engine.orders != ordersBefore) cheapSince = tick;
            if (tick - cheapSince > 1300) {
                policyViolation(property, property.cases, "a tile that can be paid waits for ever");
                cheapSince = tick;
            }
            hardRoomsSeen[HardHeldUp] += tick - cheapSince > 620;
            const unsigned temple = tilesOf(13);
            bool templeWork = false;
            for (const auto &work : state.works) templeWork |= work.kind && work.type == 13;
            if (!temple || temple >= 9 || templeWork) holedSince = tick;
            if (fate == 9 && tick - holedSince > 2500) {
                policyViolation(property, property.cases, "a Temple with a hole stays the only one");
                holedSince = tick;
            }

            // Room planning's turn: nothing, until the strategy lets the other rooms be built.
            if (use.hard.rooms && step % 25 == 0 && !closed) {
                aao::recon::planRoom(keeper, use);
                if (!state.secondary) {
                    if (phaseOf(get<uint32_t>(arena.computer, 0)) != 0) policyViolation(property, property.cases, "a room was planned that is held back");
                } else {
                    ++hardRoomsSeen[HardSecondary];
                    closed = true;
                    for (const uint8_t type : primary) {
                        bool under = false; // its ground was found later, and it is being built
                        for (const auto &work : state.works) under |= work.kind && work.type == type;
                        if (arena.script.availability[type] == 3 && !tilesOf(type) && !state.ground[type].failed && !under)
                            policyViolation(property, property.cases, "the other rooms were allowed while a first one is missing");
                    }
                    if (keeper.currentRoomToBuild == 7 && arena.script.availability[16] == 3)
                        policyViolation(property, property.cases, "a Training Room of its own was planned");
                }
                sceneKeeper(0, 0, heartX, heartY, heartX, heartY);
            }
            if (engine.rooms >= unsigned(roomSlots) - 1) break; // the model has no more rooms
            if (fate == 10 && step > 60) break;
        }
        hardRoomsSeen[HardEnemy] += testMemory.eventCount("ENEMY_AT_THE_HEART") != 0;
        if (testMemory.eventCount("ENEMY_AT_THE_HEART") && !enemyWalks)
            policyViolation(property, property.cases, "the rooms waited for an enemy that cannot reach the Heart");
        hardRoomsSeen[HardStalled] += testMemory.eventCount("ROOM_ENDED", "outcome=STALLED") != 0;
        hardRoomsSeen[HardMarkedGold] += testMemory.eventCount("GOLD_MARKED") != 0;
        hardRoomsSeen[HardNobodyCame] += testMemory.eventCount("ELITE_LAYOUT_GIVEN_UP") != 0;
        hardRoomsSeen[HardDrought] += fate == 7;
        hardRoomsSeen[HardLazy] += fate == 12;
        hardRoomsSeen[HardCaptives] += captives != 0;
        hardRoomsSeen[HardUnavailable] += missing != 0;
        if (fate == 10) {
            ++hardRoomsSeen[HardOff];
            if (engine.orders || !tasks.empty() || testMemory.eventCount("ROOM_STARTED"))
                policyViolation(property, property.cases, "something was done with the switch off");
            finish();
            return;
        }
        ++property.fired;
        bool lairWork = false;
        for (const auto &work : state.works) lairWork |= work.kind && work.type == 2;
        if (arena.script.availability[2] == 3 && tilesOf(2) >= 9 && engine.freeBeds() < int(hard.lairSpareBeds) && tilesOf(2) < 26 && !lairWork &&
            !state.ground[2].failed && !state.ground[0].failed && engine.rooms < unsigned(roomSlots) - 1)
            policyViolation(property, property.cases, "the beds wanted to spare are not there");
        // Nothing has come to a standstill: every first room that may be built stands, or has no ground.
        bool all = true;
        for (const uint8_t type : primary) {
            if (arena.script.availability[type] != 3) continue;
            const unsigned tiles = tilesOf(type);
            hardRoomsSeen[HardNoSpace] += !tiles && state.ground[type].failed;
            if (tiles >= std::min(9u, firstSize(type))) continue;
            all = false;
            if (state.ground[type].failed || engine.rooms >= unsigned(roomSlots) - 1) continue;
            policyViolation(property, property.cases, "a first room is still missing at the end");
            if (std::getenv("AAO_RECON_TRACE_PROPERTIES")) {
                std::fprintf(stderr, "room %u fate %u tiles %u gold %d imps %u rooms %u\n", type, fate, tiles, get<int32_t>(arena.player, 0x7E),
                    imps, engine.rooms);
                for (const auto &work : state.works)
                    std::fprintf(stderr, "  work kind %u type %u order %u at %u,%u %ux%u left %u last %d\n", work.kind, work.type, work.order,
                        work.x, work.y, work.w, work.h, work.left, work.lastTile);
            }
        }
        hardRoomsSeen[HardAllStand] += all;
        if (!all && std::getenv("AAO_RECON_TRACE_PROPERTIES")) {
            std::fprintf(stderr, "not all: fate %u rooms %u portal %d:", fate, engine.rooms, gate);
            for (const uint8_t type : primary) std::fprintf(stderr, " %u=%u%s", type, tilesOf(type), state.ground[type].failed ? "!" : "");
            std::fprintf(stderr, "\n");
        }
        property.nativeOutcome += all;
        finish();
    }

    // [hard_strategy.imps]: a room's ground that is partly open. Every waiting tile gets one Imp before one gets its second
    // (spread_out), the open tiles come first (claim_first), and the Imp for one is dropped on the keeper's tile beside it
    // that has the fewest marked tiles round it.
    uint64_t hardImpsSeen[6] = {};
    void hardImpsProperty(PolicyProperty &property, Rng &rng) {
        Arguments arguments;
        prepare(Mode::TrainingMoves, rng, arguments);
        quietStubs();
        t24Field(rng);
        const auto own = ownCreatures();
        if (own.size() < 4) return;
        uint8_t *const definition = get<uint8_t *>(own[0], 0x370);
        definition[0x686] = uint8_t(definition[0x686] | model::definitionWorker);
        aao::recon::Use use = reconstructedUse();
        use.memory = &testMemory;
        use.impLogistics = true;
        use.logisticsPerImpTicks = 60;
        use.logisticsMinimumWalk = 4;
        use.logisticsReinforcing = 0;
        use.logisticsMoves = 1 + rng.below(6);
        use.hard.rooms = true;
        use.hard.claimFirst = rng.chance(70);
        use.hard.spreadOut = rng.chance(70);
        testMemory.reset();
        testMemory.developmentMemory = {};
        testMemory.branchEvents.clear();
        const uint32_t now = 5000 + rng.below(100000);
        put<uint32_t>(arena.clock, 4, now);
        sceneKeeper(0, 0, 4, 4, 4, 4);
        uint8_t *const stack = arena.taskStack;
        for (uint32_t index = 1; index < 500; ++index) stack[index * 0x24 + 0x23] = 0;
        for (unsigned list = 1; list <= 2; ++list) put<uint32_t>(stack, 0x4656 + 2 * list, 0), put<uint16_t>(stack, 0x4678 + 2 * list, 0);
        // The room, four by four, far from the Imps.
        auto &work = testMemory.developmentMemory.hard.works[rng.below(4)];
        work.kind = 1;
        work.type = 6;
        work.order = 0;
        work.x = uint16_t(18 + rng.below(5));
        work.y = uint16_t(18 + rng.below(5));
        work.w = work.h = 4;
        std::set<uint32_t> tasks;
        struct Tile { int x, y; bool solid; unsigned places; };
        std::vector<Tile> tiles;
        const uint32_t done = rng.chance(50) ? 0 : 60 + rng.below(35); // percent of the room that is finished
        for (int y = work.y; y < work.y + 4; ++y)
            for (int x = work.x; x < work.x + 4; ++x) {
                work.want[(y - work.y) * 4 + x - work.x] = 6;
                const uint32_t pick = rng.chance(done) ? 100 : rng.below(100);
                if (pick < 45) sceneTile(x, y, 1, neutralId), tasks.insert(uint32_t(y) << 16 | uint32_t(x));
                else if (pick < 65) sceneTile(x, y, 0, neutralId);
            }
        const auto flags = [&](int x, int y) { return sceneFlags(x, y); };
        static constexpr int sides[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
        for (int y = work.y; y < work.y + 4; ++y)
            for (int x = work.x; x < work.x + 4; ++x) {
                const bool solid = flags(x, y) & 1;
                if (!solid && sceneOwner(x, y) == ownId) continue;
                unsigned open = 0, beside = 0;
                for (const auto &side : sides) {
                    open += !(flags(x + side[0], y + side[1]) & 0x101);
                    beside += !(flags(x + side[0], y + side[1]) & 0x181) && sceneOwner(x + side[0], y + side[1]) == ownId;
                }
                const unsigned places = solid ? 3 * open : beside ? 1u : 0u;
                if (places) tiles.push_back({x, y, solid, places});
            }
        unsigned free = 0;
        for (uint8_t *creature : own) {
            makeLiftable(rng, creature);
            put<uint32_t>(creature, 0x25E, 10); // idle
            put<int32_t>(creature, 0x37A, 0);
            put<uint16_t>(creature, 0x3C5, 0);
            put<int32_t>(creature, 0x3FB, 0);
            moveToTile(creature, 4 + int(rng.below(6)), 4 + int(rng.below(6)));
            const auto &thing = *reinterpret_cast<const dk2::CCreature *>(creature);
            free += modelWorker(creature) && get<int32_t>(creature, 0x40) > 0 && !mirrorStateInSet(thing) && mirrorCanBePicked(thing, ownId);
        }
        for (auto &creature : arena.creatures)
            if (get<uint16_t>(creature, 4) && get<uint16_t>(creature, 0x28) != ownId) moveToTile(creature, 1, 1);
        if (tiles.empty()) return;
        digTasksForTest = &tasks;
        std::memcpy(&initial, &arena, sizeof(arena));
        auto &keeper = *reinterpret_cast<dk2::MyComputerPlayer *>(arena.computer);
        boundsLimit = 0xFFFFFFFFu;
        trace.clear();
        const char budget = 12;
        aao::recon::manageWorkforce(keeper, budget, use);
        boundsLimit = 3000;
        digTasksForTest = nullptr;
        ++property.cases;
        // Who was sent where.
        struct Sent { int x, y, dropX, dropY; };
        std::vector<Sent> sent;
        for (const auto &event : testMemory.branchEvents) {
            if (event.reason != "IMP_SENT" || t24Field(event.fields, "dropped") != 1) continue;
            sent.push_back({int(t24Field(event.fields, "work_x")), int(t24Field(event.fields, "work_y")), int(t24Field(event.fields, "x")),
                int(t24Field(event.fields, "y"))});
        }
        const auto tileAt = [&](const Sent &one) -> const Tile * {
            for (const Tile &tile : tiles)
                if (tile.x == one.x && tile.y == one.y) return &tile;
            return nullptr;
        };
        const auto sentTo = [&](const Tile &tile) {
            return unsigned(std::count_if(sent.begin(), sent.end(), [&](const Sent &one) { return one.x == tile.x && one.y == tile.y; }));
        };
        std::map<uint32_t, unsigned> seen;
        bool second = false, solidSent = false;
        for (const Sent &one : sent) {
            const Tile *const tile = tileAt(one);
            if (!tile) {
                policyViolation(property, property.cases, "an Imp was sent to a tile that does not wait");
                continue;
            }
            const unsigned before = seen[uint32_t(one.y) << 16 | uint32_t(one.x)]++;
            if (use.hard.spreadOut) {
                if (before && !second)
                    for (const Tile &other : tiles)
                        if (!seen.count(uint32_t(other.y) << 16 | uint32_t(other.x)))
                            policyViolation(property, property.cases, "a tile got its second Imp before another had one");
                second |= before != 0;
                hardImpsSeen[0] += before != 0;
            }
            if (use.hard.claimFirst) {
                if (!tile->solid && solidSent && !second && !use.hard.spreadOut)
                    policyViolation(property, property.cases, "an open tile waited behind a solid one");
                solidSent |= tile->solid;
                if (!tile->solid) {
                    unsigned least = 99, there = 99;
                    for (const auto &side : sides) {
                        const int x = one.x + side[0], y = one.y + side[1];
                        if ((flags(x, y) & 0x181) || sceneOwner(x, y) != ownId) continue;
                        unsigned digs = 0;
                        for (int dy = -1; dy <= 1; ++dy)
                            for (int dx = -1; dx <= 1; ++dx) digs += tasks.count(uint32_t(y + dy) << 16 | uint32_t(x + dx)) != 0;
                        least = std::min(least, digs);
                        if (x == one.dropX && y == one.dropY) there = digs;
                    }
                    if (there != least) policyViolation(property, property.cases, "an Imp for an open tile was dropped nearer to digging than need be");
                    ++hardImpsSeen[least == 0 ? 1 : 2];
                }
            }
        }
        unsigned claims = 0, claimed = 0;
        for (const Tile &tile : tiles)
            if (!tile.solid) ++claims, claimed += sentTo(tile) != 0;
        if (use.hard.claimFirst && claims && free > 0 && arena.script.refuseDensity == 0 && claimed < std::min({claims, free, use.logisticsMoves}) &&
            sent.size() >= std::min(free, use.logisticsMoves))
            policyViolation(property, property.cases, "an open tile got nobody while a solid one did");
        property.fired += !sent.empty();
        hardImpsSeen[3] += claims && sent.size() > claims;
        hardImpsSeen[4] += !use.hard.claimFirst;
        hardImpsSeen[5] += !use.hard.spreadOut;
    }

    // [hard_strategy.gold]: a seam of infinite gold behind water. The keeper goes for it only while the bridges can be paid from
    // the gold at hand and the share of the finite gold within reach; what it holds back is the bridges and the wages less that
    // share; and a route that waits at a bridge in vain sells a tile of a listed room.
    uint64_t hardGoldSeen[10] = {};
    void hardGoldProperty(PolicyProperty &property, Rng &rng) {
        Arguments arguments;
        prepare(Mode::TrainingMoves, rng, arguments);
        quietStubs();
        t24Field(rng);
        sceneAlliances(false);
        arena.script.sceneWorld = 1;
        const auto rooms = roomsOf(arena.player);
        if (rooms.size() < 3) return;
        for (uint8_t *room : rooms) {
            room[0x18] = 0x1F;
            room[0x9A] = 1;
        }
        for (int y = 0; y < mapHeight; ++y)
            for (int x = 0; x < mapWidth; ++x) sceneTile(x, y, 2, neutralId);
        for (int y = 8; y < 16; ++y)
            for (int x = 4; x < 12; ++x) sceneTile(x, y, 0, ownId);
        t24Room(rooms[0], 5, 6, 10, 2, 2);
        put<uint32_t>(rooms[0], 0x27, uint32_t(10) << 16 | 6u);
        put<uint16_t>(arena.player, 0xB43, 6);
        put<uint16_t>(arena.player, 0xB45, 10);
        const uint8_t sold = rng.chance(50) ? 15 : 14; // a Casino, or a Graveyard
        t24Room(rooms[1], sold, 9, 13, 2, 2);
        put<uint32_t>(rooms[1], 0x27, uint32_t(14) << 16 | 10u);
        put<uint16_t>(rooms[1], 0x6B, 0);
        // Water, then earth, then the seam.
        const int row = 9 + 2 * int(rng.below(3)), water = int(rng.below(5)); // the test memory fails a site whose x + y is odd
        for (int x = 12; x < 22; ++x) sceneTile(x, row, x < 12 + water ? 3 : 1, neutralId);
        sceneTile(22, row, 7, neutralId);
        const unsigned gold = rng.chance(50) ? 0 : 1 + rng.below(6);
        for (unsigned i = 0; i < gold; ++i) sceneTile(4 + int(i), 7, 6, neutralId);
        put<uint16_t>(arena.terrain[6], 0x185, 700);
        for (auto &data : arena.roomData) put<uint16_t>(data, 0x43F, 500);
        arena.roomData[14][0x43D] |= 0x80; // the other rooms of the keeper lie somewhere: no route starts there
        arena.roomData[15][0x43D] |= 0x80;
        arena.roomData[0x1F][0x43D] &= 0x7F;
        arena.script.availability[8] = arena.script.availability[0x11] = arena.script.availability[14] = arena.script.availability[15] = 3;
        uint32_t owed = 0;
        for (uint8_t *creature : ownCreatures()) {
            put<uint16_t>(creature, 0x3CB, 0);
            put<uint32_t>(creature, 0x470, rng.chance(40) ? 50 * rng.below(6) : 0);
            owed += get<uint32_t>(creature, 0x470);
        }
        aao::recon::Use use = reconstructedUse();
        use.memory = &testMemory;
        use.expansion = use.routePlanner = true;
        use.objectiveCount = 1;
        use.objectives[0] = 2; // infinite gold
        use.infiniteGoldMaxDistance = 100;
        use.routeCosts = randomRouteCosts(rng, false);
        use.freeRoomTiles = false;
        use.expansionCheckTicks = 10;
        use.hard.reserve = rng.chance(70);
        use.hard.payableRoutes = rng.chance(70);
        use.hard.reachablePercent = 10 * rng.below(11);
        use.hard.paydayPercent = 100;
        use.hard.sellForBridges = rng.chance(80);
        use.hard.sellRooms = 1u << 15 | 1u << 14;
        // payable_wait_ticks in every second case (no draw: the scenes stay): a way to infinite gold that cannot be paid is
        // taken all the same once it has been asked for so long.
        use.hard.payableWaitTicks = property.cases % 2 ? 300 : 0;
        testMemory.reset();
        testMemory.developmentMemory = {};
        testMemory.routeMemory = {};
        testMemory.armyMemory = {};
        testMemory.branchEvents.clear();
        uint32_t tick = 5000 + rng.below(100000);
        put<uint32_t>(arena.clock, 4, tick);
        const int32_t money = int32_t(rng.below(3000));
        put<int32_t>(arena.player, 0x7E, money);
        sceneKeeper(0, 0, 6, 10, 6, 10);
        std::set<uint32_t> tasks;
        digTasksForTest = &tasks;
        sellTilesForTest = true;
        saleRefusals = 0;
        boundsLimit = 0xFFFFFFFFu;
        auto &keeper = *reinterpret_cast<dk2::MyComputerPlayer *>(arena.computer);
        auto &reserve = testMemory.developmentMemory.hard.reserve;
        ++property.cases;
        const auto finish = [&] {
            digTasksForTest = nullptr;
            sellTilesForTest = false;
            bridgesOnLiquid = false;
            boundsLimit = 3000;
            testMemory.reset();
            testMemory.developmentMemory = {};
            testMemory.routeMemory = {};
            testMemory.branchEvents.clear();
            *at<uint16_t>(vaGoodPlayerId) = 0;
        };
        trace.clear();
        aao::recon::buildBesideSlot(keeper, 1, use); // the look at the gold
        const bool looks = use.hard.reserve || use.hard.payableRoutes;
        const uint32_t reach = gold * 700;
        if (looks && reserve.reachable != reach) policyViolation(property, property.cases, "the gold within reach was miscounted");
        trace.clear();
        const bool started = aao::recon::pursueObjective(keeper, use);
        const uint32_t askedAt = tick;
        const uint32_t cost = uint32_t(water) * 500;
        const uint64_t have = uint64_t(money) + uint64_t(reach) * use.hard.reachablePercent / 100;
        const bool payable = !use.hard.payableRoutes || !cost || have >= cost;
        if (started != payable) {
            policyViolation(property, property.cases, started ? "a way was taken that cannot be paid" : "a way that can be paid was refused");
            if (std::getenv("AAO_RECON_TRACE_PROPERTIES")) {
                std::fprintf(stderr, "row %d water %d money %d reach %u way %u known %d ineligible %u why %u\n", row, water, money, reserve.reachable,
                    reserve.way, reserve.wayKnown, testMemory.ineligible, unsigned(testMemory.lastIneligible));
                for (const auto &event : testMemory.branchEvents) std::fprintf(stderr, "  %s %s\n", event.reason.c_str(), event.fields.c_str());
            }
        }
        ++hardGoldSeen[started ? 0 : 1];
        property.fired += !started;
        if (looks && (!reserve.wayKnown || reserve.way != cost)) policyViolation(property, property.cases, "the price of the way is not known");
        // The next look, after a payday.
        uint32_t wages = 0;
        if (rng.chance(60))
            for (uint8_t *creature : ownCreatures()) {
                const uint32_t wage = 25 * rng.below(20);
                put<uint32_t>(creature, 0x470, get<uint32_t>(creature, 0x470) + wage);
                wages += wage;
            }
        put<uint32_t>(arena.clock, 4, tick += 130);
        trace.clear();
        aao::recon::buildBesideSlot(keeper, 1, use);
        const uint64_t need = uint64_t(cost) + owed + wages + wages, share = uint64_t(reach) * use.hard.reachablePercent / 100;
        const uint32_t held = need > share ? uint32_t(need - share) : 0;
        if (looks && reserve.held != held) policyViolation(property, property.cases, "another sum is held back than the way and the wages ask for");
        ++hardGoldSeen[held ? 2 : 3];
        // The way that cannot be paid, asked for again and again: refused until payable_wait_ticks have passed since the first
        // refusal, then taken; without the entry never.
        if (!started && !payable) {
            const bool waits = use.hard.payableWaitTicks != 0;
            for (uint32_t at = askedAt + 150; at < askedAt + 300; at += 49) {
                put<uint32_t>(arena.clock, 4, at);
                trace.clear();
                if (aao::recon::pursueObjective(keeper, use)) {
                    policyViolation(property, property.cases, "a way that cannot be paid was taken before payable_wait_ticks");
                    break;
                }
            }
            testMemory.branchEvents.clear();
            put<uint32_t>(arena.clock, 4, askedAt + 300);
            trace.clear();
            const bool taken = aao::recon::pursueObjective(keeper, use);
            if (taken != waits || (testMemory.eventCount("UNPAID_WAY_TAKEN") != 0) != waits)
                policyViolation(property, property.cases, waits ? "a way that cannot be paid waited past payable_wait_ticks"
                                                                : "a way that cannot be paid was taken without the entry");
            ++hardGoldSeen[waits ? 8 : 9];
            finish();
            return;
        }
        use.hard.payableWaitTicks = 0; // the bridge below waits for its gold or its sale, not for this clock
        // A bridge that waits.
        if (!started || !water) {
            finish();
            return;
        }
        bridgesOnLiquid = true;
        put<int32_t>(arena.player, 0x7E, 100);
        sceneKeeper(7, 5, 12, row, 21, row);
        testMemory.developmentMemory.hard.reserve.worked = rng.chance(20);
        const bool worked = testMemory.developmentMemory.hard.reserve.worked;
        int32_t before = 100;
        unsigned waited = 0, tilesSold = 0;
        for (unsigned step = 0; step < 90; ++step) {
            put<uint32_t>(arena.clock, 4, tick += 10);
            sceneKeeper(7, 5, 12, row, 21, row);
            saleAttempts.clear();
            trace.clear();
            aao::recon::digRoute(keeper, 1, use);
            const int32_t after = get<int32_t>(arena.player, 0x7E);
            for (const auto &sale : saleAttempts) {
                ++tilesSold;
                if (!use.hard.sellForBridges || worked || reach) policyViolation(property, property.cases, "a tile was sold although gold will come, or without the switch");
                if (waited * 10 < 230) policyViolation(property, property.cases, "a tile was sold at once");
                (void) sale;
            }
            if (saleAttempts.size() > 1) policyViolation(property, property.cases, "more than one tile was sold at a time");
            if (after >= 500 || (get<uint16_t>(element(12, row), 2) & 0xFFF) != 0) break;
            before = after;
            ++waited;
        }
        (void) before;
        const bool sells = use.hard.sellForBridges && !worked && !reach;
        if (sells != (tilesSold != 0)) {
            policyViolation(property, property.cases, sells ? "a route waits for ever at a bridge" : "a tile was sold for no need");
            if (std::getenv("AAO_RECON_TRACE_PROPERTIES")) {
                std::fprintf(stderr, "row %d water %d room %u waited %u money %d tile room %u state worked %d reach %u bridge %u ask %u tick %u\n", row, water, sold,
                    waited, get<int32_t>(arena.player, 0x7E), unsigned(get<uint16_t>(element(12, row), 2) & 0xFFF), reserve.worked, reserve.reachable,
                    testMemory.developmentMemory.hard.bridgeTick, testMemory.developmentMemory.hard.bridgeAskTick, tick);
                for (const auto &event : testMemory.branchEvents) std::fprintf(stderr, "  %s %s\n", event.reason.c_str(), event.fields.c_str());
            }
        }
        ++hardGoldSeen[sells ? 4 : worked ? 5 : reach ? 6 : 7];
        finish();
    }

    // [hard_strategy.exchanges] keep_mana: Imps wait only while an exchange the mana is kept for (keep_mana_for) is near and its
    // mana is short, never the first ones, and not for ever. For a Knight they wait while the spell is still researched too.
    // keep_mana_spells: the battle spells held back meanwhile, none with a fight near the Heart.
    uint64_t hardManaSeen[12] = {};
    void hardManaProperty(PolicyProperty &property, Rng &rng) {
        Arguments arguments;
        prepare(Mode::TrainingMoves, rng, arguments);
        quietStubs();
        t24Field(rng);
        const auto rooms = roomsOf(arena.player);
        const auto own = ownCreatures();
        if (rooms.size() < 2 || own.size() < 4) return;
        for (uint8_t *room : rooms) room[0x18] = 0x1F, room[0x9A] = 1;
        const bool library = rng.chance(75);
        if (library) t24Room(rooms[0], 6, 10, 10, 3, 3);
        uint8_t *const worker = arena.definitions[0], *const other = arena.definitions[1];
        worker[0x686] = uint8_t(worker[0x686] | model::definitionWorker);
        other[0x686] = uint8_t(other[0x686] & ~model::definitionWorker);
        unsigned imps = 0, knights = 0, warlocks = 0;
        for (uint8_t *creature : own) {
            const bool imp = rng.chance(50);
            const bool knight = !imp && rng.chance(40);
            put<uint8_t *>(creature, 0x370, imp ? worker : other);
            creature[0x36F] = imp ? 1 : knight ? 22 : 5;
            put<int32_t>(creature, 0x40, 100);
            put<uint16_t>(creature, 0x3CB, 0);
            put<int32_t>(creature, 0x37A, 0);
            put<uint16_t>(creature, 0x3F9, 0);
            put<uint16_t>(creature, 0x3B7, 0);
            put<uint32_t>(creature, 0x25E, 1); // idle: nobody fights or spars
            put<uint16_t>(creature, 0x502, 0);
            put<uint32_t>(creature, 0x3E6, get<uint32_t>(creature, 0x3E6) & ~0x8000u);
            imps += imp;
            knights += knight;
            warlocks += !imp && !knight;
        }
        uint8_t *const record = arena.world + 0x2E70;
        std::memset(record, 0, templeRecordSize);
        put<uint32_t>(record, 0, 1);
        record[4] = 22;
        put<uint32_t>(record, 6, 3);
        record[10] = 7;
        put<uint32_t>(record, 0x12, 2);
        put<uint32_t>(record, 0x16, 1);
        put<uint32_t>(record, 0x1A, 13);
        uint8_t *const second = record + templeRecordSize; // a Warlock and spell 9 for a Wizard
        std::memcpy(second, record, templeRecordSize);
        second[4] = 5;
        second[10] = 9;
        put<uint32_t>(second, 0x1A, 16);
        arena.world[0x731B] = 2;
        const int32_t price = 1000 + int32_t(rng.below(20000)), dear = 1000 + int32_t(rng.below(50000));
        const int32_t known = rng.chance(60) ? 3 : int32_t(rng.below(3)), inferno = rng.chance(60) ? 3 : int32_t(rng.below(3));
        for (int i = 0; i < 12; ++i) {
            arena.spellData[i][0x75] = uint8_t(i + 1);
            put<int32_t>(arena.spellData[i], 0x58, i == 6 ? price : i == 8 ? dear : 300);
            arena.spells[i][0] = uint8_t(i + 1);
            put<int32_t>(arena.spells[i], 1, i == 6 ? known : i == 8 ? inferno : 3);
        }
        put<uint32_t>(arena.world, 0x1604, uint32_t(reinterpret_cast<uintptr_t>(arena.spellData)));
        put<int32_t>(arena.world, 0x160C, 12);
        put<int32_t>(arena.player, 0x6E, 12);
        put<uint32_t>(arena.player, 0x72, uint32_t(reinterpret_cast<uintptr_t>(arena.spells)));
        const int32_t mana = int32_t(rng.below(30000)), most = rng.chance(85) ? 200000 : price - 1;
        put<int32_t>(arena.player, 0x82, mana);
        put<int32_t>(arena.player, 0x10EA, most);
        aao::recon::Use use = reconstructedUse();
        use.memory = &testMemory;
        use.sacrifice = true;
        use.sacrificeRecipes = rng.chance(90) ? uint64_t(1) << 13 : 0;
        if (rng.chance(80)) use.sacrificeRecipes |= uint64_t(1) << 16;
        const unsigned kinds = rng.below(4); // 0: not named, which is the Knight
        use.hard.keepManaFor = (kinds & 1 ? uint64_t(1) << 13 : 0) | (kinds & 2 ? uint64_t(1) << 16 : 0);
        const bool forKnights = !kinds || (kinds & 1), forWizards = (kinds & 2) != 0;
        const unsigned kept = rng.below(4);
        use.templeExchange = uint64_t(1) << 5;
        use.templeMaximum[5] = uint8_t(kept);
        use.hard.keepManaSpells = 1u << rng.below(12) | 1u << rng.below(12);
        use.homeRadiusTiles = rng.below(12);
        use.hard.keepMana = rng.chance(90);
        use.hard.keepManaImps = rng.below(6);
        use.hard.keepManaTicks = 600 + rng.below(4000);
        testMemory.reset();
        testMemory.developmentMemory = {};
        testMemory.branchEvents.clear();
        uint32_t tick = 5000 + rng.below(100000);
        put<uint32_t>(arena.clock, 4, tick);
        auto &keeper = *reinterpret_cast<dk2::MyComputerPlayer *>(arena.computer);
        const auto asks = [&] {
            trace.clear();
            return aao::recon::impsWaitForMana(keeper, use);
        };
        ++property.cases;
        // Which exchange is near and short of mana, with `spare` more to be left.
        const auto awaited = [&](int32_t spare, bool early) {
            const auto shortOf = [&](int32_t asked) { return most >= asked && mana < asked + std::max(spare, 0); };
            if (forKnights && (use.sacrificeRecipes >> 13 & 1) && knights && (known == 3 || (early && known == 2 && library)) && shortOf(price)) return 13;
            return forWizards && (use.sacrificeRecipes >> 16 & 1) && warlocks > kept && inferno == 3 && shortOf(dear) ? 16 : 0;
        };
        // The battle spells, asked on a memory of their own.
        const auto heart = *reinterpret_cast<dk2::CPlayer *>(arena.player)->getDungeonHeartPosition();
        bool homeFight = false;
        if (rng.chance(40)) {
            uint8_t *const fighter = own[rng.below(uint32_t(own.size()))];
            put<int32_t>(fighter, 0x37A, 1);
            const int away = int(rng.below(16));
            const int side = int(heart.x) + away < mapWidth ? away : -away;
            moveToTile(fighter, int(heart.x) + side, int(heart.y));
            homeFight = unsigned(away) <= use.homeRadiusTiles;
        }
        const uint32_t held = aao::recon::battleSpellsHeld(keeper, use);
        const int reward = use.hard.keepMana ? awaited(0, false) : 0;
        if (held != (reward && !homeFight ? use.hard.keepManaSpells : 0u)) {
            policyViolation(property, property.cases, "the battle spells were not held back as the awaited exchange asks");
            if (std::getenv("AAO_RECON_TRACE_PROPERTIES"))
                std::fprintf(stderr, "held %x mask %x reward %d home %d radius %u knights %u warlocks %u kept %u known %d %d price %d %d mana %d most %d\n", held,
                    use.hard.keepManaSpells, reward, homeFight, use.homeRadiusTiles, knights, warlocks, kept, known, inferno, price, dear, mana, most);
        }
        hardManaSeen[8] += held != 0;
        hardManaSeen[9] += reward && homeFight;
        testMemory.developmentMemory = {};
        const bool waits = asks();
        const int32_t imp = reinterpret_cast<dk2::CPlayer *>(arena.player)->GetNumberOfCreaturesOfType_SpellShot(4); // 004BE560
        const int reason = use.hard.keepMana && imps >= use.hard.keepManaImps ? awaited(imp, true) : 0;
        if (waits && !reason) policyViolation(property, property.cases, "Imps wait for the mana without need");
        if (!waits && reason) policyViolation(property, property.cases, "the mana of an exchange was not kept");
        hardManaSeen[10] += reason == 16;
        hardManaSeen[11] += !reason && forWizards && !forKnights && use.hard.keepMana && warlocks && warlocks <= kept;
        property.fired += waits;
        ++hardManaSeen[waits ? 0 : !use.hard.keepMana ? 1 : imps < use.hard.keepManaImps ? 2 : !knights ? 3 : known != 3 ? 4 : most < price ? 5 : 6];
        if (!waits) return;
        bool ended = false; // it does not wait for ever
        const uint32_t began = tick;
        for (unsigned step = 0; step < 100 && !ended; ++step) {
            put<uint32_t>(arena.clock, 4, tick += 60);
            ended = !asks();
            if (ended != (tick - began >= use.hard.keepManaTicks))
                policyViolation(property, property.cases, "the mana was kept for another time than the one set");
        }
        if (!ended) policyViolation(property, property.cases, "Imps wait for ever for mana that does not come");
        ++hardManaSeen[7];
    }

    // The smaller rules of [hard_strategy], each on a scene of its own:
    //   - the growth by need on standing rooms: a Hatchery for the fighters it feeds, a Combat Pit for those it trains, and the
    //     rooms the wanted creature types come for, against a count written apart from the strategy;
    //   - the rooms the room selection leaves to the strategy: no Casino while Rogues are sent away, no Training Room where
    //     there is or can be a Combat Pit;
    //   - the exchange for a Wizard, which waits while a Library has a spell left to research.
    uint64_t hardRulesSeen[41] = {}, hardUrgentSeen[4] = {}, hardPitLimited = 0, hardPitToLimit = 0, hardPitBeyond = 0;
    void hardNeedScene(PolicyProperty &property, Rng &rng) {
        Arguments arguments;
        prepare(Mode::TrainingMoves, rng, arguments);
        quietStubs();
        t24Field(rng);
        sceneAlliances(false);
        arena.script.sceneWorld = 1;
        auto &keeper = *reinterpret_cast<dk2::MyComputerPlayer *>(arena.computer);
        const auto own = ownCreatures();
        if (own.size() < 4) return;
        for (int type = 1; type < 17; ++type) {
            put<uint16_t>(arena.roomData[type], 0x43F, 100);
            arena.roomData[type][0x43D] |= 0x80;
            arena.script.availability[type] = 3;
        }
        put<uint16_t>(arena.neutral, 0x36, 0);
        put<uint16_t>(arena.enemy, 0x36, 0);
        for (int y = 0; y < mapHeight; ++y)
            for (int x = 0; x < mapWidth; ++x) sceneTile(x, y, x < 1 || y < 1 || x > 30 || y > 30 ? 2 : 1, neutralId);
        arena.terrain[1][0x1CB] |= 1;
        arena.terrain[0][0x1CB] |= 1;
        eliteScene = EliteEngine{};
        EliteEngine &engine = eliteScene;
        const auto block = [&](uint8_t type, int x, int y, int w, int h) {
            for (int ty = y; ty < y + h; ++ty)
                for (int tx = x; tx < x + w; ++tx) {
                    sceneTile(tx, ty, 0, ownId);
                    engine.set(tx, ty, type);
                }
        };
        const int pit = 5 + int(rng.below(2)), temple = rng.chance(50) ? 3 : 5, fed = rng.chance(50) ? 3 : 5,
                  hatchery = fed == 3 ? 2 : 3 + int(rng.below(3)); // the small one is no first room
        const bool workshop = rng.chance(85), torture = rng.chance(40);
        block(5, 15, 15, 3, 3);
        block(6, 2, 2, 5, 5);
        block(2, 10, 2, 6, 5);
        block(1, 20, 2, 3, 3);
        block(16, 3, 11, pit, pit);
        block(13, 24, 7, temple, temple);
        block(4, 13, 22, fed, hatchery);
        if (workshop) block(10, 24, 16, 3, 3);
        if (torture) block(12, 24, 23, 3, 3);
        put<uint16_t>(arena.player, 0xB43, 16);
        put<uint16_t>(arena.player, 0xB45, 16);
        engine.x1 = engine.y1 = 31;
        static const uint8_t types[] = {22, 5, 4, 3, 10, 23, 45, 24};
        for (int i = 0; i < modelDefinitions; ++i) {
            uint8_t *const definition = arena.definitions[i];
            put<uint32_t>(definition, 0x686, (get<uint32_t>(definition, 0x686) & ~0x8000001u) | (i == 0 ? model::definitionWorker : 0u));
            definition[0x770] = uint8_t(100 + i);
            definition[0x771] = uint8_t(i != 0);
        }
        unsigned fighters = 0, count[64] = {};
        for (size_t i = 0; i < own.size(); ++i) {
            const bool imp = rng.chance(15), held = !imp && rng.chance(10);
            put<uint8_t *>(own[i], 0x370, arena.definitions[imp ? 0 : 1]);
            own[i][0x36F] = imp ? 1 : types[rng.below(uint32_t(std::size(types)))];
            put<int32_t>(own[i], 0x40, 100);
            put<uint16_t>(own[i], 0x3B7, 0x200);
            put<uint16_t>(own[i], 0x3CB, held ? enemyId : uint16_t(0));
            put<uint32_t>(own[i], 0x470, 0);
            fighters += !imp && !held;
            count[own[i][0x36F]] += !imp;
        }
        for (auto &creature : arena.creatures)
            if (get<uint16_t>(creature, 4) && get<uint16_t>(creature, 0x28) != ownId) moveToTile(creature, 0, 0);
        static uint8_t pool[std::size(types) * 5];
        bool offered[64] = {};
        for (size_t i = 0; i < std::size(types); ++i) {
            pool[i * 5] = types[i];
            offered[types[i]] = rng.chance(60);
            put<int32_t>(pool, int(i) * 5 + 1, offered[types[i]] ? 1 + int32_t(rng.below(9)) : 0);
        }
        put<int32_t>(arena.player, 0x1109 + 4, 1);
        put<int32_t>(arena.player, 0x1109 + 0xC, int32_t(std::size(types)));
        put<uint32_t>(arena.player, 0x1109 + 0x10, uint32_t(reinterpret_cast<uintptr_t>(pool)));
        uint8_t *const levelTables = reinterpret_cast<uint8_t *>(dk2::g_pObj6F2550);
        const uint32_t kept[2] = {get<uint32_t>(levelTables, 0x54), get<uint32_t>(levelTables, 0x58)};
        put<uint32_t>(levelTables, 0x54, 3000);
        put<uint32_t>(levelTables, 0x58, 1000);
        const uint8_t *const roomIds = at<uint8_t>(vaSceneObjects + uint32_t(roomIdBase) * 4);
        const std::vector<uint8_t> roomsBefore(roomIds, roomIds + 4 * roomSlots);
        const uint32_t tick = 5000 + rng.below(100000);
        // [hard_strategy.rooms] combat_pit_maximum_tiles: at the Pit's size it grows no more by need; with room for one row it takes
        // that row, also when the limit lies between two sizes. Without a random draw of the scene's own: the earlier scenes stay.
        const unsigned pitTiles = unsigned(pit * pit), pitPick = tick % 8;
        const unsigned pitLimit = pitPick == 0 ? pitTiles : pitPick == 1 ? pitTiles + pit + tick / 8 % 2 : pitPick == 2 ? std::max(9u, pitTiles - 1) : 100;
        put<uint32_t>(arena.clock, 4, tick);
        put<int32_t>(arena.player, 0x7E, 1000);
        sceneKeeper(0, 0, 15, 15, 15, 15);
        aao::recon::Use use = reconstructedUse();
        use.memory = &testMemory;
        use.scheduler = use.heartCentred = use.validatePlots = use.routePlanner = true;
        use.upkeepSafeTiles = 3;
        use.freeRoomTiles = false;
        auto &hard = use.hard;
        hard.rooms = hard.growByNeed = true;
        for (const uint8_t type : {uint8_t(6), uint8_t(2), uint8_t(1), uint8_t(16), uint8_t(13), uint8_t(4)}) {
            if (type == 4 && fed == 3) continue;
            hard.primary[hard.primaryCount++] = type;
            use.roomTargetArea[type] = 9;
        }
        hard.parallelRooms = hard.tilesPerTick = 1;
        hard.lairMaximum = 30;
        hard.libraryTiles = hard.combatPitTiles = 25;
        hard.templeTiles = 9;
        std::vector<unsigned> order = {13, 6, 16}; // the rooms with a target
        const bool targeted = rng.chance(35);
        if (targeted) {
            hard.libraryTiles = rng.chance(50) ? 30 : 25;
            hard.combatPitTiles = rng.chance(50) ? 49 : 25;
            hard.templeTiles = rng.chance(50) ? 25 : 9;
            if (rng.chance(70)) { // named: in this order; not named: the usual one behind them
                for (size_t i = order.size(); i > 1; --i) std::swap(order[i - 1], order[rng.below(uint32_t(i))]);
                hard.targetCount = uint8_t(rng.chance(50) ? 3 : 1);
                for (unsigned i = 0; i < hard.targetCount; ++i) hard.targets[i] = uint8_t(order[i]);
                if (hard.targetCount == 1) {
                    const unsigned first = order[0];
                    order = {13, 6, 16};
                    order.erase(std::find(order.begin(), order.end(), first));
                    order.insert(order.begin(), first);
                }
            }
        }
        const unsigned perFighter = rng.chance(50) ? 3 : 1 + rng.below(5), perTile = rng.chance(50) ? 2 : 1 + rng.below(3);
        hard.pitTilesPerFighter = perFighter;
        hard.pitMaximum = pitLimit;
        hard.creaturesPerHatcheryTile = perTile;
        std::vector<unsigned> comers = {22, 5, 4, 3, 23};
        if (rng.chance(40)) { // the creatures the rooms grow for, some of them, in an order of its own
            for (size_t i = comers.size(); i > 1; --i) std::swap(comers[i - 1], comers[rng.below(uint32_t(i))]);
            comers.resize(1 + rng.below(5));
            for (const unsigned type : comers) hard.recruits[hard.recruitCount++] = uint8_t(type);
        }
        hard.recruitPlaces = rng.below(32);
        hard.secondaryWaitTicks = 100;
        use.expelAlwaysCount = use.expelIfRoomsCount = 0;
        std::memset(use.expelMaximum, 0, sizeof(use.expelMaximum));
        std::memset(use.expelKeep, 0, sizeof(use.expelKeep));
        unsigned limit[64];
        std::fill(std::begin(limit), std::end(limit), 1000u);
        for (const uint8_t type : types) {
            if (rng.chance(20)) {
                use.expelAlways[use.expelAlwaysCount++] = type;
                limit[type] = 0;
            } else if (rng.chance(25)) {
                limit[type] = use.expelMaximum[type] = uint8_t(1 + rng.below(4));
            }
        }
        use.expelLimits = true;
        testMemory.reset();
        testMemory.developmentMemory = {};
        testMemory.armyMemory = {};
        testMemory.branchEvents.clear();
        std::set<uint32_t> tasks;
        const auto finish = [&] {
            eliteEngine = nullptr;
            digTasksForTest = nullptr;
            put<uint32_t>(levelTables, 0x54, kept[0]);
            put<uint32_t>(levelTables, 0x58, kept[1]);
            std::memcpy(at<uint8_t>(vaSceneObjects + uint32_t(roomIdBase) * 4), roomsBefore.data(), roomsBefore.size());
            boundsLimit = 3000;
            testMemory.reset();
            testMemory.developmentMemory = {};
            *at<uint16_t>(vaGoodPlayerId) = 0;
        };
        if (!engine.rebuild()) {
            finish();
            return;
        }
        boundsLimit = 0xFFFFFFFFu;
        eliteEngine = &engine;
        digTasksForTest = &tasks;
        ++property.cases;
        // What is asked for first, in the order of the strategy's list.
        const auto wanted = [&](unsigned type) { return offered[type] && count[type] < limit[type]; };
        const unsigned food = unsigned(fed * hatchery), asked = hard.recruitPlaces;
        uint8_t grows = 0;
        for (const unsigned type : order)
            if (!grows && (type == 13 ? unsigned(temple * temple) < hard.templeTiles
                    : type == 6 ? 25 < hard.libraryTiles : unsigned(pit * pit) < hard.combatPitTiles)) grows = uint8_t(type);
        const bool aimed = grows != 0;
        if (aimed);
        else if (fighters > perTile * food) grows = 4;
        else if (perFighter * fighters > pitTiles && pitTiles < pitLimit) grows = 16;
        else for (const unsigned type : comers) {
            if (grows || !wanted(type)) continue;
            if (type == 22 && unsigned((pit - 2) * (pit - 2)) < count[22] + asked && pitTiles < pitLimit) grows = 16;
            if (type == 5 && 25 < count[5] + asked) grows = 6;
            if (type == 4 && torture && 9 < count[4] + asked) grows = 12;
            if (type == 3 && workshop) grows = food < 25 ? 4 : 9 < count[3] + (!wanted(10) && asked > 1 ? 1 : asked) ? 10 : 0;
            if (type == 23 && temple < 5 && count[23] + asked > 0) grows = 13;
        }
        trace.clear();
        aao::recon::buildBesideSlot(keeper, 1, use);
        uint8_t begun = 0;
        for (const auto &work : testMemory.developmentMemory.hard.works) {
            if (work.kind) begun = work.type;
            if (!aimed && work.kind && work.type == 16 && unsigned(work.w * work.h) > pitLimit)
                policyViolation(property, property.cases, "the Combat Pit grows by need beyond combat_pit_maximum_tiles");
        }
        if (begun != grows) {
            policyViolation(property, property.cases, !grows ? "a room was enlarged that nobody needs" : !begun ? "a needed room was not enlarged"
                : "another room was enlarged than the one needed first");
            if (std::getenv("AAO_RECON_TRACE_PROPERTIES"))
                std::fprintf(stderr, "begun %u expected %u fighters %u pit %d hatchery %d temple %d workshop %d torture %d asked %u\n", begun,
                    grows, fighters, pit, hatchery, temple, workshop, torture, asked);
        }
        property.fired += grows != 0;
        if (aimed) {
            ++hardRulesSeen[36];
            hardRulesSeen[37] += hard.targetCount && order[0] != 13 && grows == order[0];
        } else {
            hardRulesSeen[38] += !grows && comers.size() < 5 && asked > 20;
            hardRulesSeen[39] += (grows == 4 && perTile != 2) || (grows == 16 && perFighter != 3);
        }
        hardPitLimited += !aimed && grows != 16 && fighters <= perTile * food && perFighter * fighters > pitTiles && pitTiles >= pitLimit;
        hardPitToLimit += !aimed && grows == 16 && pitPick == 1;
        hardPitBeyond += aimed && begun == 16 && pitTiles >= pitLimit;
        if (!aimed) ++hardRulesSeen[!grows ? 0 : grows == 4 ? (fighters > perTile * food ? 1 : 2) : grows == 16 ? (perFighter * fighters > unsigned(pit * pit) ? 3 : 4)
            : grows == 6 ? 5 : grows == 12 ? 6 : grows == 10 ? 7 : 8];

        // The room selection of the rooms of no stage.
        const bool pitThere = rng.chance(50);
        if (!pitThere) {
            for (int y = 0; y < mapHeight; ++y)
                for (int x = 0; x < mapWidth; ++x)
                    if (engine.type[y][x] == 16) engine.set(x, y, 0);
            engine.rebuild();
        }
        arena.script.availability[16] = rng.chance(50) ? 3 : 0;
        for (int i = 0; i < 16; ++i) arena.computer[0x4C6 + i] = 0;
        arena.computer[0x4C6] = 15;
        arena.computer[0x4C7] = 7;
        arena.computer[0x4C8] = 14;
        sceneKeeper(0, 0, 15, 15, 15, 15);
        put<uint32_t>(arena.computer, 0, get<uint32_t>(arena.computer, 0) & ~0x30u); // no next room is chosen
        keeper.currentRoomToBuild = 0;
        const bool leaves = rng.chance(30); // [hard_strategy.rooms] excluded_rooms
        if (leaves) use.hard.excludedRooms = 1u << 15 | 1u << 11;
        hardRulesSeen[40] += leaves && limit[24] != 0;
        const bool casino = limit[24] != 0 && !leaves, training = !pitThere && arena.script.availability[16] != 3;
        aao::recon::roomSelection(keeper, use);
        const uint8_t chosen = keeper.nextRoomToBuild;
        if (chosen != (casino ? 15 : training ? 7 : 14)) {
            policyViolation(property, property.cases, "another room was chosen than the first one that serves the strategy");
            if (std::getenv("AAO_RECON_TRACE_PROPERTIES"))
                std::fprintf(stderr, "chosen %u casino %d training %d pit %d own %u\n", chosen, casino, training, pitThere, unsigned(own.size()));
        }
        ++hardRulesSeen[casino ? 9 : training ? 10 : 11];
        finish();
    }

    void hardTreasuryScene(PolicyProperty &property, Rng &rng) { // a patch of gold a few tiles from the Heart
        Arguments arguments;
        prepare(Mode::TrainingMoves, rng, arguments);
        quietStubs();
        t24Field(rng);
        sceneAlliances(false);
        arena.script.sceneWorld = 1;
        const auto rooms = roomsOf(arena.player);
        if (rooms.size() < 2) return;
        for (uint8_t *room : rooms) room[0x18] = 0x1F, room[0x9A] = 1;
        for (int y = 0; y < mapHeight; ++y)
            for (int x = 0; x < mapWidth; ++x) sceneTile(x, y, x < 1 || y < 1 || x > 30 || y > 30 ? 2 : 1, neutralId);
        for (const int kind : {0, 1, 6}) arena.terrain[kind][0x1CB] |= 1;
        for (int y = 13; y < 18; ++y)
            for (int x = 13; x < 18; ++x) sceneTile(x, y, 0, ownId);
        t24Room(rooms[0], 5, 14, 14, 3, 3);
        put<uint32_t>(rooms[0], 0x27, uint32_t(15) << 16 | 15u);
        put<uint16_t>(arena.player, 0xB43, 15);
        put<uint16_t>(arena.player, 0xB45, 15);
        for (auto &creature : arena.creatures)
            if (get<uint16_t>(creature, 4)) moveToTile(creature, get<uint16_t>(creature, 0x28) == ownId ? 13 : 0, get<uint16_t>(creature, 0x28) == ownId ? 13 : 0);
        const int away = 4 + int(rng.below(3)), side = int(rng.below(4)), slide = int(rng.below(5)) - 2;
        const int gx = side == 0 ? 15 + away : side == 1 ? 15 - away - 2 : 14 + slide, gy = side == 2 ? 15 + away : side == 3 ? 15 - away - 2 : 14 + slide;
        for (int y = gy; y < gy + 3; ++y)
            for (int x = gx; x < gx + 3; ++x) sceneTile(x, y, 6, neutralId);
        for (int type = 1; type < 17; ++type) {
            put<uint16_t>(arena.roomData[type], 0x43F, 200);
            arena.roomData[type][0x43D] |= 0x80;
            arena.script.availability[type] = 3;
        }
        aao::recon::Use use = reconstructedUse();
        use.memory = &testMemory;
        use.scheduler = use.heartCentred = use.validatePlots = use.routePlanner = use.openHeartRing = true;
        use.hard.rooms = true;
        use.hard.treasuryOnGold = rng.chance(60);
        use.hard.primary[use.hard.primaryCount++] = 1;
        use.hard.parallelRooms = use.hard.tilesPerTick = 1;
        use.roomTargetArea[1] = 9;
        testMemory.reset();
        testMemory.developmentMemory = {};
        testMemory.branchEvents.clear();
        put<uint32_t>(arena.clock, 4, 5000 + rng.below(100000));
        put<int32_t>(arena.player, 0x7E, 3000);
        sceneKeeper(0, 0, 15, 15, 15, 15);
        std::set<uint32_t> tasks;
        digTasksForTest = &tasks;
        boundsLimit = 0xFFFFFFFFu;
        trace.clear();
        ++property.cases;
        aao::recon::buildBesideSlot(*reinterpret_cast<dk2::MyComputerPlayer *>(arena.computer), 1, use);
        boundsLimit = 3000;
        digTasksForTest = nullptr;
        unsigned covered = 0, works = 0;
        for (const auto &work : testMemory.developmentMemory.hard.works) {
            if (!work.kind) continue;
            ++works;
            for (int y = work.y; y < work.y + work.h; ++y)
                for (int x = work.x; x < work.x + work.w; ++x) covered += element(x, y)[0xA] == 6;
        }
        if (works != 1) policyViolation(property, property.cases, "the first room was not begun");
        else if (use.hard.treasuryOnGold && covered < 6)
            policyViolation(property, property.cases, "the Treasury does not stand on the gold");
        hardRulesSeen[14] += use.hard.treasuryOnGold;
        hardRulesSeen[15] += !use.hard.treasuryOnGold && covered < 6; // it does not look for gold by itself
        testMemory.developmentMemory = {};
    }

    // devices_level on open ground: a neutral Portal in the reach of a trap of the heroes, now and then with a hero beside it.
    void hardDevicesScene(PolicyProperty &property, Rng &rng) {
        Arguments arguments;
        prepare(Mode::TrainingMoves, rng, arguments);
        quietStubs();
        arena.script.creatureMutate = arena.script.jobMutate = 0;
        sceneTerrain();
        sceneThreatTables();
        const int homeX = 5, homeY = 8 + int(rng.below(12)), portalY = 8 + int(rng.below(12)), portalX = 20 + (portalY & 1);
        for (int y = 0; y < mapHeight; ++y)
            for (int x = 0; x < mapWidth; ++x) sceneTile(x, y, 0, neutralId);
        for (int dy = -1; dy <= 1; ++dy)
            for (int dx = -1; dx <= 1; ++dx) sceneTile(homeX + dx, homeY + dy, 0, ownId);
        const auto rooms = roomsOf(arena.player), neutralRooms = roomsOf(arena.neutral);
        if (rooms.empty() || neutralRooms.empty()) return;
        for (uint8_t *room : rooms) {
            room[0x18] = 5;
            room[0x9A] = 0;
            put<uint32_t>(room, 0x27, uint32_t(homeY) << 16 | uint32_t(homeX));
        }
        for (uint8_t *room : neutralRooms) room[0x18] = 0x1F;
        uint8_t *const portal = neutralRooms[0];
        portal[0x18] = 3;
        portal[0x9A] = 0;
        put<uint16_t>(portal, 0x1D, neutralId);
        put<uint32_t>(portal, 0x27, uint32_t(portalY) << 16 | uint32_t(portalX));
        sceneAlliances(true);
        sceneKeeper(0, 0, homeX, homeY, homeX, homeY);
        for (int i = 0; i < modelObjects; ++i)
            if (sceneObject(uint16_t(objectIdBase + i)) == arena.objects[i]) moveToTile(arena.objects[i], homeX, homeY);
        bool hero = false;
        const bool wanted = rng.chance(30);
        for (auto &creature : arena.creatures) {
            if (!get<uint16_t>(creature, 4) || get<uint16_t>(creature, 0x28) == ownId) continue;
            put<uint16_t>(creature, 0x28, enemyId);
            put<uint32_t>(creature, 0x3E6, get<uint32_t>(creature, 0x3E6) & ~0x200000u);
            put<uint16_t>(creature, 0x3CB, 0);
            const bool here = wanted && !hero && !modelWorker(creature);
            moveToTile(creature, here ? portalX + 1 : homeX, here ? portalY : homeY);
            hero |= here;
        }
        std::vector<unsigned> levels;
        for (uint8_t *creature : ownCreatures()) {
            put<uint32_t>(creature, 0x3E6, get<uint32_t>(creature, 0x3E6) & ~0x200000u);
            put<uint16_t>(creature, 0x3CB, 0);
            creature[0x403] = uint8_t(1 + rng.below(6));
            moveToTile(creature, homeX, homeY);
            if (!modelWorker(creature)) levels.push_back(creature[0x403]);
        }
        makeTrap(portalX - 2, portalY, enemyId, 100, true, 5, false);
        aao::recon::Use use = reconstructedUse();
        use.memory = &testMemory;
        use.expansion = use.guardedObjectives = true;
        use.objectiveCount = 1;
        use.objectives[0] = 1;
        use.portalMaxDistance = 100;
        use.guardWalkTiles = 6;
        use.guardedMinCreatures = 1 + rng.below(4);
        use.guardedMinAverageLevel = 2 + rng.below(4);
        use.hard.devicesLevel = rng.below(6);
        sceneStrengths(rng);
        testMemory.reset();
        testMemory.developmentMemory = {};
        testMemory.branchEvents.clear();
        boundsLimit = 0xFFFFFFFFu;
        trace.clear();
        static Arena untouched; // the scene before a route is begun
        std::memcpy(&untouched, &arena, sizeof(arena));
        const bool taken = aao::recon::pursueObjective(*reinterpret_cast<dk2::MyComputerPlayer *>(arena.computer), use);
        boundsLimit = 3000;
        ++property.cases;
        const unsigned own = use.hard.devicesLevel;
        const bool ready = strongestRule(levels, use.guardedMinCreatures, use.guardedMinAverageLevel),
                   alone = !hero && own && own < use.guardedMinAverageLevel && strongestRule(levels, use.guardedMinCreatures, own);
        if (testMemory.guarded.size() != 1) policyViolation(property, property.cases, "the trap at the Portal was not judged");
        else if (taken != (ready || alone))
            policyViolation(property, property.cases, "the level devices alone ask for was not applied to them alone");
        ++hardRulesSeen[ready ? 16 : alone ? 17 : 18];
        aao::recon::Use::HardRules shares;
        shares.guardedPercent[0] = 11, shares.guardedPercent[1] = 22, shares.guardedPercent[2] = 33, shares.guardedKeepPercent = 44;
        for (unsigned kind = 0; kind < 8; ++kind)
            if (shares.guardedShare(kind, true) != 44 || shares.guardedShare(kind, false) != (kind == 1 ? 11u : kind == 2 ? 22u : 33u))
                policyViolation(property, property.cases, "the share of another kind of objective was asked");
        // urgent_percent: a seam of infinite gold in the trap's reach, for a keeper with no other gold within reach. The army's
        // share of the danger there decides alone, whatever the levels ask; without the entry the usual verdict stands.
        {
            std::memcpy(&arena, &untouched, sizeof(arena));
            sceneTile(portalX, portalY + 1, 7, neutralId); // beside the hero's tile, when there is one
            put<uint16_t>(arena.player, 0xB43, uint16_t(homeX)); // the Heart, from where the gold within reach is measured
            put<uint16_t>(arena.player, 0xB45, uint16_t(homeY));
            static Arena before;
            std::memcpy(&before, &arena, sizeof(arena));
            aao::recon::Use urgent = use;
            urgent.objectives[0] = 2;
            urgent.infiniteGoldMaxDistance = 100;
            urgent.hard.devicesLevel = 0;
            urgent.armyMinimumLevel = 1;
            urgent.armyMinimumHealthPercent = 0;
            const auto judge = [&](uint32_t percent) {
                std::memcpy(&arena, &before, sizeof(arena));
                testMemory.reset();
                testMemory.developmentMemory = {};
                testMemory.branchEvents.clear();
                trace.clear();
                urgent.hard.urgentPercent = percent;
                boundsLimit = 0xFFFFFFFFu;
                const bool took = aao::recon::pursueObjective(*reinterpret_cast<dk2::MyComputerPlayer *>(arena.computer), urgent);
                boundsLimit = 3000;
                return took;
            };
            const bool usual = judge(0);
            if (testMemory.guarded.size() == 1) {
                const uint64_t danger = testMemory.guarded[0].tally.strength;
                uint64_t army = 0;
                for (const uint8_t *creature : ownCreatures())
                    if (!modelWorker(creature)) army += standingReference(creature);
                if (usual != ready) policyViolation(property, property.cases, "without urgent_percent a guarded seam was not judged by the levels");
                const uint64_t share = danger ? army * 100 / danger : 1000;
                if (share && share < 100000) {
                    if (!judge(uint32_t(share))) policyViolation(property, property.cases, "urgent gold was refused to an army with its share of the danger");
                    hardUrgentSeen[0] += !usual;
                }
                if (danger && share < 100000) {
                    if (judge(uint32_t(share) + 1)) policyViolation(property, property.cases, "urgent gold was taken by an army below its share of the danger");
                    hardUrgentSeen[1] += usual;
                }
                // With finite gold within reach the seam is not urgent: the usual verdict.
                std::memcpy(&arena, &before, sizeof(arena));
                sceneTile(homeX + 2, homeY, 6, neutralId);
                put<uint16_t>(arena.terrain[6], 0x185, 700);
                std::memcpy(&before, &arena, sizeof(arena));
                if (share < 100000 && judge(uint32_t(share) + 1 + (danger ? 0 : 1000000)) != usual && danger)
                    policyViolation(property, property.cases, "a seam was urgent although other gold is within reach");
                hardUrgentSeen[2] += danger != 0;
            } else {
                ++hardUrgentSeen[3];
            }
            std::memcpy(&arena, &before, sizeof(arena));
        }
        *at<uint16_t>(vaGoodPlayerId) = 0;
    }

    void hardWizardScene(PolicyProperty &property, Rng &rng) {
        Arguments arguments;
        prepare(Mode::TrainingMoves, rng, arguments);
        quietStubs();
        t24Field(rng);
        const auto rooms = roomsOf(arena.player);
        if (rooms.size() < 2 || ownCreatures().size() < 3) return;
        for (uint8_t *room : rooms) room[0x18] = 0x1F, room[0x9A] = 1;
        const bool library = rng.chance(70);
        if (library) t24Room(rooms[1], 6, 20, 20, 3, 3);
        t24Room(rooms[0], 0xD, 5, 5, 3, 3);
        for (int y = 5; y < 8; ++y)
            for (int x = 5; x < 8; ++x) element(x, y)[0xC] = 0;
        element(6, 6)[0xC] = 0xFF;
        std::memset(rooms[0] + 0x49, 0, 0x15);
        templeClear(rooms[0]);
        uint8_t *const record = arena.world + 0x2E70;
        std::memset(record, 0, templeRecordSize);
        const uint8_t reward = rng.chance(75) ? 16 : 13;
        for (unsigned k = 0; k < 2; ++k) put<uint32_t>(record, 6 * k, 1), record[6 * k + 4] = 5;
        put<uint32_t>(record, 0x12, 2);
        put<uint32_t>(record, 0x16, 1);
        put<uint32_t>(record, 0x1A, reward);
        arena.world[0x731B] = 1;
        const uint16_t calm = t24CalmState();
        unsigned warlocks = 0;
        for (uint8_t *creature : ownCreatures()) {
            makeLiftable(rng, creature);
            put<uint32_t>(creature, 0x25E, calm);
            put<int32_t>(creature, 0x37A, 0);
            put<uint16_t>(creature, 0x3F9, 0);
            put<uint16_t>(creature, 0x3CB, 0);
            put<uint32_t>(creature, 0x3E6, get<uint32_t>(creature, 0x3E6) & ~(0x300000u | model::flagLeaving));
            put<uint32_t>(creature, 0x3EA, get<uint32_t>(creature, 0x3EA) & ~0x100u);
            creature[0x403] = 1;
            creature[0x36F] = 5;
            warlocks += !modelWorker(creature) && t24Liftable(creature);
        }
        uint32_t open = 0;
        for (int i = 0; i < 12; ++i) {
            arena.spellData[i][0x75] = uint8_t(i + 1);
            put<int32_t>(arena.spellData[i], 0x58, 100);
            arena.spells[i][0] = uint8_t(i + 1);
            const int32_t state = rng.chance(92) ? 3 : 2;
            open |= uint32_t(state == 2) << (i + 1);
            put<int32_t>(arena.spells[i], 1, state);
        }
        put<uint32_t>(arena.world, 0x1604, uint32_t(reinterpret_cast<uintptr_t>(arena.spellData)));
        put<int32_t>(arena.world, 0x160C, 12);
        put<int32_t>(arena.player, 0x6E, 12);
        put<uint32_t>(arena.player, 0x72, uint32_t(reinterpret_cast<uintptr_t>(arena.spells)));
        aao::recon::Use use = reconstructedUse();
        use.memory = &testMemory;
        use.sacrifice = true;
        use.sacrificeMaxLevel = 10;
        use.expelCheckTicks = 30;
        use.replenishTicks = 0;
        use.sacrificeRecipes = uint64_t(1) << 16 | uint64_t(1) << 13;
        use.templeExchange = uint64_t(1) << 5;
        use.hard.wizardsLater = rng.chance(80);
        if (rng.chance(50))
            for (int k = 0; k < 3; ++k) use.hard.wizardSpells |= 2u << rng.below(12);
        const bool researching = open & (use.hard.wizardSpells ? use.hard.wizardSpells : 0xFFFFFFFFu);
        testMemory.reset();
        testMemory.developmentMemory = {};
        testMemory.branchEvents.clear();
        testMemory.expelled.clear();
        testMemory.expelWaited.clear();
        boundsLimit = 0xFFFFFFFFu;
        put<uint32_t>(arena.clock, 4, 5000 + rng.below(100000));
        trace.clear();
        ++property.cases;
        aao::recon::expelCreatures(*reinterpret_cast<dk2::MyComputerPlayer *>(arena.computer), 3, use);
        boundsLimit = 3000;
        const bool offered = testMemory.eventCount("SACRIFICE_OFFERED") != 0;
        const bool waits = use.hard.wizardsLater && library && researching && reward == 16;
        if (warlocks < 2 || arena.script.refuseDensity) return;
        if (offered == waits) policyViolation(property, property.cases, waits ? "a Warlock was exchanged while there is something to research"
                                                                              : "an exchange waited without need");
        ++hardRulesSeen[waits ? 12 : 13];
        if (offered && open && !researching && library && use.hard.wizardsLater && reward == 16) ++hardRulesSeen[31];
    }

    // [hard_strategy.training] train_after_spells: with no listed spell left to be researched and a Combat Pit there, a fighter
    // that researches is taken to the Pit although it was dropped into the Library for its research, and [training.research]
    // keeps nobody from training and carries nobody to the Library. Before that, and without the entry, the job it was dropped
    // for and the required research hold it as ever. A job other than research is never cut short.
    uint64_t hardNoPitAsked = 0; // the job moves asked whether the training comes first, without a Combat Pit
    void hardTrainingScene(PolicyProperty &property, Rng &rng) {
        Arguments arguments;
        prepare(Mode::TrainingMoves, rng, arguments);
        quietStubs();
        t24Field(rng);
        sceneThreatTables();
        arena.script.refuseDensity = 0;
        arena.script.slotDensity = 255;
        const auto rooms = roomsOf(arena.player);
        if (rooms.size() < 2) return;
        for (uint8_t *room : rooms) room[0x18] = 0x1F, room[0x9A] = 1;
        const bool pit = rng.chance(85), library = rng.chance(85);
        constexpr int x0 = 6, y0 = 6, side = 6;
        if (pit) {
            t24Room(rooms[0], 0x10, x0, y0, side, side);
            rooms[0][0x2D] = uint8_t(x0); // its tiles in a list, as the slot search walks them
            rooms[0][0x2E] = uint8_t(y0);
            for (int i = 0; i < side * side; ++i) {
                const int next = i + 1;
                element(x0 + i % side, y0 + i / side)[4] = uint8_t(next < side * side ? x0 + next % side : 0);
                element(x0 + i % side, y0 + i / side)[5] = uint8_t(next < side * side ? y0 + next / side : 0);
            }
        }
        if (library) {
            t24Room(rooms[1], 6, 20, 20, 4, 4);
            rooms[1][0x2D] = rooms[1][0x2E] = 20;
            for (int i = 0; i < 16; ++i) {
                element(20 + i % 4, 20 + i / 4)[4] = uint8_t(i < 15 ? 20 + (i + 1) % 4 : 0);
                element(20 + i % 4, 20 + i / 4)[5] = uint8_t(i < 15 ? 20 + (i + 1) / 4 : 0);
            }
        }
        arena.computer[0x98] = 0;
        arena.computer[0x4C4] = 50;
        arena.player[0x1BF] = 0; // an empty hand
        if (arena.player[0x1C0] < 4) arena.player[0x1C0] = 8;
        uint8_t &cap = *at<uint8_t>(0x006F2976), &limit = *at<uint8_t>(0x006F28FC);
        uint8_t *const levelTables = reinterpret_cast<uint8_t *>(dk2::g_pObj6F2550);
        if (!levelTables) return;
        struct CapGuard {
            uint8_t &cap, &limit, was, limitWas, *health;
            uint32_t healthWas;
            ~CapGuard() {
                cap = was;
                limit = limitWas;
                put<uint32_t>(health, 0, healthWas);
            }
        } guard{cap, limit, cap, limit, levelTables + model::healthByLevel + 4, get<uint32_t>(levelTables, model::healthByLevel + 4)};
        put<uint32_t>(guard.health, 0, 100u | 100u << 16); // the health of the levels 2 and 3 is that of level 1
        cap = 8;
        limit = rng.chance(50) ? 4 : 0; // the policy's way to the Pit, or the native one
        uint32_t open = 0;
        for (int i = 0; i < 12; ++i) {
            arena.spellData[i][0x75] = uint8_t(i + 1);
            arena.spells[i][0] = uint8_t(i + 1);
            const int32_t state = rng.chance(75) ? 3 : 1 + int32_t(rng.below(2));
            if (state == 2) open |= 2u << i;
            put<int32_t>(arena.spells[i], 1, state);
        }
        put<uint32_t>(arena.world, 0x1604, uint32_t(reinterpret_cast<uintptr_t>(arena.spellData)));
        put<int32_t>(arena.world, 0x160C, 12);
        put<int32_t>(arena.player, 0x6E, 12);
        put<uint32_t>(arena.player, 0x72, uint32_t(reinterpret_cast<uintptr_t>(arena.spells)));
        aao::recon::Use use = reconstructedUse();
        use.memory = &testMemory;
        use.trainingMoves = use.combatPitFirst = true;
        use.pitPairing = rng.chance(50);
        use.trainToLevel = 8;
        use.research = rng.chance(80);
        use.researchCreatures = 1ull << 5;
        use.researchLevel = 1;
        use.researchStallTicks = 100000;
        use.researchSpells = 0x1FFE;
        if (rng.chance(80))
            for (int k = 0; k < 3; ++k) use.hard.trainAfterSpells |= 2u << rng.below(12);
        const bool first = use.hard.trainAfterSpells && pit && !(use.hard.trainAfterSpells & open);
        const bool held = use.research && library && open && !first;
        use.hard.researchersKept = rng.chance(50) ? 1 + rng.below(3) : 0;
        use.hard.hand = rng.chance(40);
        use.hard.handAgainTicks = 40;
        use.hard.pauseTicks = property.cases % 5 < 2 ? 40 : 0; // the common pause after a drop, whoever dropped it
        std::vector<const uint8_t *> kept; // the strongest go on researching while the training comes first
        std::vector<uint16_t> research, walks, trains;
        for (uint32_t state = 0; state < modelStates; ++state) {
            const uint8_t *const entry = at<uint8_t>(vaStateEntries + state * 25);
            if (entry[0x16] == 7) continue;
            if (entry[0x17] == 4) research.push_back(uint16_t(state));
            if (entry[0x17] == 2) walks.push_back(uint16_t(state));
            if (entry[0x17] == 0xD) trains.push_back(uint16_t(state));
        }
        if (research.empty() || trains.empty()) return;
        const uint16_t calm = t24CalmState();
        struct One {
            uint8_t *creature;
            bool researches, job, lately = false;
        };
        std::vector<One> fighters;
        for (auto &creature : arena.creatures)
            if (get<uint16_t>(creature, 4)) moveToTile(creature, 0, 0);
        for (uint8_t *creature : ownCreatures()) {
            moveToTile(creature, 3, 26);
            if (modelWorker(creature)) {
                // The scene's creatures have any byte as their type: a worker is never of the researchers' type.
                auto &worker = *reinterpret_cast<dk2::CCreature *>(creature);
                if (worker.typeId == 5) worker.typeId = 4;
                continue;
            }
            makeLiftable(rng, creature);
            auto &one = *reinterpret_cast<dk2::CCreature *>(creature);
            one.typeId = 5;
            creature[0x403] = uint8_t(1 + (get<uint16_t>(creature, 4) * 5u + property.cases) % 3);
            if (use.research && library && open && first) kept.push_back(creature);
            put<uint32_t>(creature, 0x3E6, get<uint32_t>(creature, 0x3E6) & ~(0x8000u | 0x300000u));
            put<int32_t>(creature, 0x37A, 0);
            put<int32_t>(creature, 0x3FF, 0);
            put<uint16_t>(creature, 0x3F9, 0);
            put<uint16_t>(creature, 0x3CB, 0);
            put<uint16_t>(get<uint8_t *>(creature, 0x370), 0x692, 500);
            put<int32_t>(creature, 0x40, model::fullHealth(one));
            put<uint16_t>(creature, 0x4A3, 0);
            const bool researches = rng.chance(60);
            put<uint32_t>(creature, 0x25E, researches ? research[rng.below(uint32_t(research.size()))] : calm);
            if (researches && !walks.empty() && rng.chance(40)) { // on its way to its place in the Library
                one.cstate.utilityNewState = get<uint32_t>(creature, 0x25E);
                put<uint32_t>(creature, 0x25E, walks[rng.below(uint32_t(walks.size()))]);
            }
            const bool job = rng.chance(60);
            put<int32_t>(creature, 0x2BC, job ? 1 : 0);
            if (!t24Liftable(creature) && !job) continue;
            const bool lately = rng.chance(20); // the hand dropped it a moment ago
            if (lately) put<uint16_t>(creature, 0x46D, uint16_t(41 + rng.below(250)));
            fighters.push_back({creature, researches, job, lately});
        }
        if (fighters.empty()) return;
        std::stable_sort(kept.begin(), kept.end(), [](const uint8_t *a, const uint8_t *b) { return a[0x403] > b[0x403]; });
        if (kept.size() > use.hard.researchersKept) kept.resize(use.hard.researchersKept);
        testMemory.reset();
        testMemory.developmentMemory = {};
        testMemory.branchEvents.clear();
        put<uint32_t>(arena.clock, 4, 5000 + rng.below(100000));
        boundsLimit = 0xFFFFFFFFu;
        ++property.cases;
        auto &keeper = *reinterpret_cast<dk2::MyComputerPlayer *>(arena.computer);
        aao::recon::trainingMoves(keeper, 60, use);
        for (const One &one : fighters) {
            const bool dropped = get<uint32_t>(one.creature, 0x25E) == model::stateDropped;
            const int x = get<int32_t>(one.creature, 0xF6) >> 12, y = get<int32_t>(one.creature, 0xFA) >> 12;
            const bool keeps = std::find(kept.begin(), kept.end(), one.creature) != kept.end();
            const bool goes = pit && !held && !keeps && (!one.lately || use.hard.pauseTicks) && (!one.job || (first && one.researches));
            if (keeps) ++hardRulesSeen[32];
            if (one.lately && !held && !keeps && pit) ++hardRulesSeen[goes ? 33 : 34];
            if (dropped != goes)
                policyViolation(property, property.cases, goes ? one.job ? "a researcher stayed in the Library although the training comes first"
                                                                        : "a fighter was kept from the Combat Pit"
                                                               : "a fighter was taken from its job, or from the required research");
            else if (goes && (x < x0 || y < y0 || x >= x0 + side || y >= y0 + side))
                policyViolation(property, property.cases, "a fighter was not dropped in the Combat Pit");
            ++hardRulesSeen[goes ? one.job ? 19 : 20 : one.job && !one.researches && first ? 21 : held ? 22 : 23];
        }
        if (testMemory.eventCount("TRAINING_FIRST") != unsigned(first))
            policyViolation(property, property.cases, "the change to training first was not recorded once");
        // The job moves: nobody is fetched for the Library any more.
        testMemory.branchEvents.clear();
        for (const One &one : fighters) {
            put<uint32_t>(one.creature, 0x25E, trains[rng.below(uint32_t(trains.size()))]);
            put<uint16_t>(one.creature, 0x46D, 0xFFFF);
            put<int32_t>(one.creature, 0x2BC, 0);
        }
        arena.player[0x1BF] = 0;
        for (const One &one : fighters) { // they can research
            uint8_t *const definition = get<uint8_t *>(one.creature, 0x370);
            reinterpret_cast<dk2::MyCreatureDataObj *>(definition)->f78B = 1;
            definition[0x628 + 5] = 3;
        }
        aao::recon::jobMoves(keeper, 3, use);
        if (!first && testMemory.eventCount("TRAINING_FIRST"))
            policyViolation(property, property.cases, "the training came first without a Combat Pit, or with a listed spell still open");
        if (!first && !pit && use.hard.trainAfterSpells && !(use.hard.trainAfterSpells & open) && use.research) ++hardNoPitAsked;
        const unsigned sent = testMemory.eventCount("RESEARCHER_TO_LIBRARY");
        if (sent && !held && kept.empty()) policyViolation(property, property.cases, "a creature was carried to the Library although the training comes first");
        for (const One &one : fighters)
            if (!kept.empty() && get<uint32_t>(one.creature, 0x25E) == model::stateDropped && std::find(kept.begin(), kept.end(), one.creature) == kept.end())
                policyViolation(property, property.cases, "another creature than those kept was carried to the Library");
        if (sent && !kept.empty()) ++hardRulesSeen[35];
        if (sent) ++hardRulesSeen[24];
        boundsLimit = 3000;
        testMemory.developmentMemory = {};
        testMemory.branchEvents.clear();
        *at<uint16_t>(vaGoodPlayerId) = 0;
    }

    // [hard_strategy.exchanges] before_training: while an exchange can be completed, none of its creatures is sent to train, whatever
    // its level; every other fighter is. The exchange itself is made at once with a creature the engine lets the hand take, also
    // one it dropped a moment ago. A creature that sleeps is waited for. Nothing waits without the spell's mana, without the
    // entry (then the pause after a drop holds the exchange), for a creature of another player's Prison, for one above the
    // level the Temple takes, or on a look that is long past.
    uint64_t hardKeptKnights = 0, hardKeptCaptive = 0; // a Knight among those kept; one whose place a captive decides
    void hardAwaitScene(PolicyProperty &property, Rng &rng) {
        Arguments arguments;
        prepare(Mode::TrainingMoves, rng, arguments);
        quietStubs();
        t24Field(rng);
        sceneThreatTables();
        arena.script.refuseDensity = 0;
        arena.script.slotDensity = 255;
        const auto rooms = roomsOf(arena.player);
        if (rooms.size() < 2) return;
        for (uint8_t *room : rooms) room[0x18] = 0x1F, room[0x9A] = 1;
        constexpr int x0 = 14, y0 = 6, side = 6;
        t24Room(rooms[1], 0x10, x0, y0, side, side);
        rooms[1][0x2D] = uint8_t(x0);
        rooms[1][0x2E] = uint8_t(y0);
        for (int i = 0; i < side * side; ++i) {
            const int next = i + 1;
            element(x0 + i % side, y0 + i / side)[4] = uint8_t(next < side * side ? x0 + next % side : 0);
            element(x0 + i % side, y0 + i / side)[5] = uint8_t(next < side * side ? y0 + next / side : 0);
        }
        t24Room(rooms[0], 0xD, 5, 5, 3, 3);
        for (int y = 5; y < 8; ++y)
            for (int x = 5; x < 8; ++x) element(x, y)[0xC] = 0;
        element(6, 6)[0xC] = 0xFF;
        std::memset(rooms[0] + 0x49, 0, 0x15);
        templeClear(rooms[0]);
        arena.computer[0x98] = 0;
        arena.computer[0x4C4] = 50;
        arena.player[0x1BF] = 0; // an empty hand
        if (arena.player[0x1C0] < 4) arena.player[0x1C0] = 8;
        uint8_t *const record = arena.world + 0x2E70; // a creature of type 22 and the spell 7 for a Knight
        std::memset(record, 0, templeRecordSize);
        put<uint32_t>(record, 0, 1), record[4] = 22;
        put<uint32_t>(record, 6, 3), record[10] = 7;
        put<uint32_t>(record, 0x12, 2);
        put<uint32_t>(record, 0x16, 1);
        put<uint32_t>(record, 0x1A, 13);
        arena.world[0x731B] = 1;
        for (int i = 0; i < 12; ++i) {
            arena.spellData[i][0x75] = uint8_t(i + 1);
            put<int32_t>(arena.spellData[i], 0x58, 100);
            arena.spells[i][0] = uint8_t(i + 1);
            put<int32_t>(arena.spells[i], 1, 3);
        }
        put<uint32_t>(arena.world, 0x1604, uint32_t(reinterpret_cast<uintptr_t>(arena.spellData)));
        put<int32_t>(arena.world, 0x160C, 12);
        put<int32_t>(arena.player, 0x6E, 12);
        put<uint32_t>(arena.player, 0x72, uint32_t(reinterpret_cast<uintptr_t>(arena.spells)));
        const bool mana = rng.chance(80);
        reinterpret_cast<dk2::CPlayer *>(arena.player)->mana = mana ? 5000 : 50;
        uint8_t &cap = *at<uint8_t>(0x006F2976), &limit = *at<uint8_t>(0x006F28FC);
        struct CapGuard {
            uint8_t &cap, &limit, was, limitWas;
            ~CapGuard() {
                cap = was;
                limit = limitWas;
            }
        } guard{cap, limit, cap, limit};
        cap = 8;
        limit = 4;
        aao::recon::Use use = reconstructedUse();
        use.memory = &testMemory;
        use.trainingMoves = use.combatPitFirst = use.sacrifice = true;
        use.trainToLevel = 8;
        use.sacrificeMaxLevel = 3;
        use.expelCheckTicks = 30;
        use.replenishTicks = 0;
        use.sacrificeRecipes = uint64_t(1) << 13;
        use.templeExchange = uint64_t(1) << 22;
        const unsigned keep = property.cases % 4 == 2 ? 1 + unsigned(property.cases / 4) % 2 : 0; // Keep at least so many Knights
        use.templeMaximum[22] = uint8_t(keep);
        use.hard.exchangesFirst = rng.chance(85);
        const bool justMade = rng.chance(40); // an exchange was made a moment ago
        use.replenishTicks = justMade ? 480 : 0;
        use.hard.exchangeInterval = rng.chance(50) ? 480 : 0;
        use.hard.exchangeReserve = rng.chance(50) ? 64 : 1 + rng.below(2);
        use.hard.exchangeReserveTicks = 300;
        const bool due = !justMade || (use.hard.exchangesFirst && !use.hard.exchangeInterval);
        const uint32_t patience = rng.below(4); // 2: they have waited too long; 3: and trained as long
        const uint16_t calm = t24CalmState();
        std::vector<uint16_t> asleep; // the states no pick-up routine touches
        for (uint32_t state = 1; state < modelStates; ++state) {
            const uint8_t *const entry = at<uint8_t>(vaStateEntries + state * 25);
            if (entry[0x16] == 7 && entry[0x17] != 2 && entry[0x17] != 0x16) asleep.push_back(uint16_t(state));
        }
        std::vector<uint16_t> training; // at work in a Training Room or a Combat Pit
        for (uint32_t state = 1; state < modelStates; ++state) {
            const uint8_t *const entry = at<uint8_t>(vaStateEntries + state * 25);
            if ((entry[0x17] == 0xD || entry[0x17] == 0x10) && entry[0x16] != 7) training.push_back(uint16_t(state));
        }
        if (asleep.empty() || training.empty()) return;
        const bool allSleep = rng.chance(75);
        bool anyEligible = false, anyTaken = false;
        std::vector<std::pair<uint8_t *, bool>> fighters; // and whether it may be exchanged
        struct Seen {
            uint8_t *creature;
            bool knight, captive, sleeps, held;
        };
        std::vector<Seen> seen;
        for (auto &creature : arena.creatures)
            if (get<uint16_t>(creature, 4)) moveToTile(creature, 0, 0);
        for (uint8_t *creature : ownCreatures()) {
            moveToTile(creature, 3, 26);
            if (modelWorker(creature)) {
                // The arena keeps a creature's type from scene to scene, and its definition decides whether it works: a worker
                // with a Knight's type, which no game has, would take a turn at the exchange.
                reinterpret_cast<dk2::CCreature *>(creature)->typeId = 7;
                continue;
            }
            makeLiftable(rng, creature);
            auto &one = *reinterpret_cast<dk2::CCreature *>(creature);
            bool knight = rng.chance(60), captive = rng.chance(15);
            const bool sleeps = allSleep || rng.chance(40), held = rng.chance(50);
            if (keep && seen.empty()) knight = captive = true; // with a number kept: the strongest Knight is in a Prison
            one.typeId = uint8_t(knight ? 22 : 7);
            creature[0x403] = uint8_t(1 + rng.below(4));
            if (keep && seen.empty()) creature[0x403] = 4;
            put<uint32_t>(creature, 0x25E, sleeps ? asleep[rng.below(uint32_t(asleep.size()))]
                                             : rng.chance(50) ? calm : training[rng.below(uint32_t(training.size()))]);
            put<uint32_t>(creature, 0x3E6, get<uint32_t>(creature, 0x3E6) & ~(0x8000u | 0x300000u | model::flagLeaving));
            put<uint32_t>(creature, 0x3EA, get<uint32_t>(creature, 0x3EA) & ~0x100u);
            put<int32_t>(creature, 0x37A, 0);
            put<int32_t>(creature, 0x3FF, 0);
            put<uint16_t>(creature, 0x3F9, 0);
            put<uint16_t>(creature, 0x3CB, captive ? enemyId : 0);
            put<uint16_t>(creature, 0x4A3, 0);
            put<int32_t>(creature, 0x2BC, 0);
            put<uint16_t>(get<uint8_t *>(creature, 0x370), 0x692, 500);
            put<int32_t>(creature, 0x40, std::max(model::fullHealth(one), 1)); // no level table in the bare image
            put<uint16_t>(creature, 0x46D, held || captive ? uint16_t(rng.below(300)) : 0xFFFF);
            seen.push_back({creature, knight, captive, sleeps, held});
        }
        // Keep at least: the strongest so many Knights are no creatures of an exchange (of one level the earlier in the keeper's
        // list). One in another player's Prison is none of those kept while the exchanges come first.
        for (size_t i = 0; i < seen.size(); ++i) {
            const Seen &one = seen[i];
            if (one.captive) continue;
            unsigned before = 0, withCaptives = 0;
            for (size_t k = 0; k < seen.size(); ++k) {
                const Seen &other = seen[k];
                if (k == i || !other.knight) continue;
                const bool stronger = other.creature[0x403] > one.creature[0x403] || (other.creature[0x403] == one.creature[0x403] && k < i);
                withCaptives += stronger;
                before += stronger && !(other.captive && use.hard.exchangesFirst);
            }
            const bool offerable = one.knight && one.creature[0x403] <= use.sacrificeMaxLevel, eligible = offerable && before >= keep;
            hardKeptKnights += offerable && !eligible;
            hardKeptCaptive += offerable && eligible != (withCaptives >= keep);
            anyEligible = anyEligible || eligible;
            anyTaken = anyTaken || (eligible && !one.sleeps && (use.hard.exchangesFirst || !one.held));
            fighters.push_back({one.creature, eligible});
        }
        if (fighters.empty()) return;
        testMemory.reset();
        testMemory.developmentMemory = {};
        testMemory.branchEvents.clear();
        testMemory.expelled.clear();
        testMemory.expelWaited.clear();
        const uint32_t tick = 5000 + rng.below(100000);
        testMemory.developmentMemory.sacrifice.exchanges = justMade;
        testMemory.developmentMemory.sacrifice.exchangeTick = tick - 10;
        testMemory.developmentMemory.sacrifice.awaitedSince = patience < 2 ? 0 : tick - (patience == 2 ? 300 + rng.below(300) : 600 + rng.below(100));
        put<uint32_t>(arena.clock, 4, tick);
        boundsLimit = 0xFFFFFFFFu;
        ++property.cases;
        auto &keeper = *reinterpret_cast<dk2::MyComputerPlayer *>(arena.computer);
        aao::recon::expelCreatures(keeper, 3, use);
        const bool offered = testMemory.eventCount("SACRIFICE_OFFERED") != 0;
        if (offered != (anyTaken && mana && due)) policyViolation(property, property.cases, "the exchange was not made with its creature at hand, or made without");
        if (!offered) {
            const bool waits = use.hard.exchangesFirst && mana && anyEligible && due && patience != 2;
            // Who goes first: one the Portal counts, then the lower level, then the list's order.
            std::vector<const uint8_t *> turns;
            for (const auto &[creature, eligible] : fighters)
                if (eligible) turns.push_back(creature);
            std::stable_sort(turns.begin(), turns.end(), [](const uint8_t *a, const uint8_t *b) {
                const bool first = get<uint32_t>(a, 0x3E6) & model::flagCounted, second = get<uint32_t>(b, 0x3E6) & model::flagCounted;
                return first != second ? first : a[0x403] < b[0x403];
            });
            if (turns.size() > use.hard.exchangeReserve) {
                turns.resize(use.hard.exchangeReserve);
                if (waits) ++hardRulesSeen[29];
            }
            if (patience == 2 && mana && anyEligible && due && use.hard.exchangesFirst) ++hardRulesSeen[30];
            const bool late = rng.chance(30);
            put<uint32_t>(arena.clock, 4, tick + (late ? 122 + rng.below(500) : 1 + rng.below(120)));
            for (const auto &[creature, eligible] : fighters) {
                put<uint16_t>(creature, 0x46D, 0xFFFF);
                put<uint32_t>(creature, 0x25E, calm);
            }
            aao::recon::trainingMoves(keeper, 60, use);
            for (const auto &[creature, eligible] : fighters) {
                const bool trains = get<uint32_t>(creature, 0x25E) == model::stateDropped;
                const bool stays = waits && !late && std::find(turns.begin(), turns.end(), creature) != turns.end();
                if (trains == stays)
                    policyViolation(property, property.cases, stays ? "a creature a pending exchange waits for was sent to train"
                                                                    : "a fighter no exchange waits for was kept from training");
            }
            ++hardRulesSeen[waits ? late ? 26 : 25 : 27];
        } else ++hardRulesSeen[28];
        boundsLimit = 3000;
        testMemory.developmentMemory = {};
        testMemory.branchEvents.clear();
        *at<uint16_t>(vaGoodPlayerId) = 0;
    }

    void hardRulesProperty(PolicyProperty &property, Rng &rng) {
        const uint32_t which = rng.below(100);
        if (which < 50) hardNeedScene(property, rng);
        else if (which < 62) hardTreasuryScene(property, rng);
        else if (which < 78) hardDevicesScene(property, rng);
        else hardWizardScene(property, rng);
        if (which % 3 == 0) hardTrainingScene(property, rng);
        if (which % 3 == 1) hardAwaitScene(property, rng);
    }

    // The rooms of the elite creatures' patterns. An ordinary Portal anywhere on the map, whoever owns it, can bring them;
    // Hero Portals cannot. Without an ordinary one the first Library is begun as an ordinary room and no pattern is laid round the
    // Combat Pit; with one, beside Hero Portals or not, the patterns are begun as ever.
    static const char *const heroPortalsNames[] = {"no Portal: the first Library", "an own Hero Portal: the first Library",
        "a neutral Hero Portal: the first Library", "a neutral Portal: the first Library", "a rival's Portal: the first Library",
        "an own Portal: the first Library", "a destroyed Portal: the first Library", "both kinds: the first Library",
        "no Portal: the Combat Pit", "an own Hero Portal: the Combat Pit", "a neutral Hero Portal: the Combat Pit",
        "a neutral Portal: the Combat Pit", "a rival's Portal: the Combat Pit", "an own Portal: the Combat Pit",
        "a destroyed Portal: the Combat Pit", "both kinds: the Combat Pit"};
    uint64_t heroPortalsSeen[std::size(heroPortalsNames)] = {};
    void heroPortalsProperty(PolicyProperty &property, Rng &rng) {
        Arguments arguments;
        prepare(Mode::TrainingMoves, rng, arguments);
        quietStubs();
        t24Field(rng);
        sceneAlliances(false);
        arena.script.sceneWorld = 1;
        const auto own = ownCreatures();
        if (own.size() < 4) return;
        for (int type = 1; type < 17; ++type) {
            put<uint16_t>(arena.roomData[type], 0x43F, 100);
            arena.roomData[type][0x43D] |= 0x80;
            arena.script.availability[type] = 3;
        }
        put<uint16_t>(arena.neutral, 0x36, 0);
        put<uint16_t>(arena.enemy, 0x36, 0);
        put<uint16_t>(arena.player, 0x132, 0);
        for (int y = 0; y < mapHeight; ++y)
            for (int x = 0; x < mapWidth; ++x) sceneTile(x, y, x < 1 || y < 1 || x > 30 || y > 30 ? 2 : 1, neutralId);
        arena.terrain[1][0x1CB] |= 1;
        arena.terrain[0][0x1CB] |= 1;
        eliteScene = EliteEngine{};
        EliteEngine &engine = eliteScene;
        const auto block = [&](uint8_t type, int x, int y, int w, int h) {
            for (int ty = y; ty < y + h; ++ty)
                for (int tx = x; tx < x + w; ++tx) {
                    sceneTile(tx, ty, 0, ownId);
                    engine.set(tx, ty, type);
                }
        };
        const bool pit = rng.chance(50);
        const unsigned portals = rng.below(8);
        block(5, 15, 15, 3, 3);
        if (pit) {
            block(6, 2, 2, 5, 5);
            block(2, 10, 2, 6, 5);
            block(1, 20, 2, 3, 3);
            block(16, 4, 13, 5, 5);
            block(13, 25, 7, 3, 3);
            block(4, 13, 24, 5, 5);
        }
        if (portals == 1) block(0x19, 26, 25, 3, 3);
        if (portals == 5) block(3, 26, 25, 3, 3);
        put<uint16_t>(arena.player, 0xB43, 16);
        put<uint16_t>(arena.player, 0xB45, 16);
        engine.x1 = engine.y1 = 31;
        for (int i = 0; i < modelDefinitions; ++i) {
            uint8_t *const definition = arena.definitions[i];
            put<uint32_t>(definition, 0x686, (get<uint32_t>(definition, 0x686) & ~0x8000001u) | (i == 0 ? model::definitionWorker : 0u));
            definition[0x770] = uint8_t(100 + i);
            definition[0x771] = uint8_t(i != 0);
        }
        for (size_t i = 0; i < own.size(); ++i) {
            put<uint8_t *>(own[i], 0x370, arena.definitions[i ? 1 : 0]);
            own[i][0x36F] = i ? 5 : 1;
            put<int32_t>(own[i], 0x40, 100);
            put<uint16_t>(own[i], 0x3B7, 0x200);
            put<uint16_t>(own[i], 0x3CB, 0);
            put<uint32_t>(own[i], 0x470, 0);
        }
        for (auto &creature : arena.creatures)
            if (get<uint16_t>(creature, 4) && get<uint16_t>(creature, 0x28) != ownId) moveToTile(creature, 0, 0);
        put<int32_t>(arena.player, 0x1109 + 4, 0);
        put<int32_t>(arena.player, 0x1109 + 0xC, 0);
        for (int i = 0; i < 47; ++i) put<uint32_t>(arena.player, 0xFCE + 4 * i, 0);
        uint8_t *const levelTables = reinterpret_cast<uint8_t *>(dk2::g_pObj6F2550);
        const uint32_t kept[4] = {get<uint32_t>(levelTables, 0), get<uint32_t>(levelTables, 0x40), get<uint32_t>(levelTables, 0x54),
                                  get<uint32_t>(levelTables, 0x58)};
        put<uint32_t>(levelTables, 0, 25);
        put<uint32_t>(levelTables, 0x40, 4);
        put<uint32_t>(levelTables, 0x54, 3000);
        put<uint32_t>(levelTables, 0x58, 1000);
        const uint8_t *const roomIds = at<uint8_t>(vaSceneObjects + uint32_t(roomIdBase) * 4);
        const std::vector<uint8_t> roomsBefore(roomIds, roomIds + 4 * roomSlots);
        const uint32_t tick = 5000 + rng.below(100000);
        put<uint32_t>(arena.clock, 4, tick);
        put<int32_t>(arena.player, 0x7E, 1000);
        sceneKeeper(0, 0, 15, 15, 15, 15);
        aao::recon::Use use = reconstructedUse();
        use.memory = &testMemory;
        use.scheduler = use.heartCentred = use.validatePlots = use.routePlanner = use.openHeartRing = true;
        use.extendedConnectionTiles = use.farConnectionTiles = 40;
        use.upkeepSafeTiles = 3;
        use.freeRoomTiles = false;
        use.elite = true;
        use.elitePriority[34 - 32] = pit ? 0 : 1;
        use.elitePriority[43 - 32] = 2;
        use.eliteWaitLimitTicks = 1500;
        auto &hard = use.hard;
        hard.rooms = hard.eliteLayouts = true;
        for (const uint8_t type : {uint8_t(6), uint8_t(2), uint8_t(1), uint8_t(16), uint8_t(13), uint8_t(4)}) {
            hard.primary[hard.primaryCount++] = type;
            use.roomTargetArea[type] = 9;
        }
        hard.parallelRooms = hard.tilesPerTick = 1;
        hard.lairMaximum = 30;
        hard.libraryTiles = hard.combatPitTiles = 25;
        hard.templeTiles = 9;
        hard.layoutsAfter = 0;
        hard.secondaryWaitTicks = 100;
        testMemory.reset();
        testMemory.developmentMemory = {};
        testMemory.armyMemory = {};
        testMemory.branchEvents.clear();
        std::set<uint32_t> tasks;
        const auto finish = [&] {
            eliteEngine = nullptr;
            digTasksForTest = nullptr;
            put<uint32_t>(levelTables, 0, kept[0]);
            put<uint32_t>(levelTables, 0x40, kept[1]);
            put<uint32_t>(levelTables, 0x54, kept[2]);
            put<uint32_t>(levelTables, 0x58, kept[3]);
            std::memcpy(at<uint8_t>(vaSceneObjects + uint32_t(roomIdBase) * 4), roomsBefore.data(), roomsBefore.size());
            boundsLimit = 3000;
            testMemory.reset();
            testMemory.developmentMemory = {};
            testMemory.branchEvents.clear();
            *at<uint16_t>(vaGoodPlayerId) = 0;
        };
        if (!engine.rebuild()) {
            finish();
            return;
        }
        // The Portals of others: a room object of the neutral player or the rival, and its nine tiles.
        const auto foreign = [&](unsigned slot, uint8_t type, uint8_t *owner, uint16_t ownerId, int x, int y, bool destroyed) {
            uint8_t *const room = arena.rooms[slot];
            const uint16_t id = uint16_t(roomIdBase + slot);
            *at<uint8_t *>(vaSceneObjects + uint32_t(id) * 4) = room;
            std::memset(room, 0, sizeof(arena.rooms[0]));
            put<uint16_t>(room, 4, id);
            room[0x18] = type;
            room[0x9A] = destroyed ? 1 : 0;
            put<uint16_t>(room, 0x1D, ownerId);
            put<uint32_t>(room, 0x27, uint32_t(y + 1) << 16 | uint32_t(x + 1));
            put<uint16_t>(room, 0xA7, 9);
            put<uint16_t>(room, 8, get<uint16_t>(owner, 0x36));
            put<uint16_t>(owner, 0x36, id);
            for (int ty = y; ty < y + 3; ++ty)
                for (int tx = x; tx < x + 3; ++tx) {
                    sceneTile(tx, ty, 0, ownerId);
                    if (!destroyed) put<uint16_t>(element(tx, ty), 2, id);
                }
        };
        if (portals == 2 || portals == 7) foreign(roomSlots - 1, 0x19, arena.neutral, neutralId, 26, 20, false);
        if (portals == 3 || portals == 7) foreign(roomSlots - 2, 3, arena.neutral, neutralId, 26, 25, false);
        if (portals == 4) foreign(roomSlots - 2, 3, arena.enemy, enemyId, 26, 25, false);
        if (portals == 6) foreign(roomSlots - 2, 3, arena.neutral, neutralId, 26, 25, true);
        const bool ordinary = portals == 3 || portals == 4 || portals == 5 || portals == 7;
        boundsLimit = 0xFFFFFFFFu;
        eliteEngine = &engine;
        digTasksForTest = &tasks;
        trace.clear();
        ++property.cases;
        aao::recon::buildBesideSlot(*reinterpret_cast<dk2::MyComputerPlayer *>(arena.computer), 1, use);
        unsigned patterns = 0, rooms = 0;
        for (const auto &work : testMemory.developmentMemory.hard.works) {
            patterns += work.kind == 3 && work.elite == (pit ? 43 : 34);
            rooms += work.kind == 1 && work.type == 6;
        }
        if (patterns != unsigned(ordinary))
            policyViolation(property, property.cases, ordinary ? "a pattern was left out although a Portal can bring its creature"
                                                               : "a pattern was begun for a creature no Portal can bring");
        if (!pit && rooms != unsigned(!ordinary)) policyViolation(property, property.cases, "the first Library was not begun as an ordinary room");
        if ((testMemory.eventCount("ELITE_LAYOUT_LEFT_OUT") != 0) != !ordinary)
            policyViolation(property, property.cases, "the pattern left out was not recorded, or another was");
        property.fired += !ordinary;
        ++heroPortalsSeen[(pit ? 8 : 0) + portals];
        finish();
    }

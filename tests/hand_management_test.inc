// Created and maintained by GeroyAnekdotov.
// Copyright (c) 2026 GeroyAnekdotov.
// Part of native_ai_equivalence.cpp: the property of [hard_strategy.hand] (src/hand_management.inc).
//
// A field with a Hatchery, a Treasury, a Lair, a Library and a Combat Pit, any of which may be missing or of no use now, and
// the keeper's creatures on their ways to them. What the hand should do is worked out here a second time, from the
// descriptions of the entries: every creature's errand, whether it may be taken, whether the way is long enough, and of these
// the first by priority and way, as many as the entries and the budget allow. The hand has to make exactly those moves, each
// into the right room, and nothing else in the scene may change. Then the Imps that brought their gold home go back to their
// mines, and a creature just moved is left alone.
    uint64_t handSeen[22] = {};
    void hardHandProperty(PolicyProperty &property, Rng &rng) {
        Arguments arguments;
        prepare(Mode::TrainingMoves, rng, arguments);
        quietStubs();
        t24Field(rng);
        sceneThreatTables();
        arena.script.refuseDensity = 0;
        arena.script.slotDensity = 255;
        const auto rooms = roomsOf(arena.player);
        const auto own = ownCreatures();
        if (rooms.empty() || own.size() < 4) return;
        for (uint8_t *room : rooms) room[0x18] = 0x1F, room[0x9A] = 1;
        arena.computer[0x98] = 0;
        arena.computer[0x4C4] = 50;
        uint8_t &cap = *at<uint8_t>(0x006F2976), &limit = *at<uint8_t>(0x006F28FC);
        uint8_t *const levelTables = reinterpret_cast<uint8_t *>(dk2::g_pObj6F2550);
        const uint16_t calm = t24CalmState();
        struct Guard { // what of the image the scene changes
            uint8_t &cap, &limit, *tables;
            int32_t *idle;
            uint8_t was, limitWas;
            int32_t tileWas, idleWas;
            uint8_t presentWas = *at<uint8_t>(vaObjectPresence + objectIdBase), *objectWas = sceneObject(objectIdBase);
            ~Guard() {
                cap = was;
                limit = limitWas;
                if (tables) put<int32_t>(tables, 0x54, tileWas);
                *idle = idleWas;
                *at<uint8_t>(vaObjectPresence + objectIdBase) = presentWas;
                *at<uint8_t *>(vaSceneObjects + objectIdBase * 4u) = objectWas;
                boundsLimit = 3000;
                testMemory.developmentMemory = {};
                testMemory.armyMemory = {};
                testMemory.branchEvents.clear();
                *at<uint16_t>(vaGoodPlayerId) = 0;
            }
        } guard{cap, limit, levelTables,
            reinterpret_cast<int32_t *>(at<uint8_t>(vaStateGroups) + at<uint8_t>(vaStateEntries + calm * 25)[0x17] * 64u + 0x3C),
            cap, limit, levelTables ? get<int32_t>(levelTables, 0x54) : 0, 0};
        guard.idleWas = *guard.idle;
        *guard.idle = 5; // a creature in the calm state stands idle
        cap = 11;
        limit = 4;
        if (!levelTables) return;
        put<int32_t>(levelTables, 0x54, 3000);

        // The rooms.
        struct Place {
            uint8_t type;
            int x, y, side;
            uint8_t *room = nullptr;
        } places[] = {{4, 4, 4, 3}, {1, 23, 4, 3}, {2, 23, 22, 3}, {6, 4, 21, 4}, {16, 12, 12, 6}};
        enum { Food, Gold, Beds, Books, Pit };
        unsigned next = rng.below(5);
        for (size_t i = 0; i < rooms.size() && i < 5; ++i, next = (next + 1) % 5) {
            if (rng.chance(8)) continue;
            Place &place = places[next];
            place.room = rooms[i];
            t24Room(place.room, place.type, place.x, place.y, place.side, place.side);
            place.room[0x2D] = uint8_t(place.x);
            place.room[0x2E] = uint8_t(place.y);
            const int tiles = place.side * place.side;
            for (int k = 0; k < tiles; ++k) {
                uint8_t *const tile = element(place.x + k % place.side, place.y + k / place.side);
                tile[4] = uint8_t(k + 1 < tiles ? place.x + (k + 1) % place.side : 0);
                tile[5] = uint8_t(k + 1 < tiles ? place.y + (k + 1) / place.side : 0);
            }
        }
        const bool food = places[Food].room && rng.chance(80), beds = places[Beds].room && rng.chance(75);
        const uint32_t stored = rng.chance(20) ? 0 : rng.chance(80) ? 500 + rng.below(20000) : 27000;
        if (places[Food].room) put<uint16_t>(places[Food].room, 0xC, food ? 0x345 : 0);
        if (places[Gold].room) put<uint32_t>(places[Gold].room, 0x49, stored);
        if (places[Beds].room) {
            put<uint16_t>(places[Beds].room, 0x67, 9);
            put<uint16_t>(places[Beds].room, 0x6B, beds ? uint16_t(rng.below(9)) : uint16_t(9));
            moveToTile(arena.objects[0], places[Beds].x + 1, places[Beds].y + 1);
        }
        put<uint32_t>(arena.objects[0], 0x12, model::thingIsObject);
        const bool bedStands = rng.chance(85); // else the creature's bed is gone
        *at<uint8_t>(vaObjectPresence + objectIdBase) = bedStands;
        *at<uint8_t *>(vaSceneObjects + objectIdBase * 4u) = bedStands ? arena.objects[0] : nullptr;

        aao::recon::Use use = reconstructedUse();
        use.memory = &testMemory;
        use.trainingMoves = use.combatPitFirst = true;
        use.trainToLevel = 10;
        auto &hard = use.hard;
        hard.hand = rng.chance(93);
        hard.handMoves = 1 + rng.below(4);
        hard.handWalk = 2 + rng.below(8);
        hard.handImpWalk = 2 + rng.below(8);
        hard.handAgainTicks = 10 + rng.below(100);
        hard.handImpAgainTicks = 4 + rng.below(60); // an Imp has a pause of its own
        for (uint8_t &priority : hard.handPriority) priority = rng.chance(12) ? 0 : uint8_t(1 + rng.below(6));
        // One scene in three (no draw: the scenes stay): a spell is still to be researched, and creature type 5 researches. As
        // the training moves see it, such a creature is kept for the Library: the hand does not carry it to the Combat Pit.
        const bool researchFirst = property.cases % 3 == 1;
        if (researchFirst) {
            use.research = true;
            use.researchCreatures = 1ull << 5;
            use.researchLevel = 1;
            use.researchStallTicks = 100000;
            use.researchSpells = 0x1FFE;
            for (int i = 0; i < 12; ++i) {
                arena.spellData[i][0x75] = uint8_t(i + 1);
                arena.spells[i][0] = uint8_t(i + 1);
                put<int32_t>(arena.spells[i], 1, i == 3 ? 2 : 3); // one spell can be researched, the others are known
            }
            put<uint32_t>(arena.world, 0x1604, uint32_t(reinterpret_cast<uintptr_t>(arena.spellData)));
            put<int32_t>(arena.world, 0x160C, 12);
            put<int32_t>(arena.player, 0x6E, 12);
            put<uint32_t>(arena.player, 0x72, uint32_t(reinterpret_cast<uintptr_t>(arena.spells)));
        }
        const char budget = char(rng.below(6)), reserve = char(rng.below(3));
        const bool handFull = rng.chance(5);

        uint16_t foreign = 0;
        for (const auto &other : arena.creatures)
            if (get<uint16_t>(other, 4) && get<uint16_t>(other, 0x28) != ownId) foreign = get<uint16_t>(other, 4);
        uint16_t walk = 0, sleeps = 0;
        for (uint32_t state = 1; state < modelStates; ++state) {
            const uint8_t *const entry = at<uint8_t>(vaStateEntries + state * 25);
            if (!walk && entry[0x17] == 2 && entry[0x16] != 7 && state != model::stateDropped && state != 0x33 && state != 0x34) walk = uint16_t(state);
            if (!sleeps && entry[0x16] == 7) sleeps = uint16_t(state);
        }
        uint8_t *const impKind = get<uint8_t *>(own[0], 0x370);
        impKind[0x686] = uint8_t(impKind[0x686] | model::definitionWorker);

        // The creatures, and what the hand should think of each: the kind of its errand (as the priorities stand), where to,
        // and the shortest way worth it.
        struct One {
            uint8_t *creature;
            int kind = -1, room = -1, toX = 0, toY = 0, fromX, fromY;
            unsigned least = 0, order = 0, distance2 = 0;
            bool loaded = false;
        };
        std::vector<One> all;
        // Two scenes in five: the army is out with every second creature, or one of them is the offering under way. The hand
        // sends neither to train or to research; every other way of theirs it spares like anybody's.
        const unsigned busy = unsigned(property.cases % 5);
        std::vector<const uint8_t *> soldiers;
        const uint8_t *offering = nullptr, *carried = nullptr;
        for (uint8_t *creature : own) {
            makeLiftable(rng, creature);
            One one{creature};
            one.order = unsigned(all.size());
            one.fromX = 3 + int(rng.below(26));
            one.fromY = 3 + int(rng.below(26));
            moveToTile(creature, one.fromX, one.fromY);
            auto &thing = *reinterpret_cast<dk2::CCreature *>(creature);
            const bool imp = modelWorker(creature);
            put<uint32_t>(creature, 0x3E6, get<uint32_t>(creature, 0x3E6) & ~(0x300000u | 0x8000u | model::flagLeaving));
            put<int32_t>(creature, 0x37A, 0);
            put<uint16_t>(creature, 0x3F9, 0);
            put<uint16_t>(creature, 0x3CB, 0);
            put<uint16_t>(creature, 0x4A3, 0);
            put<uint16_t>(creature, 0x3C5, 0);
            put<int32_t>(creature, 0x3FB, 0);
            put<int32_t>(creature, 0x2BC, 0);
            put<uint16_t>(creature, 0x3B7, 0);
            put<uint32_t>(creature, 0x28A, 0); // content: its mood makes no job of its own
            thing.typeId = uint8_t(imp ? 1 : 5 + rng.below(3));
            creature[0x403] = uint8_t(1 + rng.below(9));
            put<uint16_t>(get<uint8_t *>(creature, 0x370), 0x692, 500);
            const uint32_t stun = get<uint32_t>(get<uint8_t *>(creature, 0x370), 0x74C) % 25;
            put<uint32_t>(get<uint8_t *>(creature, 0x370), 0x74C, stun);
            const uint32_t what = rng.below(imp ? 4 : 9);
            if (!imp && rng.chance(what == 4 ? 80 : 30)) creature[0x403] = 1; // the bare image has a health for this level only
            const int32_t full = std::max(model::fullHealth(thing), 2);
            const bool hurt = rng.chance(what == 4 ? 70 : 25);
            put<int32_t>(creature, 0x40, hurt ? std::max(full * 2 / 5, 1) : full);
            const bool below = get<int32_t>(creature, 0x40) < int32_t(50u * uint32_t(model::fullHealth(thing)) / 100u);
            const auto goes = [&](uint16_t goal) {
                put<uint32_t>(creature, 0x25E, walk);
                thing.cstate.utilityNewState = goal;
            };
            const auto to = [&](int kind, int room, bool there) {
                if (!places[room].room || !there) return;
                one.kind = kind;
                one.room = room;
                one.toX = places[room].x + places[room].side / 2;
                one.toY = places[room].y + places[room].side / 2;
            };
            const auto inside = [&](int room) {
                const Place &place = places[room];
                return place.room && one.fromX >= place.x && one.fromY >= place.y && one.fromX < place.x + place.side && one.fromY < place.y + place.side;
            };
            put<uint32_t>(creature, 0x25E, calm);
            one.least = hard.handWalk + stun / 3;
            if (imp) {
                one.least = hard.handImpWalk;
                if (what < 2) { // with gold, on its way to a Treasury
                    put<int32_t>(creature, 0x3FB, 100);
                    goes(rng.chance(80) ? 28 : 26);
                    one.loaded = thing.cstate.utilityNewState == 28;
                    if (one.loaded) to(5, Gold, stored < 27000);
                } else if (what == 2) { // to a mine far away
                    goes(26);
                    const int mineX = 15, mineY = 25;
                    sceneTile(mineX, mineY, 1, neutralId);
                    put<int32_t>(creature, 0x24E + 0x8C, mineX);
                    put<int32_t>(creature, 0x24E + 0x90, mineY);
                    int best = 1 << 30; // the ground beside it that is nearest to the Imp, in the order right, left, below, above
                    static constexpr int sides[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
                    for (const auto &side : sides) {
                        const int x = mineX + side[0], y = mineY + side[1];
                        const int away = (x - one.fromX) * (x - one.fromX) + (y - one.fromY) * (y - one.fromY);
                        if (away >= best) continue;
                        best = away;
                        one.kind = 5;
                        one.room = 5; // no room: the tile itself
                        one.toX = x;
                        one.toY = y;
                    }
                }
            } else {
                if (what == 0) goes(92), to(2, Food, food && !inside(Food));
                else if (what == 1) goes(188), to(2, Gold, stored != 0 && !inside(Gold));
                else if (what == 2) goes(80), to(1, Beds, beds && !inside(Beds));
                else if (what == 3 || what == 4) {
                    if (places[Beds].room) put<uint16_t>(creature, 0x3B7, uint16_t(objectIdBase));
                    if (what == 3) goes(81), to(2, Beds, bedStands);
                    else to(0, Beds, below && bedStands); // it stands about, hurt
                } else if (what == 5) goes(53), to(4, Books, true);
                else if (what == 6 || what == 7) {
                    goes(138), to(3, Pit, !below);
                    one.least = hard.handWalk; // no stun on the floor of the Pit
                }
            }
            // One in ten each: moved a moment ago, held by another player, in a fight, asleep, on its way out.
            const uint32_t bar = rng.below(50);
            const uint32_t pause = imp ? hard.handImpAgainTicks : hard.handAgainTicks;
            put<uint16_t>(creature, 0x46D, bar < 5 ? uint16_t(rng.below(pause + 1)) : uint16_t(pause + 1 + rng.below(300)));
            if (imp && bar >= 5 && get<uint16_t>(creature, 0x46D) <= hard.handAgainTicks) ++handSeen[18];
            if (bar >= 5 && bar < 10) put<uint16_t>(creature, 0x3CB, enemyId);
            if (bar >= 10 && bar < 15 && foreign && !imp) put<int32_t>(creature, 0x37A, 1), put<uint16_t>(creature, 0x3F9, foreign);
            if (bar >= 10 && bar < 15 && imp) put<int32_t>(creature, 0x37A, 1);
            if (bar >= 15 && bar < 18 && sleeps) put<uint32_t>(creature, 0x25E, sleeps);
            if (bar >= 18 && bar < 21) put<uint32_t>(creature, 0x3E6, get<uint32_t>(creature, 0x3E6) | model::flagLeaving);
            const bool barred = bar < 10 || (bar < 15 && (imp || foreign)) || (bar >= 15 && bar < 18 && sleeps) || (bar >= 18 && bar < 21);
            const uint32_t state = get<uint32_t>(creature, 0x25E);
            const bool taken = !barred && get<int32_t>(creature, 0x40) > 0 && !mirrorStateInSet(thing) && mirrorCanBePicked(thing, ownId) &&
                at<uint8_t>(vaStateEntries + state * 25)[0x16] != 7;
            one.distance2 = unsigned((one.toX - one.fromX) * (one.toX - one.fromX) + (one.toY - one.fromY) * (one.toY - one.fromY));
            if (one.kind >= 0 && (!taken || !hard.handPriority[one.kind] || one.distance2 < one.least * one.least)) {
                ++handSeen[!taken ? 0 : !hard.handPriority[one.kind] ? 1 : 2];
                one.kind = -1;
            }
            if ((one.kind == 3 || one.kind == 4) && (busy == 1 ? one.order % 2 == 0 : busy == 2 && !offering)) {
                if (busy == 1) soldiers.push_back(creature);
                else offering = creature;
                ++handSeen[busy == 1 ? 15 : 16];
                one.kind = -1;
            }
            // A researcher the required research keeps is not carried to the Combat Pit.
            if (researchFirst && one.kind == 3 && places[Books].room && thing.typeId == 5) {
                ++handSeen[21];
                one.kind = -1;
            }
            // An Imp the Imp logistics carried a moment ago is theirs (one case of four; no draw: the scenes stay).
            if (imp && one.kind == 5 && !carried && property.cases % 4 == 2) {
                carried = creature;
                ++handSeen[20];
                one.kind = -1;
            }
            all.push_back(one);
        }
        // Tiles under a mine may have been changed: the ground of every creature is the keeper's, or it is left out here.
        std::vector<One> wanted;
        for (const One &one : all)
            if (one.kind >= 0) wanted.push_back(one);
        std::stable_sort(wanted.begin(), wanted.end(), [&](const One &a, const One &b) {
            const int first = hard.handPriority[a.kind], second = hard.handPriority[b.kind];
            return first != second ? first < second : a.distance2 > b.distance2;
        });
        size_t moves = budget > reserve ? size_t(budget - reserve) : 0;
        moves = std::min({moves, size_t(hard.handMoves), wanted.size()});
        if (!hard.hand || handFull) moves = 0;
        arena.player[0x1BF] = handFull ? 1 : 0;
        arena.player[0x1C0] = 8;

        testMemory.reset();
        testMemory.developmentMemory = {};
        testMemory.armyMemory = {};
        testMemory.branchEvents.clear();
        if (busy == 1) {
            auto &army = testMemory.armyMemory;
            using Army = aao::recon::Memory::ArmyOperation;
            use.army = true;
            use.armyMinimumLevel = 1;
            use.armyMinimumHealthPercent = 0;
            army.phase = Army::Phase::Fighting;
            army.sized = true;
            for (const uint8_t *creature : soldiers)
                if (army.groupCount < Army::groupSlots) {
                    army.group[army.groupCount].tag = get<uint16_t>(creature, 4);
                    army.group[army.groupCount++].type = reinterpret_cast<const dk2::CCreature *>(creature)->typeId;
                }
        } else if (offering) {
            use.sacrifice = true;
            use.templeExchange = uint64_t(1) << 40; // the rules of the Temple hold; a type nobody has
            use.replenishTicks = 1;
            testMemory.developmentMemory.sacrifice.active = true;
            testMemory.developmentMemory.sacrifice.tag = get<uint16_t>(offering, 4);
        }
        uint32_t tick = 5000 + rng.below(100000);
        put<uint32_t>(arena.clock, 4, tick);
        if (carried) {
            use.impLogistics = true;
            use.logisticsPerImpTicks = 100;
            testMemory.developmentMemory.impLogistics.sent[0].imp = get<uint16_t>(carried, 4);
            testMemory.developmentMemory.impLogistics.sent[0].tick = tick - 5;
        }
        boundsLimit = 0xFFFFFFFFu;
        trace.clear();
        static Arena before;
        std::memcpy(&before, &arena, sizeof(arena));
        auto &keeper = *reinterpret_cast<dk2::MyComputerPlayer *>(arena.computer);
        ++property.cases;
        const char left = aao::recon::manageHand(keeper, budget, reserve, use);
        if (left != char(budget - char(moves))) policyViolation(property, property.cases, "the hand did not cost one action for each move");
        const auto dropped = [](const uint8_t *creature) { return get<uint32_t>(creature, 0x25E) == model::stateDropped; };
        const auto dropTile = [](const uint8_t *creature) {
            return std::pair<int, int>(get<int32_t>(creature, 0xF6) >> 12, get<int32_t>(creature, 0xFA) >> 12);
        };
        for (const One &one : all) {
            bool chosen = false;
            for (size_t i = 0; i < moves; ++i) chosen = chosen || wanted[i].creature == one.creature;
            if (dropped(one.creature) != chosen) {
                policyViolation(property, property.cases, chosen ? "the hand left a creature whose turn it was" : "the hand moved a creature it should leave");
                continue;
            }
            if (!chosen) {
                if (std::memcmp(one.creature, before.creatures[0] + (one.creature - arena.creatures[0]), sizeof(arena.creatures[0])) != 0)
                    policyViolation(property, property.cases, "the hand changed a creature it left");
                continue;
            }
            const auto [x, y] = dropTile(one.creature);
            const bool right = one.room == 5 ? x == one.toX && y == one.toY
                : x >= places[one.room].x && y >= places[one.room].y && x < places[one.room].x + places[one.room].side &&
                    y < places[one.room].y + places[one.room].side;
            if (!right) policyViolation(property, property.cases, "the hand set a creature down in the wrong place");
            ++handSeen[3 + one.kind];
            if (one.kind == 2 && one.room == Beds && (x != places[Beds].x + 1 || y != places[Beds].y + 1))
                policyViolation(property, property.cases, "a creature was not laid down at its own bed");
        }
        property.fired += moves != 0;
        if (!hard.hand) ++handSeen[9];
        if (handFull) ++handSeen[10];
        if (hard.hand && !handFull && wanted.size() > moves) ++handSeen[moves < size_t(hard.handMoves) ? 11 : 12];
        if (!moves) return;

        // A moment later: whoever was moved is left alone, though it is on the same way again, but an Imp that has handed its
        // gold in goes back to where it came from.
        put<uint32_t>(arena.clock, 4, tick += 9 + rng.below(20));
        const One *back = nullptr;
        for (const One &one : all) {
            if (dropped(one.creature)) {
                put<uint32_t>(one.creature, 0x25E, get<uint32_t>(before.creatures[0] + (one.creature - arena.creatures[0]), 0x25E));
                const auto [x, y] = dropTile(one.creature);
                if (one.loaded && !back) { // it stands on the Treasury, its hands empty
                    back = &one;
                    moveToTile(one.creature, x, y);
                    put<uint32_t>(one.creature, 0x25E, 10);
                    put<int32_t>(one.creature, 0x3FB, 0);
                }
            } else {
                put<uint32_t>(one.creature, 0x25E, calm);
                put<int32_t>(one.creature, 0x40, std::max(model::fullHealth(*reinterpret_cast<dk2::CCreature *>(one.creature)), 1));
            }
            put<uint16_t>(one.creature, 0x46D, uint16_t(std::max(hard.handAgainTicks, 29u) + 1));
        }
        arena.player[0x1BF] = 0;
        for (uint8_t &priority : hard.handPriority) priority = 1;
        hard.handMoves = 8;
        const bool pause = property.cases % 3 == 0; // the Imps' own pause has not passed yet
        hard.handImpAgainTicks = pause ? 29 : 8;
        // haul_ticks: in one case of four the time to carry an Imp back is over (no draw: the scenes stay).
        const bool hauled = property.cases % 4 == 3;
        hard.handHaulTicks = hauled ? 8 : 120;
        aao::recon::manageHand(keeper, 12, 0, use);
        for (const One &one : all) {
            const bool wouldGoBack = &one == back && !(sceneFlags(one.fromX, one.fromY) & 0x181) &&
                (get<uint16_t>(element(one.fromX, one.fromY), 8) & 0xFFF) == ownId && !t24RoomAt(one.fromX, one.fromY) &&
                [&] {
                    const auto [x, y] = std::pair<int, int>(get<int32_t>(one.creature, 0x1A) >> 12, get<int32_t>(one.creature, 0x1E) >> 12);
                    const int dx = x - one.fromX, dy = y - one.fromY;
                    return unsigned(dx * dx + dy * dy) >= hard.handImpWalk * hard.handImpWalk;
                }();
            const bool goesBack = wouldGoBack && !pause && !hauled;
            handSeen[17] += wouldGoBack && pause;
            handSeen[19] += wouldGoBack && !pause && hauled;
            if (&one == back && t24RoomAt(one.fromX, one.fromY)) continue; // it had stood in a room: some of them are no mine
            const bool imp = modelWorker(one.creature);
            if (imp && &one != back) continue; // Imps have a short pause of their own
            if (dropped(one.creature) != goesBack)
                policyViolation(property, property.cases, goesBack ? "an Imp was not carried back to its mine" : "a creature was moved again a moment later");
            else if (goesBack && dropTile(one.creature) != std::pair<int, int>(one.fromX, one.fromY))
                policyViolation(property, property.cases, "an Imp was carried back to another place than its mine");
            if (goesBack) ++handSeen[13];
            else if (!imp) ++handSeen[14];
        }
        // The summary of the time: every move is in it, by its job.
        testMemory.branchEvents.clear();
        put<uint32_t>(arena.clock, 4, tick + 600);
        aao::recon::manageHand(keeper, 0, 0, use);
        if (testMemory.eventCount("HAND_SUMMARY") != 1) policyViolation(property, property.cases, "the hand's work was not summed up");
    }
    static const char *const handNames[] = {"a creature not to be taken", "a kind switched off", "a way too short", "a hurt one laid in its bed",
        "a new one brought to a Lair", "food, bed or pay", "a fighter to the Pit", "a researcher to the Library", "an Imp with gold, or to its mine",
        "the switch off", "a full hand", "more errands than the budget", "more errands than moves_per_tick", "an Imp back at its mine",
        "left alone after a move", "a fighter of the army", "an offering", "an Imp in its pause",
        "an Imp taken within the creatures' pause", "an Imp no longer carried back after haul_ticks",
            "an Imp the logistics carried a moment ago", "a researcher kept for the Library, on its way to the Pit"};

// Created and maintained by GeroyAnekdotov.
// Copyright (c) 2026 GeroyAnekdotov.
// Part of native_ai_equivalence.cpp: the properties of [expansion] claim_land and [spells] create_gold
// (src/land_and_gold.inc).
//
// claim_land: a field of random ground (floor, earth, rock, water, lava, gold, gems, land and walls of the heroes or of a
// rival) round a Heart, and no other objective to pursue. What the keeper reaches and which stretch of free land is nearest
// is worked out here a second time, by repeated relaxation in place of the queue. The step has to take exactly such a
// stretch, or none when a rival can be reached, when finite gold is wanted and in reach, or when nothing fits; and it has to
// forget the failures when, and only when, it reaches more ground than at the look before.
//
// Land is what the keeper can make its own: the steps are counted a second time without the tiles nobody can own (a Hero
// Gate), and only floor reached so is land. A room on such floor that can be taken (a Lair of nobody or of the heroes) is
// land when no floor without a room is left; a Heart and a Portal never are. The way to the land leads over no tile nobody
// can own.
    uint64_t landSeen[30] = {};
    static const char *const landNames[] = {"a stretch of land taken", "the switch off", "a rival within reach", "gold wanted and in reach",
        "gold wanted and out of reach, land taken", "no stretch of land", "every stretch refused", "a nearer stretch refused",
        "a stretch of the heroes' land", "a way through the heroes' wall", "land that touches the keeper's own", "land under a room",
        "changed ground", "ground closed again", "a route whose land was taken", "a route whose land is still free",
        "nothing taken before the attack planner's turn",
        "land beside the keeper's own that nobody claims", "a room asked for first", "a deposit out of reach left alone", "a deposit out of reach tried again",
        "a barred tile opened out of reach, the failures kept",
        "floor behind a tile nobody can own, left alone", "a room taken as land", "a room left alone while floor without a room is free",
        "a way to the land round a tile nobody can own", "the Imps' time begun anew with the rooms' turn",
        "a Heart or a Portal, no land in the rooms' turn", "a failure in solid ground forgotten with the ground beside it",
        "a failure on ground that was within reach before, kept"};
    // A deposit no way leads to: tried once, then left alone for 300 ticks, and at once again when the ground has opened.
    void restingGoldScene(PolicyProperty &property, Rng &rng) {
        Arguments arguments;
        prepare(Mode::DepositScan, rng, arguments); // a map with gold
        quietStubs();
        aao::recon::Use use = reconstructedUse();
        use.memory = &testMemory;
        use.createGold = true; // no cast of the original beside it
        use.failedGoldSites = true;
        use.claimLand = rng.chance(85);
        testMemory.reset();
        testMemory.developmentMemory = {};
        auto &keeper = *reinterpret_cast<dk2::MyComputerPlayer *>(arena.computer);
        uint32_t tick = 5000 + rng.below(100000);
        const auto search = [&] { // is a route to a deposit begun, and is that deposit one that failed
            put<uint32_t>(arena.clock, 4, tick);
            put<uint32_t>(arena.computer, 0, get<uint32_t>(arena.computer, 0) & ~0x3C00000u);
            trace.clear();
            aao::recon::searchGold(keeper, use);
            const bool begun = phaseOf(get<uint32_t>(arena.computer, 0)) == 5;
            return begun ? TestMemory::failedSite(keeper.digRoomAtX, keeper.digRoomAtY) ? 2 : 1 : 0;
        };
        arena.script.allocFail = 0;
        put<uint32_t>(arena.world, 4, uint32_t(reinterpret_cast<uintptr_t>(arena.clock))); // the tick
        std::memcpy(&initial, &arena, sizeof(arena));
        ++property.cases;
        scanBuffersReused = true; // every search scans the deposits again
        const struct Restore {
            ~Restore() { scanBuffersReused = false; testMemory.developmentMemory = {}; }
        } restore;
        if (search() != 2) return; // no deposit, or one that can be reached
        const auto again = [&](uint32_t later) {
            std::memcpy(&arena, &initial, sizeof(arena));
            tick += later;
            return search();
        };
        const uint32_t soon = rng.below(300);
        const int second = again(soon);
        if (second != (use.claimLand ? 0 : 2)) policyViolation(property, property.cases, "a deposit nobody can reach was sought again at once");
        landSeen[19] += use.claimLand;
        if (rng.chance(50)) testMemory.developmentMemory.land.goldTried = false; // as after a change of the ground
        else tick += 300;
        if (again(0) != 2) policyViolation(property, property.cases, "a deposit out of reach was never tried again");
        ++landSeen[20];
    }
    void claimLandProperty(PolicyProperty &property, Rng &rng) {
        if (rng.chance(20)) return restingGoldScene(property, rng);
        Arguments arguments;
        for (int tries = 0; tries < 20 && (!tries || roomsOf(arena.player).empty()); ++tries) prepare(Mode::TrainingMoves, rng, arguments);
        quietStubs();
        arena.script.tallMap = false;
        put<int32_t>(arena.world, 0x9DA + 0xC, mapWidth);
        arena.script.modelCallees = 1;
        arena.script.actionCalls = 0;
        arena.script.actionLimit = 1000000;
        sceneTerrain();
        const auto rooms = roomsOf(arena.player);
        if (rooms.empty()) return;
        const bool heroes = rng.chance(65), foreign = heroes || rng.chance(45);
        sceneAlliances(heroes);
        scenePlayers();
        static constexpr uint8_t grounds[] = {2, 2, 2, 1, 1, 1, 3, 4};
        const uint8_t ground = grounds[rng.below(8)];
        for (int y = 0; y < mapHeight; ++y)
            for (int x = 0; x < mapWidth; ++x) {
                sceneTile(x, y, ground, neutralId);
                put<uint16_t>(element(x, y), 0, 0); // nothing stands on it
            }
        const auto neutralRooms = roomsOf(arena.neutral);
        // The room that stands on some of the floor: a Lair, which the Imps take with its floor (0, 2); a Hero Gate, which
        // nobody can own (1); a Heart or a Portal of somebody else, which stay what they are (3). In some scenes it stands on
        // all the floor that is not the keeper's.
        const unsigned variant = unsigned(property.cases % 20), roomScene = variant % 4;
        const uint8_t sceneRoomType = roomScene == 1 ? 23 : roomScene != 3 ? 2 : variant == 3 ? 3 : variant == 15 ? 0x19 : 5;
        const bool allRooms = variant % 5 == 2 || variant == 3 || variant == 15, oneTile = variant == 12 && !neutralRooms.empty();
        const unsigned fort = roomScene == 1 && !neutralRooms.empty() ? 1 + (variant / 4) % 2 : 0;
        arena.roomData[2][0x43D] |= 0x80;
        arena.roomData[23][0x43D] &= 0x7F;
        for (uint8_t *room : neutralRooms) {
            room[0x18] = sceneRoomType, room[0x9A] = 0;
            if (sceneRoomType == 3 || sceneRoomType == 0x19) put<uint16_t>(room, 0x1D, enemyId); // no Portal of nobody
        }
        const uint16_t sceneRoom = neutralRooms.empty() ? uint16_t(0) : uint16_t(get<uint16_t>(neutralRooms[0], 4) & 0xFFF);
        for (unsigned patch = 8 + rng.below(18); patch; --patch) {
            const uint32_t what = rng.below(100);
            const uint8_t type = what < 34 ? 0 : what < 44 ? 1 : what < 56 ? 0 : what < 66 ? 1 : what < 76 ? 2 : what < 82 ? 3 : what < 89 ? 4 : what < 95 ? 6 : 7;
            const uint16_t owner = what >= 44 && what < 66 && foreign ? enemyId : what < 3 ? ownId : neutralId;
            const uint16_t room = type == 0 && (owner == neutralId || (owner == enemyId && heroes)) && sceneRoom &&
                (allRooms || rng.chance(12)) ? sceneRoom : uint16_t(0);
            const int w = 1 + int(rng.below(7)), h = 1 + int(rng.below(5)), px = 1 + int(rng.below(30)), py = 1 + int(rng.below(30));
            for (int y = py; y < py + h && y < mapHeight - 1; ++y)
                for (int x = px; x < px + w && x < mapWidth - 1; ++x) {
                    sceneTile(x, y, type, owner);
                    put<uint16_t>(element(x, y), 2, room);
                }
        }
        // The keeper's own field with its Heart, the only room it has.
        const int heartX = 6 + int(rng.below(20)), heartY = 6 + int(rng.below(20));
        for (int y = heartY - 3; y <= heartY + 3; ++y)
            for (int x = heartX - 3; x <= heartX + 3; ++x) sceneTile(x, y, 0, ownId);
        t24Room(rooms[0], 5, heartX - 1, heartY - 1, 3, 3);
        put<uint16_t>(arena.player, 0x36, get<uint16_t>(rooms[0], 4));
        put<uint16_t>(rooms[0], 8, 0);
        put<uint16_t>(arena.player, 0xB43, uint16_t(heartX));
        put<uint16_t>(arena.player, 0xB45, uint16_t(heartY));
        // Forced ground east of the keeper's field. A fort: a tile nobody can own with free floor behind it, shut in by rock
        // (1) or with a second way through earth (2). One tile: the only floor without a room, beside the keeper's own, with
        // a room tile behind it.
        const int eastX = heartX + 4;
        const auto forced = [&](int dx, int dy, uint8_t type, uint16_t room) {
            if (eastX + dx > mapWidth - 2) return;
            sceneTile(eastX + dx, heartY + dy, type, neutralId);
            put<uint16_t>(element(eastX + dx, heartY + dy), 2, room);
        };
        if (fort) {
            for (int dy = -1; dy <= 1; ++dy)
                for (int dx = 0; dx <= 2; ++dx) forced(dx, dy, 2, 0);
            forced(0, 0, 0, sceneRoom);
            forced(1, 0, 0, 0);
            if (fort == 2) forced(0, -1, 1, 0), forced(1, -1, 1, 0);
        } else if (oneTile) {
            forced(0, 0, 0, 0);
            forced(1, 0, 0, sceneRoom);
        }
        arena.script.availability[8] = rng.chance(30) ? 3 : 0;
        arena.script.availability[0x11] = rng.chance(20) ? 3 : 0;
        const bool stone = arena.script.availability[0x11] == 3, wood = stone || arena.script.availability[8] == 3;

        auto &keeper = *reinterpret_cast<dk2::MyComputerPlayer *>(arena.computer);
        aao::recon::Use use = reconstructedUse();
        use.memory = &testMemory;
        use.expansion = use.routePlanner = use.doorBreach = true;
        use.claimLand = rng.chance(92);
        use.routeCosts.hostileWall = rng.chance(80) ? 5 + rng.below(40) : 0;
        use.objectiveCount = 1;
        use.objectives[0] = 1; // a Portal, and there is none
        const bool goldWanted = rng.chance(25);
        if (goldWanted) use.objectives[use.objectiveCount++] = 3;
        keeper.cplayer->money = goldWanted ? 100 : 20000;
        keeper.tendancyMoney = 9000;
        keeper.flagsFFFF |= 2;
        testMemory.reset();
        testMemory.developmentMemory = {};
        testMemory.branchEvents.clear();
        testMemory.dueAnswer = true;
        boundsLimit = 0xFFFFFFFFu;
        ++property.cases;
        const bool asksRoom = rng.chance(10); // a Lair, which this keeper has not
        if (asksRoom) use.guardedRooms.allCount = 1, use.guardedRooms.all[0] = 2;
        arena.script.availability[2] = 3;
        uint32_t tick = 5000 + rng.below(100000), leastTick = tick;
        unsigned least = 0;

        constexpr int side = 32, never = 1 << 20;
        static int steps[side][side], claim[side][side], label[side][side], reachBefore[side][side];
        // 0 barred to the walk, 1 passable, 2 free floor, 3 the keeper's floor, 4 a room that can be taken, 5 a tile nobody can own
        static uint8_t kind[side][side];
        unsigned barredBefore = 0, reachedBefore = 0;
        bool roomsBefore = false;
        const unsigned rounds = 1 + rng.below(3);
        for (unsigned round = 0; round < rounds; ++round) {
            // The Imps took the last floor without a room.
            if (round == 1 && oneTile && eastX <= mapWidth - 2) put<uint16_t>(element(eastX, heartY), 8, ownId);
            if (round) { // the ground changes: more of it opens, some of it closes, or nothing happens
                const uint32_t change = oneTile ? 0 : rng.below(3);
                for (unsigned n = change ? 1 + rng.below(8) : 0; n; --n) {
                    const int x = 1 + int(rng.below(30)), y = 1 + int(rng.below(30));
                    if (std::abs(x - heartX) <= 3 && std::abs(y - heartY) <= 3) continue;
                    sceneTile(x, y, change == 1 ? 0 : 2, neutralId);
                }
            }
            unsigned barred = 0;
            for (int y = 1; y < side - 1; ++y)
                for (int x = 1; x < side - 1; ++x) {
                    const uint8_t type = element(x, y)[0xA];
                    barred += type == 2 || type == 7 || (type == 3 && !wood) || (type == 4 && !stone);
                    const bool held = sceneOwner(x, y) == enemyId;
                    const bool room = (get<uint16_t>(element(x, y), 2) & 0xFFF) != 0;
                    uint8_t &here = kind[y][x];
                    if (type == 3) here = wood ? 1 : 0;
                    else if (type == 4) here = stone ? 1 : 0;
                    else if (held && !heroes) here = 0;
                    else if (type == 2 || type == 7) here = 0;
                    else if (type == 1 || type == 6) here = !held || use.routeCosts.hostileWall ? 1 : 0;
                    else here = sceneOwner(x, y) == ownId ? 3 : !room ? 2 : roomScene == 1 ? 5 : roomScene == 3 ? 1 : 4;
                    steps[y][x] = claim[y][x] = never;
                }
            // The Heart's own tiles are the keeper's whatever stands on them.
            steps[heartY][heartX] = claim[heartY][heartX] = 0;
            static constexpr int around[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
            for (bool changed = true; changed;) {
                changed = false;
                for (int y = 1; y < side - 1; ++y)
                    for (int x = 1; x < side - 1; ++x)
                        for (const auto &d : around) {
                            const int ox = x + d[0], oy = y + d[1];
                            if (ox < 1 || oy < 1 || ox > side - 2 || oy > side - 2 || !kind[y][x] || !kind[oy][ox]) continue;
                            if (steps[oy][ox] + 1 < steps[y][x]) steps[y][x] = steps[oy][ox] + 1, changed = true;
                            if (kind[y][x] != 5 && kind[oy][ox] != 5 && claim[oy][ox] + 1 < claim[y][x])
                                claim[y][x] = claim[oy][ox] + 1, changed = true;
                        }
            }
            // The land: floor without a room that the claim reaches; with none of it left, the rooms that can be taken.
            unsigned plain = 0;
            for (int y = 1; y < side - 1; ++y)
                for (int x = 1; x < side - 1; ++x) plain += kind[y][x] == 2 && claim[y][x] < never;
            const bool roomsTurn = plain == 0;
            const auto freeLand = [&](int x, int y) {
                return claim[y][x] < never && (kind[y][x] == 2 || (roomsTurn && kind[y][x] == 4));
            };
            for (int y = 1; y < side - 1; ++y)
                for (int x = 1; x < side - 1; ++x) label[y][x] = freeLand(x, y) ? y * side + x : -1;
            for (bool changed = true; changed;) {
                changed = false;
                for (int y = 1; y < side - 1; ++y)
                    for (int x = 1; x < side - 1; ++x)
                        for (const auto &d : around) {
                            const int ox = x + d[0], oy = y + d[1];
                            if (ox < 1 || oy < 1 || ox > side - 2 || oy > side - 2 || label[y][x] < 0 || label[oy][ox] < 0) continue;
                            if (label[oy][ox] < label[y][x]) label[y][x] = label[oy][ox], changed = true;
                        }
            }
            bool rival = false, goldInReach = false;
            std::map<int, int> nearest, farthest; // a stretch: the steps of the claim to its nearest and to its farthest tile
            std::set<int> touching;
            unsigned open = 0, underRoom = 0, beyondGate = 0, roomsLeft = 0, othersInTurn = 0;
            for (int y = 1; y < side - 1; ++y)
                for (int x = 1; x < side - 1; ++x) {
                    if (steps[y][x] >= never) {
                        if (kind[y][x] || heroes || sceneOwner(x, y) != enemyId || element(x, y)[0xA] == 3 || element(x, y)[0xA] == 4) {
                            if (heroes || sceneOwner(x, y) != enemyId) continue;
                        }
                        for (const auto &d : around) {
                            const int ox = x + d[0], oy = y + d[1];
                            if (ox >= 1 && oy >= 1 && ox <= side - 2 && oy <= side - 2) rival = rival || steps[oy][ox] < never;
                        }
                        continue;
                    }
                    goldInReach = goldInReach || (element(x, y)[0xA] == 6 && sceneOwner(x, y) != enemyId);
                    const bool otherRoom = kind[y][x] == 1 && element(x, y)[0xA] == 0;
                    underRoom += kind[y][x] >= 4 || otherRoom;
                    beyondGate += kind[y][x] == 2 && claim[y][x] >= never;
                    roomsLeft += kind[y][x] == 4 && claim[y][x] < never && !roomsTurn;
                    othersInTurn += otherRoom && claim[y][x] < never && roomsTurn;
                    if (!freeLand(x, y)) continue;
                    ++open;
                    const auto entry = nearest.try_emplace(label[y][x], claim[y][x]).first;
                    entry->second = std::min(entry->second, claim[y][x]);
                    int &most = farthest[label[y][x]];
                    most = std::max(most, claim[y][x]);
                    for (const auto &d : around) {
                        const int ox = x + d[0], oy = y + d[1];
                        if (ox >= 1 && oy >= 1 && ox <= side - 2 && oy <= side - 2 && kind[oy][ox] == 3) touching.insert(label[y][x]);
                    }
                }
            // Land beside the keeper's own counts once no open tile has been claimed for 1200 ticks, and by its farthest tile.
            // The time begins anew when the land is counted in the other way.
            if (round) tick += rng.chance(50) ? 300 : 1200 + rng.below(400);
            put<uint32_t>(arena.clock, 4, tick);
            const bool turned = round && roomsTurn != roomsBefore;
            const bool anew = !round || open < least || barred != barredBefore;
            landSeen[26] += use.claimLand && turned && !anew && tick - leastTick >= 1200 && !touching.empty();
            if (anew || turned) least = open, leastTick = tick;
            roomsBefore = roomsTurn;
            const bool stalled = tick - leastTick >= 1200;
            // The nearest tiles of each stretch, and whether the route to one may be begun: not a target that failed, nor one
            // beside a rival's land.
            int best = never, closest = never;
            std::set<std::pair<int, int>> right;
            for (int y = 1; y < side - 1; ++y)
                for (int x = 1; x < side - 1; ++x) {
                    if (!freeLand(x, y)) continue;
                    const bool beside_own = touching.count(label[y][x]) != 0;
                    if (beside_own ? !stalled || farthest[label[y][x]] != claim[y][x] : nearest[label[y][x]] != claim[y][x]) continue;
                    closest = std::min(closest, claim[y][x]);
                    bool beside = false;
                    for (int oy = y - 1; oy <= y + 1; ++oy)
                        for (int ox = x - 1; ox <= x + 1; ++ox) beside = beside || (!heroes && sceneOwner(ox, oy) == enemyId);
                    if (TestMemory::failedSite(unsigned(x), unsigned(y)) || beside || claim[y][x] > best) continue;
                    if (claim[y][x] < best) right.clear();
                    best = claim[y][x];
                    right.insert({x, y});
                }

            sceneKeeper(0, 0, 1, 1, 1, 1);
            keeper.flagsFFFF |= 2;
            testMemory.started.clear();
            testMemory.developmentMemory.resume = {};
            const unsigned forgotten = testMemory.forgotten;
            const bool goldTurn = goldWanted && goldInReach && aao::recon::goldGateOpen(keeper, use);
            const bool takes = use.claimLand && !rival && !goldTurn && !asksRoom && !right.empty();
            trace.clear();
            if (round == 0 && rng.chance(15)) { // ranked objectives alone go before the attack planner
                use.attackRank = 9;
                const auto before = aao::recon::expansionBeforeAttack(keeper, use);
                if (before == aao::recon::BeforeAttack::Started || !testMemory.started.empty())
                    policyViolation(property, property.cases, "land was taken before the attack planner's turn");
                use.attackRank = 0;
                landSeen[16] += takes;
                sceneKeeper(0, 0, 1, 1, 1, 1);
                keeper.flagsFFFF |= 2;
            }
            const bool started = aao::recon::pursueObjective(keeper, use);
            const bool one = testMemory.started.size() == 1 && testMemory.started[0].kind == aao::recon::Memory::Objective::Land;
            if (started != takes || started != one) {
                policyViolation(property, property.cases, started ? "land was taken without need" : "land within reach was not taken");
                if (std::getenv("AAO_RECON_TRACE_PROPERTIES"))
                    std::fprintf(stderr, "round %u claim %d rival %d gold %d %d right %zu best %d started %d heroes %d wall %u\n", round, use.claimLand, rival,
                        goldWanted, goldInReach, right.size(), best, started, heroes, use.routeCosts.hostileWall);
            } else if (started) {
                const auto &to = testMemory.started[0];
                if (!right.count({int(to.x), int(to.y)})) policyViolation(property, property.cases, "another stretch of land was taken than the nearest");
                if (phaseOf(get<uint32_t>(arena.computer, 0)) != 7 || (get<uint32_t>(arena.computer, 0) >> 26 & 0xF) != 4 ||
                    get<uint16_t>(arena.computer, 0x72) != to.x || get<uint16_t>(arena.computer, 0x74) != to.y ||
                    get<uint16_t>(arena.computer, 0x76) != heartX || get<uint16_t>(arena.computer, 0x78) != heartY)
                    policyViolation(property, property.cases, "the route to the land does not lead there from the Heart");
                ++landSeen[0];
                landSeen[17] += touching.count(label[to.y][to.x]);
                landSeen[4] += goldWanted && !goldInReach;
                landSeen[7] += best > closest;
                landSeen[8] += sceneOwner(int(to.x), int(to.y)) == enemyId;
                landSeen[23] += kind[to.y][to.x] == 4;
                bool wall = false; // the heroes' wall is part of what the keeper can pass
                for (int y = 1; y < side - 1; ++y)
                    for (int x = 1; x < side - 1; ++x)
                        wall = wall || (claim[y][x] < best && kind[y][x] == 1 && sceneOwner(x, y) == enemyId && element(x, y)[0xA] == 1);
                landSeen[9] += wall;
                ++property.fired;
            } else {
                ++landSeen[!use.claimLand ? 1 : rival ? 2 : goldTurn ? 3 : asksRoom ? 18 : closest == never ? 5 : 6];
            }
            landSeen[10] += !touching.empty();
            landSeen[11] += underRoom != 0;
            landSeen[22] += use.claimLand && beyondGate != 0;
            landSeen[24] += use.claimLand && roomsLeft != 0;
            landSeen[27] += use.claimLand && othersInTurn != 0;
            // What failed is forgotten when, and only when, its own target has come within reach: a tile the look before did
            // not reach and this one does, or for a target in solid ground a tile beside it.
            unsigned reachedNow = 0, fresh = 0;
            const auto newly = [&](int x, int y) {
                return x >= 1 && y >= 1 && x <= side - 2 && y <= side - 2 && steps[y][x] < never && reachBefore[y][x] >= never;
            };
            for (int y = 1; y < side - 1; ++y)
                for (int x = 1; x < side - 1; ++x) reachedNow += steps[y][x] < never, fresh += newly(x, y);
            const bool opened = use.claimLand && round && fresh != 0;
            landSeen[21] += use.claimLand && round && barred < barredBefore && !opened;
            if (testMemory.forgotten - forgotten != unsigned(opened)) {
                policyViolation(property, property.cases, opened ? "the ground opened and the failures were kept" : "failures were forgotten without a change of the ground");
            } else if (opened) {
                bool wrong = testMemory.openedWidth != unsigned(mapWidth);
                for (int y = 1; y < side - 1 && !wrong; ++y)
                    for (int x = 1; x < side - 1 && !wrong; ++x) {
                        const bool expected = steps[y][x] < never ? newly(x, y)
                            : newly(x + 1, y) || newly(x - 1, y) || newly(x, y + 1) || newly(x, y - 1);
                        wrong = (testMemory.openedTiles[size_t(y) * mapWidth + x] != 0) != expected;
                        landSeen[28] += expected && steps[y][x] >= never;       // a solid tile beside new ground
                        landSeen[29] += !expected && steps[y][x] < never;       // ground that was within reach before
                    }
                if (wrong) policyViolation(property, property.cases, "the failures forgotten are not those whose target has come within reach");
            }
            for (int y = 0; y < side; ++y)
                for (int x = 0; x < side; ++x) reachBefore[y][x] = steps[y][x];
            landSeen[12] += opened;
            landSeen[13] += use.claimLand && round && barred > barredBefore;
            barredBefore = barred;
            reachedBefore = reachedNow;

            // The route ends when somebody has taken the land for the keeper, and not before.
            if (started && one && rng.chance(40)) {
                const auto to = testMemory.started[0];
                const bool taken = rng.chance(50);
                if (taken) put<uint16_t>(element(int(to.x), int(to.y)), 8, ownId);
                testMemory.objectiveRouteAnswer = true;
                testMemory.objectiveKindAnswer = aao::recon::Memory::Objective::Land;
                testMemory.stalledAnswer = false;
                testMemory.objectiveEnds.clear();
                testMemory.routeMemory = {};
                aao::recon::digRoute(keeper, 2, use);
                const bool ended = testMemory.objectiveEnds == std::vector<aao::recon::Memory::RouteEnd>{aao::recon::Memory::RouteEnd::TargetTaken};
                if (ended != taken) policyViolation(property, property.cases, taken ? "the route goes on to land that is the keeper's" : "the route to free land ended");
                if (!taken) { // the way leads along the tiles that can be owned
                    const auto &plan = testMemory.routeMemory.plan;
                    bool over = false;
                    for (unsigned i = 0; plan.valid && i < plan.length; ++i) over = over || kind[plan.y[i]][plan.x[i]] == 5;
                    if (over) policyViolation(property, property.cases, "the way to the land leads over a tile nobody can own");
                    landSeen[25] += plan.valid && fort == 2 && int(to.x) == eastX + 1 && int(to.y) == heartY;
                }
                ++landSeen[taken ? 14 : 15];
                testMemory.objectiveRouteAnswer = false;
                testMemory.objectiveKindAnswer = aao::recon::Memory::Objective::ManaVault;
                testMemory.routeMemory = {};
            }
        }
        boundsLimit = 3000;
        testMemory.developmentMemory = {};
        testMemory.branchEvents.clear();
        *at<uint16_t>(vaGoodPlayerId) = 0;
    }

    // Land that heroes stand at is the last a shut in keeper takes. Two pockets of free floor, east and west of its field,
    // each behind some earth; heroes stand in either, both or none. The nearer pocket that is free of them and whose try has
    // not failed is taken; without one the nearer guarded pocket, and that only by an army that is ready. With the switch of
    // door breaching off the nearer pocket alone decides, as before.
    uint64_t guardedLandSeen[7] = {};
    static const char *const guardedLandNames[] = {"land nobody guards", "farther land taken before guarded land", "guarded land as the last",
        "guarded land without a ready army", "guarded land because the other failed", "guarded land with the switch off", "no land left"};
    void guardedLandProperty(PolicyProperty &property, Rng &rng) {
        Arguments arguments;
        for (int tries = 0; tries < 20 && (!tries || roomsOf(arena.player).empty()); ++tries) prepare(Mode::TrainingMoves, rng, arguments);
        quietStubs();
        arena.script.creatureMutate = arena.script.jobMutate = 0;
        arena.script.tallMap = false;
        put<int32_t>(arena.world, 0x9DA + 0xC, mapWidth);
        arena.script.modelCallees = 1;
        arena.script.actionCalls = 0;
        arena.script.actionLimit = 1000000;
        sceneTerrain();
        const auto rooms = roomsOf(arena.player);
        if (rooms.empty()) return;
        sceneAlliances(true);
        scenePlayers();
        for (int y = 0; y < mapHeight; ++y)
            for (int x = 0; x < mapWidth; ++x) sceneTile(x, y, 2, neutralId);
        for (uint8_t *room : roomsOf(arena.neutral)) put<uint16_t>(room, 0x1D, enemyId), room[0x18] = 5; // no Portal of nobody
        const int heartX = 16, heartY = 8 + int(rng.below(16));
        for (int y = heartY - 3; y <= heartY + 3; ++y)
            for (int x = heartX - 3; x <= heartX + 3; ++x) sceneTile(x, y, 0, ownId);
        t24Room(rooms[0], 5, heartX - 1, heartY - 1, 3, 3);
        put<uint16_t>(arena.player, 0x36, get<uint16_t>(rooms[0], 4));
        put<uint16_t>(rooms[0], 8, 0);
        put<uint16_t>(arena.player, 0xB43, uint16_t(heartX));
        put<uint16_t>(arena.player, 0xB45, uint16_t(heartY));
        struct Pocket { int x, side, way; bool guarded = false, failed = false; } pockets[2];
        const int first = 1 + int(rng.below(4)), second = first + 1 + int(rng.below(2));
        const bool eastNearer = rng.chance(50);
        for (int i = 0; i < 2; ++i) {
            Pocket &pocket = pockets[i]; // 0 the nearer
            pocket.side = (i == 0) == eastNearer ? 1 : -1;
            pocket.way = i == 0 ? first : second;
            pocket.x = heartX + pocket.side * (3 + pocket.way + 1);
            for (int n = 1; n <= pocket.way; ++n) sceneTile(heartX + pocket.side * (3 + n), heartY, 1, neutralId);
            for (int n = 0; n < 3; ++n) sceneTile(pocket.x + pocket.side * n, heartY, 0, neutralId);
            pocket.failed = TestMemory::failedSite(unsigned(pocket.x), unsigned(heartY));
        }
        const bool there[2] = {rng.chance(65), rng.chance(55)};
        for (auto &creature : arena.creatures) {
            if (!get<uint16_t>(creature, 4) || get<uint16_t>(creature, 0x28) != enemyId) continue;
            const int i = int(rng.below(5)) / 2;
            if (rng.chance(90)) put<uint32_t>(creature, 0x3E6, get<uint32_t>(creature, 0x3E6) & ~0x200000u), put<uint16_t>(creature, 0x3CB, 0);
            const bool stands = i < 2 && there[i];
            moveToTile(creature, stands ? pockets[i].x + pockets[i].side * int(rng.below(3)) : 1, stands ? heartY : 1);
            pockets[i < 2 ? i : 0].guarded |= stands && !modelWorker(creature) && !(get<uint32_t>(creature, 0x3E6) & 0x200000u) && !modelHeld(creature);
        }
        for (uint8_t *creature : ownCreatures()) moveToTile(creature, heartX + 3, heartY);
        auto &keeper = *reinterpret_cast<dk2::MyComputerPlayer *>(arena.computer);
        aao::recon::Use use = reconstructedUse();
        use.memory = &testMemory;
        use.expansion = use.routePlanner = use.claimLand = use.guardedObjectives = true;
        use.doorBreach = rng.chance(70);
        use.guardWalkTiles = 12;
        use.guardedMinCreatures = 1 + rng.below(4);
        use.guardedMinAverageLevel = 1 + rng.below(10);
        use.objectiveCount = 1;
        use.objectives[0] = 1; // a Portal, and there is none
        keeper.cplayer->money = 20000;
        keeper.tendancyMoney = 9000;
        std::vector<unsigned> levels;
        for (const uint8_t *creature : ownCreatures())
            if (!modelWorker(creature) && !(get<uint32_t>(creature, 0x3E6) & 0x200000u) && !modelHeld(creature)) levels.push_back(creature[0x403]);
        const bool ready = !levels.empty() && strongestRule(levels, use.guardedMinCreatures, use.guardedMinAverageLevel);
        const auto open = [&](const Pocket &pocket) { return !pocket.failed && (!pocket.guarded || ready); };
        const Pocket *right = nullptr;
        for (const int turn : {0, 1})
            for (const Pocket &pocket : pockets)
                if (!right && open(pocket) && (!use.doorBreach || pocket.guarded == (turn == 1))) right = &pocket;
        testMemory.reset();
        testMemory.developmentMemory = {};
        testMemory.branchEvents.clear();
        testMemory.dueAnswer = true;
        boundsLimit = 0xFFFFFFFFu;
        ++property.cases;
        put<uint32_t>(arena.clock, 4, 5000 + rng.below(100000));
        sceneKeeper(0, 0, 1, 1, 1, 1);
        keeper.flagsFFFF |= 2;
        trace.clear();
        const bool started = aao::recon::pursueObjective(keeper, use);
        const bool one = testMemory.started.size() == 1 && testMemory.started[0].kind == aao::recon::Memory::Objective::Land;
        if (started != one || started != (right != nullptr) ||
            (started && (int(testMemory.started[0].x) != right->x || int(testMemory.started[0].y) != heartY)))
            policyViolation(property, property.cases, started ? "guarded land was taken before free land, or without need" : "land that could be taken was not");
        const Pocket &nearer = pockets[0], &farther = pockets[1];
        guardedLandSeen[0] += right == &nearer && !nearer.guarded;
        guardedLandSeen[1] += use.doorBreach && right == &farther && !farther.guarded && nearer.guarded && open(nearer);
        guardedLandSeen[2] += use.doorBreach && right && right->guarded && farther.guarded && nearer.guarded;
        guardedLandSeen[3] += !ready && nearer.guarded && farther.guarded && !nearer.failed;
        guardedLandSeen[4] += use.doorBreach && right == &nearer && nearer.guarded && !farther.guarded && farther.failed;
        guardedLandSeen[5] += !use.doorBreach && right == &nearer && nearer.guarded && !farther.guarded && !farther.failed;
        guardedLandSeen[6] += !right;
        property.fired += use.doorBreach && right && (nearer.guarded || farther.guarded);
        property.nativeOutcome += started;
        boundsLimit = 3000;
        testMemory.developmentMemory = {};
        testMemory.branchEvents.clear();
        *at<uint16_t>(vaGoodPlayerId) = 0;
    }

    // The approach to a device of the heroes on which nobody can be dropped by the ordinary rule (drop_in_sight), on a corridor
    // through rock: the keeper's ground, nobody's, the device, the target behind it (or the device itself: clear_threats). The
    // Imps claim seldom. Now and then one tile of the corridor is water.
    //   - The route waits 240 ticks for the claim, over all its looks. Then it fights from the keeper's nearest tile a creature
    //     sees the device from; without one from its nearest tile within 16 steps, with one Call to Arms on the device's tile
    //     as soon as the party is there. Neither before, nor while an ordinary drop tile is there.
    //   - No such call beside a running offensive, without the spell or its mana, or after three for one device.
    //   - A bridge begins only beside the keeper's ground; before that the cursor holds.
    //   - When the device falls its call is taken away; a route that led to it is done, any other goes on.
    uint64_t trapResortSeen[20] = {};
    static const char *const trapResortNames[] = {"a fight from a tile the device does not reach", "a fight with a call",
        "the call on the device", "the engine refuses the call", "no call beside an offensive", "no call without mana or spell",
        "no fourth call", "an ordinary start", "a wait before a bridge", "a device destroyed after a call", "a route to the device done",
        "a route that goes on past it", "a call held back for an offensive", "a banner whose tag came after the device fell",
        "an open way to a standing device that is the goal", "an open way past a device that is fought",
        "no way from the keeper's ground to the device", "a banner that never came", "no fourth call in a later try",
        "a removal asked beside a new operation"};
    void trapResortProperty(PolicyProperty &property, Rng &rng) {
        Arguments arguments;
        prepare(Mode::TrainingMoves, rng, arguments);
        quietStubs();
        arena.script.creatureMutate = arena.script.jobMutate = 0;
        arena.script.modelCallees = 1;
        sceneTerrain();
        sceneThreatTables();
        for (int y = 0; y < mapHeight; ++y)
            for (int x = 0; x < mapWidth; ++x) sceneTile(x, y, 2, neutralId);
        const int row = 4 + int(rng.below(24)), cursorX = 3 + int(rng.below(4)), trapX = cursorX + 2 + int(rng.below(15)); // the walk looks 16 steps far
        const bool toDevice = rng.chance(40);
        const int targetX = toDevice ? trapX : trapX + 2 + int(rng.below(3));
        for (int x = 2; x <= targetX; ++x) sceneTile(x, row, 0, x <= cursorX ? ownId : x == trapX ? enemyId : neutralId);
        const int waterX = rng.chance(30) && trapX - cursorX > 3 ? cursorX + 2 + int(rng.below(uint32_t(trapX - cursorX - 2))) : 0;
        if (waterX) sceneTile(waterX, row, 3, neutralId);
        arena.script.availability[8] = arena.script.availability[0x11] = 3;
        sceneAlliances(true);
        for (auto &creature : arena.creatures)
            if (get<uint16_t>(creature, 4) && get<uint16_t>(creature, 0x28) == enemyId) moveToTile(creature, 1, 1);
        for (uint8_t *creature : ownCreatures()) {
            put<int32_t>(creature, 0x37A, 0);
            put<uint16_t>(creature, 0x46D, uint16_t(model::droppedCounterLimit + 1 + rng.below(500)));
            moveToTile(creature, 2, row);
        }
        const uint32_t range = 2 + rng.below(4);
        uint8_t *const trap = makeTrap(trapX, row, enemyId, 200, true, range, false);
        sceneKeeper(7, 4, cursorX, row, targetX, row);
        const bool openWay = !waterX && rng.chance(50); // the engine finds a way on foot from the cursor to the target
        const bool openLate = !openWay && !waterX && rng.chance(50); // it finds one only while the device is fought
        const bool cut = toDevice && !waterX && cursorX > 4 && rng.chance(25); // the ground behind the cursor is shut again
        if (cut) {
            sceneTile(cursorX, row, 0, neutralId);
            sceneTile(cursorX - 1, row, 2, neutralId);
        }
        arena.script.routeFound = openWay ? 255 : 0;
        arena.script.refuseDensity = 0;
        // The spell and its mana.
        const bool known = rng.chance(90);
        const int32_t cost = 15000, mana = rng.chance(88) ? 15000 + int32_t(rng.below(50000)) : int32_t(rng.below(15000));
        for (int i = 0; i < 12; ++i) {
            arena.spellData[i][0x75] = uint8_t(i + 1);
            put<int32_t>(arena.spellData[i], 0x58, i + 1 == 3 ? cost : 300);
            arena.spells[i][0] = uint8_t(i + 1);
            put<int32_t>(arena.spells[i], 1, i + 1 == 3 && !known ? 2 : 3);
            put<int32_t>(arena.spells[i], 0xD, 0);
        }
        put<uint32_t>(arena.world, 0x1604, uint32_t(reinterpret_cast<uintptr_t>(arena.spellData)));
        put<int32_t>(arena.world, 0x160C, 12);
        put<int32_t>(arena.player, 0x6E, 12);
        put<uint32_t>(arena.player, 0x72, uint32_t(reinterpret_cast<uintptr_t>(arena.spells)));
        put<int32_t>(arena.player, 0x82, mana);

        aao::recon::Use use = reconstructedUse();
        use.memory = &testMemory;
        use.routePlanner = use.expansion = use.doorBreach = use.devicesRemoval = use.deviceDropInSight = true;
        use.deviceBridge = use.clearThreats = true;
        use.plannedGround = rng.chance(50);
        use.deviceDropSteps = rng.below(5);
        use.breachFightersUndefended = 1 + rng.below(3);
        use.breachFightersMax = 3 + rng.below(3);
        use.breachMinimumHealthPercent = 0;
        use.breachEngageTicks = 60 + rng.below(140);
        use.breachEscalations = 1 + rng.below(2);
        use.breachLimitTicks = 100000;
        use.breachCallToArms = rng.chance(90);
        use.breachFullParty = rng.chance(50);
        use.breachIdleRedropTicks = rng.chance(50) ? 30 + rng.below(100) : 0;
        using Memory = aao::recon::Memory;
        using Breach = Memory::Breach;
        using RouteEnd = Memory::RouteEnd;
        testMemory.reset();
        testMemory.developmentMemory = {};
        testMemory.armyMemory = {};
        testMemory.objectiveRouteAnswer = true;
        testMemory.stalledAnswer = false;
        testMemory.objectiveKindAnswer = toDevice ? Memory::Objective::Trap : Memory::Objective::ManaVault;
        castTagForTest = 0x333;
        castTagLate = rng.chance(80); // the engine makes the banner after the cast: with the next look, or later
        castDue = false;
        const bool later = rng.chance(25), never = later && rng.chance(25); // only after the device has fallen; never at all
        put<uint16_t>(arena.player, 0x138, 0x222);
        auto &keeper = *reinterpret_cast<dk2::MyComputerPlayer *>(arena.computer);
        uint8_t *const computer = arena.computer;
        uint32_t tick = 1000 + rng.below(100000), firstWait = 0;
        unsigned calls = 0;
        bool anew = false;
        if (rng.chance(12)) { // this device has cost calls before
            calls = 3;
            firstWait = tick - 10;
            for (unsigned i = 0; i < 15; ++i) testMemory.routeMemory.called[i] = {uint16_t(40 + i), uint16_t(row), 2};
            testMemory.routeMemory.called[rng.below(15)] = {uint16_t(trapX), uint16_t(row), 3};
            testMemory.routeMemory.nextCalled = 15;
            anew = rng.chance(50); // a later try: the wait before the device begins again, the count does not
            if (anew) {
                firstWait = 0;
            } else {
                auto &wait = testMemory.routeMemory.approach;
                wait.known = true;
                wait.x = uint16_t(trapX);
                wait.y = uint16_t(row);
                wait.since = firstWait;
                wait.seen = tick;
            }
        }
        const auto callsTo = [&] {
            unsigned count = 0;
            for (const auto &one : testMemory.routeMemory.called) count += one.x == trapX && one.y == row ? one.calls : 0;
            return count;
        };
        boundsLimit = 0xFFFFFFFFu;
        ++property.cases;
        const auto bad = [&](const char *what) { policyViolation(property, property.cases, what); };
        const auto standing = [&] { return get<int32_t>(trap, offsetof(dk2::CTrap, f3C_health)) > 0; };
        const auto dead = [&] { put<int32_t>(trap, offsetof(dk2::CTrap, f3C_health), 0); };
        const auto &state = testMemory.routeMemory;
        const uint32_t claims = cut || rng.chance(50) ? 0 : rng.chance(50) ? 8 : 60;
        int ownEdge = cut ? cursorX - 2 : cursorX;
        bool ended = false, castHere = false;
        for (int call = 0; call < 90 && !ended; ++call) {
            tick += castDue ? 1 + rng.below(5) : rng.below(use.breachEngageTicks);
            put<uint32_t>(arena.clock, 4, tick);
            put<uint32_t>(computer, 0, get<uint32_t>(computer, 0) & ~(0x80u | 0x3C0000u));
            put<uint16_t>(computer, 0x9B, 0);
            const bool army = rng.chance(15);
            testMemory.armyMemory.phase = army ? Memory::ArmyOperation::Phase::Fighting : Memory::ArmyOperation::Phase::Idle;
            const int before = get<uint16_t>(computer, 0x76);
            if (rng.chance(claims) && ownEdge < before && ownEdge + 1 != trapX && !(sceneFlags(ownEdge + 1, row) & 0x180))
                sceneTile(++ownEdge, row, 0, ownId);
            const Memory::DoorBreach was = state.breach;
            if (was.active && standing() && ((castDue && later) || rng.chance(was.callCast ? 25 : 5))) dead();
            if (castDue && !later) bannerMade();
            const bool stood = standing(), callThere = (get<uint32_t>(arena.player, 0x76) & 4u) != 0;
            const int distance = trapX - ownEdge;
            const bool ordinary = !cut && distance <= int(std::min(range + use.deviceDropSteps, 16u)) && distance <= 4 && distance < int(range);
            const bool seen = !cut && distance <= 4, reachable = !cut && distance <= 16;
            if (openLate && was.active) arena.script.routeFound = 255;
            const bool mayCall = use.breachCallToArms && known && mana >= cost && !army && !callThere && calls < 3;
            const bool covered = stood && std::abs(before + 1 - trapX) < int(range);
            const bool waits = covered && !was.active && !ordinary && firstWait && tick - firstWait >= 240;
            const size_t records = testMemory.breaches.size();
            trace.clear();
            aao::recon::digRoute(keeper, char(1 + rng.below(3)), use);
            const int after = get<uint16_t>(computer, 0x76);
            ended = phaseOf(get<uint32_t>(computer, 0)) != 7;
            const RouteEnd end = testMemory.objectiveEnds.empty() ? RouteEnd::OpenLine : testMemory.objectiveEnds.back();
            unsigned casts = 0;
            for (size_t i = 0; i + 3 < trace.size(); ++i)
                if (trace[i] == idCastSpell && trace[i + 1] == 3) {
                    ++casts;
                    if (state.breach.resort || was.resort)
                        if (int(trace[i + 2] >> 12) != trapX || int(trace[i + 3] >> 12) != row) bad("a call that is not on the device");
                }
            bool started = false;
            for (size_t i = records; i < testMemory.breaches.size(); ++i) {
                const auto &record = testMemory.breaches[i];
                if (!was.active && !firstWait && (record.what == Breach::WaitsForClaim || (record.what == Breach::Approached && !record.breach.nextWork)))
                    firstWait = tick;
                if (record.what == Breach::Started) {
                    started = true;
                    const unsigned resort = record.breach.resort;
                    const bool patient = firstWait && tick - firstWait >= 240;
                    if (resort == 0 ? !ordinary : ordinary || !patient) bad("a fight at a device began too early or by the wrong rule");
                    if (resort == 1 && !seen) bad("fighters sent where nobody sees the device");
                    if (resort == 2 && (seen || !mayCall || !reachable)) bad("a fight with a call although the device is seen, or without leave for one");
                    trapResortSeen[resort == 0 ? 7 : resort - 1]++;
                } else if (record.what == Breach::FighterDropped && record.second) {
                    const uint8_t *const one = sceneObject(uint16_t(record.first));
                    if (!one || (get<int32_t>(one, 0xF6) >> 12) != ownEdge || (get<int32_t>(one, 0xFA) >> 12) != row)
                        bad("a fighter was not dropped on the keeper's nearest tile");
                } else if (record.what == Breach::CallToArms && record.breach.resort) {
                    if (army || !was.active || !was.dropped || casts != unsigned(known && !callThere)) bad("a call beside an offensive, before the fighters, or none");
                    calls += record.first != 0;
                    if (callsTo() != calls) bad("a call was not counted");
                    castHere = castHere || record.first != 0;
                    trapResortSeen[record.first ? 2 : 3]++;
                } else if (record.what == Breach::Escalated && record.breach.resort) {
                    bad("more fighters in place of the call");
                } else if (record.what == Breach::Destroyed && stood) {
                    bad("a standing device was reported destroyed");
                }
            }
            if (waits && !started && !ended && !(waterX && after >= waterX)) {
                const bool beyond = after != before; // the next tile asks for work or lies before a claimed one
                if (!beyond && seen) bad("a device in sight was not fought after the wait");
                if (!beyond && !seen && reachable && mayCall) bad("the fighters were not called to a device out of sight");
                trapResortSeen[4] += !beyond && !seen && army && known && mana >= cost && use.breachCallToArms && calls < 3;
                trapResortSeen[5] += !beyond && !seen && (!known || mana < cost);
                trapResortSeen[6] += !beyond && !seen && calls >= 3 && known && mana >= cost && !army;
                trapResortSeen[18] += !beyond && !seen && anew && known && mana >= cost && !army;
            }
            if (was.active && stood && was.resort == 2 && !was.callCast && was.dropped >= was.wanted && !ended) {
                if (!army && !callThere && !state.breach.callCast) bad("the party stood there and no call followed");
                if (army && state.breach.callCast) bad("a call beside an offensive");
                trapResortSeen[12] += army;
            }
            // Before a bridge.
            if (waterX && before + 1 == waterX && covered && !was.active && !started && !ended) {
                const bool beside = ownEdge >= before;
                if (!beside && after != before) bad("a bridge was begun away from the keeper's ground");
                trapResortSeen[8] += !beside && after == before;
            }
            if (waterX && after >= waterX && stood && !started && !was.active) break; // the bridge is the native builder's
            if (!stood) {
                const auto removed = [&] {
                    unsigned count = 0;
                    for (const auto &record : testMemory.breaches) count += record.what == Breach::CallRemoved && record.first == 0x333;
                    return count;
                };
                if (callThere && castHere && !removed()) bad("the call was not taken away after the device fell");
                if (castDue) { // the banner is not made yet when the device falls
                    if (removed()) bad("a banner that is not the operation's was taken away");
                    aao::recon::Use after = use;
                    after.retreat = rng.chance(50); // the call is taken back whatever [operations.retreat] says
                    testMemory.routeMemory.retreat = {};
                    testMemory.branchEvents.clear();
                    const auto look = [&](uint32_t ticks) { // the tick's step, without an action left too
                        const char left = char(rng.below(3));
                        put<uint32_t>(arena.clock, 4, tick += ticks);
                        if (aao::recon::evacuateFighters(keeper, left, after) != left) bad("taking a call back cost an action");
                    };
                    const auto ended = [&](const char *how) {
                        unsigned count = 0;
                        for (const auto &event : testMemory.branchEvents)
                            count += event.reason == "OPERATION_CALL_ENDED" && event.fields.find(std::string("ended=") + how) != std::string::npos;
                        return count;
                    };
                    look(2);
                    if (removed() || !state.callPending) bad("the call was forgotten before its banner was made");
                    if (never) {
                        look(70);
                        if (removed() || state.callPending || ended("no_banner") != 1) bad("a banner that never came is still waited for");
                        castDue = false;
                        ++trapResortSeen[17];
                    } else {
                        bannerMade();
                        look(1);
                        if (removed() != 1) bad("a call whose banner came late was left standing");
                        // The engine does not listen: asked again every 60 ticks, after eight times every 600, never forgotten;
                        // beside a new operation too, unless that one has a call of its own.
                        for (unsigned times = 1; times < 12; ++times) {
                            auto &breach = testMemory.routeMemory.breach;
                            breach.active = rng.chance(50);
                            breach.callCast = false;
                            look((times < 8 ? 60 : 600) - 1);
                            if (removed() != times) bad("a removal was asked again too early");
                            if (breach.active) {
                                breach.callCast = true;
                                breach.startTick = state.callTick; // the call is its own
                                look(1);
                                if (removed() != times) bad("the call of a running operation was taken away");
                                breach.startTick = state.callTick + 1; // or it found the earlier banner standing, and cast none
                                breach.callCast = rng.chance(50);
                                ++trapResortSeen[19];
                            }
                            look(1);
                            if (removed() != times + 1) bad("a banner that still stands was forgotten");
                            breach = {};
                        }
                        if (ended("still_stands") != 1) bad("a banner that outlasts its removals was not reported once");
                        put<uint32_t>(arena.player, 0x76, get<uint32_t>(arena.player, 0x76) & ~0x4u);
                        look(1);
                        if (state.callTag || ended("removed") != 1) bad("the end of a call was not seen");
                        ++trapResortSeen[13];
                    }
                }
                trapResortSeen[9] += was.active && castHere;
                if (toDevice ? !ended || end != RouteEnd::TargetTaken : ended && end == RouteEnd::TargetTaken)
                    bad("the route to a fallen device did not end, or another did");
                trapResortSeen[toDevice ? 10 : 11] += was.active;
                break;
            }
            if (stood && ended && end == RouteEnd::OpenLine) {
                if (toDevice) bad("the route to a device ended although it stands");
                if (was.active) bad("an open way ended a fight at a device");
                break;
            }
            trapResortSeen[14] += openWay && toDevice && !was.active && !ended;
            trapResortSeen[16] += cut && after == trapX - 1 && before == after && !ended;
            trapResortSeen[15] += (openWay || openLate) && !toDevice && was.active && !ended;
            if (after >= trapX && stood && !ended) bad("the route passed a standing device");
        }
        property.fired += trapResortSeen[0] + trapResortSeen[1] != 0 && firstWait != 0;
        property.nativeOutcome += castHere;
        castTagForTest = 0;
        castTagLate = castDue = false;
        boundsLimit = 3000;
        testMemory.branchEvents.clear();
        testMemory.objectiveRouteAnswer = testMemory.stalledAnswer = false;
        testMemory.objectiveKindAnswer = Memory::Objective::ManaVault;
        testMemory.developmentMemory = {};
        testMemory.armyMemory = {};
        testMemory.routeMemory = {};
        put<uint32_t>(arena.player, 0x76, get<uint32_t>(arena.player, 0x76) & ~0x4u);
        *at<uint16_t>(vaGoodPlayerId) = 0;
    }

    // [expansion.devices] clear_threats. The keeper's field round its Heart in rock, a corridor east with a trap or a Magic Door
    // of the heroes, a corridor west with a Portal of nobody or a gem seam. The device is an objective when it reaches the
    // keeper's ground or the free tile beside it, is worth it (no Boulder Trap, no alarm) and the army is ready; it goes before
    // the seam and after the Portal, and waits while an offensive or an answer to an attack runs.
    uint64_t clearThreatSeen[15] = {};
    static const char *const clearThreatNames[] = {"a trap that threatens the ground", "a Magic Door that does", "a Boulder Trap or an alarm left",
        "a device out of reach left", "a device behind earth left", "a rival's device left", "the Portal first", "before a gem seam",
        "an offensive first", "the army not ready", "the switch off", "a device whose try has failed", "only the ground beside the keeper's reached",
        "a gem seam of a better rank before the trap", "a trap with a rank before a gem seam of no better one"};
    void clearThreatsProperty(PolicyProperty &property, Rng &rng) {
        Arguments arguments;
        for (int tries = 0; tries < 20 && (!tries || roomsOf(arena.player).empty()); ++tries) prepare(Mode::TrainingMoves, rng, arguments);
        quietStubs();
        arena.script.creatureMutate = arena.script.jobMutate = 0;
        arena.script.tallMap = false;
        put<int32_t>(arena.world, 0x9DA + 0xC, mapWidth);
        arena.script.modelCallees = 1;
        arena.script.actionCalls = 0;
        arena.script.actionLimit = 1000000;
        sceneTerrain();
        sceneThreatTables();
        const auto rooms = roomsOf(arena.player);
        const auto others = roomsOf(arena.neutral);
        if (rooms.empty()) return;
        const bool hero = rng.chance(90);
        sceneAlliances(hero);
        scenePlayers();
        for (int y = 0; y < mapHeight; ++y)
            for (int x = 0; x < mapWidth; ++x) sceneTile(x, y, 2, neutralId);
        for (uint8_t *room : others) put<uint16_t>(room, 0x1D, enemyId), room[0x18] = 5; // no Portal of nobody
        const int heartX = 14, heartY = 8 + int(rng.below(16));
        for (int y = heartY - 3; y <= heartY + 3; ++y)
            for (int x = heartX - 3; x <= heartX + 3; ++x) sceneTile(x, y, 0, ownId);
        t24Room(rooms[0], 5, heartX - 1, heartY - 1, 3, 3);
        put<uint16_t>(arena.player, 0x36, get<uint16_t>(rooms[0], 4));
        put<uint16_t>(rooms[0], 8, 0);
        put<uint16_t>(arena.player, 0xB43, uint16_t(heartX));
        put<uint16_t>(arena.player, 0xB45, uint16_t(heartY));
        const int edge = heartX + 3, away = 1 + int(rng.below(8)), deviceX = edge + away;
        for (int x = edge + 1; x <= deviceX; ++x) sceneTile(x, heartY, 0, x == deviceX ? enemyId : neutralId);
        const bool earth = away > 2 && rng.chance(15);
        if (earth) sceneTile(edge + 2, heartY, 1, neutralId);
        const bool magic = rng.chance(25);
        static constexpr uint8_t types[] = {2, 3, 4, 5, 6, 8, 14, 15};
        const uint8_t type = types[rng.below(8)];
        const int range = magic ? 3 : 2 + int(rng.below(5)); // a door's arm reaches two tiles
        if (magic) makeMagicDoor(deviceX, heartY, 400, false, false);
        else makeTrap(deviceX, heartY, enemyId, 200, true, uint32_t(range), false)[offsetof(dk2::CTrap, typeId)] = type;
        const uint32_t goal = rng.below(100); // the other objective, in the west
        const bool portal = goal < 30 && !others.empty(), gems = !portal && goal < 60;
        const int goalX = heartX - 6;
        for (int x = goalX; x < heartX - 3; ++x) sceneTile(x, heartY, 0, neutralId);
        if (portal) {
            put<uint16_t>(others[0], 0x1D, neutralId);
            others[0][0x18] = 3;
            others[0][0x9A] = 0;
            put<uint32_t>(others[0], 0x27, uint32_t(heartY) << 16 | uint32_t(goalX));
        }
        if (gems) sceneTile(goalX - 1, heartY, 7, neutralId);
        for (auto &creature : arena.creatures)
            if (get<uint16_t>(creature, 4) && get<uint16_t>(creature, 0x28) == enemyId) moveToTile(creature, 1, 1);
        for (uint8_t *creature : ownCreatures()) moveToTile(creature, heartX - 2, heartY);
        auto &keeper = *reinterpret_cast<dk2::MyComputerPlayer *>(arena.computer);
        aao::recon::Use use = reconstructedUse();
        use.memory = &testMemory;
        use.expansion = use.routePlanner = use.guardedObjectives = use.doorBreach = use.devicesRemoval = use.attackingDoors = true;
        use.clearThreats = rng.chance(92);
        use.trapRank = rng.chance(45) ? 1 + rng.below(4) : 0; // [expansion.priority] trap; the seam has rank 2, the Portal 1
        use.guardWalkTiles = 6;
        use.guardedMinCreatures = 1 + rng.below(3);
        use.guardedMinAverageLevel = 1 + rng.below(6);
        use.portalMaxDistance = 60;
        use.objectiveCount = 2;
        use.objectives[0] = 2;
        use.objectives[1] = 1;
        use.objectiveRank[1] = 1;
        use.objectiveRank[2] = 2;
        use.infiniteGoldMaxDistance = 60;
        keeper.cplayer->money = 20000;
        keeper.tendancyMoney = 9000;
        std::vector<unsigned> levels;
        for (const uint8_t *creature : ownCreatures())
            if (!modelWorker(creature) && !(get<uint32_t>(creature, 0x3E6) & 0x200000u) && !modelHeld(creature)) levels.push_back(creature[0x403]);
        const bool ready = !levels.empty() && strongestRule(levels, use.guardedMinCreatures, use.guardedMinAverageLevel);
        const bool army = rng.chance(8), answer = rng.chance(5);
        const bool urgent = army || answer;
        const bool worth = hero && (magic || (type != 2 && type != 4 && type != 15));
        const bool own = away < range, reaches = !earth && away - 1 < range; // the free tile beside the field is one step nearer
        const bool failed = TestMemory::failedSite(unsigned(deviceX), unsigned(heartY));
        const bool wanted = use.clearThreats && worth && reaches && ready && !urgent && !failed;
        const bool portalTaken = portal && !TestMemory::failedSite(unsigned(goalX), unsigned(heartY));
        testMemory.reset();
        testMemory.developmentMemory = {};
        testMemory.branchEvents.clear();
        testMemory.dueAnswer = true;
        testMemory.armyMemory = {};
        if (army) testMemory.armyMemory.phase = aao::recon::Memory::ArmyOperation::Phase::Mustering;
        boundsLimit = 0xFFFFFFFFu;
        ++property.cases;
        put<uint32_t>(arena.clock, 4, 5000 + rng.below(100000));
        sceneKeeper(0, 0, 1, 1, 1, 1);
        if (answer) put<uint32_t>(arena.computer, 0, get<uint32_t>(arena.computer, 0) | 0x40000u);
        keeper.flagsFFFF |= 2;
        using Objective = aao::recon::Memory::Objective;
        // What the keeper takes without the rule: the goal a trap of a worse rank waits for.
        std::memcpy(&initial, &arena, sizeof(arena));
        aao::recon::Use without = use;
        without.clearThreats = false;
        trace.clear();
        aao::recon::pursueObjective(keeper, without);
        const Objective plain = testMemory.started.empty() ? Objective(0) : testMemory.started[0].kind;
        std::memcpy(&arena, &initial, sizeof(arena));
        testMemory.reset();
        testMemory.developmentMemory = {};
        testMemory.branchEvents.clear();
        testMemory.dueAnswer = true;
        testMemory.armyMemory = {};
        if (army) testMemory.armyMemory.phase = aao::recon::Memory::ArmyOperation::Phase::Mustering;
        const bool seamFirst = use.trapRank > 2 && plain == Objective::InfiniteGold;
        trace.clear();
        const bool started = aao::recon::pursueObjective(keeper, use);
        const Objective kind = testMemory.started.empty() ? Objective(0) : testMemory.started[0].kind;
        const bool taken = kind == Objective::Trap;
        if (portalTaken ? kind != Objective::Portal : wanted && seamFirst ? kind != Objective::InfiniteGold : taken != wanted)
            policyViolation(property, property.cases, taken ? "a device was made a goal that should not be one"
                : wanted && seamFirst ? "a goal of a better rank than the trap's was not taken first"
                : wanted ? "a device that fires at the keeper's ground was left" : "the Portal was not taken first");
        clearThreatSeen[13] += wanted && seamFirst && !portalTaken;
        clearThreatSeen[14] += taken && plain == Objective::InfiniteGold && use.trapRank != 0;
        if (taken && (!started || int(testMemory.started[0].x) != deviceX || int(testMemory.started[0].y) != heartY ||
                      phaseOf(get<uint32_t>(arena.computer, 0)) != 7))
            policyViolation(property, property.cases, "the route does not lead to the device");
        const bool alone = !portalTaken;
        const bool rest = use.clearThreats && ready && !urgent && !failed && alone;
        clearThreatSeen[0] += taken && !magic;
        clearThreatSeen[1] += taken && magic;
        clearThreatSeen[2] += rest && hero && !worth && reaches;
        clearThreatSeen[3] += rest && worth && !earth && !reaches;
        clearThreatSeen[4] += rest && worth && earth && away - 1 < range;
        clearThreatSeen[5] += rest && !hero && reaches;
        clearThreatSeen[6] += wanted && portalTaken;
        clearThreatSeen[7] += taken && gems;
        clearThreatSeen[8] += alone && urgent && worth && reaches && ready && !failed && use.clearThreats;
        clearThreatSeen[9] += alone && !ready && worth && reaches && !urgent && !failed && use.clearThreats;
        clearThreatSeen[10] += alone && !use.clearThreats && worth && reaches && ready && !urgent && !failed;
        clearThreatSeen[11] += alone && failed && worth && reaches && ready && !urgent && use.clearThreats;
        clearThreatSeen[12] += taken && !own;
        property.fired += taken;
        property.nativeOutcome += started;
        boundsLimit = 3000;
        testMemory.developmentMemory = {};
        testMemory.armyMemory = {};
        testMemory.branchEvents.clear();
        *at<uint16_t>(vaGoodPlayerId) = 0;
    }

    // The army takes its own call back (a move, a retreat, an end). The engine makes the banner some ticks after the cast.
    //   - A call taken back before its banner is made is removed as soon as the banner stands, also when the army is gone.
    //   - Without such a banner the wait ends after 60 ticks; a call cast again meanwhile is left alone.
    //   - A banner that stands is removed at once, as before.
    uint64_t callBackSeen[5] = {};
    static const char *const callBackNames[] = {"a banner made after its call was taken back", "a banner that never came",
        "a new cast meanwhile", "a banner that stood", "an army that is gone by then"};
    void armyCallBackProperty(PolicyProperty &property, Rng &rng) {
        Arguments arguments;
        prepare(Mode::AttackManagement, rng, arguments);
        quietStubs();
        arena.script.attackMutate = arena.script.creatureMutate = arena.script.jobMutate = 0;
        arena.script.actionCalls = 0;
        arena.script.actionLimit = 1000000;
        auto &keeper = *reinterpret_cast<dk2::MyComputerPlayer *>(arena.computer);
        aao::recon::Use use = reconstructedUse();
        use.memory = &testMemory;
        use.army = true;
        use.armyReturn = false;
        use.armyOffensiveLimit = 1; // the offensive ends at the first look: its call is taken back
        testMemory.reset();
        testMemory.developmentMemory = {};
        testMemory.armyMemory = {};
        testMemory.routeMemory = {};
        uint32_t tick = 5000 + rng.below(100000);
        const bool stood = rng.chance(25);
        castTagForTest = 0x333;
        castTagLate = true;
        put<uint16_t>(arena.player, 0x138, 0x222);
        put<uint32_t>(arena.player, 0x76, get<uint32_t>(arena.player, 0x76) & ~0x4u);
        castDue = !stood;
        if (stood) bannerMade();
        auto &army = testMemory.armyMemory;
        using Phase = aao::recon::Memory::ArmyOperation::Phase;
        army.phase = Phase::Fighting;
        army.startTick = tick - 500;
        army.phaseTick = tick - 400;
        army.castTick = army.callCastTick = tick;
        put<uint32_t>(arena.computer, 0, (get<uint32_t>(arena.computer, 0) & ~0x3C0000u) | 0x80u);
        boundsLimit = 0xFFFFFFFFu;
        logActions = true;
        ++property.cases;
        const auto bad = [&](const char *what) { policyViolation(property, property.cases, what); };
        const auto look = [&](uint32_t ticks) {
            put<uint32_t>(arena.clock, 4, tick += ticks);
            actionLog.clear();
            trace.clear();
            aao::recon::commandArmy(keeper, 2, use);
            unsigned removals = 0;
            for (const auto &action : actionLog) removals += action.kind == 0x3F && action.position == 0x333;
            for (const auto &action : actionLog)
                if (action.kind == 0x3F && action.position != 0x333) bad("the removal of another banner was asked");
            return removals;
        };
        const unsigned first = look(1);
        if (get<uint32_t>(arena.computer, 0) & 0x80u) bad("an offensive over its limit kept its call");
        if (first != unsigned(stood)) bad(stood ? "a banner that stands was not taken away" : "a removal without a banner");
        if (stood) {
            ++callBackSeen[3];
        } else {
            if (rng.chance(50)) { // the operation is over before the banner is made
                const auto kept = army;
                army = {};
                army.callPending = kept.callPending;
                army.callCastTick = kept.callCastTick;
                army.callRemovalTick = kept.callRemovalTick;
                ++callBackSeen[4];
            }
            const uint32_t what = rng.below(3);
            if (what == 0) {
                if (look(1 + rng.below(10))) bad("a removal without a banner");
                bannerMade();
                if (look(1) != 1) bad("the banner of a call that was taken back stands");
                ++callBackSeen[0];
            } else if (what == 1) {
                if (look(61) || army.callPending) bad("a banner that never came is still waited for");
                bannerMade(); // somebody else's
                if (look(1)) bad("a later banner was taken for the army's");
                ++callBackSeen[1];
            } else {
                put<uint32_t>(arena.computer, 0, get<uint32_t>(arena.computer, 0) | 0x80u);
                army.phase = Phase::Idle;
                bannerMade();
                if (look(1) || army.callPending) bad("the banner of a new cast was taken away");
                ++callBackSeen[2];
            }
            ++property.fired;
        }
        property.nativeOutcome += first;
        castTagForTest = 0;
        castTagLate = castDue = false;
        logActions = false;
        boundsLimit = 3000;
        put<uint32_t>(arena.player, 0x76, get<uint32_t>(arena.player, 0x76) & ~0x4u);
        testMemory.armyMemory = {};
        testMemory.branchEvents.clear();
    }

    // One goal of clear_threats from its choice to its end, tick after tick, with the memory the game uses: its due checks,
    // failures, holds, stall clock, turns and the interrupted goal. The step of the objectives, the route dig and the
    // tick's step for retreats and calls take their turns as in the game. The test plays the engine: a banner is made one to
    // three ticks after its cast and goes some ticks after its removal was asked (or only the twelfth time), the Imps never
    // claim under the device, the way on foot is open or not, and the device falls when fighters reach it (or never).
    //   - A standing device that is the goal is never "reached" (OPEN_LINE), and nothing but its fall is its end.
    //   - A route that gave its turn away is the next to be chosen, also before a nearer device that fires since.
    //   - No more than three calls go to one device as the last resort, over all tries.
    //   - No call stands for good once its operation is over.
    //   - A device that falls when it is fought is gone at the end, and is not chosen again.
    //   - All of it holds as well when the game is saved and loaded on the way.
    uint64_t goalLifeSeen[17] = {};
    static const char *const goalLifeNames[] = {"chosen", "gave its turn away", "chosen again after it", "with a nearer device beside it",
        "fought with a call", "fought in sight", "fought by the ordinary rule", "done", "done after a turn given away", "a failed try and another",
        "no fourth call", "a banner that ignored its removals", "a way on foot that is open", "saved and loaded on the way", "loaded while a call stands",
        "loaded between a turn given away and the next choice",
        "a call that stood, or was due, when its route ended"};
    uint16_t __fastcall worldLocalPlayer(void *, void *) { return 1; }
    // The memory file of a saved game, by the functions the game calls. The save itself is a file of a few bytes.
    bool savedAndLoaded(dk2::MyComputerPlayer &keeper) {
        char folder[MAX_PATH];
        if (!GetTempPathA(MAX_PATH, folder)) return false;
        const std::string own = std::string(folder) + "aao_recon_test_" + std::to_string(GetCurrentProcessId());
        const std::string save = own + "\\test.sav";
        CreateDirectoryA(own.c_str(), nullptr);
        if (std::FILE *file = std::fopen(save.c_str(), "wb")) {
            std::fputs("a saved game", file);
            std::fclose(file);
        }
        void *const slot = worldVtable[0x264 / 4];
        worldVtable[0x264 / 4] = reinterpret_cast<void *>(&worldLocalPlayer);
        eq_imp_worldInstance = arena.world;
        memoryKeepers = 1u << keeper.cplayer->playerNumber;
        aao::economy::gameSaved(save.c_str());
        aao::economy::reset();
        aao::economy::loadBegins(save.c_str());
        const bool good = std::string(aao::economy::loadedMemoryState()) == "GOOD" && aao::economy::restoreKeeper(keeper) != 0;
        aao::economy::forgetLoadedMemory();
        memoryKeepers = 0;
        worldVtable[0x264 / 4] = slot;
        std::remove((save + ".aao").c_str());
        std::remove(save.c_str());
        RemoveDirectoryA(own.c_str());
        return good;
    }
    void goalLifeProperty(PolicyProperty &property, Rng &rng) {
        Arguments arguments;
        for (int tries = 0; tries < 20 && (!tries || roomsOf(arena.player).empty()); ++tries) prepare(Mode::TrainingMoves, rng, arguments);
        quietStubs();
        arena.script.creatureMutate = arena.script.jobMutate = 0;
        arena.script.tallMap = false;
        put<int32_t>(arena.world, 0x9DA + 0xC, mapWidth);
        arena.script.modelCallees = 1;
        sceneTerrain();
        sceneThreatTables();
        const auto rooms = roomsOf(arena.player);
        if (rooms.empty()) return;
        sceneAlliances(true);
        scenePlayers();
        for (int y = 0; y < mapHeight; ++y)
            for (int x = 0; x < mapWidth; ++x) sceneTile(x, y, 2, neutralId);
        for (uint8_t *room : roomsOf(arena.neutral)) put<uint16_t>(room, 0x1D, enemyId), room[0x18] = 5; // no Portal of nobody
        const int heartX = 14, row = 8 + int(rng.below(16)), edge = heartX + 3, west = heartX - 3;
        for (int y = row - 3; y <= row + 3; ++y)
            for (int x = west; x <= edge; ++x) sceneTile(x, y, 0, ownId);
        t24Room(rooms[0], 5, heartX - 1, row - 1, 3, 3);
        put<uint16_t>(arena.player, 0x36, get<uint16_t>(rooms[0], 4));
        put<uint16_t>(rooms[0], 8, 0);
        put<uint16_t>(arena.player, 0xB43, uint16_t(heartX));
        put<uint16_t>(arena.player, 0xB45, uint16_t(row));
        // The device reaches the keeper's ground, or only the free tile beside it: then the Imps cannot claim, and nobody can
        // be dropped under it (Hopping).
        const int range = 2 + int(rng.below(5)), away = rng.chance(65) ? range : 1 + int(rng.below(uint32_t(range)));
        const int deviceX = edge + away, otherX = west - 1 - int(rng.below(2));
        for (int x = edge + 1; x <= deviceX; ++x) sceneTile(x, row, 0, x == deviceX ? enemyId : neutralId);
        for (int x = otherX; x < west; ++x) sceneTile(x, row, 0, x == otherX ? enemyId : neutralId);
        uint8_t *const trap = makeTrap(deviceX, row, enemyId, 200, true, uint32_t(range), false);
        trap[offsetof(dk2::CTrap, typeId)] = 8;
        if (stableFighters(rng, heartX - 2, row).size() < 2) return;
        const auto own = ownCreatures();
        std::vector<uint32_t> states;
        for (const uint8_t *creature : own) states.push_back(get<uint32_t>(creature, 0x25E));
        sceneKeeper(0, 0, heartX, row, heartX, row);
        const bool openWay = rng.chance(50), falls = rng.chance(75), deaf = rng.chance(10), second = rng.chance(50);
        arena.script.routeFound = openWay ? 255 : 0;
        arena.script.refuseDensity = 0;
        for (int i = 0; i < 12; ++i) {
            arena.spellData[i][0x75] = uint8_t(i + 1);
            put<int32_t>(arena.spellData[i], 0x58, i + 1 == 3 ? 15000 : 300);
            arena.spells[i][0] = uint8_t(i + 1);
            put<int32_t>(arena.spells[i], 1, 3);
            put<int32_t>(arena.spells[i], 0xD, 0);
        }
        put<uint32_t>(arena.world, 0x1604, uint32_t(reinterpret_cast<uintptr_t>(arena.spellData)));
        put<int32_t>(arena.world, 0x160C, 12);
        put<int32_t>(arena.player, 0x6E, 12);
        put<uint32_t>(arena.player, 0x72, uint32_t(reinterpret_cast<uintptr_t>(arena.spells)));
        put<int32_t>(arena.player, 0x82, 60000);
        auto &keeper = *reinterpret_cast<dk2::MyComputerPlayer *>(arena.computer);
        uint8_t *const computer = arena.computer;
        keeper.cplayer->money = 20000;
        keeper.tendancyMoney = 9000;
        keeper.flagsFFFF |= 2;
        aao::economy::reset();
        aao::recon::Use use = reconstructedUse();
        use.memory = aao::economy::memory({}, 1);
        use.expansion = use.routePlanner = use.guardedObjectives = use.doorBreach = use.devicesRemoval = use.attackingDoors = true;
        use.clearThreats = use.deviceDropInSight = use.deviceBridge = use.plannedGround = use.breachCallToArms = true;
        use.guardWalkTiles = 6;
        use.guardedMinCreatures = use.guardedMinAverageLevel = 1;
        use.deviceDropSteps = 0;
        use.objectiveCount = 1;
        use.objectives[0] = 2; // gem seams: there are none
        use.objectiveRank[2] = 1;
        use.infiniteGoldMaxDistance = 60;
        use.expansionCheckTicks = 40 + rng.below(100);
        use.expansionRetryTicks = 300 + rng.below(300);
        use.expansionStallTicks = 1200;
        use.expansionYieldTicks = rng.chance(70) ? 100 + rng.below(130) : 0; // before the wait of 240 ticks is over
        use.breachFightersUndefended = use.breachFightersDefended = 1;
        use.breachFightersMax = 2;
        use.breachMinimumHealthPercent = 0;
        use.breachEngageTicks = 60;
        use.breachEscalations = 1;
        use.breachLimitTicks = 5000;
        use.retreat = rng.chance(70);
        use.retreatAfterLosses = 2;
        use.retreatHoldTicks = 300 + rng.below(1500);
        use.retreatLimitTicks = 200;
        std::vector<std::string> log;
        memoryLog = &log;
        castTagForTest = 0x333;
        castTagLate = true;
        castDue = false;
        boundsLimit = 0xFFFFFFFFu;
        logActions = true;
        ++property.cases;
        const auto bad = [&](const char *what) {
            policyViolation(property, property.cases, what);
            if (std::getenv("AAO_RECON_TRACE_PROPERTIES"))
                for (const auto &line : log) std::fprintf(stderr, "%s\n", line.c_str());
        };
        const auto has = [](const std::string &line, const char *what) { return line.find(what) != std::string::npos; };
        const auto field = [](const std::string &line, const char *key) {
            const auto found = line.find(key);
            return found == std::string::npos ? -1 : std::atoi(line.c_str() + found + std::strlen(key));
        };
        const auto stands = [&] { return (get<uint32_t>(arena.player, 0x76) & 4u) != 0; };
        uint32_t tick = 5000 + rng.below(100000), madeAt = 0, goneAt = 0, fightUntil = 0, over = 0, lastResort = 0;
        uint32_t saveAt = rng.chance(30) ? 1 + rng.below(60) : 0;
        const bool refuses = rng.chance(15); // the engine takes the first call only in a later try
        unsigned casts = 0, resorts = 0, asked = 0, tries = 0, turns = 0;
        bool turnGiven = false, down = false, otherThere = false, reported = false, called = false;
        uint32_t idleSince = 0; // no route runs since
        bool idleCall = false;
        size_t read = 0;
        for (int step = 0; step < 900 && !(over && tick - over > (deaf ? 6000u : 900u)); ++step) {
            tick += castDue || goneAt ? 1 : 1 + rng.below(over ? 60 : 40);
            put<uint32_t>(arena.clock, 4, tick);
            put<uint32_t>(computer, 0, get<uint32_t>(computer, 0) & ~(0x80u | 0x3C0000u));
            put<uint16_t>(computer, 0x9B, 0);
            for (size_t i = 0; i < own.size(); ++i) { // on their feet again since the last look
                put<uint16_t>(own[i], 0x46D, uint16_t(model::droppedCounterLimit + 1));
                put<uint32_t>(own[i], 0x25E, states[i]);
            }
            // The engine: the banner is made, and goes; the device falls under the fighters.
            if (castDue && tick >= madeAt) bannerMade();
            if (goneAt && tick >= goneAt) {
                put<uint32_t>(arena.player, 0x76, get<uint32_t>(arena.player, 0x76) & ~0x4u);
                goneAt = 0;
            }
            if (fightUntil && tick >= fightUntil && !down) {
                put<int32_t>(trap, offsetof(dk2::CTrap, f3C_health), 0);
                down = true;
                over = tick;
            }
            trace.clear();
            actionLog.clear();
            const bool due = castDue;
            const char budget = char(1 + rng.below(3));
            castAnswer = !refuses || tries > 1 + turns;
            // The game is saved and loaded: the engine keeps the keeper, the world and a standing call; AAO's memory comes back
            // from its file.
            if (saveAt && step >= int(saveAt)) {
                saveAt = 0;
                goalLifeSeen[13] += tries != 0 && !over;
                goalLifeSeen[14] += stands() && !(get<uint32_t>(computer, 0) & 0x80u);
                goalLifeSeen[15] += turnGiven;
                const bool good = savedAndLoaded(keeper);
                memoryLog = &log;
                if (!good) {
                    bad("the memory file was not written or not read back");
                    break;
                }
                aao::recon::takeBackSavedCall(keeper, use);
                resorts = 0; // the calls spent on a device are not saved
            }
            const uint32_t phase = phaseOf(get<uint32_t>(computer, 0));
            if (phase == 7) aao::recon::digRoute(keeper, budget, use);
            else if (phase == 0) aao::recon::pursueObjective(keeper, use);
            else put<uint32_t>(computer, 0, get<uint32_t>(computer, 0) & ~0x3FC00000u);
            aao::recon::evacuateFighters(keeper, char(rng.below(3)), use);
            if (castDue && !due) madeAt = tick + 1 + rng.below(3);
            for (size_t i = 0; i + 3 < trace.size(); ++i)
                if (trace[i] == idCastSpell && trace[i + 1] == 3 && int(trace[i + 2] >> 12) == deviceX && castDue) ++casts;
            for (const auto &action : actionLog)
                if (action.kind == 0x3F && action.position == 0x333 && stands() && !goneAt && ++asked >= (deaf ? 12u : 1u)) {
                    goneAt = tick + 1 + rng.below(3);
                    goalLifeSeen[11] += deaf;
                    asked = 0;
                }
            bool failed = false;
            for (; read < log.size(); ++read) {
                const std::string &line = log[read];
                const bool here = field(line, "target_x=") == deviceX;
                if (has(line, "reason=SELECTED ")) {
                    idleSince = 0;
                    if (here && down) failed = true, bad("a device that is gone was chosen");
                    if (turnGiven && !down && !here) failed = true, bad("another goal went before the one that gave its turn away");
                    goalLifeSeen[0] += here;
                    goalLifeSeen[2] += here && turnGiven;
                    goalLifeSeen[3] += here && turnGiven && otherThere;
                    if (here) turnGiven = false, ++tries;
                } else if (has(line, "route_end=")) {
                    idleSince = tick;
                    idleCall |= stands() || castDue;
                    if (has(line, "route_end=OPEN_LINE") && (here ? !down : true)) failed = true, bad("an open way ended the route to a standing device");
                    if (here && has(line, "route_end=TARGET_TAKEN")) {
                        if (!down) failed = true, bad("a standing device was taken for gone");
                        goalLifeSeen[7]++;
                        goalLifeSeen[8] += turns != 0;
                        reported = true;
                    }
                    if (here && has(line, "route_end=YIELDED")) {
                        turnGiven = !down;
                        ++turns;
                        ++goalLifeSeen[1];
                        if (second && !otherThere) { // a nearer device, a Magic Door, fires since
                            makeMagicDoor(otherX, row, 400, false, false);
                            otherThere = true;
                        }
                    }
                } else if (here && !down && has(line, "DEVICE_FIGHTER_DROPPED") && !called) {
                    if (falls && !fightUntil) fightUntil = tick + 5 + rng.below(50);
                }
                if (here && has(line, "DEVICE_REMOVAL_STARTED")) called = has(line, "drop=called");
                if (here && called && has(line, "DEVICE_CALL_TO_ARMS ") && has(line, "cast=1") && (lastResort = tick, ++resorts > 3))
                    failed = true, bad("a fourth call to one device as the last resort");
                if (here && has(line, "DEVICE_REMOVAL_STARTED")) goalLifeSeen[has(line, "drop=called") ? 4 : has(line, "drop=seen") ? 5 : 6]++;
            }
            // No route runs: whatever became of the last one, its call is taken away, a banner made later too.
            if (!failed && !deaf && idleSince && tick - idleSince > 200 && stands()) failed = true, bad("a call stands although no operation runs");
            if (failed) break;
            if (falls && !fightUntil && casts && stands()) fightUntil = tick + 5 + rng.below(50);
            if (over && !otherThere && reported && !stands() && !castDue && !goneAt) break; // done, and nothing left standing
        }
        goalLifeSeen[9] += tries > 1 + turns;
        goalLifeSeen[10] += resorts == 3 && !down && tick - lastResort > 3000;
        goalLifeSeen[12] += openWay && tries != 0;
        if (tries && falls && !down) bad("a device that falls when it is fought still stands");
        if (over && tick - over > (deaf ? 6000u : 900u) && stands() && !otherThere) bad("a call stands long after its operation is over");
        goalLifeSeen[16] += idleCall;
        property.fired += down;
        property.nativeOutcome += tries != 0;
        memoryLog = nullptr;
        castAnswer = -1;
        castTagForTest = 0;
        castTagLate = castDue = false;
        logActions = false;
        boundsLimit = 3000;
        aao::economy::reset();
        put<uint32_t>(arena.player, 0x76, get<uint32_t>(arena.player, 0x76) & ~0x4u);
        *at<uint16_t>(vaGoodPlayerId) = 0;
    }

    // A route to a goal that lies on water or lava, the ground before it open, and the engine finding a way on foot or not.
    //   - To a magic item: the route is not at its end before the bridge under the item is built, once; without a bridge the
    //     keeper may build it fails as one that met that liquid.
    //   - To any other goal, or a goal on ground: it ends when the way is open, as before, and builds nothing.
    uint64_t liquidGoalSeen[8] = {};
    static const char *const liquidGoalNames[] = {"the bridge under an item, with an open way", "the bridge under an item, dug to",
        "no bridge for the liquid", "a goal of another kind on a liquid", "an item on ground", "an item on a standing bridge",
        "a magic item used", "a route that rested at an item until its tile was claimed"};
    void liquidGoalProperty(PolicyProperty &property, Rng &rng) {
        Arguments arguments;
        prepare(Mode::TrainingMoves, rng, arguments);
        quietStubs();
        sceneTerrain();
        sceneThreatTables();
        for (int y = 0; y < mapHeight; ++y)
            for (int x = 0; x < mapWidth; ++x) sceneTile(x, y, 2, neutralId);
        const auto rooms = roomsOf(arena.neutral);
        if (rooms.empty()) return;
        const int row = 4 + int(rng.below(24)), cursorX = 3 + int(rng.below(4)), targetX = cursorX + 1 + int(rng.below(8));
        const bool dug = targetX - cursorX > 1 && rng.chance(40);
        for (int x = 2; x < targetX; ++x) sceneTile(x, row, dug && x == targetX - 1 ? 1 : 0, x <= cursorX ? ownId : neutralId);
        const uint8_t ground = rng.chance(15) ? 0 : rng.chance(50) ? 3 : 4;
        sceneTile(targetX, row, ground, neutralId);
        sceneAlliances(false);
        sceneKeeper(7, 4, cursorX, row, targetX, row);
        for (auto &creature : arena.creatures)
            if (get<uint16_t>(creature, 4)) moveToTile(creature, 1, 1);
        const bool openWay = rng.chance(60), bridged = ground && rng.chance(15);
        arena.script.routeFound = openWay ? 255 : 0;
        arena.script.refuseDensity = 0;
        arena.script.sceneWorld = 1;
        bridgesOnLiquid = true; // the engine takes a bridge on a liquid beside the keeper's ground
        rooms[0][0x18] = 0x11;
        arena.script.sceneRoom = get<uint16_t>(rooms[0], 4);
        if (bridged) put<uint16_t>(element(targetX, row), 2, arena.script.sceneRoom);
        arena.script.availability[8] = rng.chance(60) ? 3 : 0;
        arena.script.availability[0x11] = rng.chance(60) ? 3 : 0;
        const bool stone = arena.script.availability[0x11] == 3, wood = arena.script.availability[8] == 3;
        const bool mayBridge = ground == 3 ? stone || wood : stone;
        put<int32_t>(arena.player, 0x7E, 100000);
        const bool item = rng.chance(75);
        if (item) makeSpecial(modelObjects - 3, targetX, row, 0x75, true, neutralId);
        aao::recon::Use use = reconstructedUse();
        use.memory = &testMemory;
        use.routePlanner = use.expansion = true;
        using RouteEnd = aao::recon::Memory::RouteEnd;
        using Objective = aao::recon::Memory::Objective;
        testMemory.reset();
        testMemory.developmentMemory = {};
        testMemory.armyMemory = {};
        testMemory.objectiveRouteAnswer = true;
        testMemory.stalledAnswer = false;
        testMemory.objectiveKindAnswer = item ? Objective::MagicItem : Objective::ManaVault;
        auto &keeper = *reinterpret_cast<dk2::MyComputerPlayer *>(arena.computer);
        boundsLimit = 0xFFFFFFFFu;
        ++property.cases;
        const auto bad = [&](const char *what) { policyViolation(property, property.cases, what); };
        unsigned built = 0, rested = 0;
        bool ended = false, early = false;
        uint32_t tick = 1000 + rng.below(100000);
        for (int call = 0; call < 40 && !ended; ++call) {
            put<uint32_t>(arena.clock, 4, ++tick);
            trace.clear();
            const bool mine = sceneOwner(targetX, row) == ownId;
            aao::recon::digRoute(keeper, char(1 + rng.below(3)), use);
            // The route to an item rests at the item's tile until that tile is the keeper's: the Imps come some calls later
            // (no draw: the scenes stay). The bridge the route itself builds under an item is the keeper's.
            if (phaseOf(get<uint32_t>(arena.computer, 0)) != 7 && item && !mine && !testMemory.objectiveEnds.empty() &&
                testMemory.objectiveEnds.back() == RouteEnd::OpenLine && !(ground && !bridged))
                early = true;
            if (item && get<uint16_t>(arena.computer, 0x76) == targetX && phaseOf(get<uint32_t>(arena.computer, 0)) == 7 && ++rested >= 3)
                put<uint16_t>(element(targetX, row), 8, ownId);
            for (size_t i = 0; i + 4 < trace.size(); ++i)
                if (trace[i] == idBuildRoomTile && trace[i + 1] == 1) {
                    ++built;
                    if (int(trace[i + 2]) != targetX || int(trace[i + 3]) != row) bad("a bridge beside the goal");
                }
            // The Imps dig what the route marked, and claim behind its cursor some time later.
            const int cursor = get<uint16_t>(arena.computer, 0x76);
            if (cursor < targetX && element(cursor, row)[0xA] == 1) sceneTile(cursor, row, 0, neutralId);
            if (rng.chance(30))
                for (int x = cursorX; x <= cursor && x < targetX; ++x)
                    if (!sceneFlags(x, row)) sceneTile(x, row, 0, ownId);
            ended = phaseOf(get<uint32_t>(arena.computer, 0)) != 7;
        }
        const RouteEnd end = testMemory.objectiveEnds.empty() ? RouteEnd::OpenLine : testMemory.objectiveEnds.back();
        const bool asks = item && ground && !bridged;
        if (!ended) bad("the route has no end");
        if (testMemory.objectiveEnds.size() != 1) bad("the end of the route was not reported once");
        if (early) bad("a route to an item ended before the item's tile was the keeper's");
        liquidGoalSeen[7] += item && !asks && rested >= 3;
        if (asks && mayBridge) {
            if (built != 1 || end != RouteEnd::OpenLine) bad("the route ended before the bridge under the item was built, or built it twice");
            ++liquidGoalSeen[dug ? 1 : 0];
        } else if (asks) {
            if (built || end != (ground == 3 ? RouteEnd::WaterWithoutBridge : RouteEnd::LavaWithoutBridge))
                bad("a route to an item nobody can bridge to did not fail for it");
            ++liquidGoalSeen[2];
        } else {
            if (built || end != RouteEnd::OpenLine) bad("another goal asked for a bridge");
            liquidGoalSeen[3] += !item && ground != 0;
            liquidGoalSeen[4] += item && !ground;
            liquidGoalSeen[5] += item && bridged;
        }
        if (item) { // the keeper has got the item: it is used, and that is recorded with its tile
            uint8_t *const own = makeSpecial(modelObjects - 3, targetX, row, 0x75, true, ownId);
            put<uint16_t>(element(targetX, row), 8, ownId);
            put<uint16_t>(arena.player, 0xA, get<uint16_t>(own, 4));
            put<uint16_t>(own, 0x10, 0);
            aao::recon::Use uses = use;
            uses.specialActivation = true;
            uses.expansion = rng.chance(80);
            testMemory.branchEvents.clear();
            actionLog.clear();
            logActions = true;
            aao::recon::activateSpecials(keeper, uses);
            logActions = false;
            unsigned used = 0, recorded = 0;
            for (const auto &action : actionLog) used += action.kind == 0x58;
            char where[32];
            std::snprintf(where, sizeof(where), "x=%d y=%d", targetX, row);
            for (const auto &event : testMemory.branchEvents)
                recorded += event.reason == "MAGIC_ITEM_USED" && event.fields.find(where) != std::string::npos;
            if (used) {
                if (recorded != unsigned(uses.expansion)) bad("the use of a magic item without its record, or one too many");
                ++liquidGoalSeen[6];
            } else if (recorded) {
                bad("the use of a magic item recorded without the use");
            }
            put<uint16_t>(arena.player, 0xA, 0);
        }
        property.fired += asks;
        property.nativeOutcome += !asks;
        testMemory.objectiveRouteAnswer = false;
        bridgesOnLiquid = false;
        boundsLimit = 3000;
    }

    // A magic item at the end of a corridor of open floor, the engine finding the way open, and mostly a trap on the corridor
    // beyond the item. The test plays the Imps (they claim behind the cursor, and the item's tile some calls after the route
    // rests there) and fells the trap after a while.
    //   - While a trap of the heroes that is worth an operation (no alarm, no Boulder Trap) reaches the item's tile or the way to
    //     it, the route does not end as an open way, and it does not step onto the item's tile.
    //   - Once that trap is gone the route goes on, rests at the item until its tile is the keeper's, and ends there.
    //   - An alarm, a trap out of reach, a rival keeper's trap and no trap hold nothing: the route ends at the item once its
    //     tile is the keeper's, and never before. (A Boulder Trap on the way is fought by the older rule of the routes, which
    //     takes every device of the heroes that is no alarm; so no scene tells it apart here.)
    uint64_t itemDeviceSeen[7] = {};
    static const char *const itemDeviceNames[] = {"a route held before an item by a hero trap", "an item reached after its trap fell",
        "a route to an item under a trap that failed by its own limit", "an alarm beside an item",
        "a trap out of reach of an item", "a rival keeper's trap beside an item", "an item without a trap"};
    void itemDeviceProperty(PolicyProperty &property, Rng &rng) {
        Arguments arguments;
        prepare(Mode::TrainingMoves, rng, arguments);
        quietStubs();
        arena.script.creatureMutate = arena.script.jobMutate = 0;
        sceneTerrain();
        sceneThreatTables();
        for (int y = 0; y < mapHeight; ++y)
            for (int x = 0; x < mapWidth; ++x) sceneTile(x, y, 2, neutralId);
        const int row = 4 + int(rng.below(24)), cursorX = 3 + int(rng.below(4)), targetX = cursorX + 2 + int(rng.below(7));
        const int trapX = targetX + 1 + int(rng.below(3)), endX = trapX + 1;
        for (int x = 2; x <= endX; ++x) sceneTile(x, row, 0, x <= cursorX ? ownId : neutralId);
        // 0 a hero trap in reach; 1 an alarm; 3 a trap out of reach; 4 a rival keeper's trap; 5 none.
        const uint32_t pick = rng.below(100);
        const unsigned kind = pick < 50 ? 0 : pick < 62 ? 1 : pick < 74 ? 3 : pick < 86 ? 4 : 5;
        sceneAlliances(kind != 4);
        sceneKeeper(7, 4, cursorX, row, targetX, row);
        for (auto &creature : arena.creatures)
            if (get<uint16_t>(creature, 4)) moveToTile(creature, 1, 1);
        for (uint8_t *creature : ownCreatures()) {
            put<int32_t>(creature, 0x37A, 0);
            put<uint16_t>(creature, 0x46D, uint16_t(model::droppedCounterLimit + 1 + rng.below(500)));
            put<uint32_t>(creature, 0x3E6, get<uint32_t>(creature, 0x3E6) & ~0x200000u);
            put<uint16_t>(creature, 0x3CB, 0);
            moveToTile(creature, 2, row);
        }
        arena.script.routeFound = 255; // the way is open
        arena.script.refuseDensity = 0;
        const uint32_t reach = uint32_t(trapX - targetX) + 1 + rng.below(4); // it covers the item's tile, and mostly more
        uint8_t *trap = nullptr;
        if (kind != 5) {
            trap = makeTrap(trapX, row, enemyId, 100, true, kind == 3 ? 1 : reach, false);
            setTrapKind(trap, kind == 1 ? testAlarm : testTrap, kind == 1 ? 0 : 500); // a type worth an operation, or an alarm
            if (kind == 3 && trapX - targetX < 2) moveToTile(trap, targetX + 2, row); // a range of one tile: out of reach
        }
        makeSpecial(modelObjects - 3, targetX, row, 0x75, true, neutralId);
        aao::recon::Use use = reconstructedUse();
        use.memory = &testMemory;
        use.routePlanner = use.expansion = use.doorBreach = use.devicesRemoval = true;
        use.deviceDropInSight = rng.chance(50);
        use.deviceDropSteps = rng.below(4);
        use.breachFightersUndefended = use.breachFightersDefended = 1;
        use.breachFightersMax = 2;
        use.breachMinimumHealthPercent = 0;
        use.breachEngageTicks = 1000000;
        use.breachLimitTicks = 10000000;
        use.approachPatienceTicks = 1000000;
        using RouteEnd = aao::recon::Memory::RouteEnd;
        using Objective = aao::recon::Memory::Objective;
        testMemory.reset();
        testMemory.developmentMemory = {};
        testMemory.armyMemory = {};
        testMemory.routeMemory = {};
        testMemory.objectiveRouteAnswer = true;
        testMemory.stalledAnswer = false;
        testMemory.objectiveKindAnswer = Objective::MagicItem;
        auto &keeper = *reinterpret_cast<dk2::MyComputerPlayer *>(arena.computer);
        boundsLimit = 0xFFFFFFFFu;
        logActions = true;
        ++property.cases;
        const auto bad = [&](const char *what) { policyViolation(property, property.cases, what); };
        const bool dangerous = kind == 0;
        // One dangerous case in four ends by a limit of its own (the operation's time, or the route's stall clock): the trap stays.
        const bool limited = dangerous && property.cases % 4 == 0;
        const int fellDraw = 14 + int(rng.below(10)), fellAt = limited ? 1000 : fellDraw;
        if (limited) use.breachLimitTicks = 20;
        bool ended = false, stands = dangerous, held = false;
        unsigned rested = 0;
        int ownEdge = cursorX;
        uint32_t tick = 1000 + rng.below(100000);
        for (int call = 0; call < 70 && !ended; ++call) {
            tick += 5 + rng.below(20);
            put<uint32_t>(arena.clock, 4, tick);
            put<uint32_t>(arena.computer, 0, get<uint32_t>(arena.computer, 0) & ~(0x80u | 0x3C0000u));
            if (limited && call >= 8) testMemory.stalledAnswer = true;
            if (stands && call == fellAt) { // the trap falls
                put<int32_t>(trap, offsetof(dk2::CTrap, f3C_health), 0);
                stands = false;
            }
            const int before = get<uint16_t>(arena.computer, 0x76);
            const bool mine = sceneOwner(targetX, row) == ownId;
            actionLog.clear();
            trace.clear();
            aao::recon::digRoute(keeper, char(1 + rng.below(3)), use);
            const int after = get<uint16_t>(arena.computer, 0x76);
            ended = phaseOf(get<uint32_t>(arena.computer, 0)) != 7;
            const RouteEnd end = testMemory.objectiveEnds.empty() ? RouteEnd::Stalled : testMemory.objectiveEnds.back();
            if (ended && end == RouteEnd::OpenLine) {
                if (stands) bad("a route to an item ended as an open way under a hero trap that reaches it");
                if (!mine) bad("a route to an item ended before the item's tile was the keeper's");
            }
            // An alarm and no trap leave the open way as it is: the cursor is at the item after the second call at the latest
            // (the first may be the plan's).
            if (call == 1 && !ended && (kind == 1 || kind == 5) && after != targetX)
                bad("an open way to an item that nothing holds was walked tile by tile");
            if (stands) {
                if (after == targetX) {
                    static char text[260];
                    std::string seen;
                    for (const auto &record : testMemory.breaches) seen += " " + std::to_string(int(record.what));
                    std::snprintf(text, sizeof(text), "the cursor stepped onto an item's tile under a hero trap (call %d, from %d to %d, trap at %d "
                        "reach %u, limited %d, sight %d, steps %u, own to %d, operation %d, records%s)", call, before, after, trapX, reach,
                        int(limited), int(use.deviceDropInSight), use.deviceDropSteps, ownEdge, int(testMemory.routeMemory.breach.active), seen.c_str());
                    bad(text);
                }
                held = held || (!ended && call >= 6);
                if (ended) ++itemDeviceSeen[2];
            }
            // The Imps: behind the cursor, and the item's tile three calls after the route rests on it.
            while (ownEdge < after && ownEdge + 1 < targetX) sceneTile(++ownEdge, row, 0, ownId);
            if (!ended && after == targetX && before == targetX && ++rested >= 3) put<uint16_t>(element(targetX, row), 8, ownId);
        }
        const RouteEnd end = testMemory.objectiveEnds.empty() ? RouteEnd::Stalled : testMemory.objectiveEnds.back();
        if (!ended) {
            static char text[200];
            std::snprintf(text, sizeof(text), "the route to an item has no end (kind %u, cursor %d, item at %d, trap at %d %s, limited %d, rested %u, "
                "own to %d, operation %d)", kind, int(get<uint16_t>(arena.computer, 0x76)), targetX, trapX, stands ? "stands" : "gone",
                int(limited), rested, ownEdge, int(testMemory.routeMemory.breach.active));
            bad(text);
        }
        if (testMemory.objectiveEnds.size() > 1) bad("the end of a route to an item was reported twice");
        itemDeviceSeen[0] += dangerous && held;
        if (!dangerous) {
            if (ended && end != RouteEnd::OpenLine) bad("a route to an item that no hero trap worth an operation reaches did not arrive");
            ++itemDeviceSeen[kind == 1 ? 3 : kind + 1];
        } else if (ended && end == RouteEnd::OpenLine) {
            ++itemDeviceSeen[1];
        }
        property.fired += dangerous;
        property.nativeOutcome += dangerous && held; // without the rule the route ends as an open way at once
        logActions = false;
        testMemory.objectiveRouteAnswer = testMemory.stalledAnswer = false;
        testMemory.objectiveKindAnswer = Objective::ManaVault;
        testMemory.developmentMemory = {};
        testMemory.routeMemory = {};
        *at<uint16_t>(vaGoodPlayerId) = 0;
        boundsLimit = 3000;
    }

    // A neutral Portal at the end of a corridor of open floor, the engine finding the way open. The expansion step chooses it,
    // its route arrives, and nobody takes the Portal.
    //   - After an arrival the Portal is not chosen again for stall_ticks: that is the Imps' time.
    //   - Chosen again with the keeper's land nearer than at the arrival before, it arrives again (the Imps are at work).
    //   - Chosen again with the land no nearer, the route ends as OPEN_WAY_UNCLAIMED, a failure, and the attack planner is
    //     owed a turn.
    uint64_t openGoalSeen[4] = {};
    static const char *const openGoalNames[] = {"a Portal that rests after its arrival", "a Portal chosen again with the land nearer",
        "a Portal chosen again in vain", "a Portal chosen a third time, in vain again"};
    void openGoalProperty(PolicyProperty &property, Rng &rng) {
        Arguments arguments;
        prepare(Mode::TrainingMoves, rng, arguments);
        quietStubs();
        sceneTerrain();
        for (int y = 0; y < mapHeight; ++y)
            for (int x = 0; x < mapWidth; ++x) sceneTile(x, y, 2, neutralId);
        const auto ownRooms = roomsOf(arena.player);
        const auto neutralRooms = roomsOf(arena.neutral);
        if (ownRooms.empty() || neutralRooms.empty()) return;
        const int row = 4 + 2 * int(rng.below(12)), startX = 4, length = 4 + 2 * int(rng.below(7)), portalX = startX + length;
        for (int x = 2; x <= portalX; ++x) sceneTile(x, row, 0, x <= startX ? ownId : neutralId);
        sceneAlliances(false);
        for (auto &creature : arena.creatures)
            if (get<uint16_t>(creature, 4)) moveToTile(creature, 1, 1);
        for (uint8_t *room : ownRooms) {
            room[0x18] = 5; // the Heart: every route begins at it
            room[0x9A] = 0;
            put<uint32_t>(room, 0x27, uint32_t(row) << 16 | uint32_t(startX));
        }
        for (uint8_t *room : neutralRooms) room[0x18] = 0x1F;
        uint8_t *const portal = neutralRooms[0];
        portal[0x18] = 3;
        portal[0x9A] = 0;
        put<uint16_t>(portal, 0x1D, neutralId);
        put<uint32_t>(portal, 0x27, uint32_t(row) << 16 | uint32_t(portalX));
        arena.script.routeFound = 255; // the way is open
        arena.script.refuseDensity = 0;
        aao::recon::Use use = reconstructedUse();
        use.memory = &testMemory;
        use.expansion = true;
        use.routePlanner = true;
        use.objectiveCount = 1;
        use.objectives[0] = 1;
        use.portalMaxDistance = 100;
        use.expansionStallTicks = 300 + rng.below(900);
        using RouteEnd = aao::recon::Memory::RouteEnd;
        using Objective = aao::recon::Memory::Objective;
        testMemory.reset();
        testMemory.developmentMemory = {};
        testMemory.routeMemory = {};
        testMemory.objectiveRouteAnswer = true;
        testMemory.stalledAnswer = false;
        testMemory.dueAnswer = true;
        testMemory.objectiveKindAnswer = Objective::Portal;
        auto &keeper = *reinterpret_cast<dk2::MyComputerPlayer *>(arena.computer);
        boundsLimit = 0xFFFFFFFFu;
        ++property.cases;
        const auto bad = [&](const char *what) { policyViolation(property, property.cases, what); };
        uint32_t tick = 1000 + rng.below(100000), arrivedAt = 0;
        int ownEnd = startX;        // the keeper's land reaches so far along the corridor
        int gapBefore = 0;          // its distance from the Portal at the arrival before
        unsigned arrivals = 0, vain = 0;
        for (int round = 0; round < 5; ++round) {
            put<uint32_t>(arena.clock, 4, tick);
            sceneKeeper(0, 0, startX, row, startX, row);
            testMemory.started.clear();
            testMemory.objectiveEnds.clear();
            testMemory.orderMemory = {};
            const unsigned refusals = testMemory.ineligible;
            trace.clear();
            const bool started = aao::recon::pursueObjective(keeper, use);
            const bool rests = use.routePlanner && arrivals && tick - arrivedAt < use.expansionStallTicks;
            if (started == rests) {
                bad(rests ? "a Portal whose way is open was chosen again within stall_ticks" : "a Portal that may be chosen was not");
                break;
            }
            if (rests) {
                if (testMemory.ineligible == refusals || testMemory.lastIneligible != aao::recon::Memory::Ineligible::RetryPending)
                    bad("a resting Portal was not reported as waiting for its retry");
                ++openGoalSeen[0];
            } else {
                for (int call = 0; call < 8 && phaseOf(get<uint32_t>(arena.computer, 0)) == 7; ++call) {
                    trace.clear();
                    aao::recon::digRoute(keeper, 2, use);
                }
                if (phaseOf(get<uint32_t>(arena.computer, 0)) == 7 || testMemory.objectiveEnds.size() != 1) {
                    bad("the route to a Portal with an open way did not end once");
                    break;
                }
                const int gap = portalX - ownEnd;
                const bool inVain = use.routePlanner && arrivals && gap >= gapBefore;
                if (testMemory.objectiveEnds[0] != (inVain ? RouteEnd::Unclaimed : RouteEnd::OpenLine))
                    bad(inVain ? "a Portal chosen again with the land no nearer did not count as failed"
                               : "an arrival counted as a failure although it is the first, or the land has come nearer");
                if (testMemory.orderMemory.owed != inVain) bad("the attack planner's turn was owed for an arrival, or not for a failure");
                if ((testMemory.eventCount("OPEN_WAY_UNCLAIMED") != 0) != (vain + inVain != 0)) bad("the record of a goal nobody takes is missing, or there without one");
                openGoalSeen[1] += use.routePlanner && arrivals && !inVain;
                openGoalSeen[2] += inVain && !vain;
                openGoalSeen[3] += inVain && vain;
                vain += inVain;
                ++arrivals;
                arrivedAt = tick;
                gapBefore = gap;
            }
            // Before the next look: the Imps claim some of the corridor, or nothing; and time passes.
            if (rng.chance(35) && ownEnd < portalX - 1) {
                ownEnd += 1 + int(rng.below(uint32_t(portalX - 1 - ownEnd)));
                for (int x = startX; x <= ownEnd; ++x) sceneTile(x, row, 0, ownId);
            }
            tick += rng.chance(40) ? 1 + rng.below(use.expansionStallTicks) : use.expansionStallTicks + rng.below(400);
        }
        if (arrivals > 1) ++property.fired;
        if (vain) ++property.nativeOutcome; // before, such a goal was chosen at every check
        boundsLimit = 3000;
        testMemory.objectiveRouteAnswer = false;
        testMemory.developmentMemory = {};
        testMemory.routeMemory = {};
        testMemory.orderMemory = {};
        *at<uint16_t>(vaGoodPlayerId) = 0;
    }

    // [defence] heart_defence_percent: the defence of the Heart behind a standing Call to Arms (defendHeart, in the army step).
    // The Heart, a passage east with an enemy on it and something between; the keeper's fighters far away; a call of one of
    // three kinds stands, or none.
    //   - It begins only for an enemy that can walk to the Heart (over the liquids he may enter, by no way longer than
    //     home_radius_tiles, through no shut door of the keeper's) whom the defenders do not match, and who stands at the
    //     Heart or is critical. Any other such enemy is left, with a record.
    //   - Every standing call is taken back at once; while the banner stands nobody is lifted.
    //   - Then one fighter a call is carried to the Heart, the strongest first, and no more than the proportion needs.
    //   - A Heart that is only attacked ends no offensive. A critical threat ends it only while the defenders do not match it, and
    //     then when everybody the keeper has is needed; when two looks in a row, every banner gone, find nobody else to carry; or
    //     120 ticks after it became critical. An offensive whose critical threat is met goes on.
    //   - It ends when the enemy is gone, and the army's next cast waits for recast_delay_ticks.
    uint64_t heartCallSeen[22] = {}, heartDetourTooLong = 0;
    static const char *const heartCallNames[] = {"a defence for an enemy at the Heart", "a defence for a critical threat far from it",
        "an enemy on his way who is left", "the army's call taken back", "the battle step's call taken back",
        "an operation's call taken back", "a banner that goes later", "a banner that never goes: nobody lifted",
        "the proportion met with fighters left away", "every fighter carried", "an enemy behind rock, a liquid or a shut door",
        "one whose way is too long", "the defence ended, the next cast delayed", "an offensive ended for a critical threat",
        "a hand that holds something: nobody lifted", "a defence for a Heart that loses health, the enemy far from it",
        "a Heart below its health threshold: critical", "an offensive that goes on: its critical threat was met",
        "an offensive ended because everybody is needed", "an offensive ended because nobody else can be carried",
        "an offensive ended because the threat was not met in time", "an offensive that goes on while the first defenders are carried"};
    void heartCallProperty(PolicyProperty &property, Rng &rng) {
        Arguments arguments;
        prepare(Mode::AttackResponse, rng, arguments);
        quietStubs();
        Script &script = arena.script;
        script.creatureMutate = script.jobMutate = script.prisonMutate = script.retreatMutate = script.responseMutate = 0;
        script.refuseDensity = script.responseBusy = script.responseBlocked = 0;
        script.mapSizeJitter = 0;
        script.tallMap = false;
        put<int32_t>(arena.world, 0x9DA + 0xC, mapWidth);
        sceneTerrain();
        for (int y = 0; y < mapHeight; ++y)
            for (int x = 0; x < mapWidth; ++x) {
                sceneTile(x, y, 2, neutralId);
                // Nothing stands on it: the model's creatures are not all in the list of the tile they stand on, and a thing
                // linked a second time would close a list into a ring. Whoever the scene places is linked below.
                put<uint16_t>(element(x, y), 0, 0);
            }
        const int heartX = 5, heartY = 6 + int(rng.below(uint32_t(mapHeight - 12)));
        for (int y = heartY - 2; y <= heartY + 2; ++y)
            for (int x = heartX - 2; x <= heartX + 2; ++x) sceneTile(x, y, 0, ownId);
        const int length = 1 + int(rng.below(13)), enemyX = heartX + 2 + length;
        for (int x = heartX + 3; x <= enemyX; ++x) sceneTile(x, heartY, 0, x < heartX + 6 ? ownId : neutralId);
        const int between = length > 1 ? heartX + 3 + int(rng.below(uint32_t(length - 1))) : 0;
        enum Obstacle : unsigned { Nothing, Rock, Water, Lava, Door };
        const unsigned obstacle = between ? rng.below(7) % 5 : unsigned(Nothing);
        if (obstacle == Rock) sceneTile(between, heartY, 2, neutralId);
        // Every second rock has a way round it, four steps longer: near by the distance, and perhaps too far on foot.
        static unsigned rocks = 0;
        // (Not beside the Heart: there the way round would begin on the Heart's own tiles and be shorter.)
        const bool detour = obstacle == Rock && between >= heartX + 5 && ++rocks % 2 == 0;
        if (detour)
            for (const auto &step : {std::pair{-1, 1}, std::pair{-1, 2}, std::pair{0, 2}, std::pair{1, 2}, std::pair{1, 1}})
                sceneTile(between + step.first, heartY + step.second, 0, neutralId);
        if (obstacle == Water) sceneTile(between, heartY, 3, neutralId);
        if (obstacle == Lava) sceneTile(between, heartY, 4, neutralId);
        // The fighters' place, far from home.
        const int awayX = mapWidth - 3, awayY = heartY > mapHeight / 2 ? 2 : mapHeight - 3;
        for (int y = awayY - 1; y <= awayY + 1; ++y)
            for (int x = awayX - 1; x <= awayX + 1; ++x) sceneTile(x, y, 0, ownId);
        sceneAlliances(true);
        uint8_t *enemy = nullptr;
        for (auto &creature : arena.creatures) {
            if (!get<uint16_t>(creature, 4) || get<uint16_t>(creature, 0x28) == ownId) continue;
            moveToTile(creature, mapWidth - 1, awayY > heartY ? 0 : mapHeight - 1);
        }
        for (dk2::CCreature *creature = model::firstCreature(*reinterpret_cast<dk2::CPlayer *>(arena.enemy)); creature && !enemy;
             creature = model::nextOwned(*creature))
            enemy = reinterpret_cast<uint8_t *>(creature);
        const auto own = ownCreatures();
        if (!enemy || own.size() < 2) return;
        const bool swims = rng.chance(50), lava = rng.chance(50);
        uint8_t *const definition = arena.definitions[1];
        put<uint8_t *>(enemy, 0x370, definition);
        put<uint32_t>(definition, 0x686, (get<uint32_t>(definition, 0x686) & ~(0x4001u | 0x30u)) | (swims ? 0x10u : 0) | (lava ? 0x20u : 0));
        sceneStrengths(rng); // every type has a threat and a health
        const auto value = [&](const uint8_t *creature) -> uint32_t {
            const auto &thing = *reinterpret_cast<const dk2::CCreature *>(creature);
            const int32_t threat = model::threatAtLevel(*model::definition(thing), model::level(thing));
            const int32_t full = model::fullHealth(thing), health = model::health(thing);
            if (threat <= 0 || full <= 0 || health <= 0) return 0;
            return uint32_t(uint64_t(threat) * uint64_t(health < full ? health : full) / uint64_t(full));
        };
        for (uint8_t *creature : own) { // fighters the hand may lift, in a quiet state, with their full health
            if (get<uint8_t *>(creature, 0x370) == definition) put<uint8_t *>(creature, 0x370, arena.definitions[2]);
            uint8_t *const type = get<uint8_t *>(creature, 0x370);
            put<uint32_t>(type, 0x686, get<uint32_t>(type, 0x686) & ~0x4001u);
            moveToTile(creature, awayX, awayY);
            put<uint32_t>(creature, 0x25E, 0x88);
            put<uint16_t>(creature, 0x3CB, 0);
            put<uint32_t>(creature, 0x3E6, get<uint32_t>(creature, 0x3E6) & ~uint32_t(model::flagNeverPicked | 0x200000u));
            put<int32_t>(creature, 0x40, model::fullHealth(*reinterpret_cast<const dk2::CCreature *>(creature)));
        }
        moveToTile(enemy, enemyX, heartY);
        put<uint16_t>(enemy, 0x3CB, 0);
        put<int32_t>(enemy, 0x40, model::fullHealth(*reinterpret_cast<const dk2::CCreature *>(enemy)));
        put<uint32_t>(enemy, 0x3E6, get<uint32_t>(enemy, 0x3E6) & ~uint32_t(model::flagNeverPicked));
        if (obstacle == Door) put<uint16_t>(makeDoor(between, heartY, 100), 0x28, ownId);
        reinterpret_cast<dk2::CPlayer *>(arena.player)->plist = reinterpret_cast<decltype(dk2::CPlayer::plist)>(arena.playerList);
        put<uint16_t>(arena.playerList, 0, enemyId);
        reinterpret_cast<dk2::CPlayer *>(arena.enemy)->nextIdx = 0;
        put<uint16_t>(arena.player, 0xB43, uint16_t(heartX));
        put<uint16_t>(arena.player, 0xB45, uint16_t(heartY));
        // The Heart's health: its room with the Heart object, or (no room) not known.
        const bool heartKnown = rng.chance(65);
        const int heartNow = 20 + int(rng.below(81)), heartBefore = rng.chance(50) ? heartNow + int(rng.below(3)) * 10 : -1;
        put<uint16_t>(arena.player, 0x36, 0);
        const int32_t tableBefore = get<int32_t>(reinterpret_cast<uint8_t *>(dk2::g_pObj6F2550), 0x3FB); // put back at the end
        // The Heart's room and object are the scene's own, outside the arena and under tags nothing else uses.
        static uint8_t heartRoom[sizeof(arena.rooms[0])], heartThing[sizeof(arena.objects[0])];
        constexpr uint16_t heartRoomTag = 0xFF0, heartThingTag = 0xFF1;
        uint8_t *const roomNamed = *at<uint8_t *>(vaSceneObjects + uint32_t(heartRoomTag) * 4);
        uint8_t *const objectNamed = *at<uint8_t *>(vaSceneObjects + uint32_t(heartThingTag) * 4);
        if (heartKnown) {
            std::memset(heartRoom, 0, sizeof(heartRoom));
            put<uint32_t>(heartRoom, 0, 0xDEAD0000u);
            put<uint16_t>(heartRoom, 4, heartRoomTag);
            heartRoom[0x18] = 5;
            std::memset(heartThing, 0, sizeof(heartThing));
            put<uint32_t>(heartThing, 0, uint32_t(reinterpret_cast<uintptr_t>(objectVtable)));
            put<uint16_t>(heartThing, 4, heartThingTag);
            put<uint32_t>(heartThing, 0x12, model::thingIsObject);
            put<uint16_t>(heartThing, 0x28, ownId);
            heartThing[0x12C] = 0x0D;
            put<uint16_t>(heartRoom, 0xE, heartThingTag);
            *at<uint8_t *>(vaSceneObjects + uint32_t(heartRoomTag) * 4) = heartRoom;
            *at<uint8_t *>(vaSceneObjects + uint32_t(heartThingTag) * 4) = heartThing;
            put<uint16_t>(arena.player, 0x36, heartRoomTag);
            const int32_t full = 1000 + int32_t(rng.below(4000));
            put<int32_t>(reinterpret_cast<uint8_t *>(dk2::g_pObj6F2550), 0x3FB, full);
            put<int32_t>(heartThing, 0x40, int32_t(int64_t(full) * heartNow / 100));
        }
        put<int32_t>(arena.player, 0x16, int32_t(own.size()));
        const bool handHolds = rng.chance(8); // the keeper's hand holds something: it lifts nobody
        arena.player[0x1BF] = handHolds ? 1 : 0;
        if (arena.player[0x1C0] < 2) arena.player[0x1C0] = 8;
        put<uint32_t>(arena.computer, 0, get<uint32_t>(arena.computer, 0) & ~0x3C000u); // no event of an attack
        arena.computer[0x4ED] = 0; // no number of fighters below which an offensive ends
        auto &keeper = *reinterpret_cast<dk2::MyComputerPlayer *>(arena.computer);
        testMemory.reset();
        testMemory.developmentMemory = {};
        testMemory.armyMemory = {};
        testMemory.attackRouteMemory = {};
        testMemory.routeMemory = {};
        auto &army = testMemory.armyMemory;
        auto &state = testMemory.developmentMemory.homeDefence;
        using Phase = aao::recon::Memory::ArmyOperation::Phase;
        uint32_t tick = 50000 + rng.below(100000);
        put<uint32_t>(arena.clock, 4, tick);
        // The call: the army's own, the battle step's (the keeper's flag without an army), an operation's (no flag), or none.
        enum Call : unsigned { None, Armys, Battles, Operations };
        const unsigned call = rng.chance(15) ? unsigned(None) : rng.chance(60) ? unsigned(Armys) : rng.chance(50) ? unsigned(Battles) : unsigned(Operations);
        const bool offensive = call == Armys || rng.chance(30);
        if (offensive) {
            army.phase = Phase::Fighting;
            army.startTick = army.phaseTick = army.castTick = tick - 700;
            army.targetX = uint16_t(awayX);
            army.targetY = uint16_t(awayY);
            army.byHand = call != Armys;
        }
        keeper.callToArmsPos.x = awayX << 12 | 0x800;
        keeper.callToArmsPos.y = awayY << 12 | 0x800;
        put<uint16_t>(arena.computer, 0x9B, 4);
        put<uint16_t>(arena.player, 0x138, 0x333);
        put<uint32_t>(arena.player, 0x76, (get<uint32_t>(arena.player, 0x76) & ~0x4u) | (call != None ? 4u : 0));
        put<uint32_t>(arena.computer, 0, (get<uint32_t>(arena.computer, 0) & ~0x80u) | (call == Armys || call == Battles ? 0x80u : 0));
        if (call == Operations) testMemory.routeMemory.callTag = 0x333;
        aao::recon::Use use = reconstructedUse();
        use.attackResponse = use.responseOnOwnLand = use.army = use.armyWithoutCall = true;
        use.armyReinforce = use.armyReturn = use.armyDropInSight = false;
        use.armyCallHoldTicks = 100000;
        use.armyContactLimitTicks = use.armyOffensiveLimit = 0;
        use.memory = &testMemory;
        use.armyMinimumLevel = 1; // every fighter of the scene is fit for the army: its offensive ends for nothing else
        use.armyMinimumHealthPercent = 0;
        for (uint8_t *creature : own) put<uint16_t>(creature, 0x46D, uint16_t(model::droppedCounterLimit + 600));
        use.homeRadiusTiles = 4 + rng.below(17);
        use.heartDefencePercent = rng.chance(8) ? 0 : 25 * (1 + rng.below(8));
        use.heartThreatPercent = rng.chance(50) ? 1 + rng.below(60) : 0;
        use.heartHealthPercent = rng.chance(40) ? 1 + rng.below(99) : 0;
        if (heartKnown && heartBefore >= 0) { // the look before this one saw the Heart's health
            state.lookTick = tick - 15;
            state.heartHealth = int16_t(heartBefore);
        }
        use.armyRecastDelay = rng.chance(40) ? 200 + rng.below(600) : 0;
        boundsLimit = 0xFFFFFFFFu;
        logActions = true;
        actionLog.clear();
        ++property.cases;
        const auto bad = [&](const char *what) { policyViolation(property, property.cases, what); };
        const auto removals = [&] {
            unsigned count = 0;
            for (const auto &action : actionLog) count += action.kind == 0x3F && action.position == 0x333;
            return count;
        };
        static uint8_t creaturesBefore[sizeof(arena.creatures)];
        const auto step = [&](uint8_t budget, const uint8_t *&moved) { // one call of the army step; who was moved
            std::memcpy(creaturesBefore, arena.creatures, sizeof(creaturesBefore));
            put<uint32_t>(arena.clock, 4, tick);
            script.responseUnwilling = (get<uint32_t>(arena.player, 0x76) & 4u) ? 255 : 0; // the engine's answer behind a banner
            trace.clear();
            const uint8_t left = uint8_t(aao::recon::commandArmy(keeper, char(budget), use));
            moved = nullptr;
            unsigned changes = 0;
            for (const auto &creature : arena.creatures)
                if (std::memcmp(creature, creaturesBefore + (creature - arena.creatures[0]), sizeof(arena.creatures[0])) != 0) {
                    moved = creature;
                    ++changes;
                }
            if (changes > 1 || (changes == 1 && left != uint8_t(budget - 1)) || left > budget) bad("the step moved more than one creature for one action");
            return left;
        };
        uint32_t whole = 0;
        for (const uint8_t *creature : own) whole += modelWorker(creature) ? 0 : value(creature);
        if (property.cases % 6 == 2) put<uint16_t>(definition, 0x698, 20000); // one who needs everybody
        const uint32_t threat = value(enemy);
        const uint64_t needed = uint64_t(threat) * use.heartDefencePercent / 100;
        const bool open = obstacle == Nothing || detour || (obstacle == Water && swims) || (obstacle == Lava && lava);
        const int onFoot = detour ? length + 4 : length;
        const bool walks = open && length + 2 <= int(use.homeRadiusTiles) && onFoot <= int(use.homeRadiusTiles);
        heartDetourTooLong += detour && length + 2 <= int(use.homeRadiusTiles) && !walks;
        const bool atHeart = onFoot <= 4;
        const int heartSeen = heartKnown ? int(int64_t(get<int32_t>(heartThing, 0x40)) * 100 / get<int32_t>(reinterpret_cast<uint8_t *>(dk2::g_pObj6F2550), 0x3FB)) : -1;
        const bool losing = heartKnown && heartBefore >= 0 && heartSeen < heartBefore;
        const bool weak = use.heartHealthPercent && heartSeen >= 0 && unsigned(heartSeen) < use.heartHealthPercent;
        const bool critical = (use.heartThreatPercent && uint64_t(threat) * 100 >= uint64_t(whole) * use.heartThreatPercent) || weak;
        const bool lacking = use.heartDefencePercent && walks && threat && needed > 0;
        const bool expected = lacking && (atHeart || losing || critical);
        const uint32_t flags = get<uint32_t>(arena.computer, 0);
        const uint8_t *moved = nullptr;
        step(1, moved);
        if (state.active != expected) bad(expected ? "no defence began for an enemy at the Heart nobody answers" : "a defence began without need");
        if (testMemory.eventCount("HEART_THREAT_LEFT") != unsigned(lacking && !expected)) bad("an enemy on his way was left without its record, or a record without one");
        if (!expected) {
            if (removals() || moved || get<uint32_t>(arena.computer, 0) != flags) bad("the keeper acted for a threat it leaves");
            heartCallSeen[2] += lacking;
            const bool rest = use.heartDefencePercent && threat && needed > 0 && (atHeart || losing || critical);
            heartCallSeen[10] += rest && !open;
            heartCallSeen[11] += rest && open && !walks;
            property.nativeOutcome += 1;
        } else {
            ++property.fired;
            heartCallSeen[0] += atHeart;
            heartCallSeen[1] += !atHeart && !losing && !weak;
            heartCallSeen[15] += !atHeart && losing && !critical;
            heartCallSeen[16] += weak;
            if ((call != None) != (removals() == 1)) bad(call != None ? "a standing call was not taken back at once" : "a removal was asked with no call standing");
            if (moved && call != None) bad("a fighter was lifted in the tick the defence began behind a banner");
            if (get<uint32_t>(arena.computer, 0) & 0x80u) bad("the keeper's call flag stands during a defence of the Heart");
            heartCallSeen[3] += call == Armys;
            heartCallSeen[4] += call == Battles;
            heartCallSeen[5] += call == Operations;
            const auto endedNow = [&] { return testMemory.eventCount("ARMY_RETURNS", "cause=HEART_CRITICAL") != 0; };
            const bool everybody = critical && offensive && uint64_t(whole) < needed;
            if (everybody != endedNow())
                bad(everybody ? "a critical threat that needs everybody did not end the offensive at once"
                              : "an offensive ended for the Heart before a defender could be carried home");
            bool ended = everybody;
            heartCallSeen[18] += everybody;
            heartCallSeen[21] += critical && offensive && !everybody;
            const auto liftable = [&](const uint8_t *creature) { // the engine's answers the defence asks, for a fighter away
                auto &thing = *reinterpret_cast<dk2::CCreature *>(const_cast<uint8_t *>(creature));
                const uint32_t stateNow = get<uint32_t>(creature, 0x25E);
                const uint8_t kind = at<uint8_t>(vaStateEntries + stateNow * 25)[0x16];
                return !modelWorker(creature) && value(creature) > 0 && stateNow != model::stateDropped && kind != 7 && kind != 3 &&
                    !thing.fun_48F350() && model::state(thing).fun_478050() != 0x16 && thing._belongsTo(int16_t(ownId));
            };
            const uint32_t criticalSince = tick;
            // The look that began the defence counts: no banner, and nobody the hand could lift.
            unsigned stranded = call == None && std::none_of(own.begin(), own.end(), [&](const uint8_t *creature) {
                return (get<int32_t>(creature, 0x1A) >> 12) == awayX && liftable(creature); }) && !moved;
            if (!ended && call == Armys && testMemory.eventCount("HOME_DEFENCE_CALL_BACK", "source=army by_hand=1") != 1) bad("the offensive does not go on by hand");
            // The banner goes after some calls, or never.
            const bool never = call != None && rng.chance(10);
            unsigned waits = call == None ? 0 : rng.below(4);
            heartCallSeen[6] += !never && waits > 0;
            std::vector<uint32_t> carried;
            uint64_t home = 0;
            const int calls = critical && offensive ? std::max(int(own.size()) + 12, 52) : int(own.size()) + 12;
            for (int i = -1; i < calls; ++i) {
                bool banner = false;
                if (i >= 0) { // i == -1: the call in which the defence began
                    tick += 3;
                    const bool stands = (get<uint32_t>(arena.player, 0x76) & 4u) != 0;
                    if (stands && !never && waits-- == 0) put<uint32_t>(arena.player, 0x76, get<uint32_t>(arena.player, 0x76) & ~0x4u);
                    banner = (get<uint32_t>(arena.player, 0x76) & 4u) != 0;
                    // What this look, if one is due, finds; counted before the step, as the step may carry somebody.
                    unsigned away = 0;
                    for (const uint8_t *creature : own)
                        away += (get<int32_t>(creature, 0x1A) >> 12) == awayX && liftable(creature);
                    const uint64_t homeBefore = home;
                    const bool stillFights = army.phase == Phase::Fighting;
                    step(1, moved);
                    if (state.lookTick == tick) stranded = !banner && !away ? stranded + 1 : 0;
                    if (critical && offensive && !ended && stillFights) {
                        const bool unmet = homeBefore < needed;
                        const bool nobody = stranded >= 2, late = tick - criticalSince >= 120;
                        const bool due = state.lookTick == tick && unmet && (nobody || late);
                        ended = endedNow();
                        if (ended != due && std::getenv("AAO_RECON_TRACE_PROPERTIES"))
                            for (const auto &event : testMemory.branchEvents)
                                std::fprintf(stderr, "heart_call %llu tick +%u: %s %s\n", property.cases, tick - criticalSince, event.reason.c_str(),
                                    event.fields.substr(0, 200).c_str());
                        if (ended != due)
                            bad(due ? "an offensive did not end although its critical threat cannot be met"
                                    : "an offensive ended for a critical threat that is met, or that defenders are still carried for");
                        heartCallSeen[19] += ended && nobody;
                        heartCallSeen[20] += ended && !nobody;
                    }
                }
                if (!moved) continue;
                const uint8_t *const was = creaturesBefore + (moved - arena.creatures[0]);
                const int dropX = get<int32_t>(moved, 0xF6) >> 12, dropY = get<int32_t>(moved, 0xFA) >> 12;
                if (banner) bad("a fighter was lifted while a banner stands");
                if (handHolds) bad("a fighter was lifted by a hand that holds something");
                if (get<uint16_t>(was, 0x28) != ownId || modelWorker(was)) bad("the defence lifted a creature that is no fighter of the keeper");
                if (get<uint32_t>(moved, 0x25E) == model::stateDropped && (dropX != heartX || dropY != heartY)) bad("a defender was not set down at the Heart");
                if (home >= needed) bad("more fighters were carried home than the proportion needs");
                if (!carried.empty() && value(was) > carried.back()) bad("a weaker fighter was carried home before a stronger one");
                if (get<uint32_t>(moved, 0x25E) == model::stateDropped) {
                    carried.push_back(value(was));
                    home += value(was);
                    uint8_t *const landed = arena.creatures[0] + (moved - arena.creatures[0]);
                    put<int32_t>(landed, 0x1A, get<int32_t>(was, 0x1A)); // out of the list of the tile it was lifted from
                    put<int32_t>(landed, 0x1E, get<int32_t>(was, 0x1E));
                    moveToTile(landed, heartX, heartY);
                    put<uint32_t>(landed, 0x25E, 0x88);
                }
            }
            heartCallSeen[13] += ended;
            heartCallSeen[17] += critical && offensive && !ended && home >= needed && army.phase == Phase::Fighting;
            if (!critical && endedNow()) bad("an offensive ended for a Heart that is only attacked");
            if (ended && offensive && army.phase == Phase::Fighting) bad("an offensive that ended for the Heart still fights");
            if (never && !carried.empty()) bad("a fighter was carried home although the banner never went");
            if (!never && !handHolds && home < needed && carried.size() < own.size()) {
                unsigned left = 0; // fighters that could still have been carried
                for (const uint8_t *creature : own) {
                    const auto tile = std::make_pair(get<int32_t>(creature, 0x1A) >> 12, get<int32_t>(creature, 0x1E) >> 12);
                    left += tile.first == awayX && liftable(creature);
                }
                if (left) bad("the defenders do not reach the proportion although fighters were left away");
            }
            heartCallSeen[7] += never;
            heartCallSeen[14] += handHolds;
            heartCallSeen[8] += !never && home >= needed && carried.size() < own.size();
            heartCallSeen[9] += !never && !carried.empty() && home < needed;
            if (!state.active) bad("the defence ended while the enemy still walks to the Heart");
            // The enemy is gone: the defence ends at its second quiet look, and the army's next cast waits.
            moveToTile(enemy, mapWidth - 1, awayY > heartY ? 0 : mapHeight - 1);
            put<uint32_t>(arena.player, 0x76, get<uint32_t>(arena.player, 0x76) & ~0x4u);
            uint32_t endedAt = 0;
            for (int i = 0; i < 20 && !endedAt; ++i) {
                tick += 3;
                step(0, moved);
                if (!state.active) endedAt = tick;
            }
            if (!endedAt || testMemory.eventCount("HOME_DEFENCE_ENDED") != 1) bad("the defence did not end when nobody could walk to the Heart any more");
            else if (army.recastTick < endedAt + use.armyRecastDelay) bad("a call may be cast again before recast_delay_ticks after the defence");
            heartCallSeen[12] += endedAt != 0;
        }
        logActions = false;
        boundsLimit = 3000;
        script.responseUnwilling = 0;
        put<int32_t>(reinterpret_cast<uint8_t *>(dk2::g_pObj6F2550), 0x3FB, tableBefore);
        put<uint16_t>(arena.player, 0x36, 0);
        *at<uint8_t *>(vaSceneObjects + uint32_t(heartRoomTag) * 4) = roomNamed;
        *at<uint8_t *>(vaSceneObjects + uint32_t(heartThingTag) * 4) = objectNamed;
        put<uint32_t>(arena.player, 0x76, get<uint32_t>(arena.player, 0x76) & ~0x4u);
        testMemory.armyMemory = {};
        testMemory.developmentMemory = {};
        testMemory.routeMemory = {};
        testMemory.branchEvents.clear();
        *at<uint16_t>(vaGoodPlayerId) = 0;
    }

    // The expansion of a room that has lost tiles (validate_plots, storage_recovery). A room of one to nine tiles anywhere in a
    // small field, chained in any order. The original takes the tiles with the least and the greatest x + y for its corners.
    //   - Where these span a rectangle the policy's plan is the original one, to the byte.
    //   - Where they do not the plan is the one the original makes for a room of two tiles at the corners of the rectangle round
    //     all the room's tiles: every strip is judged outside that rectangle only, so nothing else can differ.
    //   - No plan is ever without width or height. A room without a tile is not planned.
    uint64_t brokenRoomSeen[5] = {};
    static const char *const brokenRoomNames[] = {"a room as the original plans it", "corners that span nothing", "such a room planned",
        "a plan of the original without width or height", "a room without a tile"};
    void brokenRoomProperty(PolicyProperty &property, Rng &rng) {
        Arguments arguments;
        prepare(Mode::Expansion, rng, arguments);
        quietStubs();
        auto &keeper = *reinterpret_cast<dk2::MyComputerPlayer *>(arena.computer);
        auto *const room = reinterpret_cast<dk2::CRoom *>(arena.rooms[0]);
        const uint16_t tag = uint16_t(get<uint16_t>(arena.rooms[0], 4) & 0xFFF);
        if (!tag) return;
        const int left = 6 + int(rng.below(16)), top = 6 + int(rng.below(16)), open = int(rng.below(3));
        for (int y = top - 3; y < top + 8; ++y)
            for (int x = left - 3; x < left + 8; ++x) {
                sceneTile(x, y, open == 0 || rng.chance(85) ? uint8_t(rng.chance(open ? 30 : 0) ? 1 : 0) : uint8_t(2), rng.chance(90) ? ownId : neutralId);
                put<uint16_t>(element(x, y), 2, 0);
            }
        std::vector<std::pair<int, int>> tiles;
        for (unsigned n = rng.chance(4) ? 0 : 1 + rng.below(9); n; --n) {
            const std::pair<int, int> tile{left + int(rng.below(5)), top + int(rng.below(5))};
            if (std::find(tiles.begin(), tiles.end(), tile) == tiles.end()) tiles.push_back(tile);
        }
        const int endX = left - 3, endY = top - 3; // a tile without a room ends the chain
        const auto chain = [&](const std::vector<std::pair<int, int>> &of) {
            for (const auto &tile : tiles) put<uint16_t>(element(tile.first, tile.second), 2, 0);
            arena.rooms[0][0x2D] = uint8_t(of.empty() ? endX : of[0].first);
            arena.rooms[0][0x2E] = uint8_t(of.empty() ? endY : of[0].second);
            for (size_t i = 0; i < of.size(); ++i) {
                uint8_t *const at = element(of[i].first, of[i].second);
                put<uint16_t>(at, 2, tag);
                at[4] = uint8_t(i + 1 < of.size() ? of[i + 1].first : endX);
                at[5] = uint8_t(i + 1 < of.size() ? of[i + 1].second : endY);
            }
        };
        chain(tiles);
        std::memcpy(&initial, &arena, sizeof(arena));
        const auto run = [&](bool policy, Arena &out) {
            aao::recon::Use use = reconstructedUse();
            use.memory = &testMemory;
            if (policy) (rng.chance(50) ? use.validatePlots : use.storageRecovery) = true;
            trace.clear();
            const int planned = aao::recon::expandRoom(keeper, room, use);
            std::memcpy(&out, &arena, sizeof(arena));
            return planned;
        };
        static Arena mine;
        const int planned = run(true, mine);
        std::memcpy(&arena, &initial, sizeof(arena));
        std::pair<int, int> least{}, most{};
        for (const auto &tile : tiles) {
            if (&tile == &tiles[0] || tile.first + tile.second < least.first + least.second) least = tile;
            if (&tile == &tiles[0] || tile.first + tile.second > most.first + most.second) most = tile;
        }
        const bool spans = !tiles.empty() && most.first >= least.first && most.second >= least.second;
        ++property.cases;
        const auto &plan = *reinterpret_cast<const dk2::MyComputerPlayer *>(mine.computer);
        if (planned && (int8_t(plan.maxX) < 1 || int8_t(plan.maxY) < 1))
            policyViolation(property, property.cases, "an expansion without width or height was planned");
        if (tiles.empty()) {
            if (planned || std::memcmp(&mine, &initial, sizeof(arena))) policyViolation(property, property.cases, "a room without a tile was planned");
            ++brokenRoomSeen[4];
            return;
        }
        if (!spans) {
            const int native = run(false, afterOriginal);
            const auto &empty = *reinterpret_cast<const dk2::MyComputerPlayer *>(afterOriginal.computer);
            brokenRoomSeen[3] += native && (int8_t(empty.maxX) < 1 || int8_t(empty.maxY) < 1);
            std::memcpy(&arena, &initial, sizeof(arena));
            std::pair<int, int> low = tiles[0], high = tiles[0];
            for (const auto &tile : tiles) {
                low = {std::min(low.first, tile.first), std::min(low.second, tile.second)};
                high = {std::max(high.first, tile.first), std::max(high.second, tile.second)};
            }
            chain({low, high});
        }
        const int wanted = run(false, afterOriginal);
        if (planned != wanted || std::memcmp(mine.computer, afterOriginal.computer, sizeof(arena.computer)))
            policyViolation(property, property.cases, spans ? "the plan of a whole room is not the original's" : "a broken room is not planned by its extent");
        ++brokenRoomSeen[spans ? 0 : 1];
        brokenRoomSeen[2] += !spans && planned;
        property.fired += !spans;
    }

    // [spells] create_gold. A field with the Heart and perhaps a Treasury, a spell whose own test refuses some places (a rule
    // of the scene), and everything the entries speak of: gold and what is mined, mana, an exchange that waits, Imps the
    // keeper is short of, a fight. When the spell is due, for what it waits otherwise, and the tile are worked out apart. One
    // case in six: the native gold search, which no longer casts by itself.
    uint64_t createGoldSeen[20] = {};
    static const char *const createGoldNames[] = {"gold enough", "income enough", "the spell not known", "mana short", "an exchange first",
        "a fight first", "a cast", "no legal place", "the switch off", "no income known yet", "between two casts", "mana for an Imp kept",
        "before everything for want of gold", "proactive with income", "beside the Heart", "beside a Treasury", "an income above the highest",
        "a native cast left out", "the gold of a cast on its way", "a cast on the store itself"};
    void createGoldProperty(PolicyProperty &property, Rng &rng) {
        Arguments arguments;
        aao::recon::Use use = reconstructedUse();
        if (property.cases % 6 == 5) {
            prepare(Mode::GoldSearch, rng, arguments);
            quietStubs();
            arena.script.spellState = 3;
            std::memcpy(&initial, &arena, sizeof(arena));
            aao::recon::Use with = use;
            with.memory = &testMemory;
            with.createGold = true;
            const auto casts = [&](const std::vector<uint32_t> &calls) {
                for (uint32_t call : calls)
                    if (call == idCastSpell) return true;
                return false;
            };
            auto &keeper = *reinterpret_cast<dk2::MyComputerPlayer *>(arena.computer);
            trace.clear();
            aao::recon::searchGold(keeper, use);
            originalTrace.swap(trace);
            std::memcpy(&afterOriginal, &arena, sizeof(arena));
            std::memcpy(&arena, &initial, sizeof(arena));
            trace.clear();
            aao::recon::searchGold(keeper, with);
            ++property.cases;
            if (casts(trace)) policyViolation(property, property.cases, "the gold search still casts Create Gold");
            if (!casts(originalTrace) && !sameArena(afterOriginal, arena, {}, false))
                policyViolation(property, property.cases, "a gold search without a cast changed");
            createGoldSeen[17] += casts(originalTrace);
            testMemory.developmentMemory = {};
            return;
        }
        for (int tries = 0; tries < 20 && (!tries || roomsOf(arena.player).empty()); ++tries) prepare(Mode::TrainingMoves, rng, arguments);
        quietStubs();
        t24Field(rng);
        sceneAlliances(true);
        const auto rooms = roomsOf(arena.player);
        const auto own = ownCreatures();
        uint8_t *const levelTables = reinterpret_cast<uint8_t *>(dk2::g_pObj6F2550);
        if (rooms.empty() || !levelTables) return;
        struct Guard {
            uint8_t *tables;
            int32_t was;
            ~Guard() {
                put<int32_t>(tables, 0x54, was);
                spellPlaceForTest = nullptr;
                boundsLimit = 3000;
                testMemory.developmentMemory = {};
                testMemory.branchEvents.clear();
                *at<uint16_t>(vaGoodPlayerId) = 0;
            }
        } guard{levelTables, get<int32_t>(levelTables, 0x54)};
        put<int32_t>(levelTables, 0x54, 3000);
        // The rooms: a Heart of five by five and perhaps a Treasury, each with room for gold or without.
        put<uint16_t>(arena.player, 0x36, get<uint16_t>(rooms[0], 4));
        const int heartX = 8 + int(rng.below(8)), heartY = 8 + int(rng.below(14));
        t24Room(rooms[0], 5, heartX - 2, heartY - 2, 5, 5);
        put<uint16_t>(arena.player, 0xB43, uint16_t(heartX));
        put<uint16_t>(arena.player, 0xB45, uint16_t(heartY));
        const bool treasury = rooms.size() > 1 && rng.chance(75), heartFull = rng.chance(40), treasuryFull = rng.chance(25);
        const int storeX = 22 + int(rng.below(4)), storeY = 6 + int(rng.below(18));
        put<uint32_t>(rooms[0], 0x49, heartFull ? 48000 : rng.below(48000));
        put<uint16_t>(rooms[0], 8, treasury ? get<uint16_t>(rooms[1], 4) : uint16_t(0));
        if (treasury) {
            t24Room(rooms[1], 1, storeX - 1, storeY - 1, 3, 3);
            put<uint32_t>(rooms[1], 0x49, treasuryFull ? 27000 : rng.below(27000));
            put<uint16_t>(rooms[1], 8, 0);
        }
        for (int i = 0; i < 60; ++i) { // rock and foreign ground in the field, not in a room
            const int x = 3 + int(rng.below(26)), y = 3 + int(rng.below(26));
            if ((get<uint16_t>(element(x, y), 2) & 0xFFF) == 0) sceneTile(x, y, rng.chance(50) ? 2 : 0, neutralId);
        }
        // The creatures: Imps and Black Knights at peace, and perhaps one in a fight.
        uint8_t *const worker = arena.definitions[0], *const other = arena.definitions[1];
        worker[0x686] = uint8_t(worker[0x686] | model::definitionWorker);
        other[0x686] = uint8_t(other[0x686] & ~model::definitionWorker);
        int imps = 0;
        bool knights = false;
        for (uint8_t *creature : own) {
            const bool imp = rng.chance(50);
            put<uint8_t *>(creature, 0x370, imp ? worker : other);
            creature[0x36F] = imp ? 1 : 22;
            put<int32_t>(creature, 0x40, 100);
            for (const unsigned field : {0x3CB, 0x3F9, 0x3B7, 0x502}) put<uint16_t>(creature, field, 0);
            put<int32_t>(creature, 0x37A, 0);
            put<uint32_t>(creature, 0x25E, 1);
            put<uint32_t>(creature, 0x3E6, get<uint32_t>(creature, 0x3E6) & ~0x8000u);
            imps += imp;
            knights = knights || !imp;
        }
        const bool fight = !own.empty() && rng.chance(20);
        if (fight) put<int32_t>(own[rng.below(uint32_t(own.size()))], 0x37A, 1);
        put<uint32_t>(arena.player, 0x76, get<uint32_t>(arena.player, 0x76) & ~0x4u);
        // The recipe of a Knight, spell 7, and the spells.
        uint8_t *const record = arena.world + 0x2E70;
        std::memset(record, 0, templeRecordSize);
        put<uint32_t>(record, 0, 1);
        record[4] = 22;
        put<uint32_t>(record, 6, 3);
        record[10] = 7;
        put<uint32_t>(record, 0x12, 2);
        put<uint32_t>(record, 0x16, 1);
        put<uint32_t>(record, 0x1A, 13);
        arena.world[0x731B] = 1;
        const int32_t price = 1000 + int32_t(rng.below(60000)), cost = 10000 + int32_t(rng.below(10000)), imp = 1000 + int32_t(rng.below(9000));
        const int32_t known = rng.chance(88) ? 3 : int32_t(rng.below(3));
        for (int i = 0; i < 12; ++i) {
            const int spell = i == 11 ? 13 : i + 1;
            arena.spellData[i][0x75] = uint8_t(spell);
            put<int32_t>(arena.spellData[i], 0x58, spell == 13 ? cost : spell == 7 ? price : spell == 4 ? imp : 300);
            arena.spells[i][0] = uint8_t(spell);
            put<int32_t>(arena.spells[i], 1, spell == 13 ? known : 3);
            put<int32_t>(arena.spells[i], 0xD, 0);
        }
        const bool upgraded = rng.chance(40);
        put<int32_t>(arena.spells[11], 0xD, upgraded);
        put<uint32_t>(arena.world, 0x1604, uint32_t(reinterpret_cast<uintptr_t>(arena.spellData)));
        put<int32_t>(arena.world, 0x160C, 12);
        put<int32_t>(arena.player, 0x6E, 12);
        put<uint32_t>(arena.player, 0x72, uint32_t(reinterpret_cast<uintptr_t>(arena.spells)));
        put<int32_t>(arena.player, 0x10EA, 200000);
        auto &keeper = *reinterpret_cast<dk2::MyComputerPlayer *>(arena.computer);
        const int32_t mana = int32_t(rng.below(120000));
        put<int32_t>(arena.player, 0x82, mana);
        keeper.tendancyMoney = 9000;
        keeper.maximumImps = int16_t(rng.below(12));
        keeper.tilesPerImpRatio = uint8_t(rng.below(40));
        keeper.cplayer->dungeonArea = int(rng.below(400));
        const int32_t gold = int32_t(rng.below(rng.chance(80) ? 9000 : 30000));
        keeper.cplayer->money = gold;

        use.memory = &testMemory;
        use.createGold = rng.chance(94);
        use.createGoldReserve = rng.chance(30) ? 0 : rng.below(60000);
        use.sacrifice = true;
        use.sacrificeRecipes = uint64_t(1) << 13;
        use.hard.keepMana = rng.chance(60);
        use.hard.keepManaFor = uint64_t(1) << 13;
        use.hard.keepManaTicks = 1000000;
        auto &rule = use.hard.createGold;
        rule.goldThreshold = rng.chance(50) ? 0 : 1 + rng.below(20000);
        rule.minimumMana = rng.chance(60) ? 0 : rng.below(100000);
        rule.intervalTicks = 1 + rng.below(100);
        rule.incomeTicks = 60 + rng.below(1000);
        rule.expectedTicks = rng.below(2000);
        rule.maximumIncome = rng.chance(70) ? 0 : 1 + rng.below(8000);
        rule.firstBelow = rng.chance(60) ? 0 : 1 + rng.below(9000);
        rule.proactive = rng.chance(35);
        rule.beforeExchanges = rng.chance(40);
        rule.beforeImps = rng.chance(40);
        rule.beforeBattle = rng.chance(40);
        static uint32_t refuse, salt;
        static int onlyX, onlyY; // the one tile that is legal all the same: the store's own
        refuse = rng.chance(20) ? 100 : rng.below(90);
        salt = rng.next();
        onlyX = onlyY = -1;
        spellPlaceForTest = [](int x, int y) { return tileHash(x, y, salt) % 100 >= refuse || (x == onlyX && y == onlyY); };

        // The tile: of the stores with room the one nearest to the Heart (the Heart itself, if it has any); the keeper's own
        // floor nearest to it, row by row, where the spell may be cast; else the store's own tile.
        const bool atHeart = !heartFull, hasStore = atHeart || (treasury && !treasuryFull);
        const int atX = atHeart ? heartX : storeX, atY = atHeart ? heartY - 2 : storeY;
        if (refuse == 100 && rng.chance(60)) onlyX = atX, onlyY = atY;
        std::pair<int, int> place{-1, -1};
        int nearest = 1 << 20;
        for (int y = atY - 6; hasStore && y <= atY + 6; ++y)
            for (int x = atX - 6; x <= atX + 6; ++x) {
                if (x < 0 || y < 0 || x >= mapWidth || y >= mapHeight || sceneOwner(x, y) != ownId || element(x, y)[0xA] != 0 ||
                    (get<uint16_t>(element(x, y), 2) & 0xFFF) || !spellPlaceForTest(x, y))
                    continue;
                const int away = (x - atX) * (x - atX) + (y - atY) * (y - atY);
                if (away < nearest) nearest = away, place = {x, y};
            }
        if (hasStore && place.first < 0 && spellPlaceForTest(atX, atY)) place = {atX, atY};

        testMemory.reset();
        testMemory.developmentMemory = {};
        testMemory.branchEvents.clear();
        uint32_t tick = 5000 + rng.below(100000);
        int32_t mined = int32_t(rng.below(200000));
        boundsLimit = 0xFFFFFFFFu;
        ++property.cases;
        struct Look { char left; unsigned casts, waits, refused; std::string why; int x, y; };
        const char budget = char(1 + rng.below(4));
        const auto look = [&](char actions) {
            put<uint32_t>(arena.clock, 4, tick);
            keeper.cplayer->statictics.goldMined = mined;
            testMemory.branchEvents.clear();
            trace.clear();
            Look seen{};
            seen.left = aao::recon::castCreateGold(keeper, actions, use);
            for (size_t i = 0; i + 4 < trace.size(); ++i)
                if (trace[i] == idCastSpell && trace[i + 1] == 13) seen.x = int(trace[i + 2]) >> 12, seen.y = int(trace[i + 3]) >> 12, ++seen.refused;
            const unsigned tried = seen.refused;
            seen.casts = testMemory.eventCount("CREATE_GOLD_CAST");
            seen.refused = testMemory.eventCount("CREATE_GOLD_REFUSED");
            seen.waits = testMemory.eventCount("CREATE_GOLD_WAITS");
            for (const auto &event : testMemory.branchEvents)
                if (const auto found = event.fields.find(" why="); event.reason == "CREATE_GOLD_WAITS" && found != std::string::npos)
                    seen.why = event.fields.substr(found + 5, event.fields.find(' ', found + 5) - found - 5);
            if (tried > 1 || seen.left != char(actions - char(seen.casts)))
                policyViolation(property, property.cases, "Create Gold did not cost one action for one cast");
            if (tried && (seen.x != place.first || seen.y != place.second))
                policyViolation(property, property.cases, "Create Gold was cast at another place than the nearest legal one");
            if (!tried && seen.casts) policyViolation(property, property.cases, "a cast was reported and none was made");
            return seen;
        };
        const auto quiet = [&](const Look &seen) { return !seen.casts && !seen.refused && !seen.waits; };
        if (!quiet(look(budget))) policyViolation(property, property.cases, "Create Gold acted before the income was known");
        createGoldSeen[9] += use.createGold;
        const uint32_t elapsed = rule.incomeTicks + rng.below(50);
        tick += elapsed;
        const int32_t digs = rng.chance(35) ? 0 : int32_t(rng.below(9000));
        mined += digs;
        const uint32_t income = uint32_t(uint64_t(digs) * 1000 / elapsed);
        if (!quiet(look(0))) policyViolation(property, property.cases, "Create Gold acted without an action left");
        // What the entries say, one after the other.
        const uint32_t wanted = rule.goldThreshold ? rule.goldThreshold : 9000;
        const bool first = uint32_t(gold) < rule.firstBelow;
        const bool lacksImp = keeper.tilesPerImpRatio && imps < keeper.maximumImps && int(keeper.cplayer->dungeonArea) / int(keeper.tilesPerImpRatio) > imps;
        int64_t needed = std::max<int64_t>(int64_t(cost) + use.createGoldReserve, rule.minimumMana);
        const bool withoutImp = mana >= needed;
        if (!rule.beforeImps && !first && lacksImp) needed += imp;
        const bool exchange = use.hard.keepMana && knights && mana < price + cost;
        const char *why = "cast";
        if (!use.createGold) why = "off";
        else if (uint32_t(gold) >= wanted) why = "enough";
        else if ((rule.maximumIncome && income > rule.maximumIncome) ||
                 (!rule.proactive && uint64_t(gold) + uint64_t(income) * rule.expectedTicks / 1000 >= wanted)) why = "income";
        else if (known != 3) why = "spell";
        else if (mana < needed) why = "mana";
        else if (exchange && !rule.beforeExchanges && !first) why = "exchange";
        else if (fight && !rule.beforeBattle && !first) why = "fight";
        const std::string expected = why;
        const bool due = expected == "cast", waiting = !due && expected != "off" && expected != "enough";
        // The look with no action left has not looked: the same tick still serves.
        const uint32_t castTick = tick;
        const Look seen = look(budget);
        if ((seen.casts + seen.refused == 1) != due) {
            policyViolation(property, property.cases, due ? "Create Gold was due and not tried" : "Create Gold was tried against its entries");
            if (std::getenv("AAO_RECON_TRACE_PROPERTIES"))
                std::fprintf(stderr, "expected %s seen %s gold %d wanted %u income %u mana %d needed %lld price %d cost %d fight %d\n", why, seen.why.c_str(), gold,
                    wanted, income, mana, static_cast<long long>(needed), price, cost, fight);
        } else if (seen.why != (waiting ? expected : "")) {
            policyViolation(property, property.cases, "what Create Gold waits for was not reported right");
        }
        if (due && place.first < 0 && seen.casts) policyViolation(property, property.cases, "Create Gold was cast without a legal place");
        property.fired += seen.casts;
        createGoldSeen[0] += expected == "enough";
        createGoldSeen[1] += expected == "income";
        createGoldSeen[2] += expected == "spell";
        createGoldSeen[3] += expected == "mana";
        createGoldSeen[4] += expected == "exchange";
        createGoldSeen[5] += expected == "fight";
        createGoldSeen[6] += seen.casts;
        createGoldSeen[7] += due && place.first < 0;
        createGoldSeen[8] += expected == "off";
        createGoldSeen[11] += expected == "mana" && withoutImp;
        createGoldSeen[12] += due && first && ((exchange && !rule.beforeExchanges) || (fight && !rule.beforeBattle));
        createGoldSeen[13] += due && rule.proactive && uint64_t(gold) + uint64_t(income) * rule.expectedTicks / 1000 >= wanted;
        createGoldSeen[14] += due && atHeart;
        createGoldSeen[15] += due && !atHeart && hasStore;
        createGoldSeen[19] += seen.casts && place.first == atX && place.second == atY;
        createGoldSeen[16] += expected == "income" && rule.maximumIncome && income > rule.maximumIncome;
        if (expected == "off") return;
        // Before the pause is over nothing happens; then the same again, and no second record of the same wait.
        if (rule.intervalTicks > 1) {
            tick += rng.below(rule.intervalTicks - 1);
            if (!quiet(look(budget))) policyViolation(property, property.cases, "Create Gold did not keep its pause");
            createGoldSeen[10] += due;
        }
        tick += rule.intervalTicks;
        if (testMemory.developmentMemory.createGold.markTick + rule.incomeTicks <= tick) return; // the income is measured anew
        // The gold of the cast counts as there while the Imps carry it.
        const bool coming = seen.casts && !rule.proactive && tick - castTick < rule.expectedTicks &&
            uint64_t(gold) + uint64_t(income) * rule.expectedTicks / 1000 + (upgraded ? 2000 : 1000) >= wanted;
        const Look again = look(budget);
        if ((again.casts + again.refused == 1) != (due && !coming) || again.waits != unsigned(coming))
            policyViolation(property, property.cases, "Create Gold changed its mind without a reason, or repeated its record");
        createGoldSeen[18] += coming;
    }

    // [operations.retreat]: the forces at a battle (battleStrength). The keeper's land, a strip, the attacked keeper's land
    // with rock, water, lava and a wall whose gap a door may shut; an army by hand that has just lost a fighter, one of its fighters
    // at the front, creatures of the attacked keeper, and creatures and a trap of a third player, the heroes or another keeper. The
    // reassessment's defence, by who it is, against a count written here:
    //   - the attacked keeper's creatures within 12 tiles, whatever lies between;
    //   - a third player's creature within 12 tiles only when it can walk to the battle (its point, or a fighter of the army there)
    //     in at most 24 steps over the liquids it enters and through no shut door but its own, or fires on it in a clear line;
    //   - its trap only when it reaches the battle in a clear line; an ally's nothing.
    static const char *const battleNames[] = {"a third player's creature that walks to the battle", "one behind rock or a liquid: not counted",
        "one behind a shut door: not counted", "one behind its own door: counted", "one that only fires on the battle",
        "one whose way is longer than 24 steps: not counted", "a trap that reaches the battle", "a trap that does not",
        "an attacked keeper's creature without a way: counted", "the heroes", "a third keeper", "an ally's creatures",
        "a fighter of the army that brings the battle to a creature"};
    uint64_t battleSeen[std::size(battleNames)] = {};
    void battleForcesProperty(PolicyProperty &property, Rng &rng) {
        Arguments arguments;
        prepare(Mode::AttackManagement, rng, arguments);
        quietStubs();
        auto &script = arena.script;
        script.attackMutate = script.creatureMutate = script.jobMutate = script.prisonMutate = script.retreatMutate = 0;
        script.tallMap = false;
        put<int32_t>(arena.world, 0x9DA + 0xC, mapWidth);
        script.routeTestDensity = 255;
        script.refuseDensity = 0;
        script.actionCalls = 0;
        script.actionLimit = 1000000;
        uint8_t *const computer = arena.computer;
        sceneTerrain();
        sceneThreatTables();
        const bool ally = rng.chance(10), heroes = rng.chance(50);
        sceneAlliances(true);
        const auto foreign = roomsOf(arena.neutral), rooms = roomsOf(arena.player);
        if (foreign.empty() || rooms.empty()) return;
        for (int y = 0; y < mapHeight; ++y)
            for (int x = 0; x < mapWidth; ++x) sceneTile(x, y, 2, neutralId);
        const int top = 6, border = 12, heartX = 26, heartY = 11;
        const uint32_t rockShare = rng.below(3) * 9, liquidShare = rng.below(3) * 7;
        for (int y = top; y <= top + 10; ++y)
            for (int x = 2; x <= 28; ++x) {
                const uint32_t pick = x > border + 3 && x < heartX - 1 ? rng.below(100) : 99;
                sceneTile(x, y, pick < rockShare ? 2 : pick < rockShare + liquidShare ? 3 : pick < rockShare + 2 * liquidShare ? 4 : 0,
                    x <= border ? ownId : enemyId);
            }
        const bool wall = rng.chance(65), gapAtEnd = rng.chance(50);
        const int wallX = border + 5 + int(rng.below(3)), gapY = gapAtEnd ? top + 10 : top + int(rng.below(11));
        if (wall)
            for (int y = top; y <= top + 10; ++y) sceneTile(wallX, y, y == gapY ? 0 : 2, enemyId);
        // A second wall behind it with its gap at the other end: a long way for a near creature.
        if (wall && gapAtEnd)
            for (int y = top; y <= top + 10; ++y) sceneTile(wallX + 2, y, y == top ? 0 : 2, enemyId);
        scenePlayers();
        const unsigned attackedNumber = arena.enemy[0x10FC] & 0xF;
        put<uint32_t>(arena.playerList, 0xA, uint32_t(reinterpret_cast<uintptr_t>(arena.attacked)) + attackedPlayerSize -
            attackedNumber * attackedPlayerSize);
        for (uint8_t *room : foreign)
            if (room[0x18] == 5) room[0x18] = 0x1F;
        foreign[0][0x18] = 5;
        foreign[0][0x9A] = 0;
        put<uint16_t>(foreign[0], 0x27, uint16_t(heartX));
        put<uint16_t>(foreign[0], 0x29, uint16_t(heartY));
        put<uint16_t>(arena.attacked, 0x36, get<uint16_t>(foreign[0], 4));
        put<uint16_t>(arena.enemy, 0xB43, uint16_t(heartX));
        put<uint16_t>(arena.enemy, 0xB45, uint16_t(heartY));
        for (uint8_t *room : rooms)
            if (room[0x18] == 5 || room[0x18] == 2) room[0x18] = 0x1F;
        rooms[0][0x18] = 5;
        rooms[0][0x9A] = 0;
        put<uint16_t>(arena.player, 0xB43, 4);
        put<uint16_t>(arena.player, 0xB45, uint16_t(top + 1));
        const auto fighters = stableFighters(rng, 4, top + 3);
        sceneStrengths(rng);
        if (fighters.size() < 2) return;
        for (int i = 0; i < modelDefinitions; ++i) { // which liquids a type enters, and its ranged attack
            uint8_t *const definition = arena.definitions[i];
            definition[0x686] = uint8_t((definition[0x686] & ~0x30) | (rng.chance(25) ? 0x10 : 0) | (rng.chance(25) ? 0x20 : 0));
            definition[model::spellSlotCountOffset] = uint8_t(rng.chance(35) ? 1 : 0);
            definition[model::spellSlotOffset] = 1;
            definition[model::spellSlotOffset + 1] = uint8_t(rng.below(6));
        }
        // The others: the first of the attacked keeper in sight of the border, more of it behind; then the third player's.
        std::vector<uint8_t *> foes;
        for (auto &creature : arena.creatures)
            if (get<uint16_t>(creature, 4) && get<uint16_t>(creature, 0x28) != ownId) foes.push_back(creature);
        if (foes.size() < 3) return;
        const uint16_t calm = t24CalmState();
        const bool door = wall && rng.chance(70);
        const auto place = [&](uint8_t *creature, uint16_t owner, int x, int y) {
            if ((sceneFlags(x, y) & 1) || (door && x == wallX && y == gapY)) x = border + 1; // nobody stands in rock or a shut door
            put<uint16_t>(creature, 0x28, owner);
            put<uint16_t>(creature, 0x3CB, rng.chance(8) && creature != foes[0] ? ownId : uint16_t(0));
            put<uint32_t>(creature, 0x3E6, get<uint32_t>(creature, 0x3E6) & ~(0x200000u | model::flagNeverPicked | 0x8000u));
            if (rng.chance(8) && creature != foes[0]) put<uint32_t>(creature, 0x3E6, get<uint32_t>(creature, 0x3E6) | 0x200000u);
            put<uint32_t>(creature, 0x25E, calm);
            put<int32_t>(creature, 0x37A, 0);
            put<uint16_t>(creature, 0x3F9, 0);
            put<int32_t>(creature, 0x40, std::max<int32_t>(1, model::fullHealth(*reinterpret_cast<dk2::CCreature *>(creature))));
            moveToTile(creature, x, y);
        };
        place(foes[0], enemyId, border + 1, top + int(rng.below(11)));
        for (size_t i = 1; i < foes.size(); ++i) {
            const int x = wall && rng.chance(60) ? wallX + 1 + int(rng.below(3)) : border + 1 + int(rng.below(15));
            place(foes[i], i == 1 ? enemyId : neutralId, x, top + int(rng.below(11)));
        }
        if (rng.chance(35)) { // one that fires across the lava round it, near the creature at the border
            uint8_t *const shooter = foes[2];
            const int x = border + 3, y = get<int32_t>(foes[0], 0x1E) >> 12;
            uint8_t *const definition = get<uint8_t *>(shooter, 0x370);
            definition[0x686] = uint8_t(definition[0x686] & ~0x30);
            definition[model::spellSlotCountOffset] = 1;
            definition[model::spellSlotOffset + 1] = 0;
            for (const auto &side : {std::pair{0, 0}, std::pair{1, 0}, std::pair{-1, 0}, std::pair{0, 1}, std::pair{0, -1}})
                if (inMap(x + side.first, y + side.second) && x + side.first < wallX)
                    sceneTile(x + side.first, y + side.second, side.first || side.second ? 4 : 0, enemyId);
            place(shooter, neutralId, x, y);
        }
        const uint16_t doorOwner = rng.chance(50) ? neutralId : enemyId;
        if (door) put<uint16_t>(makeDoor(wallX, gapY, rng.chance(85) ? 100 : 0), 0x28, doorOwner);
        const bool trap = rng.chance(60);
        const int trapX = border + 2 + int(rng.below(7)), trapY = top + int(rng.below(11));
        const unsigned trapReach = 2 + rng.below(4);
        const bool trapPlaced = trap && !(sceneFlags(trapX, trapY) & 1) && !(door && trapX == wallX && trapY == gapY);
        if (trapPlaced) setTrapKind(makeTrap(trapX, trapY, neutralId, 500, true, trapReach, false), testFearTrap, 1234);
        arena.player[0x1AE + arena.neutral[0x10FC]] = ally ? 1 : 0;
        *at<uint16_t>(vaGoodPlayerId) = heroes ? neutralId : uint16_t(0);
        aao::recon::Use use = reconstructedUse();
        use.attackManagement = use.attackFront = use.callToArmsRemoval = true;
        use.memory = &testMemory;
        use.army = use.armyWithoutCall = use.armyDropInSight = use.armyCastAtFront = use.armyRetreat = true;
        use.armyReinforce = use.armyReturn = false;
        use.armyMinimumLevel = 1;
        use.armyMinimumHealthPercent = 0;
        use.armyMinimumFighters = 1;
        use.armyFrontTiles = 8;
        use.armyCallHoldTicks = 100000;
        use.armyContactLimitTicks = 0;
        use.retreatAfterLosses = 1;
        use.retreatHoldTicks = 600;
        testMemory.reset();
        testMemory.developmentMemory = {};
        testMemory.armyMemory = {};
        testMemory.routeMemory = {};
        testMemory.branchEvents.clear();
        auto &army = testMemory.armyMemory;
        auto &keeper = *reinterpret_cast<dk2::MyComputerPlayer *>(computer);
        const uint32_t now = 5000 + rng.below(20000);
        put<uint32_t>(computer, 0, get<uint32_t>(computer, 0) & ~(0x80u | 0x3C0000u));
        put<uint16_t>(computer, 0x9B, uint16_t(1u << attackedNumber));
        put<uint32_t>(arena.player, 0x76, get<uint32_t>(arena.player, 0x76) & ~0x4u);
        put<uint16_t>(arena.player, 0x138, 0);
        arena.player[0x1BF] = 0;
        army.phase = aao::recon::Memory::ArmyOperation::Phase::Fighting;
        army.byHand = true;
        army.startTick = army.phaseTick = army.castTick = now - 90;
        army.targetX = uint16_t(heartX - 2);
        army.targetY = uint16_t(heartY);
        // One fighter fell; another stands at the front, or far ahead beyond the wall, or at home.
        const auto type = [](uint8_t *creature) { return uint8_t(reinterpret_cast<dk2::CCreature *>(creature)->typeId); };
        army.members[0] = {get<uint16_t>(fighters[0], 4), type(fighters[0]), false, 10};
        army.members[1] = {get<uint16_t>(fighters[1], 4), type(fighters[1]), false, 10};
        army.memberCount = 2;
        put<uint32_t>(fighters[0], 0x3E6, get<uint32_t>(fighters[0], 0x3E6) | 0x200000u);
        const unsigned stands = rng.below(3);
        int frontX = stands == 0 ? border : stands == 1 ? wallX + 1 : 4;
        const int frontY = stands == 1 ? top + 1 + int(rng.below(9)) : top + 3;
        if (stands == 1 && (sceneFlags(frontX, frontY) & 1)) frontX = border;
        moveToTile(fighters[1], frontX, frontY);
        boundsLimit = 0xFFFFFFFFu;
        put<uint32_t>(arena.clock, 4, now);
        trace.clear();
        static Arena scene;
        std::memcpy(&scene, &arena, sizeof(arena));
        aao::recon::commandArmy(keeper, 1, use);
        std::memcpy(&arena, &scene, sizeof(arena));
        boundsLimit = 3000;
        const auto done = [&] {
            testMemory.armyMemory = {};
            testMemory.developmentMemory = {};
            testMemory.branchEvents.clear();
            *at<uint16_t>(vaGoodPlayerId) = 0;
        };
        int64_t got[5] = {-1, -1, -1, -1, -1};
        int battleX = -1, battleY = -1;
        for (const auto &event : testMemory.branchEvents) {
            if (event.reason != "ARMY_REASSESSED") continue;
            static const char *const fields[] = {"defence", "defence_attacked", "defence_keepers", "defence_heroes", "defence_traps"};
            for (int i = 0; i < 5; ++i) got[i] = int64_t(t24Field(event.fields, fields[i]));
            battleX = int(t24Field(event.fields, "battle_x"));
            battleY = int(t24Field(event.fields, "battle_y"));
        }
        if (battleX < 0) return done(); // no frontline in this scene
        ++property.cases;
        // The count.
        const auto liquidAt = [&](int x, int y) { return sceneFlags(x, y) & 0x80 ? 1u : sceneFlags(x, y) & 0x100 ? 2u : 0u; };
        const auto shut = [&](int x, int y, int owner) {
            for (const uint8_t *thing = sceneObject(get<uint16_t>(element(x, y), 0)); thing; thing = sceneObject(get<uint16_t>(thing, 0xC)))
                if (get<uint32_t>(thing, 0x12) == model::thingIsDoor && int(get<uint16_t>(thing, 0x28)) != owner && get<int32_t>(thing, 0x40) > 0)
                    return true;
            return false;
        };
        const auto blocks = [&](int x, int y) {
            if (!inMap(x, y) || (sceneFlags(x, y) & 1)) return true;
            for (const uint8_t *thing = sceneObject(get<uint16_t>(element(x, y), 0)); thing; thing = sceneObject(get<uint16_t>(thing, 0xC)))
                if (get<uint32_t>(thing, 0x12) == model::thingIsDoor && model::doorBlocksSight(*reinterpret_cast<const dk2::CDoor *>(thing)))
                    return true;
            return false;
        };
        const auto within = [&](int x, int y) { return (x - battleX) * (x - battleX) + (y - battleY) * (y - battleY) <= 144; };
        std::vector<std::pair<int, int>> battle{{battleX, battleY}};
        if (within(frontX, frontY)) battle.emplace_back(frontX, frontY);
        // The steps from a tile to the battle (any: a way over every liquid; through: through every door); -1 without one.
        const auto way = [&](int fromX, int fromY, unsigned liquids, int owner, bool doors, size_t targets) {
            std::vector<int> steps(size_t(mapWidth) * mapHeight, -1), queue{fromY * mapWidth + fromX};
            steps[size_t(queue[0])] = 0;
            for (size_t head = 0; head < queue.size(); ++head) {
                const int tx = queue[head] % mapWidth, ty = queue[head] / mapWidth;
                for (size_t i = 0; i < targets; ++i)
                    if (tx == battle[i].first && ty == battle[i].second) return steps[size_t(queue[head])];
                for (const auto &move : {std::pair{1, 0}, std::pair{-1, 0}, std::pair{0, 1}, std::pair{0, -1}}) {
                    const int nx = tx + move.first, ny = ty + move.second;
                    if (!inMap(nx, ny) || steps[size_t(ny) * mapWidth + nx] >= 0) continue;
                    const bool goal = std::find(battle.begin(), battle.begin() + ptrdiff_t(targets), std::pair{nx, ny}) != battle.begin() + ptrdiff_t(targets);
                    // The battle's own tiles may be a door, a wall or a liquid: whatever is fought there is beside it.
                    if (!goal && ((sceneFlags(nx, ny) & 1) || (liquidAt(nx, ny) & ~liquids) || (doors && shut(nx, ny, owner)))) continue;
                    steps[size_t(ny) * mapWidth + nx] = steps[size_t(queue[head])] + 1;
                    queue.push_back(ny * mapWidth + nx);
                }
            }
            return -1;
        };
        uint64_t attackedSum = 0, thirdSum = 0, trapSum = 0;
        for (auto &creature : arena.creatures) {
            const uint16_t owner = get<uint16_t>(creature, 0x28);
            if (!get<uint16_t>(creature, 4) || owner == ownId) continue;
            const int x = get<int32_t>(creature, 0x1A) >> 12, y = get<int32_t>(creature, 0x1E) >> 12;
            if (!within(x, y) || (get<uint32_t>(creature, 0x3E6) & 0x200000u) || modelHeld(creature)) continue;
            const auto &thing = *reinterpret_cast<const dk2::CCreature *>(creature);
            const int32_t full = model::fullHealth(thing), health = model::health(thing);
            const int32_t threat = model::threatAtLevel(*model::definition(thing), model::level(thing));
            const uint64_t value = full > 0 && health > 0 && threat > 0 ? uint64_t(threat) * uint64_t(std::min(health, full)) / uint64_t(full) : 0;
            const uint8_t *const definition = get<const uint8_t *>(creature, 0x370);
            const unsigned liquids = (definition[0x686] & 0x10 ? 1u : 0u) | (definition[0x686] & 0x20 ? 2u : 0u) | liquidAt(x, y);
            const int steps = way(x, y, liquids, owner, true, battle.size());
            const bool walks = steps >= 0 && steps <= 24;
            if (owner == enemyId) {
                attackedSum += value;
                battleSeen[8] += value && !walks;
                continue;
            }
            battleSeen[11] += ally && value;
            if (ally) continue;
            bool ranged = false, fires = false;
            for (unsigned slot = 0; slot < definition[model::spellSlotCountOffset] && slot < 3; ++slot) {
                const uint8_t *const entry = definition + model::spellSlotOffset + model::spellSlotSize * slot;
                ranged = ranged || (entry[0] == 1 && entry[1] <= creature[0x403]);
            }
            for (const auto &tile : battle) {
                const int dx = tile.first - x, dy = tile.second - y;
                fires = fires || (ranged && dx * dx + dy * dy <= 16 && ((!dx && !dy) || referenceSight(x, y, tile.first, tile.second, blocks)));
            }
            if (walks || fires) thirdSum += value;
            if (!value) continue;
            const int free = way(x, y, 3, owner, false, battle.size()), dry = way(x, y, liquids, owner, false, battle.size());
            battleSeen[0] += walks;
            battleSeen[1] += !walks && !fires && dry < 0;
            battleSeen[2] += !walks && !fires && dry >= 0 && dry <= 24;
            battleSeen[3] += walks && door && doorOwner == neutralId && way(x, y, liquids, -1, true, battle.size()) < 0;
            battleSeen[4] += fires && !walks;
            battleSeen[5] += !fires && steps > 24;
            battleSeen[9] += heroes && (walks || fires);
            battleSeen[10] += !heroes && (walks || fires);
            battleSeen[12] += battle.size() > 1 && walks && !(way(x, y, liquids, owner, true, 1) >= 0);
            (void)free;
        }
        if (trapPlaced && within(trapX, trapY) && !ally) {
            bool reaches = false;
            for (const auto &tile : battle) {
                const int dx = tile.first - trapX, dy = tile.second - trapY;
                reaches = reaches || (!dx && !dy) || (dx * dx + dy * dy < int(trapReach * trapReach) && referenceSight(trapX, trapY, tile.first, tile.second, blocks));
            }
            if (reaches) trapSum = 1234;
            ++battleSeen[reaches ? 6 : 7];
        }
        const auto bad = [&](const char *what) { policyViolation(property, property.cases, what); };
        if (uint64_t(got[1]) != attackedSum) bad("the attacked keeper's creatures at the battle are not all counted, or others are");
        if (uint64_t(heroes ? got[3] : got[2]) != thirdSum) bad("a third player's creature that cannot take part was counted, or one that can was not");
        if ((heroes ? got[2] : got[3]) != 0) bad("a third player's creatures were counted for the wrong side");
        if (uint64_t(got[4]) != trapSum) bad("a trap that does not reach the battle was counted, or one that does was not");
        if (uint64_t(got[0]) != attackedSum + thirdSum + trapSum) bad("the defence is not the sum of its sides");
        property.fired += thirdSum != 0;
        ++property.nativeOutcome;
        done();
    }

    // Use::endlessWalkGuard: a passage towards a tile nobody can dig, by the reconstructed route dig and by the original
    // one (whose keeper has the guard as well). Where the line walker would run for ever it is not called: the keeper's task ends
    // as after a walk that gave up, a gold route under the failure policy is given up as a failure, and the plot dig that follows
    // does not turn back to the passage. Everywhere else the walker is called as ever.
    static const char *const endlessWalkNames[] = {"a passage into a gem seam", "a passage into rock", "open ground behind the seam's tile",
        "earth at the end", "lava at the end", "earth on the way", "a walk along a wall", "the guard off", "the original route dig",
        "a bridge before the seam", "a gold route given up", "the plot dig after it"};
    uint64_t endlessWalkSeen[std::size(endlessWalkNames)] = {};
    void endlessWalkProperty(PolicyProperty &property, Rng &rng) {
        Arguments arguments;
        prepare(Mode::RouteDig, rng, arguments);
        quietStubs();
        sceneTerrain();
        sceneAlliances(false);
        put<uint32_t>(arena.terrain[5], 0x17B, 3); // rock as the game's: solid and impenetrable
        arena.script.sceneWorld = 1;
        arena.script.routeFound = 0;
        for (int y = 0; y < mapHeight; ++y)
            for (int x = 0; x < mapWidth; ++x) sceneTile(x, y, x < 1 || y < 1 || x > 30 || y > 30 ? 5 : 0, neutralId);
        const unsigned kind = rng.chance(40) ? rng.below(2) : rng.below(7);
        const int toX = 9 + int(rng.below(14)), toY = 9 + int(rng.below(14)), side = int(rng.below(4)), away = 3 + int(rng.below(5)),
            slide = int(rng.below(3)) - 1;
        const int stepX = side == 0 ? 1 : side == 1 ? -1 : 0, stepY = side == 2 ? 1 : side == 3 ? -1 : 0;
        const int fromX = toX - stepX * away + (stepX ? 0 : slide), fromY = toY - stepY * away + (stepY ? 0 : slide);
        const uint8_t hard = kind == 1 ? 5 : 7;
        for (int y = -1; y <= 1; ++y)
            for (int x = -1; x <= 1; ++x) sceneTile(toX + x, toY + y, hard, neutralId);
        if (kind == 2) sceneTile(toX, toY + 1, 0, neutralId);
        if (kind == 3) sceneTile(toX, toY, 1, neutralId);
        if (kind == 4) sceneTile(toX, toY, 4, neutralId);
        if (kind == 5) // a bank of earth across the way
            for (int i = -3; i <= 3; ++i) sceneTile(toX - stepX * 2 + (stepX ? 0 : i), toY - stepY * 2 + (stepX ? i : 0), 1, neutralId);
        const bool never = kind <= 1, liquid = rng.chance(30), lava = rng.chance(50);
        sceneTile(fromX, fromY, liquid ? (lava ? 4 : 3) : 0, ownId);
        sceneTile(fromX - stepX, fromY - stepY, 0, ownId); // the keeper's ground beside the bridge
        arena.script.availability[8] = arena.script.availability[0x11] = 3;
        put<int32_t>(arena.player, 0x7E, 30000);
        aao::recon::Use use = reconstructedUse();
        use.endlessWalkGuard = rng.chance(85);
        use.routeDig = use.enemyLandTest = rng.chance(60);
        const bool gold = use.routeDig && rng.chance(35);
        use.goldRouteFailure = gold;
        use.memory = gold ? &testMemory : nullptr;
        testMemory.reset();
        testMemory.routes.clear();
        sceneKeeper(7, gold ? 6 : 2, fromX, fromY, toX, toY);
        put<uint32_t>(arena.computer, 0, (get<uint32_t>(arena.computer, 0) & ~2u) | (kind == 6 ? 2u : 0u));
        put<int32_t>(arena.computer, 4, 900);
        auto &keeper = *reinterpret_cast<dk2::MyComputerPlayer *>(arena.computer);
        const char budget = never ? char(1 + rng.below(3)) : char(1); // the stub moves the cursor: one step is looked at
        bridgesOnLiquid = true;
        boundsLimit = 0xFFFFFFFFu;
        lineWalkerCalls = 0;
        const unsigned stopped = aao::recon::endlessWalksStopped;
        trace.clear();
        ++property.cases;
        const char left = aao::recon::digRoute(keeper, budget, use);
        const auto bad = [&](const char *what) { policyViolation(property, property.cases, what); };
        if (!never || !use.endlessWalkGuard) {
            if (!lineWalkerCalls) bad("the line walker was left out although it would have ended, or without the guard");
            if (aao::recon::endlessWalksStopped != stopped) bad("a walk that ends was counted as stopped");
            endlessWalkSeen[7] += never;
        } else {
            ++property.fired;
            if (lineWalkerCalls) bad("the line walker was called for a walk without end");
            if (aao::recon::endlessWalksStopped != stopped + 1) bad("the stopped walk was not counted once");
            if (left != budget - 1) bad("the stopped walk cost more than its unit");
            if (get<int32_t>(arena.computer, 4) != 0) bad("the clock of the task was not set back");
            if (get<uint16_t>(arena.computer, 0x76) != fromX || get<uint16_t>(arena.computer, 0x78) != fromY) bad("the cursor was moved");
            const uint32_t phase = phaseOf(get<uint32_t>(arena.computer, 0));
            if (gold) {
                if (phase != 4) bad("a gold route that cannot arrive was not given up");
                if (testMemory.routes.size() != 1 || testMemory.routes[0].end != aao::recon::Memory::RouteEnd::WalkGaveUp)
                    bad("a gold route that cannot arrive was not remembered as a failure");
                ++endlessWalkSeen[10];
            } else {
                if (phase != 2) bad("the task did not go on with the plot");
                // The plot of two by two tiles behind the passage.
                put<uint16_t>(arena.computer, 0x82, 0);
                put<uint32_t>(arena.computer, 0x86, uint32_t(toY) << 16 | uint32_t(toX));
                arena.computer[0x8F] = arena.computer[0x90] = arena.computer[0x91] = 1;
                arena.computer[0x92] = arena.computer[0x93] = 2;
                keeper.currentRoomToBuild = 1;
                use.memory = nullptr;
                for (unsigned step = 0; step < 4 && phaseOf(get<uint32_t>(arena.computer, 0)) == 2; ++step) aao::recon::digRoomPlot(keeper, 1, use);
                if (phaseOf(get<uint32_t>(arena.computer, 0)) != 3) bad("the plot dig after the passage did not go on to the building");
                if (aao::recon::endlessWalksStopped != stopped + 1) bad("the passage was tried again at once");
                ++endlessWalkSeen[11];
            }
            endlessWalkSeen[8] += !use.routeDig;
            endlessWalkSeen[9] += liquid;
        }
        if (use.endlessWalkGuard || !never) ++endlessWalkSeen[kind];
        bridgesOnLiquid = false;
        boundsLimit = 3000;
        testMemory.routes.clear();
        *at<uint16_t>(vaGoodPlayerId) = 0;
    }

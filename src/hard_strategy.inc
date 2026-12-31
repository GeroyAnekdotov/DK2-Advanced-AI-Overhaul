// Created and maintained by GeroyAnekdotov.
// Copyright (c) 2026 GeroyAnekdotov.
// AAO (Native Foundation): [hard_strategy], the competitive strategy of AAO Hard.
//
// Included once, by native_ai_reconstruction.cpp, whose helpers it uses. Its decisions are made here and nowhere else;
// the other rules only ask it, each behind one test of Use::hard, which is off for every keeper but one whose configuration
// sets [hard_strategy] enabled.
//
// The rooms. In place of the room planning, which knows one size and one place in the order for each room and holds the
// task slot while it searches and digs, the strategy develops the dungeon by the state of the game:
//   1. The primary rooms, in their order, each with its first size. Several are under way at a time, beside the task slot:
//      a room's ground and the passage to it are marked together, and each tile is built as soon as it is claimed and paid.
//   2. The Lair grows ahead of the need for beds. A creature a captor holds counts as one without a bed in the game's own
//      count (004C6DD0), so it does here.
//   3. The growth to the intermediate targets, and the room patterns of the elite creatures the configuration ranks. The
//      Library is built in the pattern of the elite Warlock from its first tile. A pattern is left alone while its creature
//      is awaited; afterwards its odd tiles (Lair corners, the ring of Training Room) join the room they stand round.
//   4. Growth by need: a full room, an army too large for its Combat Pit, a full Treasury.
//   5. Every other room is held back until the first four are done and the army stands, or a time without that has passed.
//      The room planning builds them then. A Training Room of its own is never built where there can be a Combat Pit.
// The gold goes to the tiles in that order. What the way to the next gold and the next payday cost is held back from
// steps 3 to 5.
//
// The Portal weighs a creature type by the places its room offers less those of the type the keeper has (004DCE70,
// 004DBF90), so step 4 also enlarges the room of a wanted type while few places are left: the Combat Pit for Black Knights,
// whose exchanges for Knights free their places again. No room is enlarged for a type the keeper sends away.
//
// Nothing waits for ever. A room without ground is tried smaller, then left for a while; a pattern without ground becomes an
// ordinary room, and one whose creature does not come is given up; a tile without gold lets the cheaper ones go on; an exchange
// that does not come near lets the Imps be made. Wages that are owed, beds and an enemy at the Heart go before the stages.
//
// The engine's rules are its own: every tile is dug, claimed and paid, every creature comes out of a Portal, and the order
// of the research is the level's.
namespace {
    using Hard = Development::Hard;
    using HardWork = Hard::Work;
    unsigned hardFighters(MyComputerPlayer &computer);
    constexpr uint8_t hardLibraryType = 6, hardTrainingType = 7, hardCasinoType = 15, hardPitType = 16, hardRogue = 24;
    constexpr uint8_t hardWarlock = 34; // the elite creature of the Library's pattern
    constexpr uint32_t hardLookTicks = 5, hardPlanTicks = 10, hardReserveTicks = 120, hardBridgeForgets = 60, hardWayForgets = 2400;
    constexpr uint8_t hardByNeed = 0xFE; // the order of a growth by need: it holds nothing back
    constexpr unsigned hardRefusals = 8;       // orders the engine may refuse for a room before its tile is left out

    Hard &hardState(MyComputerPlayer &computer, const aao::recon::Use &use) { return use.memory->development(computer).hard; }

    bool hardInside(int x, int y, int x0, int y0, int w, int h) { return x >= x0 && y >= y0 && x < x0 + w && y < y0 + h; }

    unsigned hardRing(const HardWork &work, unsigned cell) { // steps from the middle of the window
        const int dx = absolute(2 * int(cell % work.w) - (int(work.w) - 1)), dy = absolute(2 * int(cell / work.w) - (int(work.h) - 1));
        return unsigned(dx > dy ? dx : dy) / 2;
    }

    // -----------------------------------------------------------------------------------------------------------------
    // What the strategy tells the other rules.

    // Another plan leaves the tile alone: the ground of a room under way, and of a pattern whose creature is awaited, with
    // the tiles round it, so that no room joins one of them.
    bool hardReserved(MyComputerPlayer &computer, const aao::recon::Use &use, int x, int y) {
        const Hard &state = hardState(computer, use);
        for (const HardWork &work : state.works)
            if (work.kind != Hard::Free && hardInside(x, y, int(work.x) - 1, int(work.y) - 1, work.w + 2, work.h + 2)) return true;
        for (const auto &layout : state.layouts)
            if (layout.elite && !layout.missing && !layout.came &&
                hardInside(x, y, int(layout.x) - 1, int(layout.y) - 1, layout.w + 2, layout.h + 2))
                return true;
        return false;
    }

    // Do the tiles meet a room under way or a pattern: the room upkeep takes such a room neither for damaged nor for lost.
    bool hardUses(MyComputerPlayer &computer, const aao::recon::Use &use, int x0, int y0, int x1, int y1) {
        const auto meets = [&](int x, int y, int w, int h) { return x1 >= x && y1 >= y && x0 < x + w && y0 < y + h; };
        const Hard &state = hardState(computer, use);
        for (const HardWork &work : state.works)
            if (work.kind != Hard::Free && meets(work.x, work.y, work.w, work.h)) return true;
        for (const auto &layout : state.layouts)
            if (layout.elite && layout.w && meets(layout.x, layout.y, layout.w, layout.h)) return true;
        return false;
    }

    // Is the elite creature the strategy's: the step of [creatures.elite], which turns standing rooms over for a while,
    // serves it only after the strategy has found no ground for its pattern.
    bool hardServesElite(MyComputerPlayer &computer, const aao::recon::Use &use, unsigned id) {
        for (const auto &layout : hardState(computer, use).layouts)
            if (layout.elite == id) return !layout.missing;
        return true;
    }

    bool hardPrimary(const aao::recon::Use &use, uint8_t type) {
        for (unsigned i = 0; i < use.hard.primaryCount; ++i)
            if (use.hard.primary[i] == type) return true;
        return false;
    }
    uint8_t hardPlace(const aao::recon::Use &use, uint8_t type) {
        for (unsigned i = 0; i < use.hard.primaryCount; ++i)
            if (use.hard.primary[i] == type) return uint8_t(i);
        return 0xFF;
    }
    bool hardBuildable(MyComputerPlayer &computer, uint8_t type) { return computer.cplayer->fun_4BAB20(type) == 3; }

    // The room selection passes over the rooms the strategy builds itself, and over the Training Room where a Combat Pit can be.
    bool hardRoomPassedOver(MyComputerPlayer &computer, const aao::recon::Use &use, uint8_t room) {
        if (hardPrimary(use, room)) return true;
        if (room < 32 && (use.hard.excludedRooms >> room & 1)) return true;
        if (room == hardCasinoType) { // it brings Rogues alone
            uint32_t rooms = 0;
            const unsigned limit = templeRules(computer, use) ? aao::recon::templeLimit(use, hardRogue)
                : aao::recon::populationLimit(use, hardRogue, ownRoomTypes(computer), rooms);
            return limit == 0;
        }
        return room == hardTrainingType && (hardBuildable(computer, hardPitType) || roomNearestHeart(computer, hardPitType));
    }

    // A room that is only the odd part of a pattern: the Lair corners of the Library, the ring of Training Room. It is no Lair
    // and no Training Room of the keeper's own.
    bool hardOdd(const Hard &state, const CRoom &room) {
        if (room.typeId != hardTrainingType && room.typeId != uint8_t(lairType)) return false;
        for (const auto &layout : state.layouts)
            if (layout.elite && layout.w && hardInside(room.firstSlab.x, room.firstSlab.y, layout.x, layout.y, layout.w, layout.h)) return true;
        return false;
    }

    // The keeper's room of the type nearest the Heart, no odd part of a pattern (roomNearestHeart).
    CRoom *hardMain(MyComputerPlayer &computer, const Hard &state, uint8_t type) {
        int heartX, heartY;
        heartTile(computer, heartX, heartY);
        CRoom *nearest = nullptr;
        uint32_t best = 0;
        unsigned walked = 0;
        for (CRoom *room = roomObject(computer.cplayer->roomList); room && walked < roomWalkLimit;
             room = roomObject(room->playerRoomListNodeY), ++walked) {
            if (room->typeId != type || model::roomDestroyed(*room) || hardOdd(state, *room)) continue;
            const uint32_t centre = load32(&room->centrePos);
            const int dx = int(centre & 0xFFFF) - heartX, dy = int(centre >> 16) - heartY;
            const uint32_t distance = uint32_t(dx * dx + dy * dy);
            if (nearest && distance >= best) continue;
            nearest = room;
            best = distance;
        }
        return nearest;
    }

    // The tiles the rooms under way still lack, in gold. `primaryOnly`: those of the primary rooms and of the beds.
    bool hardUrgent(const HardWork &work) { return work.order < hardByNeed; }
    uint32_t hardMissing(MyComputerPlayer &computer, const aao::recon::Use &use, bool primaryOnly) {
        uint64_t sum = 0;
        for (const HardWork &work : hardState(computer, use).works) {
            if (work.kind == Hard::Free || (primaryOnly && !hardUrgent(work))) continue;
            for (unsigned cell = 0; cell < unsigned(work.w) * work.h; ++cell) {
                if (!work.want[cell]) continue;
                const CRoom *const room = ownRoomOn(computer, work.x + int(cell % work.w), work.y + int(cell / work.w));
                if (!room || room->typeId != work.want[cell]) sum += tilePrice(computer, work.want[cell]);
            }
        }
        return sum > 0x7FFFFFFFu ? 0x7FFFFFFFu : uint32_t(sum);
    }

    // The gold no growth and no secondary room may touch.
    uint32_t hardKept(MyComputerPlayer &computer, const aao::recon::Use &use) {
        uint32_t kept = use.hard.reserve ? hardState(computer, use).reserve.held : 0u;
        if (use.hard.rooms) kept += hardMissing(computer, use, true);
        return kept; // the reserve holds the wages as well
    }

    // [economy] gold_marks_by_demand: what the rooms under way still cost.
    uint32_t hardDemand(MyComputerPlayer &computer, const aao::recon::Use &use) {
        return hardMissing(computer, use, false) + (use.hard.reserve ? hardState(computer, use).reserve.held : 0u);
    }

    // The tiles the Imps are wanted at, room by room in the order the rooms are paid in: the passage from the dungeon on,
    // then the ground.
    unsigned hardTiles(MyComputerPlayer &computer, const aao::recon::Use &use, uint32_t *out, unsigned limit) {
        const Hard &state = hardState(computer, use);
        unsigned count = 0, done = 0;
        for (unsigned turn = 0; turn < Hard::slots; ++turn) {
            const HardWork *next = nullptr;
            unsigned at = 0;
            for (unsigned i = 0; i < Hard::slots; ++i) {
                const HardWork &work = state.works[i];
                if (work.kind == Hard::Free || (done >> i & 1) || (next && work.order >= next->order)) continue;
                next = &work;
                at = i;
            }
            if (!next) break;
            done |= 1u << at;
            for (unsigned i = 0; i < next->passage && count < limit; ++i)
                out[count++] = uint32_t(next->passageY[i]) << 16 | next->passageX[i];
            for (unsigned cell = 0; cell < unsigned(next->w) * next->h && count < limit; ++cell)
                if (next->want[cell]) out[count++] = uint32_t(next->y + cell / next->w) << 16 | uint32_t(next->x + cell % next->w);
        }
        return count;
    }

    // -----------------------------------------------------------------------------------------------------------------
    // The gold for the way to the next gold ([hard_strategy.gold]).

    // The bridges of the path planned last, in gold.
    uint32_t hardBridges(MyComputerPlayer &computer) {
        const bool wooden = hardBuildable(computer, 8);
        const uint32_t water = tilePrice(computer, wooden ? 8 : 0x11), stone = tilePrice(computer, 0x11);
        uint32_t cost = 0;
        for (unsigned i = 0; i < planLengthLast; ++i) {
            const uint8_t kind = groundKind(planGround[planPath[i]]);
            if (kind == uint8_t(RouteGround::Water)) cost += water;
            else if (kind == uint8_t(RouteGround::Lava)) cost += stone;
        }
        return cost;
    }

    // The finite gold a passage of the keeper can reach over dry ground, in gold.
    uint32_t hardReachableGold(MyComputerPlayer &computer, const aao::recon::Use &use) {
        const int width = int(computer.world->cmap.width), height = int(computer.world->cmap.height);
        if (width <= 2 || height <= 2 || width > int(siteSide) || height > int(siteSide)) return 0;
        int heartX, heartY;
        heartTile(computer, heartX, heartY);
        passageHeartRing = use.openHeartRing;
        measurePassages(computer, use, width, height, heartX, heartY, use.hard.goldReachTiles);
        passageHeartRing = false;
        uint32_t tiles = 0;
        for (int y = 1; y < height - 1; ++y)
            for (int x = 1; x < width - 1; ++x) {
                if (terrainAt(computer.world, uint32_t(x), uint32_t(y)) != finiteGoldTerrain) continue;
                bool reached = siteReach[size_t(y) * size_t(width) + size_t(x)] != siteUnreached;
                for (const auto &step : plotSideSteps)
                    reached = reached || siteReach[size_t(y + step[1]) * size_t(width) + size_t(x + step[0])] != siteUnreached;
                tiles += reached;
            }
        return tiles * uint32_t(dk2::g_MyTerrainDataObj_arr[finiteGoldTerrain]->f185);
    }

    void hardReserveLook(MyComputerPlayer &computer, const aao::recon::Use &use, uint32_t now) {
        auto &reserve = hardState(computer, use).reserve;
        if (reserve.known && now >= reserve.tick && now - reserve.tick < hardReserveTicks) return;
        const bool first = !reserve.known;
        reserve.known = true;
        reserve.tick = now;
        uint32_t owed = 0;
        unsigned walked = 0;
        for (const CCreature *creature = model::firstCreature(*computer.cplayer); creature && walked < creatureWalkLimit;
             creature = model::nextOwned(*creature), ++walked)
            if (!model::heldByCaptor(*creature)) owed += model::payOwed(*creature);
        if (!first && owed > reserve.owed) reserve.wages = owed - reserve.owed; // a payday: the wages were added to the debts
        reserve.owed = owed;
        reserve.reachable = hardReachableGold(computer, use);
        if (reserve.wayKnown && now >= reserve.wayTick && now - reserve.wayTick >= hardWayForgets) reserve.wayKnown = false; // no way was judged since
        const uint64_t need = uint64_t(reserve.worked || !reserve.wayKnown ? 0u : reserve.way) + owed +
            uint64_t(reserve.wages) * use.hard.paydayPercent / 100;
        const uint64_t have = uint64_t(reserve.reachable) * use.hard.reachablePercent / 100;
        const uint32_t held = need > have ? uint32_t(need - have) : 0u, before = reserve.held;
        reserve.held = held;
        if (use.hard.reserve && (held != before || first))
            report(computer, use, "HARD_STRATEGY", "GOLD_RESERVE", true, held ? 1u : 0u,
                "policy=hard_strategy.gold held=%u way=%u way_known=%u infinite_gold_worked=%u owed=%u wages=%u reachable_gold=%u "
                "money=%d", held, reserve.way, unsigned(reserve.wayKnown), unsigned(reserve.worked), owed, reserve.wages,
                reserve.reachable, int(computer.cplayer->money));
    }

    // The keeper's seams of infinite gold were counted (the survey of the expansion's check).
    void hardSeams(MyComputerPlayer &computer, const aao::recon::Use &use, unsigned worked) {
        hardState(computer, use).reserve.worked = worked != 0;
    }

    // payable_routes: a way over liquid is taken only while its bridges can be paid from the gold at hand and the share of the
    // finite gold within reach, or while infinite gold is worked. The cheapest way to infinite gold is what the reserve is
    // for.
    bool hardRoutePayable(MyComputerPlayer &computer, const aao::recon::Use &use, bool infiniteGold) {
        auto &reserve = hardState(computer, use).reserve;
        const uint32_t cost = hardBridges(computer), now = computer.world->getGameTick();
        if (infiniteGold && (!reserve.wayKnown || reserve.wayTick != now || cost < reserve.way)) {
            reserve.wayKnown = true;
            reserve.wayTick = now;
            reserve.way = cost;
        }
        if (!use.hard.payableRoutes || !cost || reserve.worked) return true;
        const uint64_t have = uint64_t(computer.cplayer->money > 0 ? uint32_t(computer.cplayer->money) : 0u) +
            uint64_t(reserve.reachable) * use.hard.reachablePercent / 100;
        if (have >= cost) {
            if (infiniteGold) reserve.unpaidTick = 0;
            return true;
        }
        // payable_wait_ticks: a keeper without gold would wait here for ever, and only a route that runs sells tiles for its
        // bridges or is what created gold is made for.
        if (!infiniteGold || !use.hard.payableWaitTicks) return false;
        if (!reserve.unpaidTick || now < reserve.unpaidTick || now - reserve.unpaidAsked > hardWayForgets) reserve.unpaidTick = now ? now : 1;
        reserve.unpaidAsked = now;
        if (now - reserve.unpaidTick < use.hard.payableWaitTicks) return false;
        report(computer, use, "HARD_STRATEGY", "UNPAID_WAY_TAKEN", true, 0, "policy=hard_strategy.gold cost=%u money=%d waited=%u reachable_gold=%u",
            cost, int(computer.cplayer->money), unsigned(now - reserve.unpaidTick), reserve.reachable);
        return true;
    }

    // sell_for_bridges: a route has waited at a bridge the keeper cannot pay, and no gold will come: one room tile is sold. Of
    // the listed rooms the ones nobody uses go first, tile by tile from their edge; a primary room keeps nine tiles.
    bool hardSellsForBridge(MyComputerPlayer &computer, const aao::recon::Use &use, uint32_t price) {
        Hard &state = hardState(computer, use);
        const uint32_t now = computer.world->getGameTick();
        if (!state.bridgeTick || now < state.bridgeAskTick || now - state.bridgeAskTick > hardBridgeForgets) state.bridgeTick = now;
        state.bridgeAskTick = now;
        hardReserveLook(computer, use, now);
        if (!use.hard.sellRooms || now - state.bridgeTick < use.hard.bridgePatienceTicks || state.reserve.worked || state.reserve.reachable ||
            markedFiniteGold(computer, 1))
            return false;
        int bestX = -1, bestY = -1;
        unsigned best = 0, bestType = 0, walked = 0;
        for (CRoom *room = roomObject(computer.cplayer->roomList); room && walked < roomWalkLimit;
             room = roomObject(room->playerRoomListNodeY), ++walked) {
            const uint8_t type = room->typeId;
            if (type >= 32 || !(use.hard.sellRooms >> type & 1) || model::roomDestroyed(*room)) continue;
            if (hardPrimary(use, type) && room->size <= 9) continue;
            const unsigned id = model::tag(*room) & 0xFFF;
            const uint32_t centre = load32(&room->centrePos);
            for (int dy = -8; dy <= 8; ++dy)
                for (int dx = -8; dx <= 8; ++dx) {
                    const int x = int(centre & 0xFFFF) + dx, y = int(centre >> 16) + dy;
                    if (!inMap(computer, x, y) || (mapElementAt(computer.world, uint32_t(x), uint32_t(y))->_roomIdFFF & 0xFFF) != id)
                        continue;
                    unsigned beside = 0;
                    for (const auto &step : plotSideSteps)
                        beside += inMap(computer, x + step[0], y + step[1]) &&
                            (mapElementAt(computer.world, uint32_t(x + step[0]), uint32_t(y + step[1]))->_roomIdFFF & 0xFFF) == id;
                    const unsigned worth = 1000 + (room->usedCapacity ? 0u : 500u) + (4 - beside) * 10 + (room->size < 100 ? 0u : 1u);
                    if (worth <= best) continue;
                    best = worth;
                    bestX = x;
                    bestY = y;
                    bestType = type;
                }
        }
        if (bestX < 0) return false;
        const int before = int(computer.cplayer->money);
        if (eliteTurnTile(computer, bestX, bestY, eliteFloor, true) != EliteTile::Ordered) return false;
        ++state.sold;
        report(computer, use, "HARD_STRATEGY", "TILE_SOLD_FOR_BRIDGE", false, 0,
            "policy=hard_strategy.gold room=%u x=%d y=%d bridge_price=%u money_before=%d money=%d waited=%u sold=%u", bestType, bestX,
            bestY, price, before, int(computer.cplayer->money), unsigned(now - state.bridgeTick), state.sold);
        return true;
    }

    // devices_level, danger_percent: the army a guarded objective asks for. Doors and traps alone ask for the level of their own;
    // whatever guards it, the army's strength is to be a share of the danger measured there.
    // urgent_percent: a seam of infinite gold, for a keeper that has no other gold within reach, asks for that share alone
    // (true: it has decided, and no other share is asked).
    bool hardGuards(MyComputerPlayer &computer, const aao::recon::Use &use, unsigned kind, unsigned guards, unsigned devices, uint32_t danger,
                    aao::recon::Memory::GuardedArmy &army, bool &ready) {
        using Failed = aao::recon::Memory::GuardedFailed;
        if (kind == unsigned(Objective::InfiniteGold) && use.hard.urgentPercent && !army.missingRoom) {
            hardReserveLook(computer, use, computer.world->getGameTick());
            const auto &reserve = hardState(computer, use).reserve;
            if (!reserve.worked && !reserve.reachable) {
                ready = uint64_t(armyStrength(computer, use)) * 100 >= uint64_t(danger) * use.hard.urgentPercent;
                army.failed = ready ? Failed::None : Failed::Strength;
                return true;
            }
        }
        if (!ready && !guards && devices && use.hard.devicesLevel && use.hard.devicesLevel < army.minimumAverageLevel &&
            !army.missingRoom) {
            ArmyCount count;
            unsigned strongest = 0;
            if (strongestReady(computer, use, army.minimumCreatures, use.hard.devicesLevel, count, strongest)) {
                ready = true;
                army.failed = Failed::None;
                army.minimumAverageLevel = use.hard.devicesLevel;
                army.neededLevelSum = (army.minimumCreatures ? army.minimumCreatures : count.creatures) * use.hard.devicesLevel;
            }
        }
        if (ready && use.hard.dangerPercent && danger &&
            uint64_t(armyStrength(computer, use)) * 100 < uint64_t(danger) * use.hard.dangerPercent) {
            ready = false;
            army.failed = Failed::Strength;
        }
        return false;
    }

    // wizards_after_research: the Warlocks research until no spell is left to be researched, or none of wizard_spells.
    bool hardRecipeWaits(MyComputerPlayer &computer, const aao::recon::Use &use, const SacrificeRecipe &recipe) {
        constexpr unsigned wizard = 16;
        if (!use.hard.wizardsLater || recipe.rewardKind != rewardCreature || (recipe.rewardData & 0xFFFF) != wizard) return false;
        if (!roomNearestHeart(computer, hardLibraryType)) return false; // nothing is researched any more
        const unsigned spells = unsigned(computer.world->v_getAvailableSpellCount());
        for (unsigned spell = 1; spell <= spells && spell < 32; ++spell)
            if ((!use.hard.wizardSpells || (use.hard.wizardSpells >> spell & 1)) && computer.cplayer->fun_4BAFA0(int(spell)) == researchable) return true;
        return false;
    }

    // [hard_strategy.training] train_after_spells: with the listed spells known the fighters go to the Combat Pit first, the
    // researchers among them. A spell the level never offers is not waited for, and without a Combat Pit the research goes on.
    // No research is forbidden: whoever recovers, waits for its turn or trains no more studies by itself, as natively.
    bool hardTrainsFirst(MyComputerPlayer &computer, const aao::recon::Use &use) {
        if (!use.hard.trainAfterSpells || !use.memory || !((ownRoomTypes(computer) >> hardPitType) & 1)) return false;
        const unsigned spells = unsigned(computer.world->v_getAvailableSpellCount());
        for (unsigned spell = 1; spell <= spells && spell < 32; ++spell)
            if (((use.hard.trainAfterSpells >> spell) & 1) && computer.cplayer->fun_4BAFA0(int(spell)) == researchable) return false;
        Hard &state = hardState(computer, use);
        if (!state.trainsFirst)
            report(computer, use, "HARD_STRATEGY", "TRAINING_FIRST", false, 0,
                "policy=hard_strategy.training spells=0x%x fighters=%u", unsigned(use.hard.trainAfterSpells), hardFighters(computer));
        state.trainsFirst = true;
        return true;
    }

    // -----------------------------------------------------------------------------------------------------------------
    // The rooms ([hard_strategy.rooms]).

    // What a tile of a room under way is now: as wanted, the keeper's to build on, to be claimed, to be dug, or out of reach.
    enum class HardTile : uint8_t { Done, Ready, Claim, Dig, Lost };
    HardTile hardTile(MyComputerPlayer &computer, int x, int y, uint8_t want) {
        if (!inMap(computer, x, y)) return HardTile::Lost;
        const dk2::MyMapElement *const element = mapElementAt(computer.world, uint32_t(x), uint32_t(y));
        const uint32_t flags = terrainFlags(computer, x, y);
        if (flags & 1) return (flags & 8) && !(flags & 2) && element->arr6DA4A8_idx != gemTerrain ? HardTile::Dig : HardTile::Lost;
        if (flags & 0x180) return HardTile::Lost;
        const unsigned owner = unsigned(uint16_t(element->_playerIdFFF) & 0xFFF);
        if (element->_roomIdFFF & 0xFFF) {
            const CRoom *const room = ownRoomOn(computer, x, y);
            return !room ? HardTile::Lost : room->typeId == want ? HardTile::Done : HardTile::Ready;
        }
        if (owner == computer.cplayer->f0_tagId) return HardTile::Ready;
        return owner == dk2::g_neutralPlayerId ? HardTile::Claim : HardTile::Lost;
    }

    template <typename Visit> void hardVisit(const HardWork &work, Visit visit) { // the ground still to be won: (x, y, cell or -1)
        for (unsigned i = 0; i < work.passage && i < Hard::passageLimit; ++i)
            visit(int(work.passageX[i]), int(work.passageY[i]), -1);
        for (unsigned cell = 0; cell < unsigned(work.w) * work.h; ++cell)
            if (work.want[cell]) visit(int(work.x) + int(cell % work.w), int(work.y) + int(cell / work.w), int(cell));
    }

    Hard::EliteLayout *hardLayoutOf(Hard &state, unsigned elite) {
        for (auto &layout : state.layouts)
            if (elite && layout.elite == elite) return &layout;
        return nullptr;
    }

    void hardEnds(MyComputerPlayer &computer, const aao::recon::Use &use, Hard &state, HardWork &work, const char *outcome,
                  uint32_t now) {
        const bool built = !std::strcmp(outcome, "BUILT");
        unsigned lacking = 0;
        if (!built)
            hardVisit(work, [&](int x, int y, int cell) {
                const HardTile tile = hardTile(computer, x, y, cell < 0 ? uint8_t(0) : work.want[cell]);
                if (tile == HardTile::Done || (cell < 0 && tile == HardTile::Ready)) return;
                ++lacking;
                if (tile != HardTile::Dig && tile != HardTile::Claim) return;
                if (lacking <= 8) blockPlotTile(computer, use, x, y); // no plan uses it for a while
                if (tile == HardTile::Dig && taskOn(computer, x, y) && !workedAt(computer, x, y)) {
                    dk2::GameAction release{};
                    release.data1 = release.data2 = uint32_t(y) << 16 | uint32_t(x);
                    release.actionKind = 0x29; // the native untag (00512A20)
                    release.playerTagId = computer.cplayer->f0_tagId;
                    computer.world->callActionHandler(&release);
                }
            });
        ++(built ? state.built : state.givenUp);
        const auto since = [&](uint32_t tick) { return tick ? unsigned(tick - work.startTick) : 0u; };
        report(computer, use, "HARD_STRATEGY", "ROOM_ENDED", false, 0,
            "policy=hard_strategy.rooms room=%u kind=%s elite=%u outcome=%s x=%u y=%u width=%u height=%u ticks=%u first_claim=%u "
            "ground=%u first_tile=%u placed=%u lacking=%u money=%d built=%u given_up=%u", unsigned(work.type),
            work.kind == Hard::NewRoom ? "new" : work.kind == Hard::Growth ? "growth" : "elite_layout", unsigned(work.elite), outcome,
            unsigned(work.x), unsigned(work.y), unsigned(work.w), unsigned(work.h), unsigned(now - work.startTick),
            since(work.claimTick), since(work.groundTick), since(work.builtTick), unsigned(work.placed), lacking,
            int(computer.cplayer->money), state.built, state.givenUp);
        if (Hard::EliteLayout *const layout = hardLayoutOf(state, work.elite)) {
            layout->built = built;
            layout->missing = !built;
            if (!built || !work.repair) layout->tick = now; // a repaired pattern goes on waiting for its creature
        }
        if (!built) {
            state.ground[work.type & 31].failed = true;
            state.ground[work.type & 31].failedTick = now;
        }
        work = {};
    }

    // The ground of a room under way: what is left is marked and counted. A tile that can never be one is left out; a pattern
    // needs every tile.
    void hardLookAt(MyComputerPlayer &computer, const aao::recon::Use &use, Hard &state, HardWork &work, uint32_t now) {
        if (work.lookTick && now >= work.lookTick && now - work.lookTick < hardLookTicks) return;
        work.lookTick = now;
        CPlayer *const player = computer.cplayer;
        unsigned left = 0, wanted = 0, done = 0;
        bool lost = false;
        hardVisit(work, [&](int x, int y, int cell) {
            const HardTile tile = hardTile(computer, x, y, cell < 0 ? uint8_t(0) : work.want[cell]);
            wanted += cell >= 0;
            done += cell >= 0 && tile == HardTile::Done;
            if (!work.claimTick && (tile == HardTile::Ready || tile == HardTile::Done) && work.kind != Hard::Growth) work.claimTick = now;
            if (tile == HardTile::Lost) {
                if (cell < 0 || work.kind == Hard::Layout) {
                    lost = true;
                } else {
                    work.want[cell] = 0;
                    --wanted;
                }
            } else if (tile == HardTile::Claim) {
                ++left;
            } else if (tile == HardTile::Dig) {
                left += 2;
                if (taskOn(computer, x, y)) return;
                if (uint32_t(0x1F4u - player->taskStack->numberOfFreeTasks) >= 0x1C2u) return; // the route dig's capacity rule
                if (issueDig(computer.world, uint32_t(y) << 16 | uint32_t(x), player->f0_tagId) != 0) computer.untagGoldCounter = 0xF0;
            }
        });
        if (lost) return hardEnds(computer, use, state, work, "GROUND_LOST", now);
        if (done == wanted) return hardEnds(computer, use, state, work, "BUILT", now);
        if (!left && !work.groundTick) work.groundTick = now;
        work.lastTile = work.elite && done + 1 == wanted;
        if (!work.lastTile) work.lastTick = now;
        else if (now - work.lastTick >= use.eliteWaitLimitTicks) return hardEnds(computer, use, state, work, "NOBODY_CAN_COME", now);
        if (uint16_t(left) != work.left || !left) { // with the ground whole it waits for gold, or for the creature it is for
            work.left = uint16_t(left);
            work.progressTick = now;
        }
        if (now - work.progressTick < use.hard.stallTicks) return;
        bool worked = false;
        hardVisit(work, [&](int x, int y, int) { worked = worked || workedAt(computer, x, y); });
        if (worked) work.progressTick = now;
        else hardEnds(computer, use, state, work, "STALLED", now);
    }

    // The tile that completes a pattern waits, as in the step of [creatures.elite], while the creature cannot come.
    const char *hardLastTileWaits(MyComputerPlayer &computer, unsigned elite) {
        if (eliteWorldFull(computer, worldCreatureMargin)) return "WORLD_FULL";
        if (elitePortalWait(computer) < 0) return "NO_PORTAL";
        return eliteFreeBeds(computer) < 0 ? "NO_BED" : nullptr;
    }

    // Which tile is built next, the least first: the core of the first room; beds while the Portal is shut for want of them;
    // the primary rooms in their order, each from its middle on; then the growth.
    uint32_t hardRank(const HardWork &work, unsigned cell, bool shut) {
        const uint32_t ring = hardRing(work, cell);
        if (work.order == 0 && work.kind != Hard::Growth && ring <= 1) return ring;
        if (shut && work.want[cell] == uint8_t(lairType)) return 1u << 16 | ring;
        return (hardUrgent(work) ? 2u : 3u) << 16 | uint32_t(work.order) << 8 | ring;
    }

    char hardBuild(MyComputerPlayer &computer, char actionsLeft, const aao::recon::Use &use, uint32_t now) {
        Hard &state = hardState(computer, use);
        const bool shut = eliteFreeBeds(computer) <= 0;
        const uint32_t route = routeGoldNeed(computer, use), others = hardKept(computer, use),
            owed = use.hard.reserve ? state.reserve.owed : 0u;
        // What a tile leaves in the store: the first room's core and the beds a shut Portal waits for nothing, the primary rooms
        // the bridges of the running route and the wages owed, the growth also what the strategy keeps.
        const auto keptFor = [&](const HardWork &work, uint32_t rank) {
            return rank <= (1u << 16 | 0xFF) ? 0u : route + (hardUrgent(work) ? owed : others);
        };
        const bool patient = !state.shortTick || now < state.shortTick || now - state.shortTick < use.hard.shortGoldTicks;
        for (unsigned placed = 0; placed < use.hard.tilesPerTick && actionsLeft > 0; ++placed) {
            HardWork *best = nullptr;
            unsigned bestCell = 0;
            uint32_t bestRank = 0;
            for (HardWork &work : state.works) {
                if (work.kind == Hard::Free) continue;
                const unsigned cells = unsigned(work.w) * work.h;
                unsigned open = 0;
                for (unsigned cell = 0; work.elite && cell < cells; ++cell)
                    open += work.want[cell] && hardTile(computer, int(work.x) + int(cell % work.w), int(work.y) + int(cell / work.w),
                        work.want[cell]) != HardTile::Done;
                for (unsigned cell = 0; cell < cells; ++cell) {
                    if (!work.want[cell]) continue;
                    const uint32_t rank = hardRank(work, cell, shut);
                    if (best && rank >= bestRank) continue;
                    if (hardTile(computer, int(work.x) + int(cell % work.w), int(work.y) + int(cell / work.w), work.want[cell]) !=
                        HardTile::Ready)
                        continue;
                    if (!patient && int64_t(computer.cplayer->money) <
                            int64_t(tilePrice(computer, work.want[cell])) + int64_t(keptFor(work, rank)))
                        continue; // the dearer tile has waited long enough: one that can be paid goes on
                    if (open == 1)
                        if (const char *const why = hardLastTileWaits(computer, work.elite)) {
                            report(computer, use, "HARD_STRATEGY", "ELITE_LAYOUT_WAITS", true, unsigned(why[0]) << 8 | work.elite,
                                "policy=hard_strategy.rooms elite=%u cause=%s free_beds=%d portal_wait=%d", unsigned(work.elite), why,
                                eliteFreeBeds(computer), int(elitePortalWait(computer)));
                            break;
                        }
                    best = &work;
                    bestCell = cell;
                    bestRank = rank;
                }
            }
            if (!best) return actionsLeft;
            const uint8_t want = best->want[bestCell];
            const int x = int(best->x) + int(bestCell % best->w), y = int(best->y) + int(bestCell / best->w);
            const bool sells = ownRoomOn(computer, x, y) != nullptr;
            const uint32_t price = tilePrice(computer, want);
            const uint32_t kept = keptFor(*best, bestRank);
            if (int64_t(computer.cplayer->money) < int64_t(price) + int64_t(kept)) {
                if (!state.shortTick || now < state.shortTick) state.shortTick = now;
                noteGoldShort(computer, use, price + kept);
                report(computer, use, "HARD_STRATEGY", "ROOM_WAITS_FOR_GOLD", true, want,
                    "policy=hard_strategy.rooms room=%u for=%u needed=%u kept=%u money=%d", unsigned(want), unsigned(best->type), price,
                    kept, int(computer.cplayer->money));
                return actionsLeft;
            }
            const EliteTile answer = eliteTurnTile(computer, x, y, want, true);
            actionsLeft = char(actionsLeft - 1);
            if (answer == EliteTile::Ordered) {
                best->refused = 0;
                best->progressTick = now;
                if (sells) continue; // the old tile is gone; the new one is the next order
                if (patient) state.shortTick = 0;
                ++best->placed;
                if (!best->builtTick) best->builtTick = now;
                continue;
            }
            if (++best->refused < hardRefusals) return actionsLeft; // something stands on it: another tick
            best->refused = 0;
            blockPlotTile(computer, use, x, y);
            if (best->kind == Hard::Layout) hardEnds(computer, use, state, *best, "REFUSED", now);
            else best->want[bestCell] = 0;
        }
        return actionsLeft;
    }

    // Ground a room of the type can have now: a plot tile by the rules of every plot, away from hostile fighters, and not the
    // side of infinite gold, which only a Treasury may take.
    bool hardGround(MyComputerPlayer &computer, const aao::recon::Use &use, uint8_t type, int x, int y) {
        const Development &development = use.memory->development(computer);
        if (roomParked(computer, use) && inPlot(plotOf(development.parkedRoom.room), x, y)) return false;
        const uint32_t phase = taskPhaseOf(computer);
        if ((phase == 2 || phase == 3) && inPlot(plannedPlot(computer), x, y)) return false;
        return plotTileUsable(computer, use, type, x, y) && !threatNearTile(x, y) && (type == treasuryType || !besideGem(computer, x, y));
    }

    // The ground another room keeps for its growth.
    bool hardOthersGround(const Hard &state, uint8_t type, int x, int y) {
        for (unsigned other = 1; other < 32; ++other) {
            const auto &ground = state.ground[other];
            if (other != type && ground.w && hardInside(x, y, ground.x, ground.y, ground.w, ground.h)) return true;
        }
        return false;
    }

    HardWork *hardFreeWork(Hard &state) {
        for (HardWork &work : state.works)
            if (work.kind == Hard::Free) return &work;
        return nullptr;
    }

    void hardBegins(MyComputerPlayer &computer, const aao::recon::Use &use, HardWork &work, uint32_t now) {
        work.startTick = work.progressTick = work.lastTick = now;
        work.lookTick = 0;
        unsigned tiles = 0, solid = 0, gold = 0;
        uint32_t price = 0;
        hardVisit(work, [&](int x, int y, int cell) {
            solid += (terrainFlags(computer, x, y) & 1) != 0;
            gold += terrainAt(computer.world, uint32_t(x), uint32_t(y)) == finiteGoldTerrain;
            if (cell < 0) return;
            ++tiles;
            price += tilePrice(computer, work.want[cell]);
        });
        work.left = 0xFFFF;
        report(computer, use, "HARD_STRATEGY", "ROOM_STARTED", false, 0,
            "policy=hard_strategy.rooms room=%u kind=%s elite=%u order=%u x=%u y=%u width=%u height=%u tiles=%u passage=%u to_dig=%u "
            "gold_tiles=%u price=%u money=%d free_beds=%d", unsigned(work.type),
            work.kind == Hard::NewRoom ? "new" : work.kind == Hard::Growth ? "growth" : "elite_layout", unsigned(work.elite),
            unsigned(work.order), unsigned(work.x), unsigned(work.y), unsigned(work.w), unsigned(work.h), tiles, unsigned(work.passage),
            solid, gold, price, int(computer.cplayer->money), eliteFreeBeds(computer));
    }

    // The site of a new room of w x h tiles, in the middle of tw x th tiles of ground it can grow on, nearest the Heart by its
    // own distance and its passage. Kept while a site keeps them, given up one after the other: the ground for the growth, a
    // row of earth to every other room. `apart`: that row is needed (a pattern). A Treasury goes where it covers finite gold,
    // for some way.
    struct HardSite {
        bool found = false;
        int x = 0, y = 0, groundX = 0, groundY = 0, entryX = 0, entryY = 0;
        bool grows = false;
        uint32_t score = 0;
    };
    HardSite hardSite(MyComputerPlayer &computer, const aao::recon::Use &use, uint8_t type, int w, int h, int tw, int th, bool apart) {
        HardSite best;
        const int width = int(computer.world->cmap.width), height = int(computer.world->cmap.height);
        if (width <= 2 || height <= 2 || width > int(siteSide) || height > int(siteSide)) return best;
        const Hard &state = hardState(computer, use);
        const auto index = [&](int x, int y) { return size_t(y) * size_t(width) + size_t(x); };
        const unsigned tag = computer.cplayer->f0_tagId;
        int heartX, heartY;
        heartTile(computer, heartX, heartY);
        surveyFighters(computer, use.upkeepSafeTiles);
        for (unsigned which = 0; which < SumCount; ++which) std::memset(siteSums[which], 0, (siteSide + 1) * sizeof(uint16_t));
        for (int y = 0; y < height; ++y) {
            uint16_t row[SumCount] = {};
            for (unsigned which = 0; which < SumCount; ++which) siteSums[which][size_t(y + 1) * (siteSide + 1)] = 0;
            for (int x = 0; x < width; ++x) {
                const dk2::MyMapElement *const element = mapElementAt(computer.world, uint32_t(x), uint32_t(y));
                const bool usable = hardGround(computer, use, type, x, y);
                row[SumUnusable] = uint16_t(row[SumUnusable] + !usable);
                row[SumRooms] = uint16_t(row[SumRooms] + ((element->_roomIdFFF & 0xFFF) != 0 &&
                    unsigned(uint16_t(element->_playerIdFFF) & 0xFFF) == tag));
                row[SumOpen] = uint16_t(row[SumOpen] + (usable && (terrainFlags(computer, x, y) & 1)));   // here: to be dug
                row[SumBesideGem] = uint16_t(row[SumBesideGem] + hardOthersGround(state, type, x, y));    // here: kept by another
                row[SumWantedGold] = uint16_t(row[SumWantedGold] + (element->arr6DA4A8_idx == finiteGoldTerrain));
                for (unsigned which = 0; which < SumCount; ++which)
                    siteSums[which][size_t(y + 1) * (siteSide + 1) + size_t(x + 1)] =
                        uint16_t(siteSums[which][size_t(y) * (siteSide + 1) + size_t(x + 1)] + row[which]);
            }
        }
        unsigned limit = use.extendedConnectionTiles > use.farConnectionTiles ? use.extendedConnectionTiles : use.farConnectionTiles;
        if (limit < 12) limit = 12;
        if (limit > Hard::passageLimit) limit = Hard::passageLimit;
        for (unsigned ringOpen = 0; ringOpen < (use.openHeartRing ? 2u : 1u) && !best.found; ++ringOpen) {
            passageHeartRing = ringOpen != 0;
            measurePassages(computer, use, width, height, heartX, heartY, limit);
            passageHeartRing = false;
            for (unsigned pass = 0; pass < 3 && !best.found; ++pass) {
                const bool grows = pass == 0;
                const int gw = grows ? tw : w, gh = grows ? th : h;
                if (pass == 2 && apart) break;
                for (int gy = 1; gy + gh < height; ++gy)
                    for (int gx = 1; gx + gw < width; ++gx) {
                        if (siteSum(SumUnusable, gx, gy, gx + gw, gy + gh)) continue;
                        if (!insideBuildArea(computer, gx, gy) || !insideBuildArea(computer, gx + gw, gy + gh)) continue;
                        if (pass < 2 && (siteSum(SumRooms, gx - 1, gy - 1, gx + gw + 1, gy + gh + 1) ||
                                         siteSum(SumBesideGem, gx, gy, gx + gw, gy + gh)))
                            continue;
                        const int x = gx + (gw - w) / 2, y = gy + (gh - h) / 2;
                        const int dx = 2 * x + w - 1 - 2 * heartX, dy = 2 * y + h - 1 - 2 * heartY;
                        const unsigned gold = siteSum(SumWantedGold, x, y, x + w, y + h);
                        uint32_t score = 1000 + tiles(uint32_t(dx * dx + dy * dy)) + siteSum(SumOpen, x, y, x + w, y + h) / 2;
                        if (type != treasuryType) score += 2 * gold; // a tile of gold takes longer to dig
                        else if (use.hard.treasuryOnGold) score -= 3 * gold;
                        if (best.found && score >= best.score) continue;
                        unsigned reach = siteUnreached;
                        int atX = 0, atY = 0;
                        for (int ty = y; ty < y + h; ++ty)
                            for (int tx = x; tx < x + w; ++tx)
                                if (siteReach[index(tx, ty)] < reach) {
                                    reach = siteReach[index(tx, ty)];
                                    atX = tx;
                                    atY = ty;
                                }
                        if (reach == siteUnreached || reach > limit) continue;
                        score += 4 * reach;
                        if (best.found && score >= best.score) continue;
                        best = {true, x, y, gx, gy, atX, atY, grows && (tw > w || th > h), score};
                    }
            }
        }
        return best;
    }

    // The passage measured last to the entry of the site: its tiles that are not the keeper's floor yet, from the dungeon on.
    void hardPassage(MyComputerPlayer &computer, const HardSite &site, HardWork &work) {
        const int width = int(computer.world->cmap.width);
        uint32_t tiles[Hard::passageLimit];
        unsigned count = 0;
        uint32_t at = uint32_t(site.entryY) << 16 | uint32_t(site.entryX);
        for (unsigned steps = 0; steps < siteSide * siteSide; ++steps) {
            const int x = int(at & 0xFFFF), y = int(at >> 16);
            if (siteReach[size_t(y) * size_t(width) + size_t(x)] == 0) break;
            const bool own = !(terrainFlags(computer, x, y) & 1) &&
                ownerAt(computer.world, uint32_t(x), uint32_t(y)) == computer.cplayer->f0_tagId;
            if (!own && !hardInside(x, y, work.x, work.y, work.w, work.h) && count < Hard::passageLimit) tiles[count++] = at;
            at = siteFrom[size_t(y) * size_t(width) + size_t(x)];
        }
        work.passage = uint8_t(count);
        for (unsigned i = 0; i < count; ++i) {
            work.passageX[i] = uint16_t(tiles[count - 1 - i] & 0xFFFF);
            work.passageY[i] = uint16_t(tiles[count - 1 - i] >> 16);
        }
    }

    void hardSides(unsigned area, int &w, int &h) {
        unsigned shortSide = 3, longSide = 3;
        aao::recon::plotSides(area < 9 ? 9 : area > 100 ? 100 : area, shortSide, longSide);
        w = int(longSide);
        h = int(shortSide);
    }

    bool hardNotNow(const aao::recon::Use &use, const Hard &state, uint8_t type, uint32_t now) { // the last search in vain is too young
        const auto &ground = state.ground[type & 31];
        return ground.failed && now >= ground.failedTick && now - ground.failedTick < use.hard.retryTicks;
    }
    void hardNoSite(MyComputerPlayer &computer, const aao::recon::Use &use, Hard &state, uint8_t type, const char *what, uint32_t now) {
        state.ground[type & 31].failed = true;
        state.ground[type & 31].failedTick = now;
        report(computer, use, "HARD_STRATEGY", "NO_GROUND", true, type, "policy=hard_strategy.rooms room=%u for=%s", unsigned(type), what);
    }

    // The room pattern of an elite creature on new ground. False: there is none.
    bool hardNewLayout(MyComputerPlayer &computer, const aao::recon::Use &use, Hard &state, unsigned elite, uint8_t type, uint8_t order,
                       uint32_t now) {
        const ElitePattern pattern = elitePattern(elite);
        Hard::EliteLayout *layout = hardLayoutOf(state, elite);
        if (!layout) layout = [&]() -> Hard::EliteLayout * {
            for (auto &slot : state.layouts)
                if (!slot.elite) return &slot;
            return nullptr;
        }();
        HardWork *const work = hardFreeWork(state);
        if (!pattern || !layout || !work) return false;
        *layout = {};
        layout->elite = uint8_t(elite);
        layout->tick = now;
        const HardSite site = hardSite(computer, use, type, pattern.width(), pattern.height(), pattern.width(), pattern.height(), true);
        if (!site.found) {
            layout->missing = true;
            return false;
        }
        layout->x = uint16_t(site.x);
        layout->y = uint16_t(site.y);
        layout->w = uint8_t(pattern.width());
        layout->h = uint8_t(pattern.height());
        *work = {};
        work->kind = Hard::Layout;
        work->type = type;
        work->elite = uint8_t(elite);
        work->order = order;
        work->x = layout->x;
        work->y = layout->y;
        work->w = layout->w;
        work->h = layout->h;
        for (unsigned cell = 0; cell < unsigned(work->w) * work->h; ++cell)
            work->want[cell] = pattern.at(int(cell % work->w), int(cell / work->w));
        hardPassage(computer, site, *work);
        hardBegins(computer, use, *work, now);
        return true;
    }

    // The room pattern of an elite creature round the rooms that stand: nothing of them is turned over.
    bool hardLayoutRound(MyComputerPlayer &computer, const aao::recon::Use &use, Hard &state, unsigned elite, uint32_t now) {
        const ElitePattern pattern = elitePattern(elite);
        Hard::EliteLayout *layout = hardLayoutOf(state, elite);
        if (!layout)
            for (auto &slot : state.layouts)
                if (!slot.elite && !layout) layout = &slot;
        HardWork *const work = hardFreeWork(state);
        const int width = int(computer.world->cmap.width), height = int(computer.world->cmap.height);
        if (!pattern || !layout || !work || width > int(siteSide) || height > int(siteSide)) return false;
        *layout = {};
        layout->elite = uint8_t(elite);
        layout->tick = now;
        surveyFighters(computer, use.upkeepSafeTiles);
        surveyEliteTiles(computer, use, width, height);
        for (size_t i = 0; i < size_t(width) * size_t(height); ++i)
            if (eliteTiles[i] < eliteTileFloor) eliteTiles[i] |= eliteFixed;
        int heartX, heartY;
        heartTile(computer, heartX, heartY);
        uint32_t price[17] = {}, refund[17] = {}, shortOf = 0;
        for (uint8_t type = 1; type < 17; ++type) price[type] = tilePrice(computer, type);
        const ElitePlace place =
            searchElitePlace(computer, use, pattern, width, height, heartX, heartY, 1000, price, refund, shortOf, true);
        // The room it is for stands already: a pattern from nothing would be a second one.
        const unsigned area = unsigned(pattern.width() * pattern.height());
        if (!place.found || (use.hard.layoutReusePercent ? place.reused * 100 < area * use.hard.layoutReusePercent : place.reused * 3 < area)) {
            layout->missing = true;
            report(computer, use, "HARD_STRATEGY", "NO_GROUND", true, 0x100 | elite, "policy=hard_strategy.rooms room=0 for=elite_%u", elite);
            return false;
        }
        layout->x = uint16_t(place.x);
        layout->y = uint16_t(place.y);
        layout->w = uint8_t(pattern.width());
        layout->h = uint8_t(pattern.height());
        *work = {};
        work->kind = Hard::Layout;
        work->type = pattern.anchor();
        work->elite = uint8_t(elite);
        work->x = layout->x;
        work->y = layout->y;
        work->w = layout->w;
        work->h = layout->h;
        for (unsigned cell = 0; cell < unsigned(work->w) * work->h; ++cell)
            work->want[cell] = pattern.at(int(cell % work->w), int(cell / work->w));
        hardBegins(computer, use, *work, now);
        return true;
    }

    // A new room: of its first size, or smaller where the dungeon has no such ground.
    bool hardNewRoom(MyComputerPlayer &computer, const aao::recon::Use &use, Hard &state, uint8_t type, unsigned area, unsigned target,
                     uint8_t order, uint32_t now) {
        HardWork *const work = hardFreeWork(state);
        if (!work) return false;
        int w, h, tw, th;
        hardSides(area, w, h);
        hardSides(target > area ? target : area, tw, th);
        if (tw < w || th < h) tw = w, th = h;
        HardSite site;
        for (;;) {
            site = hardSite(computer, use, type, w, h, tw, th, false);
            if (site.found || (w <= 3 && h <= 3)) break;
            if (w > h) --w;
            else --h;
            if (w < 3) w = 3;
            if (h < 3) h = 3;
            tw = w;
            th = h;
        }
        if (!site.found) {
            hardNoSite(computer, use, state, type, "new_room", now);
            return false;
        }
        *work = {};
        work->kind = Hard::NewRoom;
        work->type = type;
        work->order = order;
        work->x = uint16_t(site.x);
        work->y = uint16_t(site.y);
        work->w = uint8_t(w);
        work->h = uint8_t(h);
        for (unsigned cell = 0; cell < unsigned(w * h); ++cell) work->want[cell] = type;
        auto &ground = state.ground[type & 31];
        ground = {};
        if (site.grows) {
            ground.x = uint16_t(site.groundX);
            ground.y = uint16_t(site.groundY);
            ground.w = uint8_t(tw);
            ground.h = uint8_t(th);
        }
        hardPassage(computer, site, *work);
        hardBegins(computer, use, *work, now);
        return true;
    }

    // A tile of a pattern whose creature has come, or that was given up, may join the room: the ring of Training Room the Combat Pit, and the Lair
    // corners the Library, these only while the other beds suffice without them.
    bool hardJoins(MyComputerPlayer &computer, const aao::recon::Use &use, const Hard &state, uint8_t type, int x, int y) {
        const CRoom *const room = ownRoomOn(computer, x, y);
        if (!room || (room->typeId != hardTrainingType && room->typeId != uint8_t(lairType))) return false;
        for (const auto &layout : state.layouts) {
            if (!layout.elite || !(layout.came || layout.missing) || !hardInside(x, y, layout.x, layout.y, layout.w, layout.h)) continue;
            if (room->typeId == hardTrainingType) return type == hardPitType;
            return type == hardLibraryType && eliteFreeBeds(computer) >= int(use.hard.lairSpareBeds) + 4;
        }
        return false;
    }

    // The growth of the room of the type nearest the Heart towards `goal` tiles: the rectangle round it that reaches the goal
    // with the fewest new tiles, as square as can be; the largest there is when none reaches it; never one of more than `most`
    // tiles. A tile of a pattern that joins the room counts half: the ring of Training Room is not left beside the Combat Pit.
    bool hardGrow(MyComputerPlayer &computer, const aao::recon::Use &use, Hard &state, uint8_t type, unsigned goal, uint8_t order,
                  uint32_t now, unsigned most = 100) {
        HardWork *const work = hardFreeWork(state);
        const CRoom *const room = hardMain(computer, state, type);
        if (!work || !room || hardNotNow(use, state, type, now)) return false;
        const unsigned id = model::tag(*room) & 0xFFF;
        const int width = int(computer.world->cmap.width), height = int(computer.world->cmap.height);
        int x0 = width, y0 = height, x1 = -1, y1 = -1;
        for (int y = 0; y < height; ++y)
            for (int x = 0; x < width; ++x)
                if ((mapElementAt(computer.world, uint32_t(x), uint32_t(y))->_roomIdFFF & 0xFFF) == id) {
                    if (x < x0) x0 = x;
                    if (x > x1) x1 = x;
                    if (y < y0) y0 = y;
                    if (y > y1) y1 = y;
                }
        constexpr int side = int(Hard::side);
        if (x1 < 0 || x1 - x0 >= side || y1 - y0 >= side) return false;
        for (const auto &layout : state.layouts) // a pattern is not touched while its creature is awaited
            if (layout.elite && !layout.missing && !layout.came && x1 >= int(layout.x) && y1 >= int(layout.y) &&
                x0 < int(layout.x) + layout.w && y0 < int(layout.y) + layout.h)
                return false;
        surveyFighters(computer, use.upkeepSafeTiles);
        static uint8_t grid[3 * Hard::side][3 * Hard::side]; // 0 no tile of it, 1 a new tile, 2 its own, 3 a tile that joins it
        const int left = x1 - side + 1, top = y1 - side + 1; // the first tile a rectangle can begin at
        const int spanX = x0 + side - left, spanY = y0 + side - top;
        for (int gy = 0; gy < spanY; ++gy)
            for (int gx = 0; gx < spanX; ++gx) {
                const int x = left + gx, y = top + gy;
                uint8_t &tile = grid[gy][gx];
                tile = 0;
                if (!inMap(computer, x, y)) continue;
                const CRoom *const other = ownRoomOn(computer, x, y);
                if (other && other->typeId == type) tile = 2;
                else if (hardJoins(computer, use, state, type, x, y)) tile = 3;
                else if (!other && insideBuildArea(computer, x, y) && hardGround(computer, use, type, x, y) &&
                         !hardOthersGround(state, type, x, y))
                    tile = 1;
            }
        int bestX = 0, bestY = 0, bestW = 0, bestH = 0;
        uint32_t bestScore = 0xFFFFFFFFu;
        const int bw = x1 - x0 + 1, bh = y1 - y0 + 1;
        for (int h = bh; h <= side; ++h)
            for (int w = bw; w <= side; ++w) {
                if (unsigned(w * h) > most) continue;
                for (int y = y1 - h + 1; y <= y0; ++y)
                    for (int x = x1 - w + 1; x <= x0; ++x) {
                        if (x < 1 || y < 1) continue;
                        unsigned fresh = 0, joined = 0;
                        bool fits = true;
                        for (int ty = y; ty < y + h && fits; ++ty)
                            for (int tx = x; tx < x + w && fits; ++tx) {
                                const uint8_t tile = grid[ty - top][tx - left];
                                fits = tile != 0;
                                fresh += tile != 2;
                                joined += tile == 3;
                            }
                        if (!fits || !fresh) continue;
                        const uint32_t uneven = uint32_t(absolute(w - h)) * 10;
                        const uint32_t score = (unsigned(w * h) >= goal ? fresh * 8 + uneven : 100000u - uint32_t(w * h) * 40 + uneven) - joined * 4;
                        if (score >= bestScore) continue;
                        bestScore = score;
                        bestX = x;
                        bestY = y;
                        bestW = w;
                        bestH = h;
                    }
            }
        unsigned fresh = 0;
        for (int y = bestY; y < bestY + bestH; ++y)
            for (int x = bestX; x < bestX + bestW; ++x) fresh += grid[y - top][x - left] != 2;
        if (!fresh || (bestScore >= 90000u && fresh < 3)) { // a tile or two short of the goal are no growth
            hardNoSite(computer, use, state, type, "growth", now);
            return false;
        }
        *work = {};
        work->kind = Hard::Growth;
        work->type = type;
        work->order = order;
        work->x = uint16_t(bestX);
        work->y = uint16_t(bestY);
        work->w = uint8_t(bestW);
        work->h = uint8_t(bestH);
        for (int y = bestY; y < bestY + bestH; ++y)
            for (int x = bestX; x < bestX + bestW; ++x)
                work->want[(y - bestY) * bestW + (x - bestX)] = grid[y - top][x - left] == 2 ? uint8_t(0) : type;
        hardBegins(computer, use, *work, now);
        return true;
    }

    // The keeper's rooms by type, with what is under way.
    struct HardRooms {
        unsigned tiles[32] = {}, coming[32] = {}; // standing; still missing in the rooms under way
        bool worked[32] = {}, full[32] = {};
    };
    void hardCount(MyComputerPlayer &computer, const aao::recon::Use &use, Hard &state, HardRooms &rooms, uint32_t now) {
        unsigned walked = 0;
        bool full[32] = {}, seen[32] = {};
        for (CRoom *room = roomObject(computer.cplayer->roomList); room && walked < roomWalkLimit;
             room = roomObject(room->playerRoomListNodeY), ++walked) {
            const uint8_t type = room->typeId;
            if (type >= 32 || model::roomDestroyed(*room) || hardOdd(state, *room)) continue;
            rooms.tiles[type] += room->size;
            const bool taken = room->totalCapacity != 0 && room->usedCapacity >= room->totalCapacity;
            full[type] = (!seen[type] || full[type]) && taken; // every room of the type
            seen[type] = true;
        }
        for (const HardWork &work : state.works) {
            if (work.kind == Hard::Free) continue;
            rooms.worked[work.type & 31] = true;
            for (unsigned cell = 0; cell < unsigned(work.w) * work.h; ++cell) {
                const uint8_t want = work.want[cell];
                if (!want) continue;
                const CRoom *const room = ownRoomOn(computer, int(work.x) + int(cell % work.w), int(work.y) + int(cell / work.w));
                rooms.coming[want & 31] += !room || room->typeId != want;
            }
        }
        for (unsigned type = 1; type < 32; ++type) {
            uint32_t &since = state.ground[type].fullTick;
            if (!full[type]) since = 0;
            else if (!since) since = now;
            rooms.full[type] = since && now - since >= use.hard.fullTicks;
        }
    }

    unsigned hardFighters(MyComputerPlayer &computer) {
        unsigned count = 0, walked = 0;
        for (const CCreature *creature = model::firstCreature(*computer.cplayer); creature && walked < creatureWalkLimit;
             creature = model::nextOwned(*creature), ++walked)
            count += !model::isWorker(*model::definition(*creature)) && !model::heldByCaptor(*creature) && model::health(*creature) > 0;
        return count;
    }

    unsigned hardImps(MyComputerPlayer &computer) {
        unsigned count = 0, walked = 0;
        for (const CCreature *creature = model::firstCreature(*computer.cplayer); creature && walked < creatureWalkLimit;
             creature = model::nextOwned(*creature), ++walked)
            count += model::isWorker(*model::definition(*creature)) && model::health(*creature) > 0 && !model::heldByCaptor(*creature);
        return count;
    }

    // The first size of a primary room ([rooms.size]), and what it is to grow to before the need alone decides.
    unsigned hardFirstSize(MyComputerPlayer &computer, const aao::recon::Use &use, uint8_t type) {
        const unsigned area = storageAreaOf(computer, use, type);
        return area < 9 ? 9u : area > 100 ? 100u : area;
    }
    unsigned hardTarget(const aao::recon::Use &use, uint8_t type, unsigned first) {
        const unsigned target = type == hardLibraryType ? use.hard.libraryTiles : type == hardPitType ? use.hard.combatPitTiles
            : type == uint8_t(templeType) ? use.hard.templeTiles : first;
        return target > first ? target : first;
    }

    // Has the map an ordinary Portal (type 3), whoever owns it: the keeper's own, a neutral one, or a rival's by its tiles. A Hero
    // Portal (0x19) sends heroes only, so without an ordinary one no elite creature can ever come.
    bool hardOrdinaryPortal(MyComputerPlayer &computer) {
        if (elitePortalWait(computer) >= 0) return true;
        const auto ordinary = [](const CRoom &room) { return room.typeId == uint8_t(portalType) && !model::roomDestroyed(room); };
        unsigned walked = 0;
        if (const auto *const neutral = static_cast<const CPlayer *>(dk2::sceneObjects[dk2::g_neutralPlayerId]))
            for (const CRoom *room = model::firstRoom(*neutral); room && walked < roomWalkLimit; room = model::nextRoom(*room), ++walked)
                if (ordinary(*room)) return true;
        const uint32_t width = uint32_t(computer.world->cmap.width), height = uint32_t(computer.world->cmap.height);
        for (uint32_t y = 0; y < height; ++y)
            for (uint32_t x = 0; x < width; ++x) {
                const unsigned id = mapElementAt(computer.world, x, y)->_roomIdFFF & 0xFFF;
                const CRoom *const room = id ? roomObject(id) : nullptr;
                if (room && ordinary(*room)) return true;
            }
        return false;
    }

    // Is the pattern of the elite creature still to be built: ranked, not used up, its rooms allowed, and no ground looked for in
    // vain a short while ago. One that was begun and given up is not begun again: its rooms serve as ordinary ones, and its odd
    // tiles are known by its window. The step of [creatures.elite] may still turn rooms over for the creature.
    bool hardWantsLayout(MyComputerPlayer &computer, const aao::recon::Use &use, Hard &state, unsigned elite, uint32_t now) {
        if (!use.hard.eliteLayouts || elite < Elite::firstId || elite >= Elite::firstId + Elite::patterns ||
            !use.elitePriority[elite - Elite::firstId] || eliteCame(computer, elite))
            return false;
        const ElitePattern pattern = elitePattern(elite);
        if (!pattern) return false;
        const uint32_t kinds = pattern.rooms();
        for (uint8_t type = 1; type < 17; ++type)
            if ((kinds >> type & 1) && !hardBuildable(computer, type)) return false;
        const Hard::EliteLayout *const layout = hardLayoutOf(state, elite);
        if (layout && !(layout->missing && !layout->w && now - layout->tick >= use.hard.layoutRetryTicks)) return false;
        if (hardOrdinaryPortal(computer)) return true;
        report(computer, use, "HARD_STRATEGY", "ELITE_LAYOUT_LEFT_OUT", true, elite, // its room is built as an ordinary one
            "policy=hard_strategy.rooms elite=%u cause=NO_ORDINARY_PORTAL_ON_THE_MAP", elite);
        return false;
    }

    // The rooms that bring a creature type: `other`, a second type the same room brings; `food`, the tiles of Hatchery the type
    // asks for besides; `step`, the tiles of one enlargement. From Data\editor\Creatures.kwd and the attraction 004DC810.
    struct HardRecruit {
        uint8_t room, creature, other, food, step;
    };
    constexpr HardRecruit hardRecruits[] = {
        {hardPitType, 22, 0, 0, 7},                 // Black Knights: the inner tiles of the Combat Pit
        {hardLibraryType, 5, 45, 0, 5},             // Warlocks (with nine tiles of Temple the Maiden as well)
        {uint8_t(tortureChamberType), 4, 0, 0, 3},  // Mistresses: the devices
        {10, 3, 10, 25, 3},                         // Bile Demons: the Workshop, beside a Hatchery of 25 tiles; Trolls
        {uint8_t(templeType), 23, 0, 0, 5},         // Dark Angels: a Temple with its Hand
    };

    // Does the keeper want more of the type: the level's pool holds one, and no rule sends it away or limits it to what there is.
    bool hardWanted(MyComputerPlayer &computer, const aao::recon::Use &use, unsigned creature) {
        const dk2::CCreaturePool &pool = computer.cplayer->creaturePool; // 00506400: 5-byte records, the type and its number
        const auto *record = reinterpret_cast<const uint8_t *>(intptr_t(pool.creatureTypes));
        bool offered = false;
        for (int i = 0; pool.opened && record && i < pool.creatureTypes_count && i < 256 && !offered; ++i, record += 5)
            offered = record[0] == creature && load32(record + 1) != 0;
        if (!offered) return false;
        uint32_t rooms = 0;
        const unsigned limit = templeRules(computer, use) ? aao::recon::templeLimit(use, creature)
            : aao::recon::populationLimit(use, creature, ownRoomTypes(computer), rooms);
        return limit == aao::recon::populationUnlimited || ownCount(computer, creature) < limit;
    }

    // The places the keeper's rooms of the type offer the creatures it brings (004DCE70): the inner tiles of a Combat Pit, two
    // of a Temple with its Hand (five tiles by five), else the room's own capacity.
    unsigned hardPlaces(MyComputerPlayer &computer, uint8_t type) {
        unsigned places = 0, walked = 0;
        for (CRoom *room = roomObject(computer.cplayer->roomList); room && walked < roomWalkLimit;
             room = roomObject(room->playerRoomListNodeY), ++walked) {
            if (room->typeId != type || model::roomDestroyed(*room)) continue;
            if (type == uint8_t(templeType)) {
                places += room->size >= 25 ? 2 : 0;
            } else if (type != hardPitType) {
                places += room->totalCapacity;
            } else {
                const unsigned id = model::tag(*room) & 0xFFF;
                const uint32_t centre = load32(&room->centrePos);
                const auto of = [&](int x, int y) {
                    return inMap(computer, x, y) &&
                        (mapElementAt(computer.world, uint32_t(x), uint32_t(y))->_roomIdFFF & 0xFFF) == id;
                };
                for (int y = int(centre >> 16) - 8; y <= int(centre >> 16) + 8; ++y)
                    for (int x = int(centre & 0xFFFF) - 8; x <= int(centre & 0xFFFF) + 8; ++x) {
                        bool inner = of(x, y);
                        for (int dy = -1; dy <= 1 && inner; ++dy)
                            for (int dx = -1; dx <= 1 && inner; ++dx) inner = of(x + dx, y + dy);
                        places += inner;
                    }
            }
        }
        return places;
    }

    // The rooms with a target in their order: the named ones, then the others as usual.
    void hardTargetOrder(const aao::recon::Use &use, uint8_t (&order)[3]) {
        unsigned count = 0;
        const auto add = [&](uint8_t type) {
            for (unsigned i = 0; i < count; ++i)
                if (order[i] == type) return;
            if (count < 3) order[count++] = type;
        };
        for (unsigned i = 0; i < use.hard.targetCount; ++i) add(use.hard.targets[i]);
        add(uint8_t(templeType));
        add(hardLibraryType);
        add(hardPitType);
    }

    // What is begun next; at most one room per look. standingTick: every primary room stands and has its target.
    void hardPlan(MyComputerPlayer &computer, const aao::recon::Use &use, Hard &state, uint32_t now) {
        if (state.planned && now >= state.planTick && now - state.planTick < hardPlanTicks) return;
        state.planned = true;
        state.planTick = now;
        HardRooms rooms;
        hardCount(computer, use, state, rooms, now);

        // The patterns that stand: has the creature come; a pattern that has lost a tile is completed again.
        for (auto &layout : state.layouts) {
            if (!layout.elite || layout.missing || !layout.built || layout.came) continue;
            if (eliteCame(computer, layout.elite)) {
                layout.came = true;
                unsigned there = 0, walked = 0;
                for (const CCreature *creature = model::firstCreature(*computer.cplayer); creature && walked < creatureWalkLimit;
                     creature = model::nextOwned(*creature), ++walked)
                    there += aao::recon::eliteType(*creature) == layout.elite;
                report(computer, use, "HARD_STRATEGY", "ELITE_CAME", false, 0,
                    "policy=hard_strategy.rooms elite=%u creatures=%u waited=%u", unsigned(layout.elite), there, unsigned(now - layout.tick));
                continue;
            }
            if (now - layout.tick >= use.eliteWaitLimitTicks) { // it does not come: its rooms go on as ordinary ones
                layout.missing = true;
                layout.tick = now;
                report(computer, use, "HARD_STRATEGY", "ELITE_LAYOUT_GIVEN_UP", false, 0,
                    "policy=hard_strategy.rooms elite=%u free_beds=%d portal_wait=%d", unsigned(layout.elite), eliteFreeBeds(computer),
                    int(elitePortalWait(computer)));
                continue;
            }
            HardWork *const work = hardFreeWork(state);
            if (!work || now - layout.tick < use.hard.fullTicks || aao::recon::elitePatternStands(computer, layout.elite)) continue;
            const ElitePattern pattern = elitePattern(layout.elite);
            layout.built = false;
            *work = {};
            work->kind = Hard::Layout;
            work->type = pattern.anchor();
            work->elite = layout.elite;
            work->repair = true;
            work->x = layout.x;
            work->y = layout.y;
            work->w = layout.w;
            work->h = layout.h;
            for (unsigned cell = 0; cell < unsigned(work->w) * work->h; ++cell)
                work->want[cell] = pattern.at(int(cell % work->w), int(cell / work->w));
            hardBegins(computer, use, *work, now);
            return;
        }

        // A pattern that waits with its last tile alone is no work.
        unsigned active = 0, load = 0, staged = 0;
        for (const HardWork &work : state.works)
            if (work.kind != Hard::Free && !work.lastTile) {
                ++active;
                staged += work.order != hardByNeed;
                load += work.left == 0xFFFF ? 2u * work.w * work.h : work.left;
            }
        const bool free = !active || (active < use.hard.parallelRooms && load <= use.hard.loadPerImp * hardImps(computer));
        if (free) { // an enemy at the Heart: the Imps and the gold are not sent to another place now
            int heartX, heartY;
            heartTile(computer, heartX, heartY);
            surveyFighters(computer, use.upkeepSafeTiles);
            // By the way it has, not by the distance: one behind rock, lava or a shut door is no reason to wait.
            if (guardNearTile(heartX, heartY) && enemyWalksToHeart(computer, use.upkeepSafeTiles, use.homeRadiusTiles)) {
                report(computer, use, "HARD_STRATEGY", "ENEMY_AT_THE_HEART", true, 0, "policy=hard_strategy.rooms rooms_under_way=%u", active);
                return;
            }
        }

        // 1. The primary rooms.
        bool begun = true, hopeful = false; // hopeful: one of them had no search in vain yet
        for (unsigned i = 0; i < use.hard.primaryCount; ++i) {
            const uint8_t type = use.hard.primary[i];
            // A Temple with a hole in it takes no offering, and a room of a few tiles serves nobody: it is completed, or
            // another one is built.
            const bool holed = rooms.tiles[type & 31] && rooms.tiles[type & 31] < (type == uint8_t(templeType) ? 9u : 7u);
            if (type >= 32 || (rooms.tiles[type] && !holed) || rooms.worked[type] || !hardBuildable(computer, type) ||
                (type == hardTrainingType && hardRoomPassedOver(computer, use, type)))
                continue;
            if (hardNotNow(use, state, type, now)) continue; // no ground a short while ago: the others go on
            begun = false;
            hopeful = hopeful || !state.ground[type & 31].failed;
            if (!free) continue; // the others are only asked whether one of them is still to be tried
            const unsigned first = hardFirstSize(computer, use, type), target = hardTarget(use, type, first);
            // A first room that is begun has the gold before the rooms of no stage again: their clock starts anew.
            if ((holed && hardGrow(computer, use, state, type, 9, uint8_t(i), now)) ||
                (type == hardLibraryType && use.hard.libraryLayoutFirst && hardWantsLayout(computer, use, state, hardWarlock, now) &&
                 hardNewLayout(computer, use, state, hardWarlock, type, uint8_t(i), now)) ||
                hardNewRoom(computer, use, state, type, first, target, uint8_t(i), now)) {
                state.standingTick = 0;
                return;
            }
        }

        // 2. The beds, ahead of the need: captives count, as they do for the Portal.
        const uint8_t lair = uint8_t(lairType), lairPlace = hardPlace(use, lair);
        if (rooms.tiles[lair] && lairPlace != 0xFF && !rooms.worked[lair] && active < Hard::slots) {
            const int beds = eliteFreeBeds(computer) + int(rooms.coming[lair]);
            const unsigned tiles = rooms.tiles[lair] + rooms.coming[lair], most = use.hard.lairMaximum;
            if (beds < int(use.hard.lairSpareBeds) && tiles < most) {
                unsigned more = unsigned(int(use.hard.lairSpareBeds) - beds);
                if (more < 3) more = 3;
                const CRoom *const main = hardMain(computer, state, lair);
                unsigned goal = (main ? main->size : 0u) + more;
                if (goal > most) goal = most;
                if (hardGrow(computer, use, state, lair, goal, lairPlace, now)) return;
                if (!hardNotNow(use, state, 0, now)) { // it cannot grow where it stands: a second one
                    if (hardNewRoom(computer, use, state, lair, use.hard.secondLairTiles, use.hard.secondLairTiles, lairPlace, now)) return;
                    state.ground[0].failed = true;
                    state.ground[0].failedTick = now;
                }
            }
        }
        if (!begun) { // a room that finds no ground does not keep the others waiting for ever
            if (hopeful) state.standingTick = 0;
            else if (!state.standingTick) state.standingTick = now;
            return;
        }
        if (!free) return;

        // 3. The growth: first sizes not reached yet, the full Treasury, the Temple, the patterns, the other targets.
        const uint32_t store = aao::recon::goldStore(computer);
        if (rooms.tiles[treasuryType] && !rooms.worked[treasuryType] && use.hard.growByNeed && store &&
            uint64_t(computer.cplayer->money > 0 ? uint32_t(computer.cplayer->money) : 0u) * 100 >= uint64_t(store) * use.hard.treasuryFullPercent) {
            const CRoom *const main = hardMain(computer, state, treasuryType);
            if (main && hardGrow(computer, use, state, treasuryType, main->size + use.hard.treasuryStep, hardPlace(use, treasuryType), now)) return;
        }
        for (unsigned i = 0; i < use.hard.primaryCount; ++i) {
            const uint8_t type = use.hard.primary[i];
            const CRoom *const main = type < 32 && !rooms.worked[type] && type != lair ? hardMain(computer, state, type) : nullptr;
            const unsigned first = main ? hardFirstSize(computer, use, type) : 0u;
            // A Library in the pattern has its Lair corners in place of four tiles.
            if (!main || main->size + (type == hardLibraryType && use.hard.eliteLayouts ? 4u : 0u) >= first) continue;
            if (hardGrow(computer, use, state, type, first, uint8_t(i), now)) return;
        }
        const auto grows = [&](uint8_t type, unsigned target) {
            const CRoom *const main = hardPrimary(use, type) && !rooms.worked[type] ? hardMain(computer, state, type) : nullptr;
            return main && main->size < target && hardGrow(computer, use, state, type, target, 0xFF, now);
        };
        const auto &offering = use.memory->development(computer).sacrifice;
        const bool exchanging = offering.active || offering.exchangeRecipe != 0xFF;
        const auto patterns = [&] {
            for (unsigned rank = 1; rank <= Elite::patterns; ++rank)
                for (unsigned i = 0; i < Elite::patterns; ++i) {
                    const unsigned elite = Elite::firstId + i;
                    if (use.elitePriority[i] != rank || !hardWantsLayout(computer, use, state, elite, now)) continue;
                    const uint32_t kinds = elitePattern(elite).rooms();
                    bool stands = false; // a room of the pattern, the Lair apart: it is laid round it
                    for (uint8_t type = 1; type < 17; ++type) stands |= (kinds >> type & 1) && type != lair && rooms.tiles[type];
                    if (stands && hardLayoutRound(computer, use, state, elite, now)) return true;
                }
            return false;
        };
        uint8_t targets[3];
        hardTargetOrder(use, targets);
        for (unsigned i = 0; i <= 3; ++i) {
            if (i == use.hard.layoutsAfter && patterns()) return;
            if (i == 3) break;
            const uint8_t type = targets[i];
            if (type == uint8_t(templeType) && exchanging) continue;
            if (grows(type, type == hardLibraryType ? use.hard.libraryTiles : type == hardPitType ? use.hard.combatPitTiles
                                                                                   : use.hard.templeTiles)) return;
        }
        if (!staged && !state.standingTick) state.standingTick = now;

        // 4. By need: the food, the places to train and to research, and the places the wanted creatures come for.
        if (!use.hard.growByNeed) return;
        const unsigned fighters = hardFighters(computer);
        const auto more = [&](uint8_t type, unsigned step) {
            const CRoom *const main = !rooms.worked[type] ? hardMain(computer, state, type) : nullptr;
            const unsigned most = type == hardPitType ? use.hard.pitMaximum : 100u; // combat_pit_maximum_tiles
            if (!main || main->size >= most) return false;
            const unsigned goal = main->size + step;
            return hardGrow(computer, use, state, type, goal > most ? most : goal, hardByNeed, now, most);
        };
        const unsigned hatchery = rooms.tiles[hatcheryType];
        if (hatchery && fighters > hatchery * use.hard.creaturesPerHatcheryTile && more(hatcheryType, use.hard.hatcheryStep)) return;
        if (rooms.tiles[hardPitType] && fighters * use.hard.pitTilesPerFighter > rooms.tiles[hardPitType] && more(hardPitType, use.hard.combatPitStep)) return;
        if (rooms.full[hardLibraryType] && more(hardLibraryType, use.hard.libraryStep)) return;
        if (!exchanging && rooms.full[templeType] && more(uint8_t(templeType), use.hard.templeStep)) return;
        const unsigned kinds = use.hard.recruitCount ? use.hard.recruitCount : unsigned(sizeof(hardRecruits) / sizeof(hardRecruits[0]));
        for (unsigned i = 0; i < kinds; ++i) {
            const HardRecruit *named = use.hard.recruitCount ? nullptr : &hardRecruits[i];
            for (const HardRecruit &known : hardRecruits)
                if (!named && known.creature == use.hard.recruits[i]) named = &known;
            if (!named) continue;
            const HardRecruit &recruit = *named;
            const uint8_t type = recruit.room;
            if (!rooms.tiles[type] || (exchanging && type == uint8_t(templeType)) || !hardWanted(computer, use, recruit.creature))
                continue;
            // A room that brings an unwanted type as well is not enlarged beyond a place for the next wanted one.
            const bool shared = recruit.other && !hardWanted(computer, use, recruit.other) && !hardPrimary(use, type);
            const unsigned asked = shared && use.hard.recruitPlaces > 1 ? 1u : use.hard.recruitPlaces;
            if (recruit.food && hatchery && hatchery < recruit.food && !rooms.worked[hatcheryType]) {
                if (more(hatcheryType, recruit.food - hatchery)) return;
                continue;
            }
            const unsigned places = hardPlaces(computer, type), have = ownCount(computer, recruit.creature);
            if (places >= have + asked || (type == uint8_t(templeType) && places)) continue; // a Temple offers its two places once
            if (more(type, use.hard.recruitStep ? use.hard.recruitStep : recruit.step)) return;
        }
    }

    // May the room planning build the rooms of no stage now.
    bool hardSecondary(MyComputerPlayer &computer, const aao::recon::Use &use, Hard &state, uint32_t now) {
        if (!use.hard.primaryCount) return state.secondary = true; // no room is the strategy's own
        if (!state.standingTick || now < state.standingTick) {
            state.secondary = false;
            return false;
        }
        const bool before = state.secondary;
        const bool late = now - state.standingTick >= use.hard.secondaryWaitTicks;
        if (!state.secondary) {
            ArmyCount army;
            unsigned strongest = 0;
            state.secondary = late || !use.hard.secondaryFighters ||
                strongestReady(computer, use, use.hard.secondaryFighters, use.hard.secondaryLevel, army, strongest);
        }
        if (state.secondary && !before)
            report(computer, use, "HARD_STRATEGY", "SECONDARY_ROOMS", false, 0,
                "policy=hard_strategy.rooms why=%s waited=%u fighters=%u money=%d", late ? "time" : "army",
                unsigned(now - state.standingTick), hardFighters(computer), int(computer.cplayer->money));
        return state.secondary;
    }

    // Room planning's turn of the task slot. True: it is over; the strategy builds its rooms beside the slot. False: the rooms of
    // no stage may be planned now, with the gold the strategy does not need.
    bool hardTakesTurn(MyComputerPlayer &computer, const aao::recon::Use &use) {
        Hard &state = hardState(computer, use);
        if ((computer.flags & nextRoomSet) && !portalToken(computer.nextRoomToBuild)) {
            const uint8_t type = computer.nextRoomToBuild & 0x7F;
            if (computer.nextRoomToBuild == digOnlyToken || !state.secondary || hardRoomPassedOver(computer, use, type))
                computer.nextRoomToBuild = 3; // a creature's request for a room the strategy sees to itself
        }
        if (hardSecondary(computer, use, state, computer.world->getGameTick()) &&
            int64_t(computer.cplayer->money) > int64_t(hardKept(computer, use)))
            return false;
        computer.currentRoomToBuild = 0;
        developmentRan(computer, use, true); // the turn was used: a route that gave it goes on at once
        return true;
    }

    // Finite gold for the rooms under way, marked beside the task slot: a route that holds the slot for a long time keeps the gold
    // search waiting, and the rooms with it. The nearest gold a short passage reaches is marked with that passage, a few tiles at
    // a time, while the rooms cost more than there is and nothing is marked.
    void hardMine(MyComputerPlayer &computer, const aao::recon::Use &use, Hard &state, uint32_t now) {
        if (state.mineTick && now >= state.mineTick && now - state.mineTick < use.hard.mineTicks) return;
        state.mineTick = now;
        const uint32_t phase = taskPhaseOf(computer);
        if (phase == 5 || phase == 6 || int64_t(computer.cplayer->money) >= int64_t(hardMissing(computer, use, false)) ||
            markedFiniteGold(computer, 1))
            return;
        const int width = int(computer.world->cmap.width), height = int(computer.world->cmap.height);
        if (width <= 2 || height <= 2 || width > int(siteSide) || height > int(siteSide)) return;
        const auto index = [&](int x, int y) { return size_t(y) * size_t(width) + size_t(x); };
        CPlayer *const player = computer.cplayer;
        int heartX, heartY, bestX = -1, bestY = -1;
        heartTile(computer, heartX, heartY);
        surveyFighters(computer, use.upkeepSafeTiles);
        uint32_t best = 0;
        for (unsigned ringOpen = 0; ringOpen < (use.openHeartRing ? 2u : 1u) && bestX < 0; ++ringOpen) {
            passageHeartRing = ringOpen != 0;
            measurePassages(computer, use, width, height, heartX, heartY, use.hard.mineReach);
            passageHeartRing = false;
            for (int y = 1; y < height - 1; ++y)
                for (int x = 1; x < width - 1; ++x) {
                    if (terrainAt(computer.world, uint32_t(x), uint32_t(y)) != finiteGoldTerrain || siteReach[index(x, y)] > use.hard.mineReach ||
                        threatNearTile(x, y) || hardReserved(computer, use, x, y))
                        continue;
                    const uint32_t dx = uint32_t(x - heartX), dy = uint32_t(y - heartY);
                    const uint32_t cost = uint32_t(siteReach[index(x, y)]) * 4 + tiles(dx * dx + dy * dy);
                    if (bestX >= 0 && cost >= best) continue;
                    best = cost;
                    bestX = x;
                    bestY = y;
                }
        }
        if (bestX < 0) return;
        unsigned marked = 0, passage = 0;
        const auto mark = [&](int x, int y) {
            if (!inMap(computer, x, y) || (terrainFlags(computer, x, y) & 0xB) != 9 || taskOn(computer, x, y) ||
                uint32_t(0x1F4u - player->taskStack->numberOfFreeTasks) >= 0x1C2u)
                return false;
            if (issueDig(computer.world, uint32_t(y) << 16 | uint32_t(x), player->f0_tagId) != 0) computer.untagGoldCounter = 0xF0;
            return true;
        };
        for (uint32_t at = uint32_t(bestY) << 16 | uint32_t(bestX); siteReach[index(int(at & 0xFFFF), int(at >> 16))] != 0;
             at = siteFrom[index(int(at & 0xFFFF), int(at >> 16))])
            passage += mark(int(at & 0xFFFF), int(at >> 16));
        for (int reach = 1; reach <= 2; ++reach) // the gold beside it, the nearer first
            for (int y = bestY - reach; y <= bestY + reach; ++y)
                for (int x = bestX - reach; x <= bestX + reach; ++x)
                    if (marked < use.hard.mineBatch && inMap(computer, x, y) &&
                        terrainAt(computer.world, uint32_t(x), uint32_t(y)) == finiteGoldTerrain && !hardReserved(computer, use, x, y))
                        marked += mark(x, y);
        report(computer, use, "HARD_STRATEGY", "GOLD_MARKED", true, 0,
            "policy=hard_strategy.rooms x=%d y=%d passage=%u gold_tiles=%u money=%d rooms_cost=%u", bestX, bestY, passage, marked,
            int(computer.cplayer->money), hardMissing(computer, use, false));
    }

    // The strategy's step beside the task slot.
    char hardStep(MyComputerPlayer &computer, char actionsLeft, const aao::recon::Use &use) {
        const uint32_t now = computer.world->getGameTick();
        Hard &state = hardState(computer, use);
        if (use.hard.reserve || use.hard.payableRoutes) hardReserveLook(computer, use, now);
        if (!use.hard.rooms) return actionsLeft;
        for (HardWork &work : state.works)
            if (work.kind != Hard::Free) hardLookAt(computer, use, state, work, now);
        actionsLeft = hardBuild(computer, actionsLeft, use, now);
        hardPlan(computer, use, state, now);
        hardMine(computer, use, state, now);
        return actionsLeft;
    }
}

// [hard_strategy.exchanges] keep_mana, keep_mana_for: is the mana (less `spare`) short of what an exchange for one of these
// creatures has to see, and that exchange near: its creature is there beyond the number kept, and its spell is known. For a
// Knight's, whose spell is among the first ones, and with `early` it may still be researched in a Library.
// Each asker has a clock of its own: their conditions differ, and one that waits for nothing would set the other's back.
enum class ManaAsker : uint8_t { Imps, Battle, Gold };
static bool exchangeManaAwaited(MyComputerPlayer &computer, const aao::recon::Use &use, int spare, bool early, ManaAsker asker) {
    uint32_t &since = hardState(computer, use).manaTick[unsigned(asker)];
    const uint32_t now = computer.world->getGameTick();
    constexpr unsigned knight = 13;
    const uint64_t rewards = use.hard.keepManaFor ? use.hard.keepManaFor : uint64_t(1) << knight;
    SacrificeRecipe recipes[recipeTableLimit];
    const unsigned count = worldRecipes(computer, recipes);
    for (unsigned r = 0; r < count; ++r) {
        const unsigned reward = recipes[r].rewardData & 0xFFFF;
        if (reward >= 64 || !(rewards >> reward & 1) || !recipeEnabled(use, recipes[r])) continue;
        if (use.hard.wizardsLater && hardRecipeWaits(computer, use, recipes[r])) continue;
        bool close = true;
        int cost = 0;
        for (unsigned k = 0; k < recipes[r].count && close; ++k) {
            const SacrificeItem &item = recipes[r].items[k];
            if (item.kind == offeredCreature) {
                const unsigned kept = aao::recon::exchangeLimit(use, item.id);
                close = ownCount(computer, item.id) > (kept == aao::recon::populationUnlimited ? 0u : kept);
                continue;
            }
            const int known = computer.cplayer->fun_4BAFA0(item.id);
            close = known == spellCastable || (early && reward == knight && known == researchable && roomNearestHeart(computer, hardLibraryType));
            const int asks = spellCost(computer, item.id);
            if (asks > cost) cost = asks;
        }
        if (!close || !cost || computer.cplayer->maxMana < cost) continue;
        if (int64_t(computer.cplayer->mana) >= int64_t(cost) + (spare > 0 ? spare : 0)) continue;
        if (!since || now < since) since = now;
        if (now - since >= use.hard.keepManaTicks) { // the mana does not come together: Imps are of more use for as long again
            if (now - since >= 2 * use.hard.keepManaTicks) since = 0;
            return false;
        }
        report(computer, use, "HARD_STRATEGY", "MANA_KEPT", true, 0,
            "policy=hard_strategy.exchanges mana=%d needed=%d imps=%u reward=%u", int(computer.cplayer->mana), cost, hardImps(computer), reward);
        return true;
    }
    since = 0;
    return false;
}

bool aao::recon::impsWaitForMana(MyComputerPlayer &computer, const Use &use) {
    if (!use.hard.keepMana || !use.memory || hardImps(computer) < use.hard.keepManaImps) return false;
    return exchangeManaAwaited(computer, use, spellCost(computer, createImpSpell), true, ManaAsker::Imps);
}

uint32_t aao::recon::battleSpellsHeld(MyComputerPlayer &computer, const Use &use) {
    uint32_t held = use.hard.keepMana && use.hard.keepManaSpells && use.memory && exchangeManaAwaited(computer, use, 0, false, ManaAsker::Battle)
        ? use.hard.keepManaSpells : 0;
    if (use.hard.healReserve || use.hard.attackReserve) { // [hard_strategy.mana]: with the spell paid, so much has to be left
        const int count = computer.world->v_getAvailableSpellCount();
        for (int spell = 1; spell <= count && spell < 32; ++spell) {
            const auto *const data = reinterpret_cast<const dk2::MyKeeperSpellDataObj *>(computer.world->v_fun_50DD60(uint8_t(spell)));
            const uint32_t kinds = data ? uint32_t(data->f54) : 0;
            const auto dear = [&](uint32_t kind, unsigned reserve) {
                return (kinds & kind) && reserve && int64_t(computer.cplayer->mana) < int64_t(int32_t(data->f58)) + int64_t(reserve);
            };
            if (dear(battleSpellHeals, use.hard.healReserve) || dear(battleSpellAttacks, use.hard.attackReserve)) held |= 1u << spell;
        }
    }
    if (!held) return 0;
    const dk2::Pos2us *const heart = computer.cplayer->getDungeonHeartPosition();
    const int hx = int(heart->x), hy = int(heart->y), reach = int(use.homeRadiusTiles);
    unsigned walked = 0;
    for (const CCreature *creature = model::firstCreature(*computer.cplayer); creature && walked < armyCreatureWalk;
         creature = model::nextOwned(*creature), ++walked) {
        const dk2::Vec3i &at = model::position(*creature);
        const int dx = (at.x >> 12) - hx, dy = (at.y >> 12) - hy;
        if (dx * dx + dy * dy <= reach * reach && combatState(computer, *creature, use, false) == Combat::Hostile) return 0;
    }
    return held;
}

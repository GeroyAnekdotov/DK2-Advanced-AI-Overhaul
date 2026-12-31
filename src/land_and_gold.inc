// Created and maintained by GeroyAnekdotov.
// Copyright (c) 2026 GeroyAnekdotov.
// Part of native_ai_reconstruction.cpp (included there once, after every helper it uses). For every AAO profile.
//
// [expansion] claim_land: land as an objective of its own. Every other objective is a thing on the map (a Portal, a seam, a
// vault, a creature, an item, a rival). Where none can be reached, a keeper would wait for ever, although the map may open a
// way once more land is its own: many levels change their ground when a keeper claims a place. So, with nothing else to
// pursue and no way to any rival, the keeper takes the reachable land that is nobody's or the heroes', the nearest first. The
// rule knows no map, no place and no script: it reads the ground the original computer player reads, and nothing of what a
// human sees or of the level's triggers. Land beside the keeper's own is left to the Imps, unless it stays unclaimed for long:
// then something holds it, and it is taken like any other goal, with the army's readiness and the operations at devices.
//
// Land is what the keeper can make its own, which is less than what its creatures reach. The Imps take land tile by tile
// from the keeper's own, and a tile of one of the map's special rooms (a Hero Gate and its like, neverOwnedAt) is never
// anybody's: a creature walks over it, and the floor behind it stays out of the Imps' reach until another way leads there.
// So the land is counted along the tiles that can be owned, and the route to it is planned along them too: it comes to a
// fort by its door and not over its gate. And when no floor without a room is left to take, the rooms standing on such
// floor are the land: a room of nobody, of the neutral player or of the heroes that a keeper could build is taken with
// its floor (a Heart and a Portal are not; a Portal is an objective of its own).
//
// One look over the ground (landLook), made with each check of the objectives: what the keeper can reach from its Heart by
// the ways the route planner may use (dug earth, floor, bridges it can build, the heroes' land where routes may cross it),
// whether that touches a rival's land, a gold seam or gems, and how many tiles are barred for good (rock, liquid no bridge
// crosses). More ground in reach than at the look before: a way has opened. What had failed for want of a way may
// succeed now, so the failures are forgotten and everything is judged afresh in the same check. A barred tile that opens
// where the keeper does not come (another player's bridge on a liquid it cannot cross) leaves the failures as they are.
//
// [expansion.devices] clear_threats: a device of the heroes that fires at the keeper's land is an objective of its own. The Imps,
// the creatures and the army under it are hurt or driven off whether or not a route leads past it. The route to it is an
// objective's: its way, its bridges, the readiness for what guards it, its retry; and it is fought by the operation at
// devices (operationStep), like one that stands in the way of another goal.
//
// [spells] create_gold: the spell Create Gold where it works. The original casts it at the Heart's position plus one tile,
// inside the Heart, where the spell's own test refuses it (004FD619 to 004FD64E, 004BB8A0). Here it is a step of the tick:
// while there is too little gold, what is mined does not make it up and the mana is there, the gold is made on the keeper's
// own ground beside a Treasury with room for it, and the Imps carry it in.
namespace {
    constexpr uint8_t createGoldSpell = 13;
    constexpr uint32_t createGoldPile = 1000, createGoldPileUpgraded = 2000; // the gold of one cast (KeeperSpells.kwd)
    constexpr uint16_t landUnreached = 0xFFFF;
    constexpr uint32_t landStallTicks = 1200;
    bool landFree(unsigned tile, bool rooms);
    uint16_t landSteps[planTileLimit], landQueue[planTileLimit], landPart[planTileLimit];
    uint16_t landClaim[planTileLimit], landClaimQueue[planTileLimit]; // the steps of the claim, and its tiles in their order
    uint8_t landGround[planTileLimit], landTaken[planTileLimit], landRoom[planTileLimit];
    enum : uint8_t { landNoRoom, landOtherRoom, landRoomToTake, landNeverOwned };

    // What stands on a tile, for the claim: nothing; a tile nobody can own; a room the Imps take with its floor (one a keeper
    // could build; whose floor it is the ground decides, landFree); or another room (a Heart, a Portal).
    uint8_t landRoomAt(MyComputerPlayer &computer, int x, int y) {
        const unsigned id = mapElementAt(computer.world, uint32_t(x), uint32_t(y))->_roomIdFFF & 0xFFF;
        const CRoom *const room = id ? roomObject(id) : nullptr;
        if (!id) return landNoRoom;
        if (!room) return landOtherRoom;
        if (neverOwnedAt(computer, x, y)) return landNeverOwned;
        const uint8_t type = room->typeId;
        if (type == originHeartType || type == originPortalType || type == originHeroPortalType) return landOtherRoom;
        return landRoomToTake;
    }

    // Is the tile barred whatever the keeper does: rock and gems, or liquid it has no bridge for. By its terrain, which no
    // door and no room changes.
    bool landBarred(MyComputerPlayer &computer, const GroundRule &rule, int x, int y) {
        const uint32_t flags = terrainFlags(computer, x, y);
        if (flags & 0x180) return !((flags & 0x80) ? rule.waterBridge : rule.lavaBridge) && !standingBridgeAt(computer.world, x, y);
        return (flags & 1) && (!(flags & 8) || (flags & 2));
    }

    void landLook(MyComputerPlayer &computer, const aao::recon::Use &use, LandLook &look) {
        look = {};
        const int width = int(computer.world->cmap.width), height = int(computer.world->cmap.height);
        if (width < 3 || height < 3 || width > int(planSide) || height > int(planSide)) return;
        GroundRule rule = groundRule(computer, use, use.doorBreach, false);
        const unsigned count = unsigned(width) * unsigned(height);
        for (unsigned tile = 0; tile < count; ++tile) {
            const int x = int(tile % unsigned(width)), y = int(tile / unsigned(width));
            landSteps[tile] = landClaim[tile] = landUnreached;
            landGround[tile] = groundKind(routeGroundAt(computer, rule, x, y));
            landRoom[tile] = landGround[tile] == uint8_t(RouteGround::Blocked) ? uint8_t(landNoRoom) : landRoomAt(computer, x, y);
            if (x > 0 && y > 0 && x < width - 1 && y < height - 1) look.barred += landBarred(computer, rule, x, y);
        }
        int heartX = 0, heartY = 0;
        heartTile(computer, heartX, heartY);
        if (!inMap(computer, heartX, heartY)) return;
        unsigned head = 0, tail = 0;
        const unsigned start = unsigned(heartY) * unsigned(width) + unsigned(heartX);
        landSteps[start] = 0;
        landQueue[tail++] = uint16_t(start);
        while (head < tail) {
            const unsigned tile = landQueue[head++];
            const int x = int(tile % unsigned(width)), y = int(tile / unsigned(width));
            for (const auto &side : fourSides) {
                const int sx = x + side[0], sy = y + side[1];
                if (sx <= 0 || sy <= 0 || sx >= width - 1 || sy >= height - 1) continue;
                const unsigned next = unsigned(sy) * unsigned(width) + unsigned(sx);
                if (landSteps[next] != landUnreached) continue;
                if (landGround[next] == uint8_t(RouteGround::Blocked)) {
                    look.gems = look.gems || terrainAt(computer.world, uint32_t(sx), uint32_t(sy)) == gemTerrain;
                    const unsigned owner = ownerAt(computer.world, uint32_t(sx), uint32_t(sy));
                    look.rival = look.rival || (owner != 0 && owner != unsigned(dk2::g_neutralPlayerId) &&
                        owner != unsigned(dk2::g_goodPlayerId) && hostileOwner(computer, rule, owner));
                    continue;
                }
                look.gold = look.gold || landGround[next] == uint8_t(RouteGround::Gold);
                landSteps[next] = uint16_t(landSteps[tile] + 1);
                landQueue[tail++] = uint16_t(next);
            }
        }
        look.reached = tail;
        look.known = true;
        // What the keeper can make its own: the same ground without the tiles nobody can own.
        unsigned claimHead = 0, claimTail = 0;
        landClaim[start] = 0;
        landClaimQueue[claimTail++] = uint16_t(start);
        while (claimHead < claimTail) {
            const unsigned tile = landClaimQueue[claimHead++];
            const int x = int(tile % unsigned(width)), y = int(tile / unsigned(width));
            for (const auto &side : fourSides) {
                const int sx = x + side[0], sy = y + side[1];
                if (sx <= 0 || sy <= 0 || sx >= width - 1 || sy >= height - 1) continue;
                const unsigned next = unsigned(sy) * unsigned(width) + unsigned(sx);
                if (landClaim[next] != landUnreached || landGround[next] == uint8_t(RouteGround::Blocked) ||
                    landRoom[next] == landNeverOwned) continue;
                landClaim[next] = uint16_t(landClaim[tile] + 1);
                landClaimQueue[claimTail++] = uint16_t(next);
            }
        }
        look.claimed = claimTail;
        auto &state = use.memory->development(computer).land;
        // What failed for want of a way is tried again when its own target has come within reach: the tiles the look before
        // did not reach and this one does, and the solid tiles beside them (a seam, a rival's land). Every other failure
        // keeps its wait: one new tile somewhere would else forget them all, each time the ground changes. A barred tile that
        // opens where the keeper does not come changes nothing for it.
        static uint8_t landBefore[16][planTileLimit / 8]; // for each keeper: the tiles its look before reached
        static uint8_t landOpened[planTileLimit];
        uint8_t *const before = landBefore[unsigned(computer.cplayer->playerNumber) & 15];
        if (state.known) {
            unsigned fresh = 0, rivals = 0;
            std::memset(landOpened, 0, count);
            for (unsigned at = 0; at < tail; ++at) {
                const unsigned tile = landQueue[at];
                if (before[tile >> 3] & (1u << (tile & 7))) continue;
                landOpened[tile] = 1;
                ++fresh;
            }
            for (unsigned at = 0; fresh && at < tail; ++at) {
                const unsigned tile = landQueue[at];
                if (landOpened[tile] != 1) continue;
                const int x = int(tile % unsigned(width)), y = int(tile / unsigned(width));
                for (const auto &side : fourSides) {
                    const int sx = x + side[0], sy = y + side[1];
                    if (sx < 0 || sy < 0 || sx >= width || sy >= height) continue;
                    const unsigned next = unsigned(sy) * unsigned(width) + unsigned(sx);
                    if (landSteps[next] != landUnreached || landOpened[next]) continue;
                    landOpened[next] = 2;
                    // A rival whose land has come within reach: the waits of the attacks on it begin anew.
                    const unsigned owner = ownerAt(computer.world, uint32_t(sx), uint32_t(sy));
                    if (owner == 0 || owner == unsigned(dk2::g_neutralPlayerId) || owner == unsigned(dk2::g_goodPlayerId) ||
                        !hostileOwner(computer, rule, owner)) continue;
                    if (const CPlayer *const player = playerOfTag(computer, uint16_t(owner))) {
                        use.memory->attackFailures(computer, unsigned(player->playerNumber)) = 0;
                        use.memory->development(computer).failedMusters.count[player->playerNumber & 15] = 0;
                        ++rivals;
                    }
                }
            }
            if (fresh) {
                use.memory->forgetFailuresAt(computer, landOpened, unsigned(width), unsigned(height));
                state.goldTried = false;
                report(computer, use, "EXPANSION_OBJECTIVE", "GROUND_OPENED", false, 0,
                    "policy=claim_land opened=%u rival_tiles=%u barred=%u barred_before=%u reached=%u reached_before=%u rival=%u "
                    "gold=%u gems=%u", fresh, rivals, look.barred, state.barred, look.reached, state.reached,
                    unsigned(look.rival), unsigned(look.gold), unsigned(look.gems));
            }
        }
        std::memset(before, 0, planTileLimit / 8);
        for (unsigned at = 0; at < tail; ++at) before[landQueue[at] >> 3] |= uint8_t(1u << (landQueue[at] & 7));
        const uint32_t now = computer.world->getGameTick();
        uint32_t open = 0;
        for (unsigned at = 0; at < claimTail; ++at) open += landFree(landClaimQueue[at], false);
        look.rooms = open == 0; // no floor without a room is left: the rooms that can be taken are the land
        if (look.rooms)
            for (unsigned at = 0; at < claimTail; ++at) open += landFree(landClaimQueue[at], true);
        look.open = open;
        // The Imps' time begins anew when the land is counted in another way.
        if (!state.known || open < state.least || look.barred != state.barred || now < state.leastTick || look.rooms != state.rooms) {
            state.least = open;
            state.leastTick = now;
        }
        look.stalled = now - state.leastTick >= landStallTicks;
        state.known = true;
        state.rooms = look.rooms;
        state.barred = look.barred;
        state.reached = look.reached;
        report(computer, use, "EXPANSION_OBJECTIVE", "GROUND_LOOK", true, 0,
            "policy=claim_land barred=%u reached=%u claim=%u rival=%u gold=%u gems=%u open=%u rooms=%u stalled=%u", look.barred,
            look.reached, look.claimed, unsigned(look.rival), unsigned(look.gold), unsigned(look.gems), open, unsigned(look.rooms),
            unsigned(look.stalled));
    }

    // Land to take: floor of nobody or of the heroes that the keeper can make its own, with no room on it; with `rooms` also
    // such floor under a room that can be taken.
    bool landFree(unsigned tile, bool rooms) {
        if (landClaim[tile] == landUnreached) return false;
        if (landGround[tile] != uint8_t(RouteGround::OpenGround) && landGround[tile] != uint8_t(RouteGround::HostileFloor)) return false;
        return landRoom[tile] == landNoRoom || (rooms && landRoom[tile] == landRoomToTake);
    }

    // The stretches of free land the last look reached, each by its tile nearest to the Heart along the ground that can be
    // owned. One that touches the keeper's own floor is left to the Imps, which claim it from there by themselves; when they
    // do not get on (`stalled`) it counts by its farthest tile, so that the way there leads through all of it.
    unsigned landCandidates(MyComputerPlayer &computer, const aao::recon::Use &use, const LandLook &look, Candidate *out, unsigned limit) {
        const int width = int(computer.world->cmap.width);
        std::memset(landTaken, 0, size_t(width) * size_t(computer.world->cmap.height));
        unsigned count = 0;
        for (unsigned at = 0; at < look.claimed && count < limit; ++at) { // in the order the look reached them
            const unsigned first = landClaimQueue[at];
            if (landTaken[first] || !landFree(first, look.rooms)) continue;
            unsigned head = 0, tail = 0;
            bool touches = false;
            landTaken[first] = 1;
            landPart[tail++] = uint16_t(first);
            while (head < tail) {
                const unsigned tile = landPart[head++];
                for (const auto &side : fourSides) {
                    const unsigned next = unsigned(int(tile) + side[1] * width + side[0]); // never the map's border: that is barred
                    touches = touches || landGround[next] == uint8_t(RouteGround::OwnFloor);
                    if (landTaken[next] || !landFree(next, look.rooms)) continue;
                    landTaken[next] = 1;
                    landPart[tail++] = uint16_t(next);
                }
            }
            if (touches && !look.stalled) continue;
            unsigned goal = first;
            for (unsigned i = 0; touches && i < tail; ++i)
                if (landClaim[landPart[i]] > landClaim[goal]) goal = landPart[i];
            Candidate &candidate = out[count];
            if (!routeStart(computer, use, int(goal % unsigned(width)), int(goal / unsigned(width)), candidate)) return count;
            candidate.distance = uint32_t(landClaim[goal]) * landClaim[goal];
            ++count;
        }
        return count;
    }

    // Nothing else is to be pursued: is there land to take, and which.
    bool claimsLand(MyComputerPlayer &computer, const aao::recon::Use &use, const LandLook &look, Candidate &taken) {
        if (!use.claimLand || !look.known || look.rival) return false; // with a way to a rival the ways to everything else exist
        if (aao::recon::portalStageRoom(use.guardedRooms, ownRoomTypes(computer), availableStageRooms(computer, use.guardedRooms)))
            return false; // the rooms every guarded goal waits for come first here too
        Candidate candidates[candidateLimit];
        const unsigned count = landCandidates(computer, use, look, candidates, candidateLimit);
        report(computer, use, "EXPANSION_OBJECTIVE", "NO_WAY_OUT", true, 0,
            "policy=claim_land reached=%u claim=%u barred=%u gold=%u gems=%u open=%u rooms=%u stretches=%u", look.reached,
            look.claimed, look.barred, unsigned(look.gold), unsigned(look.gems), look.open, unsigned(look.rooms), count);
        if (!count) return false;
        if (!clearsGuards(use)) return takeNearest(computer, use, Objective::Land, candidates, count, taken);
        // Land that heroes stand at is the very last: only when no other land can be taken (clearGuards).
        Candidate guarded[candidateLimit];
        unsigned free = 0, held = 0;
        for (unsigned i = 0; i < count; ++i) {
            if (guardedLand(computer, use, candidates[i].x, candidates[i].y)) guarded[held++] = candidates[i];
            else candidates[free++] = candidates[i];
        }
        return (free && takeNearest(computer, use, Objective::Land, candidates, free, taken)) ||
            (held && takeNearest(computer, use, Objective::Land, guarded, held, taken));
    }

    // A device of the heroes (heroDeviceOn) worth an operation of its own: one that hurts or frightens (Sentries, Fear Traps, a Magic Door and
    // their like). Not the Boulder Trap (2), whose stone rolls once, nor the alarms (4, 15). The traps on pressure are no
    // devices here: they are hidden and act on their own tile only.
    bool worthClearing(const Device &device) {
        return device.kind == uint8_t(DeviceKind::Door) || (device.type != 2 && device.type != 4 && device.type != 15);
    }

    // Does it reach the keeper's land, or the open ground beside it that the Imps claim next.
    bool threatensLand(MyComputerPlayer &computer, const Device &device) {
        const unsigned tag = computer.cplayer->f0_tagId;
        const auto own = [&](int x, int y) { return inMap(computer, x, y) && ownerAt(computer.world, uint32_t(x), uint32_t(y)) == tag; };
        for (int y = device.y - deviceScanReach; y <= device.y + deviceScanReach; ++y)
            for (int x = device.x - deviceScanReach; x <= device.x + deviceScanReach; ++x) {
                if (!inMap(computer, x, y) || (terrainFlags(computer, x, y) & 0x181)) continue;
                bool near_ = own(x, y);
                for (const auto &side : fourSides) near_ = near_ || own(x + side[0], y + side[1]);
                if (near_ && deviceReaches(computer, device, x, y)) return true;
            }
        return false;
    }

    bool threatStands(MyComputerPlayer &computer, const aao::recon::Use &use, int x, int y) {
        Device device;
        return heroDeviceOn(computer, use, x, y, device) != nullptr;
    }

    bool urgentCombat(MyComputerPlayer &computer, const aao::recon::Use &use) {
        return (computer.flags & (callToArmsInUse | eventTaskCount)) || callStands(computer) ||
            armyActive(use.memory->armyOperation(computer)) || use.memory->armyOperation(computer).callPending ||
            homeDefenceActive(computer, use);
    }

    // The devices of the heroes a clear_threats goal can be; `out` takes them (null: they are only counted for the record).
    // `waits`: why no such goal begins at this look (null: it may).
    unsigned surveyThreats(MyComputerPlayer &computer, const aao::recon::Use &use, Candidate *out, const char *waits) {
        unsigned count = 0, devices = 0, worth = 0, threatening = 0, x0 = 0, y0 = 0;
        const int width = int(computer.world->cmap.width), height = int(computer.world->cmap.height);
        for (int y = 0; y < height && count < candidateLimit; ++y)
            for (int x = 0; x < width && count < candidateLimit; ++x) {
                if (ownerAt(computer.world, uint32_t(x), uint32_t(y)) != dk2::g_goodPlayerId) continue; // a device stands on its owner's tile
                Device device;
                if (!heroDeviceOn(computer, use, x, y, device)) continue;
                ++devices;
                if (!worthClearing(device)) continue;
                ++worth;
                if (!threatensLand(computer, device)) continue;
                if (!threatening++) {
                    x0 = unsigned(x);
                    y0 = unsigned(y);
                }
                if (out && routeStart(computer, use, x, y, out[count])) ++count;
            }
        if (devices)
            report(computer, use, "EXPANSION_OBJECTIVE", "THREAT_LOOK", true, 0,
                "policy=clear_threats devices=%u worth=%u reach_ground=%u with_start=%d first_x=%u first_y=%u waits=%s", devices, worth,
                threatening, out ? int(count) : -1, x0, y0, waits ? waits : "none");
        return count;
    }

    bool clearsThreat(MyComputerPlayer &computer, const aao::recon::Use &use, Candidate &taken) {
        if (urgentCombat(computer, use)) {
            surveyThreats(computer, use, nullptr, "urgent_combat");
            return false;
        }
        Candidate candidates[candidateLimit];
        const unsigned count = surveyThreats(computer, use, candidates, nullptr);
        const auto &resume = use.memory->development(computer).resume;
        if (!count && !(resume.active && resume.kind == uint8_t(Objective::Trap))) return false;
        return takeNearest(computer, use, Objective::Trap, candidates, count, taken);
    }

    // The legal place for Create Gold: the keeper's own floor without a room nearest to the store, by the spell's own test,
    // else the store's tile itself.
    bool createGoldPlace(MyComputerPlayer &computer, dk2::Vec3i &point, int &x, int &y) {
        int heartX = 0, heartY = 0, storeX = 0, storeY = 0;
        heartTile(computer, heartX, heartY);
        if (!goldRoomTile(computer, heartX, heartY, storeX, storeY)) return false; // no room for more gold
        constexpr int reach = 6;
        int least = 0x7FFFFFFF;
        for (;;) { // the nearest first; the test is the engine's and is asked for as few tiles as possible
            int best = 0x7FFFFFFF, bestX = 0, bestY = 0;
            for (int dy = -reach; dy <= reach; ++dy)
                for (int dx = -reach; dx <= reach; ++dx) {
                    const int distance = (dx * dx + dy * dy) * 1000 + (dy + reach) * 20 + dx + reach;
                    if (distance >= best || (least != 0x7FFFFFFF && distance <= least)) continue;
                    if (!inMap(computer, storeX + dx, storeY + dy) || !rescueGround(computer, storeX + dx, storeY + dy) ||
                        roomOn(computer, storeX + dx, storeY + dy)) continue;
                    best = distance;
                    bestX = storeX + dx;
                    bestY = storeY + dy;
                }
            if (best == 0x7FFFFFFF) break;
            least = best;
            point = tilePoint(bestX, bestY);
            if (computer.cplayer->sub_4BB8A0(createGoldSpell, int(reinterpret_cast<intptr_t>(&point)), 0)) {
                x = bestX;
                y = bestY;
                return true;
            }
        }
        x = storeX;
        y = storeY;
        point = tilePoint(x, y);
        return computer.cplayer->sub_4BB8A0(createGoldSpell, int(reinterpret_cast<intptr_t>(&point)), 0) != 0;
    }

    // Does a creature of the keeper fight an enemy now; sparring in the own Combat Pit is no fight.
    bool keeperFights(MyComputerPlayer &computer, const aao::recon::Use &use) {
        unsigned walked = 0;
        for (const CCreature *creature = model::firstCreature(*computer.cplayer); creature && walked < armyCreatureWalk;
             creature = model::nextOwned(*creature), ++walked)
            if (combatState(computer, *creature, use, false) == Combat::Hostile) return true;
        return false;
    }
}

// See the header.
char aao::recon::castCreateGold(MyComputerPlayer &computer, char actionsLeft, const Use &use) {
    if (!use.createGold || !use.memory || actionsLeft <= 0) return actionsLeft;
    const auto &rule = use.hard.createGold;
    auto &state = use.memory->development(computer).createGold;
    const uint32_t now = computer.world->getGameTick();
    const int32_t mined = int32_t(computer.cplayer->statictics.goldMined);
    if (!state.marked || now < state.markTick || mined < state.markMined) {
        state.marked = true;
        state.incomeKnown = false;
        state.markTick = now;
        state.markMined = mined;
    } else if (now - state.markTick >= rule.incomeTicks) { // the gold mined in 1000 ticks, over the time just past
        state.income = uint32_t(uint64_t(uint32_t(mined - state.markMined)) * 1000 / (now - state.markTick));
        state.incomeKnown = true;
        state.markTick = now;
        state.markMined = mined;
    }
    if (!state.incomeKnown || (state.asked && now >= state.askTick && now - state.askTick < rule.intervalTicks)) return actionsLeft;
    state.asked = true;
    state.askTick = now;
    const uint32_t gold = uint32_t(computer.cplayer->money > 0 ? computer.cplayer->money : 0);
    const uint32_t wanted = rule.goldThreshold ? rule.goldThreshold : uint32_t(computer.tendancyMoney);
    const int64_t mana = computer.cplayer->mana;
    int64_t needed = 0;
    // The piles of the last casts count as there for expectedTicks: the Imps need their time to carry them.
    if (state.made && (now < state.madeTick || now - state.madeTick >= rule.expectedTicks)) state.made = 0;
    // What a cast waits for is written when it changes; enough gold is no wait.
    const auto waits = [&](uint8_t why) {
        static constexpr const char *names[] = {"none", "income", "spell", "mana", "exchange", "fight"};
        if (state.waits != why && why)
            report(computer, use, "SPELL_POLICY", "CREATE_GOLD_WAITS", false, 0,
                "policy=create_gold mode=%s why=%s gold=%u wanted=%u income_per_1000=%u mana=%d mana_needed=%d",
                rule.proactive ? "proactive" : "emergency", names[why], gold, wanted, state.income, int(mana), int(needed));
        state.waits = why;
        return actionsLeft;
    };
    if (gold >= wanted) return waits(0);
    if (rule.maximumIncome && state.income > rule.maximumIncome) return waits(1);
    if (!rule.proactive && uint64_t(gold) + uint64_t(state.income) * rule.expectedTicks / 1000 + state.made >= wanted) return waits(1);
    const int cost = spellCost(computer, createGoldSpell);
    if (computer.cplayer->fun_4BAFA0(createGoldSpell) != spellCastable || cost <= 0) return waits(2);
    needed = int64_t(cost) + use.createGoldReserve;
    if (needed < int64_t(rule.minimumMana)) needed = rule.minimumMana;
    const bool first = gold < rule.firstBelow; // so little gold that nothing else goes before it
    if (!rule.beforeImps && !first) { // an Imp the keeper is short of comes first, by the original's own two tests (00500EDA)
        const int imps = int(hardImps(computer));
        const int ratio = int(computer.tilesPerImpRatio);
        if (imps < int(computer.maximumImps) && ratio > 0 && int(computer.cplayer->dungeonArea) / ratio > imps) {
            const int imp = spellCost(computer, createImpSpell);
            if (imp > 0) needed += imp;
        }
    }
    if (mana < needed) return waits(3);
    if (!rule.beforeExchanges && !first && use.hard.keepMana && exchangeManaAwaited(computer, use, cost, false, ManaAsker::Gold)) return waits(4);
    if (!rule.beforeBattle && !first && keeperFights(computer, use)) return waits(5);
    waits(0);
    dk2::Vec3i point{};
    int x = 0, y = 0;
    const bool place = createGoldPlace(computer, point, x, y);
    const bool cast = place && computer.cplayer->fun_4BBD30(createGoldSpell, &point, nullptr) != 0;
    if (cast) {
        ++state.casts;
        if (!state.made) state.madeTick = now;
        state.made += computer.cplayer->fun_4BB0D0(createGoldSpell) ? createGoldPileUpgraded : createGoldPile;
    }
    report(computer, use, "SPELL_POLICY", cast ? "CREATE_GOLD_CAST" : "CREATE_GOLD_REFUSED", !cast, 0,
        "policy=create_gold mode=%s gold=%u wanted=%u income_per_1000=%u mana=%d cost=%d mana_needed=%d x=%d y=%d casts=%u why=%s",
        rule.proactive ? "proactive" : "emergency", gold, wanted, state.income, int(mana), cost, int(needed), x, y, state.casts,
        cast ? "none" : place ? "engine" : "no_place");
    return cast ? char(actionsLeft - 1) : actionsLeft;
}

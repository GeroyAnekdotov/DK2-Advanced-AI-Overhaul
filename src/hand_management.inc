// Created and maintained by GeroyAnekdotov.
// Copyright (c) 2026 GeroyAnekdotov.
// Part of native_ai_reconstruction.cpp (included there once, after every helper it uses).
//
// [hard_strategy.hand]: the hand saves the keeper's creatures their walks, all the time and a battle notwithstanding.
// Measured without it (four matches of the competitive opening): nine tenths of the time a fighter gives to food, bed and
// pay is the way there, a fifth of all its time; a quarter of the Imps' time is the way between a mine and a Treasury.
//
// What a creature does stays its own choice and the choice of the steps that give it work (training, research, exchanges,
// welfare). The hand looks for creatures that are on a way and sets them down where they are going:
//   - to its first home, its bed, its food or its pay: the room's own landing takes it there (0046F4F0, 00463500, 00472690);
//   - to the Library or the Combat Pit: a free place of that room, by the tests of the training moves;
//   - an Imp with gold to a Treasury with room (its landing there hands the gold in, 0046F0D1 to 00466AC0), and back to the
//     mine it came from.
// A creature that stands about, hurt, with a bed of its own is laid in it.
//
// Coordination. One look a tick over all of them; the moves are ranked together ([hard_strategy.hand.priority]; of equals
// the longest way) and at most movesPerTick are made, each one action. The steps for a battle come before it in the tick,
// and it leaves them half of the tick's budget as well as the rest of the work: `reserve`. Never taken: a creature that
// fights, answers the Call to Arms or belongs to an operation or the army; one another player holds; one that waits for its
// exchange; one that eats, sleeps or takes its pay; one the hand has moved less than againTicks ago, whoever moved it.
// The same errand is not repeated for errandAgainTicks. A way counts by its straight distance, which no walk is shorter
// than, and has to be longer by what the creature sleeps off after the drop (its type's stun).
namespace {
    using Hand = Development::Hand;
    enum HandJob : uint8_t { HandNone, HandHurt, HandHome, HandBed, HandFood, HandPay, HandResearch, HandTrain, HandGold, HandMine };
    static_assert(HandMine + 1 == Hand::jobs);
    constexpr const char *handJobNames[Hand::jobs] = {"none", "hurt", "home", "bed", "food", "pay", "research", "training",
        "gold", "mine"};
    // The kind of a job in handPriority: wounded, home, care, training, research, gold.
    constexpr uint8_t handKinds[Hand::jobs] = {0, 0, 1, 2, 2, 2, 4, 3, 5, 5};
    constexpr uint32_t handArrivesTicks = 40, handSummaryTicks = 600;
    constexpr uint32_t workerBankStateA = 28, workerBankStateB = 29; // an Imp brings its gold to a Treasury (00466A40, 00466AC0)
    constexpr unsigned handStunTicksPerTile = 3;                     // the ticks of a stun that are worth one tile of a way

    // The state a creature on its way goes to; 0 for one that is not on a way.
    uint32_t walkGoal(const CCreature &creature) {
        return model::stateGroupOf(model::stateId(creature)) == 2 ? uint32_t(model::state(creature).utilityNewState) : 0;
    }

    // The stun of a creature the hand sets down on ordinary ground (its type's, definition +0x74C, 004810F0).
    unsigned dropStun(const CCreature &creature) {
        const uint32_t ticks = model::rawDword(model::definition(creature), 0x74C);
        return ticks < 200 ? ticks : 200;
    }

    // A tile of a Treasury of the keeper with room for gold, else of its Heart with room, the room nearest to (x, y).
    bool goldRoomTile(MyComputerPlayer &computer, int x, int y, int &toX, int &toY) {
        const uint32_t perTile = treasuryTileGold();
        if (!perTile) return false;
        const CRoom *nearest = nullptr;
        uint32_t best = 0;
        unsigned walked = 0;
        for (const CRoom *room = roomObject(computer.cplayer->roomList); room && walked < roomWalkLimit;
             room = roomObject(room->playerRoomListNodeY), ++walked) {
            const bool heart = room->typeId == 5;
            if ((room->typeId != treasuryType && !heart) || model::roomDestroyed(*room)) continue;
            if (uint64_t(model::roomGold(*room)) >= uint64_t(perTile) * (heart ? 16u : unsigned(room->size))) continue;
            const uint32_t centre = load32(&room->centrePos);
            const int dx = int(centre & 0xFFFF) - x, dy = int(centre >> 16) - y;
            const uint32_t distance = uint32_t(dx * dx + dy * dy);
            if (nearest && distance >= best) continue;
            nearest = room;
            best = distance;
        }
        if (!nearest) return false;
        if (nearest->typeId != 5) return roomTileOf(computer, *nearest, toX, toY);
        // The Heart holds gold on its ring: its tile nearest to the Imp that can be stood on.
        const uint32_t centre = load32(&nearest->centrePos);
        const unsigned id = model::tag(*nearest) & 0xFFF;
        bool found = false;
        int least = 0;
        for (int dy = -3; dy <= 3; ++dy)
            for (int dx = -3; dx <= 3; ++dx) {
                const int tx = int(centre & 0xFFFF) + dx, ty = int(centre >> 16) + dy;
                if ((absolute(dx) < 2 && absolute(dy) < 2) || !inMap(computer, tx, ty) || (terrainFlags(computer, tx, ty) & 1)) continue;
                if ((mapElementAt(computer.world, uint32_t(tx), uint32_t(ty))->_roomIdFFF & 0xFFF) != id) continue;
                const int distance = (tx - x) * (tx - x) + (ty - y) * (ty - y);
                if (found && distance >= least) continue;
                found = true;
                least = distance;
                toX = tx;
                toY = ty;
            }
        return found;
    }

    // The keeper's standing room of a type, not the one being built; the first in its list.
    CRoom *workRoom(MyComputerPlayer &computer, uint8_t type) {
        if ((computer.currentRoomToBuild & 0x7F) == type) return nullptr;
        unsigned walked = 0;
        for (CRoom *room = roomObject(computer.cplayer->roomList); room && walked < roomWalkLimit;
             room = roomObject(room->playerRoomListNodeY), ++walked)
            if (room->typeId == type && !model::roomDestroyed(*room)) return room;
        return nullptr;
    }

    // The tests of every pick-up of the hand, with this rule's own pause in place of the 300 ticks, for an Imp its own.
    bool handMayTake(MyComputerPlayer &computer, CCreature &creature, const aao::recon::Use &use) {
        const bool imp = model::isWorker(*model::definition(creature));
        if (model::health(creature) <= 0 || model::heldByCaptor(creature)) return false;
        if (model::stateFlags(creature) & (model::flagNeverPicked | model::flagLeaving)) return false;
        if (model::droppedCounter(creature) <= (imp ? use.hard.handImpAgainTicks : use.hard.handAgainTicks)) return false;
        if (model::stateKind(model::stateId(creature)) == stateKindNeverMoved) return false;
        if (computer.cplayer->hasThingInHand(int16_t(model::tag(creature)))) return false;
        if (model::stateId(creature) == model::stateDropped || creature.fun_48F350()) return false;
        return creature._belongsTo(int16_t(computer.cplayer->f0_tagId)) != 0;
    }

    // Where the hand would set a creature down, and for what.
    HandJob creatureErrand(MyComputerPlayer &computer, CCreature &creature, const aao::recon::Use &use, int &x, int &y) {
        const dk2::Vec3i &at = model::position(creature);
        const int fromX = at.x >> 12, fromY = at.y >> 12;
        const auto bed = [&]() {
            const uint16_t tag = model::lairBed(creature);
            const auto *const object = tag && dk2::sceneObjectsPresent[tag] ? static_cast<const dk2::CThing *>(dk2::sceneObjects[tag]) : nullptr;
            if (!object || model::thingType(*object) != model::thingIsObject) return false;
            x = model::position(*object).x >> 12;
            y = model::position(*object).y >> 12;
            const CRoom *const room = inMap(computer, x, y) ? roomOn(computer, x, y) : nullptr;
            return room && room->typeId == uint8_t(lairType) && ownerAt(computer.world, uint32_t(x), uint32_t(y)) == computer.cplayer->f0_tagId;
        };
        const auto remedy = [&](WelfareNeed need, HandJob job) {
            const CRoom *const room = remedyRoom(computer, need, fromX, fromY);
            if (!room || roomOn(computer, fromX, fromY) == room) return HandNone;
            if (need == NeedUnpaid && room->typeId == 5) return HandNone; // the Heart's ring: it finds its own place there
            return roomTileOf(computer, *room, x, y) ? job : HandNone;
        };
        const uint32_t goal = walkGoal(creature);
        const uint32_t group = goal ? model::stateGroupOf(goal) : 0;
        if (group == model::eatStateGroup) return remedy(NeedHungry, HandFood);
        if (group == model::payStateGroup) return remedy(NeedUnpaid, HandPay);
        if (group == model::homeStateGroup)
            return model::lairBed(creature) == 0 ? remedy(NeedHomeless, HandHome) : bed() ? HandBed : HandNone;
        const bool hurt = model::health(creature) < retreatThreshold(computer, creature);
        if (group == researchStateGroup) {
            const CRoom *const library = workRoom(computer, uint8_t(libraryType));
            return library && roomTileOf(computer, *library, x, y) ? HandResearch : HandNone;
        }
        if (group == pitStateGroup || group == pitWaitStateGroup) {
            const CRoom *const pit = hurt ? nullptr : workRoom(computer, uint8_t(rescuePitType));
            return pit && roomTileOf(computer, *pit, x, y) ? HandTrain : HandNone;
        }
        if (!goal && hurt && model::state(creature).sub_478A20() == idleWorkerJobClass && bed()) return HandHurt;
        return HandNone;
    }

    struct HandMove {
        CCreature *creature = nullptr;
        HandJob job = HandNone;
        int x = 0, y = 0;
        uint32_t rank = 0;
    };

    // Makes the move. False: the room has no place for the creature, or the engine refused it.
    bool makeHandMove(MyComputerPlayer &computer, const aao::recon::Use &use, const HandMove &move) {
        dk2::Vec3i point = tilePoint(move.x, move.y);
        if (move.job == HandResearch || move.job == HandTrain) {
            CRoom *const room = workRoom(computer, move.job == HandResearch ? uint8_t(libraryType) : uint8_t(rescuePitType));
            uint8_t slotByte = 0;
            bool held = false;
            if (!room || !(move.job == HandResearch ? exeRoomSlot(room, 1, 0, &point, &slotByte) != 0
                                                    : pitSlot(computer, *room, *move.creature, use, point, held)))
                return false;
            return liftAndDrop(computer, *move.creature, point);
        }
        return carry(computer, *move.creature, point);
    }

    Hand::Sent *handEntry(Hand &hand, const CCreature &creature) {
        for (auto &entry : hand.sent)
            if (entry.tag == model::tag(creature) && entry.type == uint8_t(creature.typeId)) return &entry;
        return nullptr;
    }

    // What became of the hand's moves: a creature that does something else than walk after handArrivesTicks has arrived.
    void judgeHandMoves(MyComputerPlayer &computer, const aao::recon::Use &use, Hand &hand, uint32_t now) {
        for (auto &entry : hand.sent) {
            if (!entry.tag) continue;
            if (now < entry.tick) {
                entry = {};
                continue;
            }
            if (!entry.judged && now - entry.tick >= handArrivesTicks) {
                entry.judged = true;
                const CCreature *const creature = model::creature(entry.tag);
                if (creature && uint8_t(creature->typeId) == entry.type && model::owner(*creature) == computer.cplayer->f0_tagId)
                    ++(walkGoal(*creature) ? hand.walking : hand.arrived)[entry.job];
            }
            if (now - entry.tick > (use.hard.handErrandAgainTicks > use.hard.handHaulTicks ? use.hard.handErrandAgainTicks : use.hard.handHaulTicks)) entry = {};
        }
    }
}

// See the header.
char aao::recon::manageHand(MyComputerPlayer &computer, char actionsLeft, char reserve, const Use &use) {
    if (!use.hard.hand || !use.memory) return actionsLeft;
    Hand &hand = use.memory->development(computer).hand;
    const uint32_t now = computer.world->getGameTick();
    judgeHandMoves(computer, use, hand, now);
    if (now >= hand.summaryTick + handSummaryTicks || now < hand.summaryTick) {
        unsigned made = 0;
        for (unsigned job = 1; job < Hand::jobs; ++job) made += hand.made[job];
        if (hand.summaryTick && made) {
            const auto &m = hand.made, &a = hand.arrived, &w = hand.walking;
            report(computer, use, "HARD_STRATEGY", "HAND_SUMMARY", false, 0,
                "policy=hand moves=%u tiles=%u refused=%u waited=%u hurt=%u/%u/%u home=%u/%u/%u bed=%u/%u/%u food=%u/%u/%u "
                "pay=%u/%u/%u research=%u/%u/%u training=%u/%u/%u gold=%u/%u/%u mine=%u/%u/%u", made, hand.tiles, hand.refused,
                hand.waited, m[HandHurt], a[HandHurt], w[HandHurt], m[HandHome], a[HandHome], w[HandHome], m[HandBed], a[HandBed],
                w[HandBed], m[HandFood], a[HandFood], w[HandFood], m[HandPay], a[HandPay], w[HandPay], m[HandResearch],
                a[HandResearch], w[HandResearch], m[HandTrain], a[HandTrain], w[HandTrain], m[HandGold], a[HandGold], w[HandGold],
                m[HandMine], a[HandMine], w[HandMine]);
        }
        std::memset(hand.made, 0, sizeof(hand.made));
        std::memset(hand.arrived, 0, sizeof(hand.arrived));
        std::memset(hand.walking, 0, sizeof(hand.walking));
        hand.tiles = hand.refused = hand.waited = 0;
        hand.summaryTick = now ? now : 1;
    }
    if (actionsLeft <= reserve || model::handCount(*computer.cplayer) != 0) return actionsLeft;

    constexpr unsigned moveLimit = 8;
    HandMove moves[moveLimit];
    unsigned count = 0, wanted = 0, walked = 0;
    const unsigned limit = use.hard.handMoves < moveLimit ? use.hard.handMoves : moveLimit;
    const auto offer = [&](CCreature &creature, HandJob job, int x, int y, int fromX, int fromY, unsigned least) {
        const unsigned priority = use.hard.handPriority[handKinds[job]];
        const int dx = x - fromX, dy = y - fromY;
        const uint32_t distance2 = uint32_t(dx * dx + dy * dy);
        if (!priority || distance2 < least * least) return;
        ++wanted;
        const HandMove move{&creature, job, x, y, uint32_t(16 - priority) << 24 | (distance2 < 0xFFFFFF ? distance2 : 0xFFFFFFu)};
        unsigned at = 0; // the best `limit` moves, the best first; of equals the earlier in the keeper's list
        while (at < count && moves[at].rank >= move.rank) ++at;
        if (at >= limit) return;
        if (count < limit) ++count;
        for (unsigned i = count - 1; i > at; --i) moves[i] = moves[i - 1];
        moves[at] = move;
    };
    ExpelWatch expelWatch;
    ResearchWatch researchWatch;
    for (CCreature *creature = model::firstCreature(*computer.cplayer); creature && walked < armyCreatureWalk;
         creature = model::nextOwned(*creature), ++walked) {
        const dk2::Vec3i &at = model::position(*creature);
        const int fromX = at.x >> 12, fromY = at.y >> 12;
        Hand::Sent *const last = handEntry(hand, *creature);
        int x = 0, y = 0;
        if (model::isWorker(*model::definition(*creature))) {
            if (!use.hard.handPriority[handKinds[HandGold]] || model::draggedThing(*creature) != 0 || creature->isInBattleFlag != 0) continue;
            if (last && now - last->tick < use.hard.handImpAgainTicks) continue;
            if (logisticsMoved(computer, use, model::tag(*creature), now)) continue; // carried to its work a moment ago
            const uint32_t goal = walkGoal(*creature);
            HandJob job = HandNone;
            if (creature->goldHeld > 0) {
                if ((goal == workerBankStateA || goal == workerBankStateB) && goldRoomTile(computer, fromX, fromY, x, y)) job = HandGold;
            } else if (last && last->job == HandGold && last->mineX && now - last->tick < use.hard.handHaulTicks &&
                       (goal || model::workerIdle(*creature))) { // not one that has found work where it stands
                x = last->mineX; // it has handed its gold in: back to where it came from
                y = last->mineY;
                if (rescueGround(computer, x, y)) job = HandMine;
            } else if (model::workerMines(goal)) {
                int jobX = 0, jobY = 0;
                model::workerJobTile(*creature, jobX, jobY);
                int best = 0;
                for (const auto &side : fourSides) {
                    const int sx = jobX + side[0], sy = jobY + side[1];
                    if (sx <= 0 || sy <= 0 || !inMap(computer, sx, sy) || !rescueGround(computer, sx, sy)) continue;
                    const int distance = (sx - fromX) * (sx - fromX) + (sy - fromY) * (sy - fromY);
                    if (job != HandNone && distance >= best) continue;
                    job = HandMine;
                    best = distance;
                    x = sx;
                    y = sy;
                }
            }
            if (job == HandNone || !handMayTake(computer, *creature, use)) continue;
            offer(*creature, job, x, y, fromX, fromY, use.hard.handImpWalk);
            continue;
        }
        const HandJob job = creatureErrand(computer, *creature, use, x, y);
        if (job == HandNone || (last && last->job == job && now - last->tick < use.hard.handErrandAgainTicks)) continue;
        if (!handMayTake(computer, *creature, use) || combatEngaged(combatState(computer, *creature, use))) continue;
        if (job == HandResearch || job == HandTrain) {
            if (armyNeeds(computer, use, *creature) || heldForExpulsion(computer, *creature, use, expelWatch)) continue;
            // As the training moves see it: a researcher kept for the Library is not carried to the Combat Pit, nor, while the
            // training comes first, one that is to train to the Library.
            if (job == HandTrain && heldForResearch(computer, *creature, use, researchWatch)) continue;
            if (job == HandResearch && researcherReady(*creature, use) && hardTrainsFirst(computer, use) &&
                (!use.hard.researchersKept || !researcherKept(computer, *creature, use)))
                continue;
        }
        offer(*creature, job, x, y, fromX, fromY, use.hard.handWalk + (job == HandTrain ? 0 : dropStun(*creature) / handStunTicksPerTile));
    }
    for (unsigned i = 0; i < count && actionsLeft > reserve; ++i) {
        const HandMove &move = moves[i];
        const dk2::Vec3i from = model::position(*move.creature);
        const uint32_t before = model::stateId(*move.creature);
        const uint32_t goal = walkGoal(*move.creature);
        const int fromX = from.x >> 12, fromY = from.y >> 12;
        const bool dropped = makeHandMove(computer, use, move);
        if (!dropped) ++hand.refused;
        Hand::Sent *entry = handEntry(hand, *move.creature);
        for (auto &slot : hand.sent)
            if (!entry && !slot.tag) entry = &slot;
        if (entry) {
            *entry = {};
            entry->tag = model::tag(*move.creature);
            entry->type = uint8_t(move.creature->typeId);
            entry->job = move.job;
            entry->tick = now;
            entry->judged = !dropped;
            if (move.job == HandGold && dropped && rescueGround(computer, fromX, fromY)) {
                entry->mineX = uint16_t(fromX);
                entry->mineY = uint16_t(fromY);
            }
        }
        if (!dropped) continue;
        --actionsLeft;
        --wanted;
        ++hand.made[move.job];
        const int dx = move.x - fromX, dy = move.y - fromY;
        hand.tiles += unsigned(absolute(dx) > absolute(dy) ? absolute(dx) : absolute(dy));
        report(computer, use, "HARD_STRATEGY", "HAND_MOVED", true, uint32_t(move.job) << 16 | model::tag(*move.creature),
            "policy=hand job=%s creature=%u creature_type=%u level=%u state=%u goal=%u from_x=%d from_y=%d x=%d y=%d",
            handJobNames[move.job], unsigned(model::tag(*move.creature)), unsigned(move.creature->typeId),
            unsigned(model::level(*move.creature)), unsigned(before), unsigned(goal), fromX, fromY, move.x, move.y);
    }
    hand.waited += wanted;
    return actionsLeft;
}

// Created and maintained by GeroyAnekdotov.
// Copyright (c) 2026 GeroyAnekdotov.
// The memory and the records of the policy branches of gold economy stability, of the rooms the keeper cannot pay for
// and of the room construction priorities, and the second expiry of the tick's untag step; see economic_stability.h.
//
// What this module may do, and nothing else:
//   - read the keeper's task state, money, statistics and the world tick;
//   - remember, per keeper, the seams whose gold routes failed or whose marks stalled, the target of the current
//     gold route, the unfinished plot and the stall watch of the untag step; and answer the reconstructions' questions
//     about it;
//   - call the native gold untag 004FA7C0 through its dispatcher (recon::untagGold), repeatedly while it still removes a
//     task (the stall rule);
//   - write the records ECONOMY_CORRECTION, CONSTRUCTION_POLICY and ROOM_REQUEST_POLICY, and the
//     record TRAINING_POLICY of the Combat Pit preference of the training moves 004FF5C0;
//   - remember the objective route the expansion step started, where its cursor last moved and
//     the objectives that failed, answer the step's and the route dig's questions about them, and write the record
//     EXPANSION_OBJECTIVE;
//   - remember the stage room a Portal waits for and the last expulsion check, and write the records of
//     the staged Portals (EXPANSION_OBJECTIVE, CONSTRUCTION_POLICY), of the Heart-centred placement, the local
//     Treasuries and the Guard Room switch (CONSTRUCTION_POLICY, ROOM_REQUEST_POLICY) and of the creature expulsion
//     (CREATURE_POLICY).
// It never issues a dig, build, spell or creature action, never chooses a tile and never writes the keeper's state: the
// decisions are made inside the reconstructed native functions.

#include "economic_stability.h"
#include "ai_diagnostics.h"
#include "native_ai_model.h"

#include <array>
#include <cstdio>
#include <vector>
#include <dk2/CWorld.h>
#include <dk2/MyComputerPlayer.h>
#include <dk2/entities/CCreature.h>
#include <dk2/entities/CPlayer.h>
#include <dk2/entities/data/MyTerrainDataObj.h>
#include <dk2/entities/player/MyTaskStack.h>
#include <dk2_globals.h>

using namespace aao;

namespace {
    using Memory = recon::Memory;

    constexpr unsigned keeperSlots = 10;
    constexpr unsigned digTaskList = 2;   // the list both native gold triggers test and 004FA7C0 walks
    // Two sites are the same seam when they are this near: a seam's site is its mean tile, which moves a little as the
    // seam is mined.
    constexpr int sameSiteTiles = 2;
    // A price block of room planning counts as a need for gold for this many ticks (planning runs again within a few
    // ticks while the keeper waits in task phase 0).
    constexpr unsigned priceBlockWindow = 64;
    // A repeated record of the same kind and subject is written again only after this many ticks; the record then says
    // how many were not written.
    constexpr unsigned reportInterval = 600;
    // Marks that stalled this many times after routes to the same target make the seam a failed one.
    constexpr unsigned stallsToFail = 2;
    // The task stack holds 500 tasks: the release cannot need more calls of the native untag than that.
    constexpr unsigned untagCallLimit = 500;

    constexpr unsigned phaseOf(uint32_t flags) { return (flags >> 22) & 0xF; }

    const char *roomName(unsigned type) {
        static const char *const names[] = {"none", "treasury", "lair", "portal", "hatchery", "heart", "library",
            "training_room", "wooden_bridge", "guard_room", "workshop", "prison", "torture_chamber", "temple",
            "graveyard", "casino", "combat_pit", "stone_bridge"};
        return type < sizeof(names) / sizeof(names[0]) ? names[type] : "other";
    }

    struct Failed {
        bool used = false;
        uint16_t x = 0, y = 0;
        unsigned tick = 0;
        unsigned hold = 0; // remembered this long instead of the retry time (0: the retry time)
    };

    // An objective whose route failed, by its kind and target.
    struct FailedObjective {
        bool used = false;
        uint8_t kind = 0;
        uint16_t x = 0, y = 0;
        unsigned tick = 0;
        unsigned hold = 0; // as Failed::hold
    };

    // One limited record subject: a reason code and a key (a tile, a token).
    struct Report {
        bool used = false;
        unsigned reason = 0, key = 0, tick = 0, suppressed = 0;
    };

    struct Keeper {
        // The stall rule: the stall watch, the dig task count and the gold mined when either last changed.
        bool watching = false;
        unsigned watchTick = 0;
        unsigned tasks = 0;
        int mined = 0;
        // The stall rule: the last tick room planning could not pay for its room while dig tasks were pending.
        bool priceBlocked = false;
        unsigned priceBlockTick = 0;
        // Failed seams: the target of the last gold route and how often its marks stalled.
        bool hasTarget = false;
        uint16_t targetX = 0, targetY = 0;
        unsigned stalls = 0;
        std::array<Failed, 8> failed{};
        // Seam access: rejected tiles since the last record.
        unsigned rejected = 0;
        // The unfinished plot.
        Memory::Plot plot{};
        Memory::TreasuryShape treasuryShape{}; // the irregular plot of a local Treasury
        // The Combat Pit preference, per outcome (Memory::Training) since its last record.
        std::array<unsigned, 3> trainingAttempts{}, trainingDrops{};
        // Readiness checks and levels granted since the last DEVELOPMENT_CHECK record, and the
        // fighters passed over for training per reason (Memory::Participant) since its last record.
        unsigned developmentChecks = 0, levelsGranted = 0;
        // Ticks that ran the Imp creation for sparring alone since the last record.
        unsigned sparringTicks = 0;
        std::array<unsigned, 6> trainingHeld{};
        // Gold tiles the seam dig connected since the last record ([economy] connecting_earth_tiles).
        unsigned connected = 0;
        // The expansion step. The last check; the objective route last started and where its
        // cursor last moved; the failed objectives; what the keeper held at the last check.
        bool checked = false;
        unsigned checkTick = 0;
        Memory::AttackOrder attackOrder{};
        bool objectiveActive = false;
        uint8_t objectiveKind = 0;
        uint16_t objectiveX = 0, objectiveY = 0, cursorX = 0, cursorY = 0;
        unsigned objectiveTick = 0, cursorTick = 0;
        // Where a route that yielded the task slot stood and for how long, so that a route that cannot go
        // on there is given up after stall_ticks all the same, however often it was interrupted.
        uint16_t yieldX = 0, yieldY = 0;
        unsigned yieldTicks = 0;
        std::array<FailedObjective, 16> failedObjectives{};
        bool holdingsKnown = false;
        unsigned portals = 0, vaultTiles = 0, gemFaces = 0, specials = 0;
        // The hold the failure of this tick is remembered with (holdTarget).
        unsigned holdTicks = 0, holdTick = 0;
        // Staged Portals: the room an eligible Portal waits for (0: none), as last reported.
        uint8_t stageRoom = 0;
        bool stageWaited = false;
        // Creature expulsion: the last check, and the creatures expelled this match.
        bool expelChecked = false;
        unsigned expelTick = 0, expelled = 0;
        // The planned path of the running route and the door breach it waits at.
        Memory::RouteState route{};
        // The development turn, the plots and walls that could not be worked, the started readiness.
        Memory::Development development{};
        // The watch of a lost Call to Arms removal.
        Memory::CallToArmsWatch callWatch{};
        // The attack route handed to the route dig, the failed attack routes in a row per
        // attacked player number, and the last readiness verdict reported.
        Memory::AttackRoute attackRoute{};
        std::array<unsigned, 16> attackFailures{};
        bool readinessKnown = false, readinessVerdict = false;
        // The cover of infinite gold sites, and the observation last reported.
        Memory::InfiniteGoldCover cover{};
        unsigned coverPositions = 0, coverTiles = 0, coverSites = 0;
        // [rooms.captured]: the ownership memory (its tile words live in capturedTiles) and the tiles
        // sold this match.
        Memory::CapturedRooms captured{};
        unsigned capturedSold = 0;
        // [attack.army]: the army of the running attack.
        Memory::ArmyOperation army{};
        // [creatures.rescue]: the Imps dropped beside unconscious creatures.
        Memory::Rescue rescue{};
        // [defence] blocking_response_to_threat_fix: the creatures the attack response passes over.
        Memory::BlockedResponders blockedResponders{};
        Memory::PrisonerHeals prisonerHeals{};
        std::array<Report, 48> reports{};
    };

    std::array<Keeper, keeperSlots> keepers{};
    // [rooms.captured]: the tile words of each keeper's ownership memory, outside Keeper so that a reset
    // builds no large temporary; cleared with the keepers.
    std::array<std::vector<uint16_t>, keeperSlots> capturedTiles{};

    Keeper *keeperOf(const dk2::MyComputerPlayer &computer) {
        if (!computer.world || !computer.cplayer || !computer.cplayer->taskStack) return nullptr;
        const unsigned number = unsigned(computer.cplayer->playerNumber);
        return number < keeperSlots ? &keepers[number] : nullptr;
    }

    unsigned tickOf(const dk2::MyComputerPlayer &computer) { return computer.world->getGameTick(); }

    bool sameSite(unsigned ax, unsigned ay, unsigned bx, unsigned by) {
        const int dx = int(ax) - int(bx), dy = int(ay) - int(by);
        return dx >= -sameSiteTiles && dx <= sameSiteTiles && dy >= -sameSiteTiles && dy <= sameSiteTiles;
    }

    void expire(Keeper &keeper, unsigned tick, int retryTicks) {
        for (auto &entry : keeper.failed)
            if (entry.used && (tick < entry.tick || tick - entry.tick >= (entry.hold ? entry.hold : unsigned(retryTicks))))
                entry = {};
    }

    // The hold a failure reported in this tick is remembered with (0: the retry time).
    unsigned holdOf(const Keeper &keeper, unsigned tick) { return keeper.holdTick == tick ? keeper.holdTicks : 0; }

    // Remembers a seam as failed. Returns true when it was not remembered before.
    bool markFailed(Keeper &keeper, unsigned x, unsigned y, unsigned tick, unsigned hold = 0) {
        Failed *slot = nullptr;
        for (auto &entry : keeper.failed) {
            if (entry.used && sameSite(entry.x, entry.y, x, y)) {
                entry.tick = tick;
                entry.hold = hold;
                return false;
            }
            // A free entry, else the oldest one.
            if (!slot || (slot->used && (!entry.used || entry.tick < slot->tick))) slot = &entry;
        }
        slot->used = true;
        slot->x = uint16_t(x);
        slot->y = uint16_t(y);
        slot->tick = tick;
        slot->hold = hold;
        return true;
    }

    unsigned failedCount(const Keeper &keeper) {
        unsigned count = 0;
        for (const auto &entry : keeper.failed) count += entry.used;
        return count;
    }

    // True when a record of this reason and key is due: the first time, or reportInterval after the last one written.
    // `suppressed` receives how many were not written since.
    bool reportDue(Keeper &keeper, unsigned reason, unsigned key, unsigned tick, unsigned &suppressed) {
        Report *slot = nullptr;
        for (auto &entry : keeper.reports) {
            if (entry.used && entry.reason == reason && entry.key == key) {
                if (tick >= entry.tick && tick - entry.tick < reportInterval) {
                    ++entry.suppressed;
                    return false;
                }
                suppressed = entry.suppressed;
                entry.tick = tick;
                entry.suppressed = 0;
                return true;
            }
            if (!slot || (slot->used && (!entry.used || entry.tick < slot->tick))) slot = &entry;
        }
        *slot = {true, reason, key, tick, 0};
        suppressed = 0;
        return true;
    }

    enum ReasonCode : unsigned {
        RouteFailed = 1, OpenArrival, PassedOver, SeamRejected, StallRelease, PlotStopped, PlotResumed, PlotWaiting,
        ShareAdmitted, RequestNotPermitted, RequestWaits, UntagSkipped,
        TrainingPit, TrainingRoomWounded, TrainingRoomPitFull, // in the order of Memory::Training
        SeamConnected, ObjectiveIneligible, // ObjectiveIneligible + Memory::Ineligible (eight codes)
        PortalWaits = ObjectiveIneligible + 8, GuardRoomRequest, PlacementNoSite, PlacementExpansion, TreasuryWaits,
        TreasuryNoGround, GuardedPortalWaits, GuardedPortalReady,
        DoorWaitsForClaim, DoorWaitsForFighters, DoorWaitsForMilitary, DoorDamaged,
        // TrainingHeld + Memory::Participant (four codes)
        DevelopmentCheck, TrainingHeld,
        ExpelWaits = TrainingHeld + 6, // + Memory::ExpelWait (three codes)
        MiningSuspended = ExpelWaits + 3,
        SparringNoFight,
        CallRemovalRepeated,
        AttackReadiness,
        CoverGemHeld, CoverKept, RangedPositions,
        DeviceApproached,
        NextReason,
    };

    const char *creatureTypeName(unsigned type) {
        static const char *const names[] = {"none", "imp", "prince_felix", "bile_demon", "mistress", "warlock",
            "dark_elf", "goblin", "vampire", "skeleton", "troll", "salamander", "firefly"};
        if (type < sizeof(names) / sizeof(names[0])) return names[type];
        // The elite variants (32 to 44) and the Maiden Of The Nest (45), as [creatures.expel] names them.
        static const char *const later[] = {"elite_firefly", "elite_goblin", "elite_warlock", "elite_troll",
            "elite_dark_elf", "elite_skeleton", "elite_mistress", "elite_salamander", "elite_rogue", "elite_bile_demon",
            "elite_vampire", "elite_black_knight", "elite_dark_angel", "maiden_of_the_nest"};
        if (type >= 32 && type - 32 < sizeof(later) / sizeof(later[0])) return later[type - 32];
        return type == 22 ? "black_knight" : type == 23 ? "dark_angel" : type == 24 ? "rogue" : "other";
    }

    // Room names joined by '+', for a mask of room types.
    void roomMaskText(uint32_t rooms, char *out, size_t size) {
        size_t length = 0;
        out[0] = 0;
        for (unsigned type = 1; type < 32; ++type) {
            if (!((rooms >> type) & 1)) continue;
            const int written = std::snprintf(out + length, size - length, "%s%s", length ? "+" : "", roomName(type));
            if (written <= 0 || size_t(written) >= size - length) break;
            length += size_t(written);
        }
        if (!length) std::snprintf(out, size, "none");
    }

    const char *objectiveName(unsigned kind) {
        static const char *const names[] = {"none", "portal", "infinite_gold", "finite_gold", "mana_vault",
            "neutral_creature", "magic_item", "reconnect"};
        return kind < sizeof(names) / sizeof(names[0]) ? names[kind] : "other";
    }

    // A device's kind (Memory::DeviceKind).
    const char *deviceKindName(unsigned kind) {
        static const char *const names[] = {"trap", "magic_door", "fear_trap", "alarm"};
        return kind < sizeof(names) / sizeof(names[0]) ? names[kind] : "other";
    }

    const char *ineligibleName(Memory::Ineligible why) {
        switch (why) {
            case Memory::Ineligible::OutOfRange: return "OUT_OF_RANGE";
            case Memory::Ineligible::BridgeNotResearched: return "BRIDGE_NOT_RESEARCHED";
            case Memory::Ineligible::BridgesProhibited: return "BRIDGES_PROHIBITED";
            case Memory::Ineligible::EnemyLand: return "ENEMY_LAND";
            case Memory::Ineligible::RetryPending: return "RETRY_PENDING";
            case Memory::Ineligible::GuardedNotReady: return "GUARDED_NOT_READY";
            case Memory::Ineligible::NoRoute: return "NO_ROUTE";
            case Memory::Ineligible::NoSafeSide: return "NO_SAFE_SIDE";
        }
        return "UNKNOWN";
    }

    // [rooms.captured].
    const char *capturedVerdictName(recon::CapturedVerdict verdict) {
        switch (verdict) {
            case recon::CapturedVerdict::Sell: return "SELL";
            case recon::CapturedVerdict::KeptRecaptured: return "KEPT_RECAPTURED";
            case recon::CapturedVerdict::KeptUnsellable: return "KEPT_UNSELLABLE";
            case recon::CapturedVerdict::KeptUnbuildable: return "KEPT_UNBUILDABLE";
            case recon::CapturedVerdict::KeptBridge: return "KEPT_BRIDGE";
            case recon::CapturedVerdict::KeptConfiguration: return "KEPT_CONFIGURATION";
            case recon::CapturedVerdict::SaleRefused: return "SALE_REFUSED";
            case recon::CapturedVerdict::KeptInfiniteGold: return "KEPT_INFINITE_GOLD";
        }
        return "UNKNOWN";
    }

    const char *capturedFromName(recon::CapturedFrom from) {
        switch (from) {
            case recon::CapturedFrom::Neutral: return "neutral";
            case recon::CapturedFrom::Enemy: return "enemy";
            case recon::CapturedFrom::Own: return "own";
            case recon::CapturedFrom::None: break;
        }
        return "none";
    }

    const char *routeEndName(Memory::RouteEnd end) {
        switch (end) {
            case Memory::RouteEnd::OpenLine: return "OPEN_LINE";
            case Memory::RouteEnd::WalkGaveUp: return "WALK_GAVE_UP";
            case Memory::RouteEnd::WaterWithoutBridge: return "WATER_WITHOUT_BRIDGE";
            case Memory::RouteEnd::LavaWithoutBridge: return "LAVA_WITHOUT_BRIDGE";
            case Memory::RouteEnd::EnemyLand: return "ENEMY_LAND";
            case Memory::RouteEnd::Stalled: return "STALLED";
            case Memory::RouteEnd::TargetTaken: return "TARGET_TAKEN";
            case Memory::RouteEnd::NoRoute: return "NO_ROUTE";
            case Memory::RouteEnd::DoorBreachFailed: return "DOOR_BREACH_FAILED";
            case Memory::RouteEnd::DoorBreachTimedOut: return "DOOR_BREACH_TIMED_OUT";
            case Memory::RouteEnd::Guarded: return "GUARDED";
            case Memory::RouteEnd::Retreated: return "RETREATED";
            case Memory::RouteEnd::Yielded: return "YIELDED";
        }
        return "UNKNOWN";
    }

    class KeeperMemory final : public Memory {
    public:
        economy::Settings settings;

        bool goldSiteFailed(dk2::MyComputerPlayer &computer, unsigned x, unsigned y) override {
            Keeper *const keeper = keeperOf(computer);
            if (!keeper || settings.failedDepositRetryTicks <= 0) return false;
            expire(*keeper, tickOf(computer), settings.failedDepositRetryTicks);
            for (const auto &entry : keeper->failed)
                if (entry.used && sameSite(entry.x, entry.y, x, y)) return true;
            return false;
        }

        void goldRouteEnded(dk2::MyComputerPlayer &computer, RouteEnd end) override {
            Keeper *const keeper = keeperOf(computer);
            if (!keeper) return;
            const unsigned tick = tickOf(computer);
            const unsigned targetX = computer.digRoomAtX, targetY = computer.digRoomAtY;
            const bool arrival = end == RouteEnd::OpenLine;
            // A failure is remembered unless the obstacle is the enemy, nor when the route only gave the task slot to
            // room planning.
            if (end == RouteEnd::Yielded) return;
            const bool remember = !arrival && end != RouteEnd::EnemyLand && settings.failedDepositRetryTicks > 0;
            const bool remembered = remember && markFailed(*keeper, targetX, targetY, tick, holdOf(*keeper, tick));
            unsigned suppressed = 0;
            if (!remembered && !reportDue(*keeper, arrival ? OpenArrival : RouteFailed, targetY << 16 | targetX, tick,
                    suppressed)) return;
            char fields[420];
            std::snprintf(fields, sizeof(fields),
                "reason=%s policy=failed_gold_route_handling native_function=004FDC50 route_end=%s target_x=%u "
                "target_y=%u cursor_x=%u cursor_y=%u seam_dig=%s remembered=%u failed_deposits=%u retry_ticks=%d "
                "hold_ticks=%u money=%d repeats=%u",
                arrival ? "GOLD_ROUTE_OPEN_ARRIVAL" : end == RouteEnd::Guarded ? "GOLD_ROUTE_GUARDED" : "GOLD_ROUTE_FAILED",
                routeEndName(end), targetX, targetY,
                unsigned(computer.digRoomAtCurrentX), unsigned(computer.digRoomAtCurrentY),
                arrival ? "at_target" : "skipped", unsigned(remember), failedCount(*keeper),
                settings.failedDepositRetryTicks, remember ? holdOf(*keeper, tick) : 0, int(computer.cplayer->money),
                suppressed);
            emitPolicyBranch("ECONOMY_CORRECTION", computer, fields);
        }

        void goldTargetTaken(dk2::MyComputerPlayer &computer, unsigned x, unsigned y, bool passedOver,
                             char reader) override {
            Keeper *const keeper = keeperOf(computer);
            if (!keeper) return;
            if (!keeper->hasTarget || !sameSite(keeper->targetX, keeper->targetY, x, y)) keeper->stalls = 0;
            keeper->hasTarget = true;
            keeper->targetX = uint16_t(x);
            keeper->targetY = uint16_t(y);
            if (!passedOver) return;
            unsigned suppressed = 0;
            if (!reportDue(*keeper, PassedOver, y << 16 | x, tickOf(computer), suppressed)) return;
            char fields[320];
            std::snprintf(fields, sizeof(fields),
                "reason=GOLD_SITE_PASSED_OVER policy=failed_deposit_retry_ticks native_function=%s target_x=%u "
                "target_y=%u failed_deposits=%u retry_ticks=%d repeats=%u",
                reader == 'P' ? "004FC690" : "004FD590", x, y, failedCount(*keeper), settings.failedDepositRetryTicks,
                suppressed);
            emitPolicyBranch("ECONOMY_CORRECTION", computer, fields);
        }

        void seamTileRejected(dk2::MyComputerPlayer &computer, unsigned x, unsigned y) override {
            Keeper *const keeper = keeperOf(computer);
            if (!keeper) return;
            ++keeper->rejected;
            unsigned suppressed = 0;
            const unsigned target = unsigned(computer.digRoomAtY) << 16 | computer.digRoomAtX;
            if (!reportDue(*keeper, SeamRejected, target, tickOf(computer), suppressed)) return;
            char fields[320];
            std::snprintf(fields, sizeof(fields),
                "reason=GOLD_SEAM_ACCESS_REJECTED policy=gold_seam_access_check native_function=004FD750 tile_x=%u "
                "tile_y=%u target_x=%u target_y=%u rejected_tiles=%u",
                x, y, unsigned(computer.digRoomAtX), unsigned(computer.digRoomAtY), keeper->rejected);
            keeper->rejected = 0;
            emitPolicyBranch("ECONOMY_CORRECTION", computer, fields);
        }

        void roomPriceBlocked(dk2::MyComputerPlayer &computer) override {
            Keeper *const keeper = keeperOf(computer);
            if (!keeper) return;
            keeper->priceBlocked = true;
            keeper->priceBlockTick = tickOf(computer);
        }

        Plot &plot(dk2::MyComputerPlayer &computer) override {
            static Plot none; // a keeper without a slot (never the configured keeper): a plot that is never held
            Keeper *const keeper = keeperOf(computer);
            if (!keeper) {
                none = {};
                return none;
            }
            return keeper->plot;
        }

        void plotEvent(dk2::MyComputerPlayer &computer, PlotEvent event, const Plot &plot, uint32_t price) override {
            Keeper *const keeper = keeperOf(computer);
            if (!keeper) return;
            const unsigned reason = event == PlotEvent::Stopped ? PlotStopped
                : event == PlotEvent::Resumed ? PlotResumed : PlotWaiting;
            unsigned suppressed = 0;
            // Stops and resumptions are rare and always written; the wait is written once per interval.
            if (event == PlotEvent::Waiting &&
                !reportDue(*keeper, reason, plot.token, tickOf(computer), suppressed)) return;
            const char *const name = event == PlotEvent::Stopped ? "PLOT_STOPPED_UNPAID_TILE"
                : event == PlotEvent::Resumed ? "PLOT_RESUMED" : "PLOT_WAITING_FOR_GOLD";
            char fields[360];
            std::snprintf(fields, sizeof(fields),
                "reason=%s policy=free_room_tiles native_function=%s room=%s token=%u tile_price=%u money=%d "
                "plot_x=%u plot_y=%u cursor_x=%u cursor_y=%u repeats=%u",
                name, event == PlotEvent::Stopped ? "004FD2B0" : "004FC690", roomName(plot.token & 0x7F),
                unsigned(plot.token), price, int(computer.cplayer->money), unsigned(plot.startX),
                unsigned(plot.startY), unsigned(plot.cursorX), unsigned(plot.cursorY), suppressed);
            emitPolicyBranch("CONSTRUCTION_POLICY", computer, fields);
        }

        void initialShareAdmitted(dk2::MyComputerPlayer &computer, uint32_t fullPrice, uint32_t initialPrice,
                                  unsigned tiles) override {
            Keeper *const keeper = keeperOf(computer);
            if (!keeper) return;
            unsigned suppressed = 0;
            if (!reportDue(*keeper, ShareAdmitted, computer.currentRoomToBuild, tickOf(computer), suppressed)) return;
            char fields[320];
            std::snprintf(fields, sizeof(fields),
                "reason=INITIAL_SHARE_ADMITTED policy=initial_tiles_percent native_function=004FC690 room=%s token=%u "
                "area=%u initial_tiles=%u full_price=%u initial_price=%u money=%d repeats=%u",
                roomName(computer.currentRoomToBuild & 0x7F), unsigned(computer.currentRoomToBuild),
                unsigned(computer.defaultRoomSize), tiles, fullPrice, initialPrice, int(computer.cplayer->money),
                suppressed);
            emitPolicyBranch("CONSTRUCTION_POLICY", computer, fields);
        }

        void roomRequest(dk2::MyComputerPlayer &computer, unsigned message, unsigned token, Request what) override {
            Keeper *const keeper = keeperOf(computer);
            if (!keeper) return;
            const unsigned reason = what == Request::NotPermitted ? RequestNotPermitted
                : what == Request::WaitsForBasicRooms ? RequestWaits
                : what == Request::GuardRoomDisabled ? GuardRoomRequest : UntagSkipped;
            unsigned suppressed = 0;
            if (!reportDue(*keeper, reason, message << 8 | (token & 0xFF), tickOf(computer), suppressed)) return;
            const char *const name = what == Request::NotPermitted ? "REQUEST_NOT_PERMITTED"
                : what == Request::WaitsForBasicRooms ? "REQUEST_WAITS_FOR_BASIC_ROOMS"
                : what == Request::GuardRoomDisabled ? "GUARD_ROOM_DISABLED" : "GOLD_UNTAG_SKIPPED";
            const char *const policy = what == Request::UntagSkipped ? "capacity_request_gold_untag"
                : what == Request::GuardRoomDisabled ? "guard_room"
                : message == 41 ? "allowed_creature_requests" : "allowed_expansion_requests";
            char fields[300];
            // Message 0 is room planning 004FC690, which let a pending Guard Room token lapse.
            std::snprintf(fields, sizeof(fields),
                "reason=%s policy=%s native_function=%s message=%u room=%s token=%u repeats=%u",
                name, what == Request::WaitsForBasicRooms ? "basic_rooms" : policy, message ? "004FA400" : "004FC690",
                message, roomName(token & 0x7F), token & 0xFF, suppressed);
            emitPolicyBranch("ROOM_REQUEST_POLICY", computer, fields);
        }

        // One record per outcome and interval, with the attempts and drops since the last one.
        void trainingChoice(dk2::MyComputerPlayer &computer, uint16_t creature, Training where, bool dropped) override {
            Keeper *const keeper = keeperOf(computer);
            if (!keeper) return;
            const unsigned index = unsigned(where);
            if (index >= keeper->trainingAttempts.size()) return;
            ++keeper->trainingAttempts[index];
            keeper->trainingDrops[index] += dropped;
            unsigned suppressed = 0;
            if (!reportDue(*keeper, TrainingPit + index, 0, tickOf(computer), suppressed)) return;
            static const char *const names[] = {"COMBAT_PIT_PREFERRED", "TRAINING_ROOM_WOUNDED", "TRAINING_ROOM_PIT_FULL"};
            char fields[320];
            std::snprintf(fields, sizeof(fields),
                "reason=%s policy=combat_pit_first native_function=004FF5C0 room=%s creature=%u dropped=%u "
                "attempts=%u drops=%u repeats=%u",
                names[index], where == Training::CombatPit ? "combat_pit" : "training_room", unsigned(creature),
                unsigned(dropped), keeper->trainingAttempts[index], keeper->trainingDrops[index], suppressed);
            keeper->trainingAttempts[index] = 0;
            keeper->trainingDrops[index] = 0;
            emitPolicyBranch("TRAINING_POLICY", computer, fields);
        }

        // One record per interval, with the checks and the levels granted since the last one.
        void developmentCheck(dk2::MyComputerPlayer &computer, unsigned attackLevel, unsigned trainingLevel,
                              unsigned grantLevel, unsigned fighters, unsigned belowTraining, unsigned belowGrant,
                              unsigned granted, bool trainingWanted) override {
            Keeper *const keeper = keeperOf(computer);
            if (!keeper) return;
            ++keeper->developmentChecks;
            keeper->levelsGranted += granted;
            unsigned suppressed = 0;
            if (!reportDue(*keeper, DevelopmentCheck, 0, tickOf(computer), suppressed)) return;
            char fields[400];
            std::snprintf(fields, sizeof(fields),
                "reason=DEVELOPMENT_CHECK policy=train_to_level native_function=004FAB10 attack_level=%u "
                "training_level=%u grant_level=%u minimum_creatures=%u fighters=%u below_training=%u below_grant=%u "
                "training_wanted=%u checks=%u levels_granted=%u repeats=%u",
                attackLevel, trainingLevel, grantLevel, unsigned(computer.iAMinimumCreatures), fighters, belowTraining,
                belowGrant, unsigned(trainingWanted), keeper->developmentChecks, keeper->levelsGranted, suppressed);
            keeper->developmentChecks = 0;
            keeper->levelsGranted = 0;
            emitPolicyBranch("TRAINING_POLICY", computer, fields);
        }

        // One record per reason and interval, with the fighters passed over since the last one.
        void trainingHeld(dk2::MyComputerPlayer &computer, uint16_t creature, Participant why) override {
            Keeper *const keeper = keeperOf(computer);
            const unsigned index = unsigned(why);
            if (!keeper || index == 0 || index >= keeper->trainingHeld.size()) return;
            ++keeper->trainingHeld[index];
            unsigned suppressed = 0;
            if (!reportDue(*keeper, TrainingHeld + index, 0, tickOf(computer), suppressed)) return;
            static const char *const names[] = {"", "TRAINING_HELD_DOOR_BREACH", "TRAINING_HELD_BATTLE",
                "TRAINING_HELD_CALL_TO_ARMS", "TRAINING_HELD_EXPEL_PENDING", "TRAINING_HELD_ARMY"};
            char fields[260];
            std::snprintf(fields, sizeof(fields),
                "reason=%s policy=train_to_level native_function=004FF5C0 creature=%u call_to_arms_tag=%u held=%u "
                "repeats=%u", names[index], unsigned(creature),
                // The tag names a standing call only while bit 0x4 of +0x76 is set.
                aao::model::callToArmsStands(*computer.cplayer) ? unsigned(computer.cplayer->callToArmsTag) : 0u,
                keeper->trainingHeld[index], suppressed);
            keeper->trainingHeld[index] = 0;
            emitPolicyBranch("TRAINING_POLICY", computer, fields);
        }

        Memory::ArmyOperation &armyOperation(dk2::MyComputerPlayer &computer) override {
            if (Keeper *const keeper = keeperOf(computer)) return keeper->army;
            static Memory::ArmyOperation none;
            none = {};
            return none;
        }

        Memory::Rescue &rescueState(dk2::MyComputerPlayer &computer) override {
            if (Keeper *const keeper = keeperOf(computer)) return keeper->rescue;
            static Memory::Rescue none;
            none = {};
            return none;
        }

        Memory::PrisonerHeals &prisonerHeals(dk2::MyComputerPlayer &computer) override {
            if (Keeper *const keeper = keeperOf(computer)) return keeper->prisonerHeals;
            static Memory::PrisonerHeals none;
            none = {};
            return none;
        }

        Memory::BlockedResponders &blockedResponders(dk2::MyComputerPlayer &computer) override {
            if (Keeper *const keeper = keeperOf(computer)) return keeper->blockedResponders;
            static Memory::BlockedResponders none;
            none = {};
            return none;
        }

        // The records the branches write themselves. A limited one is keyed by its reason code (hashed,
        // above the codes of the other records) and the caller's key.
        void event(dk2::MyComputerPlayer &computer, const char *record, const char *reason, const char *fields,
                   bool limited, unsigned key) override {
            Keeper *const keeper = keeperOf(computer);
            if (!keeper) return;
            unsigned suppressed = 0;
            if (limited) {
                unsigned code = 2166136261u;
                for (const char *c = reason; *c; ++c) code = (code ^ uint8_t(*c)) * 16777619u;
                if (!reportDue(*keeper, code | 0x80000000u, key, tickOf(computer), suppressed)) return;
            }
            char text[800];
            if (limited) std::snprintf(text, sizeof(text), "reason=%s %s repeats=%u", reason, fields, suppressed);
            else std::snprintf(text, sizeof(text), "reason=%s %s", reason, fields);
            emitPolicyBranch(record, computer, text);
        }

        void seamTileConnected(dk2::MyComputerPlayer &computer, unsigned x, unsigned y, unsigned earthTiles) override {
            Keeper *const keeper = keeperOf(computer);
            if (!keeper) return;
            ++keeper->connected;
            unsigned suppressed = 0;
            const unsigned target = unsigned(computer.digRoomAtY) << 16 | computer.digRoomAtX;
            if (!reportDue(*keeper, SeamConnected, target, tickOf(computer), suppressed)) return;
            char fields[320];
            std::snprintf(fields, sizeof(fields),
                "reason=GOLD_TILE_CONNECTED policy=connecting_earth_tiles native_function=004FD750 tile_x=%u tile_y=%u "
                "earth_tiles=%u target_x=%u target_y=%u connected_tiles=%u",
                x, y, earthTiles, unsigned(computer.digRoomAtX), unsigned(computer.digRoomAtY), keeper->connected);
            keeper->connected = 0;
            emitPolicyBranch("ECONOMY_CORRECTION", computer, fields);
        }

        // The expansion step. A route the step started is over when the task slot is free again at the next check,
        // whether or not the route dig reported its end (the task timeout of the tick, MCPF_TimesOut, resets a task
        // without one).
        bool expansionDue(dk2::MyComputerPlayer &computer, unsigned interval) override {
            Keeper *const keeper = keeperOf(computer);
            if (!keeper) return false;
            const unsigned tick = tickOf(computer);
            if (keeper->checked && tick >= keeper->checkTick && tick - keeper->checkTick < interval) return false;
            keeper->checked = true;
            keeper->checkTick = tick;
            if (keeper->objectiveActive) {
                keeper->objectiveActive = false;
                objectiveRecord(computer, *keeper, "ROUTE_ENDED", "route_end=TASK_RESET remembered=0");
            }
            return true;
        }

        AttackOrder &attackOrder(dk2::MyComputerPlayer &computer) override {
            static AttackOrder none;
            Keeper *const keeper = keeperOf(computer);
            if (!keeper) {
                none = {};
                return none;
            }
            return keeper->attackOrder;
        }

        bool objectiveFailed(dk2::MyComputerPlayer &computer, Objective kind, unsigned x, unsigned y,
                             unsigned retryTicks) override {
            Keeper *const keeper = keeperOf(computer);
            if (!keeper) return false;
            const unsigned tick = tickOf(computer);
            for (auto &entry : keeper->failedObjectives) {
                if (!entry.used) continue;
                if (tick < entry.tick || tick - entry.tick >= (entry.hold ? entry.hold : retryTicks)) {
                    entry = {};
                    continue;
                }
                if (entry.kind == uint8_t(kind) && sameSite(entry.x, entry.y, x, y)) return true;
            }
            return false;
        }

        void objectiveIneligible(dk2::MyComputerPlayer &computer, Objective kind, unsigned x, unsigned y,
                                 Ineligible why) override {
            Keeper *const keeper = keeperOf(computer);
            if (!keeper) return;
            unsigned suppressed = 0;
            const unsigned key = unsigned(kind) << 28 | (y & 0x3FFF) << 14 | (x & 0x3FFF);
            if (!reportDue(*keeper, ObjectiveIneligible + unsigned(why), key, tickOf(computer), suppressed)) return;
            char fields[320];
            std::snprintf(fields, sizeof(fields),
                "reason=INELIGIBLE policy=objectives objective=%s target_x=%u target_y=%u why=%s repeats=%u",
                objectiveName(unsigned(kind)), x, y, ineligibleName(why), suppressed);
            emitPolicyBranch("EXPANSION_OBJECTIVE", computer, fields);
        }

        void objectiveStarted(dk2::MyComputerPlayer &computer, Objective kind, unsigned x, unsigned y,
                              unsigned distance) override {
            Keeper *const keeper = keeperOf(computer);
            if (!keeper) return;
            const unsigned tick = tickOf(computer);
            keeper->objectiveActive = true;
            keeper->objectiveKind = uint8_t(kind);
            keeper->objectiveX = uint16_t(x);
            keeper->objectiveY = uint16_t(y);
            keeper->objectiveTick = tick;
            keeper->cursorX = computer.digRoomAtCurrentX;
            keeper->cursorY = computer.digRoomAtCurrentY;
            keeper->cursorTick = tick;
            char fields[120];
            std::snprintf(fields, sizeof(fields), "distance=%u money=%d", distance, int(computer.cplayer->money));
            objectiveRecord(computer, *keeper, "SELECTED", fields);
        }

        bool objectiveRoute(dk2::MyComputerPlayer &computer) override {
            const Keeper *const keeper = keeperOf(computer);
            return keeper && keeper->objectiveActive && phaseOf(computer.flags) == 7 &&
                computer.digRoomAtX == keeper->objectiveX && computer.digRoomAtY == keeper->objectiveY;
        }

        Objective objectiveKind(dk2::MyComputerPlayer &computer) override {
            const Keeper *const keeper = keeperOf(computer);
            return keeper ? Objective(keeper->objectiveKind) : Objective(0);
        }

        void objectiveMoved(dk2::MyComputerPlayer &computer, unsigned x, unsigned y) override {
            Keeper *const keeper = keeperOf(computer);
            if (!keeper || !keeper->objectiveActive) return;
            keeper->objectiveX = uint16_t(x);
            keeper->objectiveY = uint16_t(y);
        }

        bool objectiveStalled(dk2::MyComputerPlayer &computer, unsigned stallTicks) override {
            Keeper *const keeper = keeperOf(computer);
            if (!keeper || !keeper->objectiveActive) return false;
            const unsigned tick = tickOf(computer);
            if (computer.digRoomAtCurrentX != keeper->cursorX || computer.digRoomAtCurrentY != keeper->cursorY ||
                tick < keeper->cursorTick) {
                keeper->cursorX = computer.digRoomAtCurrentX;
                keeper->cursorY = computer.digRoomAtCurrentY;
                keeper->cursorTick = tick;
                if (keeper->yieldTicks && keeper->cursorX == keeper->yieldX && keeper->cursorY == keeper->yieldY) {
                    keeper->cursorTick = tick - std::min(keeper->yieldTicks, tick);
                    keeper->yieldTicks = 0;
                }
                return false;
            }
            return tick - keeper->cursorTick >= stallTicks;
        }

        void objectiveRouteEnded(dk2::MyComputerPlayer &computer, RouteEnd end) override {
            Keeper *const keeper = keeperOf(computer);
            if (!keeper || !keeper->objectiveActive) return;
            keeper->objectiveActive = false;
            // A failure is remembered unless the obstacle is the enemy (as for gold routes).
            // A Portal that is no longer neutral is no failure of the route and is not remembered (it is
            // no candidate while a keeper owns it); the next check of the step is due at once, so that another
            // objective is chosen without waiting for the interval.
            const bool taken = end == RouteEnd::TargetTaken;
            if (taken) keeper->checked = false;
            if (end == RouteEnd::Yielded) {
                const unsigned tick = tickOf(computer);
                const bool still = keeper->cursorX == computer.digRoomAtCurrentX &&
                    keeper->cursorY == computer.digRoomAtCurrentY && tick >= keeper->cursorTick;
                keeper->yieldX = computer.digRoomAtCurrentX;
                keeper->yieldY = computer.digRoomAtCurrentY;
                keeper->yieldTicks = still ? tick - keeper->cursorTick : 0;
            }
            // A neutral creature and a magic item are not the keeper's when the route arrives (the
            // Imps that follow the route convert the creature and claim the item's tile), so the target is remembered
            // on arrival as well and is not chosen again before the retry time.
            // A route that restored access (Reconnect) arrived when it reached its room.
            const bool arrived = end == RouteEnd::OpenLine &&
                (keeper->objectiveKind < uint8_t(Objective::NeutralCreature) ||
                 keeper->objectiveKind == uint8_t(Objective::Reconnect));
            const bool remember = !arrived && end != RouteEnd::EnemyLand && !taken && end != RouteEnd::Yielded;
            const unsigned hold = remember ? holdOf(*keeper, tickOf(computer)) : 0;
            if (remember) {
                FailedObjective *slot = nullptr;
                for (auto &entry : keeper->failedObjectives)
                    if (!slot || (slot->used && (!entry.used || entry.tick < slot->tick))) slot = &entry;
                *slot = {true, keeper->objectiveKind, keeper->objectiveX, keeper->objectiveY, tickOf(computer), hold};
            }
            char fields[200];
            std::snprintf(fields, sizeof(fields),
                "route_end=%s remembered=%u hold_ticks=%u cursor_x=%u cursor_y=%u route_ticks=%u",
                routeEndName(end), unsigned(remember), hold, unsigned(computer.digRoomAtCurrentX),
                unsigned(computer.digRoomAtCurrentY), tickOf(computer) - keeper->objectiveTick);
            objectiveRecord(computer, *keeper,
                end == RouteEnd::Stalled ? "STALLED" : taken ? "TARGET_TAKEN" : "ROUTE_ENDED", fields);
        }

        // Staged Portals. The room is remembered only while an eligible Portal waits for it: without a
        // Portal to take, the room selection keeps its configured order.
        void portalStage(dk2::MyComputerPlayer &computer, unsigned ownedPortals, unsigned waitsFor,
                         bool portalThere) override {
            Keeper *const keeper = keeperOf(computer);
            if (!keeper) return;
            const bool waits = waitsFor != 0 && portalThere;
            keeper->stageRoom = waits ? uint8_t(waitsFor) : 0;
            const unsigned tick = tickOf(computer);
            if (waits) {
                keeper->stageWaited = true;
                unsigned suppressed = 0;
                if (!reportDue(*keeper, PortalWaits, ownedPortals << 8 | waitsFor, tick, suppressed)) return;
                char fields[260];
                std::snprintf(fields, sizeof(fields),
                    "reason=PORTAL_WAITS_FOR_ROOM policy=staged_portals objective=portal owned_portals=%u stage=owned_%u "
                    "room=%s repeats=%u",
                    ownedPortals, ownedPortals >= 3 ? 3u : ownedPortals, roomName(waitsFor), suppressed);
                emitPolicyBranch("EXPANSION_OBJECTIVE", computer, fields);
            } else if (keeper->stageWaited && waitsFor == 0) {
                keeper->stageWaited = false;
                char fields[200];
                std::snprintf(fields, sizeof(fields),
                    "reason=PORTAL_STAGE_MET policy=staged_portals objective=portal owned_portals=%u stage=owned_%u "
                    "portal_there=%u",
                    ownedPortals, ownedPortals >= 3 ? 3u : ownedPortals, unsigned(portalThere));
                emitPolicyBranch("EXPANSION_OBJECTIVE", computer, fields);
            }
        }

        unsigned portalStageRoom(dk2::MyComputerPlayer &computer) override {
            const Keeper *const keeper = keeperOf(computer);
            return keeper ? keeper->stageRoom : 0;
        }

        void stageRoomScheduled(dk2::MyComputerPlayer &computer, unsigned room) override {
            if (!keeperOf(computer)) return;
            char fields[200];
            std::snprintf(fields, sizeof(fields),
                "reason=STAGE_ROOM_SCHEDULED policy=staged_portals native_function=004F93B0 room=%s token=%u money=%d",
                roomName(room), room, int(computer.cplayer->money));
            emitPolicyBranch("CONSTRUCTION_POLICY", computer, fields);
        }

        // Guarded objectives: once per interval, target and verdict, the thresholds of the test, the level sum of the
        // strongest fighters it averaged, and the test that failed; `objective=attack` for an attack route.
        void guardedObjective(dk2::MyComputerPlayer &computer, unsigned kind, unsigned x, unsigned y, unsigned guards,
                              unsigned devices, const GuardedArmy &army, bool ready, const DeviceTally &tally) override {
            Keeper *const keeper = keeperOf(computer);
            if (!keeper) return;
            unsigned suppressed = 0;
            if (!reportDue(*keeper, ready ? GuardedPortalReady : GuardedPortalWaits, y << 16 | x, tickOf(computer),
                    suppressed)) return;
            static const char *const failures[] = {"none", "rooms", "creatures", "levels"};
            const unsigned failed = unsigned(army.failed) < 4 ? unsigned(army.failed) : 0;
            char fields[800];
            std::snprintf(fields, sizeof(fields),
                "reason=%s policy=guarded_objectives objective=%s target_x=%u target_y=%u guards=%u devices=%u "
                "traps=%u magic_doors=%u fear_traps=%u alarms=%u planned_lines=%u guards_in_liquid=%u guards_firing=%u device=%s device_type=%u device_x=%u "
                "device_y=%u creatures=%u level_sum=%u average_level_x10=%u minimum_creatures=%u minimum_average_level=%u "
                "needed_level_sum=%u strongest_level_sum=%u failed=%s missing_room=%s repeats=%u",
                ready ? "GUARDED_OBJECTIVE_READY" : "GUARDED_OBJECTIVE_WAITS",
                army.attack ? "attack" : kind ? objectiveName(kind) : "gold_route",
                x, y, guards, devices, unsigned(tally.traps), unsigned(tally.doors), unsigned(tally.fear),
                unsigned(tally.alarms), unsigned(tally.plannedLines), unsigned(tally.liquidGuards),
                unsigned(tally.firingGuards), tally.first ? deviceKindName(tally.firstKind) : "none",
                unsigned(tally.firstType), unsigned(tally.firstX), unsigned(tally.firstY), army.creatures, army.levelSum,
                army.creatures ? army.levelSum * 10 / army.creatures : 0, army.minimumCreatures, army.minimumAverageLevel,
                army.neededLevelSum, army.strongestLevelSum, failures[failed],
                army.missingRoom ? roomName(army.missingRoom) : "none", suppressed);
            emitPolicyBranch("EXPANSION_OBJECTIVE", computer, fields);
        }

        // The watch of a lost Call to Arms removal.
        CallToArmsWatch &callToArmsWatch(dk2::MyComputerPlayer &computer) override {
            static CallToArmsWatch none;
            Keeper *const keeper = keeperOf(computer);
            if (!keeper) {
                none = {};
                return none;
            }
            return keeper->callWatch;
        }

        // A removal that took and the orphaned call are written always; repetitions once per interval and banner.
        void callToArmsRemoval(dk2::MyComputerPlayer &computer, uint16_t tag, uint32_t stateBefore, uint32_t stateAfter,
                               bool slapped, CallRemoval what, unsigned repeats) override {
            Keeper *const keeper = keeperOf(computer);
            if (!keeper) return;
            unsigned suppressed = 0;
            if (what == CallRemoval::Repeated &&
                !reportDue(*keeper, CallRemovalRepeated, tag, tickOf(computer), suppressed))
                return;
            const char *const outcome = what == CallRemoval::Taken ? "taken" : what == CallRemoval::Repeated ?
                "repeated" : "orphaned";
            const auto state = [](uint32_t value) { return value == 0xFFFFFFFFu ? -1 : int(value); };
            char fields[400];
            std::snprintf(fields, sizeof(fields),
                "reason=%s policy=call_to_arms_removal_confirm_ticks native_function=004FEFC0 outcome=%s tag=%u "
                "call_stands=%u banner_state_before=%d banner_state_after=%d banner_slapped=%u repeats=%u "
                "lost_since=%u cooldown=%d suppressed=%u",
                what == CallRemoval::Orphaned ? "CALL_TO_ARMS_ORPHANED" : "CALL_TO_ARMS_REMOVAL", outcome,
                unsigned(tag), unsigned(aao::model::callToArmsStands(*computer.cplayer)), state(stateBefore),
                state(stateAfter), unsigned(slapped), repeats, keeper->callWatch.lost ? keeper->callWatch.firstLostTick : 0u,
                computer.cannotAttackCounter, suppressed);
            emitPolicyBranch("MILITARY_POLICY", computer, fields);
        }

        // The attack route handed to the route dig.
        AttackRoute &attackRoute(dk2::MyComputerPlayer &computer) override {
            static AttackRoute none;
            Keeper *const keeper = keeperOf(computer);
            if (!keeper) {
                none = {};
                return none;
            }
            return keeper->attackRoute;
        }

        unsigned &attackFailures(dk2::MyComputerPlayer &computer, unsigned number) override {
            static unsigned none;
            Keeper *const keeper = keeperOf(computer);
            if (!keeper || number >= keeper->attackFailures.size()) {
                none = 0;
                return none;
            }
            return keeper->attackFailures[number];
        }

        // With [expansion.priority] attack, the last check of the objectives ranked before the attack: its tick, whether
        // it was forced by the attack (else due), and each judged objective's verdict (`objective:VERDICT`, an ineligible
        // one with its nearest candidate's reason).
        void attackRouteStarted(dk2::MyComputerPlayer &computer, const AttackRoute &route, unsigned budget) override {
            Keeper *const keeper = keeperOf(computer);
            if (!keeper) return;
            const AttackOrder &order = keeper->attackOrder;
            char verdicts[200] = "none";
            size_t used = 0;
            static const char *const names[] = {"NOT_JUDGED", "NOT_WANTED", "REQUIREMENTS_WAIT", "NO_CANDIDATE",
                "INELIGIBLE", "TAKEN"};
            for (unsigned kind = 1; order.checked && kind <= objectiveKinds; ++kind) {
                const unsigned verdict = order.verdict[kind];
                if (verdict == unsigned(ObjectiveVerdict::NotJudged) || verdict >= 6) continue;
                const int written = verdict == unsigned(ObjectiveVerdict::Ineligible)
                    ? std::snprintf(verdicts + used, sizeof(verdicts) - used, "%s%s:%s", used ? "," : "",
                          objectiveName(kind), ineligibleName(Ineligible(order.why[kind])))
                    : std::snprintf(verdicts + used, sizeof(verdicts) - used, "%s%s:%s", used ? "," : "",
                          objectiveName(kind), names[verdict]);
                if (written <= 0 || size_t(written) >= sizeof(verdicts) - used) break;
                used += size_t(written);
            }
            char fields[560];
            std::snprintf(fields, sizeof(fields),
                "reason=ATTACK_ROUTE_STARTED policy=attack_route native_function=004FAEF0 kind=%s attacked_player=%u "
                "start_x=%u start_y=%u target_x=%u target_y=%u budget=%u failures=%u objectives_check=%s "
                "objectives_check_tick=%u objectives_before=%s",
                route.launched ? "launch" : "resume", unsigned(route.number), unsigned(route.startX),
                unsigned(route.startY), unsigned(route.targetX), unsigned(route.targetY), budget,
                route.number < keeper->attackFailures.size() ? keeper->attackFailures[route.number] : 0u,
                !order.checked ? "none" : order.forced ? "forced" : "due", order.checked ? order.checkTick : 0u,
                verdicts);
            emitPolicyBranch("MILITARY_POLICY", computer, fields);
        }

        void attackRouteEnded(dk2::MyComputerPlayer &computer, const AttackRoute &route, AttackEnd end, bool refunded,
                              unsigned budget, unsigned failures, unsigned pause) override {
            if (!keeperOf(computer)) return;
            static const char *const ends[] = {"TUNNEL_STORED", "ARRIVED", "TIMED_OUT", "NO_ROUTE", "WALK_GAVE_UP",
                "WATER_WITHOUT_BRIDGE", "LAVA_WITHOUT_BRIDGE", "ENDED", "GUARDED", "STALLED", "SUPERSEDED"};
            const unsigned index = unsigned(end);
            char fields[420];
            std::snprintf(fields, sizeof(fields),
                "reason=ATTACK_ROUTE_ENDED policy=failed_route_refund native_function=004FDC50 kind=%s "
                "attacked_player=%u route_end=%s cursor_x=%u cursor_y=%u target_x=%u target_y=%u ticks=%u refunded=%u "
                "budget=%u failures=%u pause=%u",
                route.launched ? "launch" : "resume", unsigned(route.number),
                index < sizeof(ends) / sizeof(ends[0]) ? ends[index] : "UNKNOWN", unsigned(computer.digRoomAtCurrentX),
                unsigned(computer.digRoomAtCurrentY), unsigned(route.targetX), unsigned(route.targetY),
                tickOf(computer) - route.startTick, unsigned(refunded), budget, failures, pause);
            emitPolicyBranch("MILITARY_POLICY", computer, fields);
        }

        // Written when the verdict changes, else once per interval.
        void attackReadiness(dk2::MyComputerPlayer &computer, unsigned level, unsigned ready, unsigned belowLevel,
                             unsigned unavailable, unsigned expelPending, unsigned minimum, bool verdict) override {
            Keeper *const keeper = keeperOf(computer);
            if (!keeper) return;
            unsigned suppressed = 0;
            const bool changed = !keeper->readinessKnown || keeper->readinessVerdict != verdict;
            if (!reportDue(*keeper, AttackReadiness, unsigned(verdict), tickOf(computer), suppressed) && !changed) return;
            keeper->readinessKnown = true;
            keeper->readinessVerdict = verdict;
            // `needed` names the count that makes the keeper ready. The comparison is the native one (004FAB10, jg):
            // more than minimum_creatures, so 5 needs 6.
            char fields[400];
            std::snprintf(fields, sizeof(fields),
                "reason=ATTACK_READINESS policy=count_combat_ready native_function=004FAEF0 attack_level=%u "
                "combat_ready=%u below_level=%u unavailable=%u expel_pending=%u minimum_creatures=%u needed=%u "
                "comparison=more_than ready=%u changed=%u repeats=%u",
                level, ready, belowLevel, unavailable, expelPending, minimum, minimum + 1, unsigned(verdict),
                unsigned(changed), suppressed);
            emitPolicyBranch("MILITARY_POLICY", computer, fields);
        }

        void holdTarget(dk2::MyComputerPlayer &computer, unsigned ticks) override {
            Keeper *const keeper = keeperOf(computer);
            if (!keeper) return;
            keeper->holdTicks = ticks;
            keeper->holdTick = tickOf(computer);
        }

        // One record per interval, with the ticks since the last one that took the Imp
        // creation for sparring alone, and what the Imp creation then reads (the Imps, their limit, the tiles per Imp).
        void sparringNoFight(dk2::MyComputerPlayer &computer, unsigned sparring) override {
            Keeper *const keeper = keeperOf(computer);
            if (!keeper) return;
            ++keeper->sparringTicks;
            unsigned suppressed = 0;
            if (!reportDue(*keeper, SparringNoFight, 0, tickOf(computer), suppressed)) return;
            char fields[320];
            std::snprintf(fields, sizeof(fields),
                "reason=SPARRING_NO_FIGHT policy=sparring_is_no_fight native_function=00500C20 sparring=%u imps=%d "
                "maximum_imps=%u tiles_per_imp=%u dungeon_area=%d call_to_arms=%u ticks=%u repeats=%u",
                sparring, computer.cplayer->GetNumberOfCreaturesOfType(1u), unsigned(computer.maximumImps),
                unsigned(computer.tilesPerImpRatio), int(computer.cplayer->dungeonArea),
                unsigned((uint32_t(computer.flags) & 0x80u) != 0), keeper->sparringTicks, suppressed);
            keeper->sparringTicks = 0;
            emitPolicyBranch("CREATURE_POLICY", computer, fields);
        }

        // Once per interval and device.
        void miningSuspended(dk2::MyComputerPlayer &computer, unsigned x, unsigned y, unsigned deviceX,
                             unsigned deviceY, unsigned deviceKind, unsigned deviceType) override {
            Keeper *const keeper = keeperOf(computer);
            if (!keeper) return;
            unsigned suppressed = 0;
            if (!reportDue(*keeper, MiningSuspended, deviceY << 16 | deviceX, tickOf(computer), suppressed)) return;
            char fields[240];
            std::snprintf(fields, sizeof(fields),
                "reason=MINING_SUSPENDED_DEVICE policy=devices native_function=004FE0A0 tile_x=%u tile_y=%u device_x=%u "
                "device_y=%u device=%s device_type=%u repeats=%u",
                x, y, deviceX, deviceY, deviceKindName(deviceKind), deviceType, suppressed);
            emitPolicyBranch("ECONOMY_CORRECTION", computer, fields);
        }

        // The cover of infinite gold mining sites.
        InfiniteGoldCover &infiniteGoldCover(dk2::MyComputerPlayer &computer) override {
            static InfiniteGoldCover none;
            Keeper *const keeper = keeperOf(computer);
            if (!keeper) {
                none = {};
                return none;
            }
            return keeper->cover;
        }

        // A held gem is written once per interval and tile; a tile kept as cover once until it is released (the
        // reconstruction remembers it); a released mark, a released tile and a failed seam always.
        void coverEvent(dk2::MyComputerPlayer &computer, Cover what, unsigned x, unsigned y, unsigned workX, unsigned workY,
                        unsigned fireX, unsigned fireY, unsigned type) override {
            Keeper *const keeper = keeperOf(computer);
            if (!keeper) return;
            const unsigned tick = tickOf(computer);
            unsigned suppressed = 0;
            const unsigned key = y << 16 | x;
            if (what == Cover::GemHeld && !reportDue(*keeper, CoverGemHeld, key, tick, suppressed)) return;
            if (what == Cover::Kept && !reportDue(*keeper, CoverKept, key, tick, suppressed)) return;
            const char *name = what == Cover::Kept ? "INFINITE_GOLD_COVER_KEPT"
                : what == Cover::GemHeld ? "GEM_HELD_RANGED"
                : what == Cover::MarkReleased ? "COVER_MARK_RELEASED"
                : what == Cover::Released ? "COVER_RELEASED" : "COVER_SEAM_FAILED";
            bool remembered = false;
            if (what == Cover::SeamFailed && settings.failedDepositRetryTicks > 0) // the native gold search's retry
                remembered = markFailed(*keeper, x, y, tick);
            char fields[360];
            std::snprintf(fields, sizeof(fields),
                "reason=%s policy=infinite_gold_cover native_function=004FD750 tile_x=%u tile_y=%u work_x=%u work_y=%u "
                "fire_x=%u fire_y=%u shooter=%s shooter_type=%u remembered=%u repeats=%u",
                name, x, y, workX, workY, fireX, fireY, type == 255 ? "none" : creatureTypeName(type), type,
                unsigned(remembered), suppressed);
            emitPolicyBranch("ECONOMY_CORRECTION", computer, fields);
        }

        // Written when the positions, the sites or the cover changed, else once per interval.
        void rangedPositions(dk2::MyComputerPlayer &computer, unsigned positions, unsigned added, unsigned expired,
                             unsigned devices, unsigned sites, unsigned cover) override {
            Keeper *const keeper = keeperOf(computer);
            if (!keeper) return;
            const bool changed = added || expired || positions != keeper->coverPositions || cover != keeper->coverTiles ||
                sites != keeper->coverSites;
            unsigned suppressed = 0;
            if (!changed && !reportDue(*keeper, RangedPositions, 0, tickOf(computer), suppressed)) return;
            if (!changed && !positions) return; // nothing to tell
            keeper->coverPositions = positions;
            keeper->coverTiles = cover;
            keeper->coverSites = sites;
            const InfiniteGoldCover &state = keeper->cover;
            unsigned newest = 0;
            for (unsigned i = 1; i < state.positionCount && i < InfiniteGoldCover::positionCapacity; ++i)
                if (state.positions[i].seen > state.positions[newest].seen) newest = i;
            const FiringPosition *const latest = state.positionCount ? &state.positions[newest] : nullptr;
            char fields[360];
            std::snprintf(fields, sizeof(fields),
                "reason=RANGED_POSITIONS policy=infinite_gold_cover positions=%u added=%u expired=%u devices=%u sites=%u "
                "cover_tiles=%u newest_x=%u newest_y=%u newest=%s newest_type=%u repeats=%u",
                positions, added, expired, devices, sites, cover, latest ? unsigned(latest->x) : 0u,
                latest ? unsigned(latest->y) : 0u,
                !latest ? "none" : latest->device ? deviceKindName(latest->kind) : creatureTypeName(latest->type),
                latest ? unsigned(latest->type) : 0u, suppressed);
            emitPolicyBranch("ECONOMY_CORRECTION", computer, fields);
        }

        // Heart-centred placement: a site taken is written always (one per room), the rest once per
        // interval and room.
        void placement(dk2::MyComputerPlayer &computer, Placement what, unsigned token, unsigned x, unsigned y,
                       unsigned distance, unsigned sites, unsigned starts) override {
            Keeper *const keeper = keeperOf(computer);
            if (!keeper) return;
            if (what == Placement::SiteExtended || what == Placement::SiteBesideGold) {
                char fields[320];
                std::snprintf(fields, sizeof(fields),
                    "reason=%s policy=%s native_function=004FCE70 room=%s token=%u x=%u y=%u heart_distance=%u "
                    "passage_tiles=%u plot_tiles=%u",
                    what == Placement::SiteExtended ? "SITE_EXTENDED" : "TREASURY_BESIDE_GOLD",
                    what == Placement::SiteExtended ? "extended_connection_tiles" : "near_heart_distance",
                    roomName(token & 0x7F), token & 0xFF, x, y, distance, sites, starts);
                emitPolicyBranch("CONSTRUCTION_POLICY", computer, fields);
                return;
            }
            unsigned suppressed = 0;
            if (what != Placement::SiteNearHeart &&
                !reportDue(*keeper, what == Placement::NoSite ? PlacementNoSite : PlacementExpansion, token & 0xFF,
                    tickOf(computer), suppressed)) return;
            const char *const name = what == Placement::SiteNearHeart ? "SITE_NEAR_HEART"
                : what == Placement::NoSite ? "NO_SITE_NEAR_HEART" : "EXPANSION_NEAREST_HEART";
            char fields[320];
            std::snprintf(fields, sizeof(fields),
                "reason=%s policy=heart_centred native_function=%s room=%s token=%u x=%u y=%u heart_distance=%u "
                "sites=%u starts=%u repeats=%u",
                name, what == Placement::ExpansionNearest ? "004FC690" : "004FCE70", roomName(token & 0x7F),
                token & 0xFF, x, y, distance, sites, starts, suppressed);
            emitPolicyBranch("CONSTRUCTION_POLICY", computer, fields);
        }

        Development &development(dk2::MyComputerPlayer &computer) override {
            static Development none; // a keeper without a slot: a state that never holds anything
            Keeper *const keeper = keeperOf(computer);
            if (!keeper) {
                none = {};
                return none;
            }
            return keeper->development;
        }

        // Local Treasuries: a start is written always, a wait once per interval and deposit.
        TreasuryShape &treasuryShape(dk2::MyComputerPlayer &computer) override {
            static TreasuryShape none; // a keeper without a slot: a shape that is never active
            Keeper *const keeper = keeperOf(computer);
            if (!keeper) {
                none = {};
                return none;
            }
            return keeper->treasuryShape;
        }

        void localTreasury(dk2::MyComputerPlayer &computer, Treasury what, unsigned x, unsigned y, unsigned width,
                           unsigned height, unsigned tiles, unsigned depositX, unsigned depositY, bool infinite,
                           unsigned price) override {
            Keeper *const keeper = keeperOf(computer);
            if (!keeper) return;
            unsigned suppressed = 0;
            if (what != Treasury::Started &&
                !reportDue(*keeper, what == Treasury::WaitsForGold ? TreasuryWaits : TreasuryNoGround,
                    depositY << 16 | depositX, tickOf(computer), suppressed)) return;
            const char *const name = what == Treasury::Started ? "LOCAL_TREASURY_STARTED"
                : what == Treasury::WaitsForGold ? "LOCAL_TREASURY_WAITS_FOR_GOLD" : "LOCAL_TREASURY_NO_GROUND";
            char fields[340];
            std::snprintf(fields, sizeof(fields),
                "reason=%s policy=local_treasury native_function=004FD2B0 room=treasury x=%u y=%u width=%u height=%u "
                "tiles=%u shape=%s deposit_x=%u deposit_y=%u deposit=%s price=%u money=%d repeats=%u",
                name, x, y, width, height, tiles, tiles == width * height ? "rectangle" : "irregular", depositX, depositY,
                what == Treasury::NoGround ? "unknown" : infinite ? "gems" : "gold", price,
                int(computer.cplayer->money), suppressed);
            emitPolicyBranch("CONSTRUCTION_POLICY", computer, fields);
        }

        // Creature expulsion: at most one check per `interval` ticks.
        bool expelDue(dk2::MyComputerPlayer &computer, unsigned interval) override {
            Keeper *const keeper = keeperOf(computer);
            if (!keeper) return false;
            const unsigned tick = tickOf(computer);
            if (keeper->expelChecked && tick >= keeper->expelTick && tick - keeper->expelTick < interval) return false;
            keeper->expelChecked = true;
            keeper->expelTick = tick;
            return true;
        }

        void creatureExpelled(dk2::MyComputerPlayer &computer, uint16_t creature, unsigned type, uint32_t rooms,
                              bool dropped, unsigned keep, unsigned population) override {
            Keeper *const keeper = keeperOf(computer);
            if (!keeper) return;
            keeper->expelled += dropped;
            char roomsText[160];
            roomMaskText(rooms, roomsText, sizeof(roomsText));
            char fields[360];
            std::snprintf(fields, sizeof(fields),
                "reason=%s policy=expel rule=%s creature=%u creature_type=%s type_id=%u rooms=%s dropped=%u expelled=%u keep=%u "
                "population=%u",
                dropped ? "CREATURE_EXPELLED" : "EXPEL_PICK_UP_REFUSED", rooms ? "if_rooms_exist" : keep ? "maximum" : "always",
                unsigned(creature), creatureTypeName(type), type, roomsText, unsigned(dropped), keeper->expelled, keep,
                population);
            emitPolicyBranch("CREATURE_POLICY", computer, fields);
        }

        // The check is not counted, and one record per reason, creature and interval is written.
        void expelWaits(dk2::MyComputerPlayer &computer, uint16_t creature, unsigned type, ExpelWait why) override {
            Keeper *const keeper = keeperOf(computer);
            if (!keeper) return;
            keeper->expelChecked = false;
            unsigned suppressed = 0;
            if (!reportDue(*keeper, ExpelWaits + unsigned(why), creature, tickOf(computer), suppressed)) return;
            static const char *const names[] = {"COMBAT_PARTICIPANT", "ANTI_THRASH", "NOT_LIFTABLE"};
            const dk2::CCreature *const thing = static_cast<const dk2::CCreature *>(dk2::sceneObjects[creature]);
            char fields[300];
            std::snprintf(fields, sizeof(fields),
                "reason=EXPEL_WAITS policy=expel why=%s creature=%u creature_type=%s type_id=%u level=%u state=%u "
                "dropped_counter=%u repeats=%u", names[unsigned(why) < 3 ? unsigned(why) : 2], unsigned(creature),
                creatureTypeName(type), type, thing ? unsigned(thing->level) : 0u,
                thing ? unsigned(thing->cstate.currentStateId) : 0u, thing ? unsigned(thing->lastDroppedCounter) : 0u,
                suppressed);
            emitPolicyBranch("CREATURE_POLICY", computer, fields);
        }

        // [rooms.captured]: the ownership memory. A keeper without a slot gets an empty one (no tiles:
        // the step does nothing). A new map size starts the memory again, with a new baseline.
        CapturedRooms &capturedRooms(dk2::MyComputerPlayer &computer, unsigned width, unsigned height) override {
            static CapturedRooms none;
            none = {};
            Keeper *const keeper = keeperOf(computer);
            if (!keeper) return none;
            std::vector<uint16_t> &tiles = capturedTiles[size_t(keeper - keepers.data())];
            CapturedRooms &captured = keeper->captured;
            if (captured.width != width || captured.height != height || tiles.size() != size_t(width) * height) {
                tiles.assign(size_t(width) * height, 0);
                captured = {};
                captured.width = uint16_t(width);
                captured.height = uint16_t(height);
            }
            captured.tiles = tiles.data();
            return captured;
        }

        // Every captured room is written (one record per room and verdict at a scan, captures are rare).
        void capturedRoom(dk2::MyComputerPlayer &computer, unsigned type, unsigned x, unsigned y, unsigned tiles,
                          recon::CapturedFrom from, recon::CapturedVerdict verdict) override {
            Keeper *const keeper = keeperOf(computer);
            if (!keeper) return;
            char fields[300];
            std::snprintf(fields, sizeof(fields),
                "reason=CAPTURED_ROOM policy=captured_rooms room=%s room_type=%u tile_x=%u tile_y=%u tiles=%u from=%s "
                "verdict=%s pending=%u", roomName(type), type, x, y, tiles, capturedFromName(from),
                capturedVerdictName(verdict), unsigned(keeper->captured.pendingCount));
            emitPolicyBranch("CONSTRUCTION_POLICY", computer, fields);
        }

        void capturedRoomSold(dk2::MyComputerPlayer &computer, unsigned type, unsigned x, unsigned y, unsigned sold,
                              unsigned refused, int goldChange, unsigned pending) override {
            Keeper *const keeper = keeperOf(computer);
            if (!keeper) return;
            keeper->capturedSold += sold;
            char fields[300];
            std::snprintf(fields, sizeof(fields),
                "reason=CAPTURED_ROOM_SOLD policy=captured_rooms native_action=0x30 room=%s room_type=%u tile_x=%u "
                "tile_y=%u sold=%u refused=%u gold_change=%d pending=%u sold_total=%u money=%d", roomName(type), type,
                x, y, sold, refused, goldChange, pending, keeper->capturedSold, computer.cplayer->money);
            emitPolicyBranch("CONSTRUCTION_POLICY", computer, fields);
        }

        // The route planner and the door breach.
        RouteState &routeState(dk2::MyComputerPlayer &computer) override {
            static RouteState none; // a keeper without a slot: nothing is kept
            Keeper *const keeper = keeperOf(computer);
            if (!keeper) {
                none = {};
                return none;
            }
            return keeper->route;
        }

        // A path is written always: one per route, and one more whenever the route had to be planned again.
        void routePlanned(dk2::MyComputerPlayer &computer, bool objective, unsigned tiles, unsigned cost, unsigned digs,
                          unsigned bridges, unsigned doors, bool again, unsigned plannedLines,
                          unsigned newTiles) override {
            const Keeper *const keeper = keeperOf(computer);
            if (!keeper) return;
            char fields[360];
            if (keeper->route.attack) {
                std::snprintf(fields, sizeof(fields),
                    "reason=ATTACK_ROUTE_PLANNED policy=route_planner native_function=004FDC50 attacked_player=%u "
                    "target_x=%u target_y=%u cursor_x=%u cursor_y=%u tiles=%u cost=%u dig_tiles=%u bridge_tiles=%u "
                    "replanned=%u new_tiles=%u",
                    unsigned(keeper->attackRoute.number), unsigned(computer.digRoomAtX), unsigned(computer.digRoomAtY),
                    unsigned(computer.digRoomAtCurrentX), unsigned(computer.digRoomAtCurrentY), tiles, cost, digs,
                    bridges, unsigned(again), newTiles);
                emitPolicyBranch("MILITARY_POLICY", computer, fields);
            } else if (objective) {
                std::snprintf(fields, sizeof(fields),
                    "reason=%s policy=route_planner native_function=004FDC50 objective=%s target_x=%u target_y=%u "
                    "cursor_x=%u cursor_y=%u tiles=%u cost=%u dig_tiles=%u bridge_tiles=%u doors=%u planned_lines=%u "
                    "new_tiles=%u",
                    again ? "ROUTE_REPLANNED" : "ROUTE_PLANNED", objectiveName(keeper->objectiveKind),
                    unsigned(computer.digRoomAtX), unsigned(computer.digRoomAtY), unsigned(computer.digRoomAtCurrentX),
                    unsigned(computer.digRoomAtCurrentY), tiles, cost, digs, bridges, doors, plannedLines,
                    newTiles);
                emitPolicyBranch("EXPANSION_OBJECTIVE", computer, fields);
            } else {
                std::snprintf(fields, sizeof(fields),
                    "reason=GOLD_ROUTE_PLANNED policy=route_planner native_function=004FDC50 target_x=%u target_y=%u "
                    "cursor_x=%u cursor_y=%u tiles=%u cost=%u dig_tiles=%u bridge_tiles=%u replanned=%u planned_lines=%u "
                    "money=%d new_tiles=%u",
                    unsigned(computer.digRoomAtX), unsigned(computer.digRoomAtY), unsigned(computer.digRoomAtCurrentX),
                    unsigned(computer.digRoomAtCurrentY), tiles, cost, digs, bridges, unsigned(again), plannedLines,
                    int(computer.cplayer->money), newTiles);
                emitPolicyBranch("ECONOMY_CORRECTION", computer, fields);
            }
        }

        // The states of a wait and the door's damage are written once per interval and door, everything else always.
        void doorBreach(dk2::MyComputerPlayer &computer, Breach what, const DoorBreach &breach, unsigned first,
                        unsigned second) override {
            Keeper *const keeper = keeperOf(computer);
            if (!keeper) return;
            const unsigned key = unsigned(breach.y) << 16 | breach.x;
            const unsigned limited = what == Breach::WaitsForClaim ? DoorWaitsForClaim
                : what == Breach::WaitsForFighters ? DoorWaitsForFighters
                : what == Breach::WaitsForMilitary ? DoorWaitsForMilitary
                : what == Breach::Damaged ? DoorDamaged
                : what == Breach::Approached ? DeviceApproached : 0;
            unsigned suppressed = 0;
            if (limited && !reportDue(*keeper, limited, key, tickOf(computer), suppressed)) return;
            // The removal of a device writes the same records under its own names, and the losses and the retreat of an
            // operation are records of either kind.
            const bool device = breach.kind == 1;
            const char *name = device ? "DEVICE_REMOVAL_STARTED" : "DOOR_BREACH_STARTED";
            char deviceText[64];
            // A door breach names the door when it is a device itself (a Magic Door, with attacking_doors).
            const bool attackingDoor =
                !device && breach.deviceKind == unsigned(Memory::DeviceKind::Door) && breach.deviceType;
            std::snprintf(deviceText, sizeof(deviceText), "device=%s device_type=%u",
                device || attackingDoor ? deviceKindName(breach.deviceKind) : "none", unsigned(breach.deviceType));
            const char *policy = device ? "devices" : "door_breach";
            char more[160] = "";
            switch (what) {
                case Breach::Started: // the devices and the party before its caps
                    std::snprintf(more, sizeof(more),
                        "defence_threat=%u devices=%u device_defended=%u fighters_configured=%u available=%u fear_threat=%d",
                        second, unsigned(breach.devices), unsigned(breach.deviceDefended), unsigned(breach.configured),
                        unsigned(breach.available), int(breach.fearThreat));
                    break;
                case Breach::WaitsForClaim: name = device ? "DEVICE_WAITS_FOR_CLAIM" : "DOOR_WAITS_FOR_CLAIM"; break;
                case Breach::Approached: { // out_of_sight, the keeper's nearest tile, the next tile's work
                    static const char *const works[] = {"claim", "dig", "bridge", "step"};
                    name = "DEVICE_APPROACHED";
                    std::snprintf(more, sizeof(more), "access=%s from_x=%u from_y=%u own_x=%u own_y=%u next_work=%s",
                        breach.access == unsigned(Memory::DeviceAccess::OutOfSight) ? "out_of_sight" : "closed", first,
                        second, unsigned(breach.ownX), unsigned(breach.ownY),
                        breach.nextWork < 4 ? works[breach.nextWork] : "other");
                    break;
                }
                case Breach::WaitsForFighters:
                    name = device ? "DEVICE_WAITS_FOR_FIGHTERS" : "DOOR_WAITS_FOR_FIGHTERS";
                    break;
                case Breach::WaitsForMilitary:
                    name = device ? "DEVICE_WAITS_FOR_MILITARY" : "DOOR_WAITS_FOR_MILITARY";
                    break;
                case Breach::FighterDropped:
                    name = device ? "DEVICE_FIGHTER_DROPPED" : "DOOR_FIGHTER_DROPPED";
                    // The drop tile and its squared distance from the target, in tiles.
                    std::snprintf(more, sizeof(more), "creature=%u dropped=%u drop_x=%u drop_y=%u drop_distance2=%d", first,
                        second, unsigned(breach.dropX), unsigned(breach.dropY),
                        (int(breach.dropX) - int(breach.x)) * (int(breach.dropX) - int(breach.x)) +
                            (int(breach.dropY) - int(breach.y)) * (int(breach.dropY) - int(breach.y)));
                    break;
                case Breach::Damaged: name = device ? "DEVICE_DAMAGED" : "DOOR_DAMAGED"; break;
                case Breach::Escalated: name = device ? "DEVICE_REMOVAL_ESCALATED" : "DOOR_BREACH_ESCALATED"; break;
                case Breach::CallToArms:
                    name = device ? "DEVICE_CALL_TO_ARMS" : "DOOR_CALL_TO_ARMS";
                    std::snprintf(more, sizeof(more), "cast=%u call_tag=%u", first, second);
                    break;
                case Breach::CallRemoved:
                    name = device ? "DEVICE_CALL_TO_ARMS_REMOVED" : "DOOR_CALL_TO_ARMS_REMOVED";
                    std::snprintf(more, sizeof(more), "call_tag=%u answer=%u", first, second);
                    break;
                case Breach::Destroyed:
                    name = device ? "DEVICE_DESTROYED" : "DOOR_DESTROYED";
                    std::snprintf(more, sizeof(more), "breach_ticks=%u", first);
                    break;
                case Breach::NotEngaged:
                    name = device ? "DEVICE_REMOVAL_FAILED" : "DOOR_BREACH_FAILED";
                    std::snprintf(more, sizeof(more), "breach_ticks=%u", first);
                    break;
                case Breach::TimedOut:
                    name = device ? "DEVICE_REMOVAL_TIMED_OUT" : "DOOR_BREACH_TIMED_OUT";
                    std::snprintf(more, sizeof(more), "breach_ticks=%u", first);
                    break;
                case Breach::FighterLost:
                    name = "OPERATION_FIGHTER_LOST";
                    policy = "retreat";
                    std::snprintf(more, sizeof(more), "creature=%u", first);
                    break;
                case Breach::RetreatStarted: {
                    static const char *const causes[] = {"LOSSES", "NO_SURVIVOR", "FAILED", "TIMED_OUT", "ROUTE_ENDED",
                        "NO_PROGRESS"};
                    name = "OPERATION_RETREAT_STARTED";
                    policy = "retreat";
                    std::snprintf(more, sizeof(more), "cause=%s force_threat=%u defence_threat=%u",
                        breach.cause < sizeof(causes) / sizeof(causes[0]) ? causes[breach.cause] : "OTHER", first, second);
                    break;
                }
                case Breach::FighterRecovered:
                    name = "OPERATION_FIGHTER_RECOVERED";
                    policy = "retreat";
                    std::snprintf(more, sizeof(more), "creature=%u dropped=%u", first, second);
                    break;
                case Breach::Retreated:
                    name = "OPERATION_RETREATED";
                    policy = "retreat";
                    std::snprintf(more, sizeof(more), "recovered=%u retreat_ticks=%u", first,
                        tickOf(computer) - breach.retreatTick);
                    break;
            }
            // The route the operation is on and its target. The objective is named on an objective route only: the
            // keeper's last objective stays set after its route ends, so it would name a route that ended long before.
            // An operation without the route (None) names the keeper's last objective.
            using BreachRoute = Memory::BreachRoute;
            static const char *const routes[] = {"unknown", "objective", "attack", "passage", "gold"};
            const unsigned routeKind = breach.route < sizeof(routes) / sizeof(routes[0]) ? breach.route : 0;
            const bool known = routeKind != unsigned(BreachRoute::None);
            const unsigned objectiveKind = !known ? keeper->objectiveKind
                : routeKind == unsigned(BreachRoute::Objective) ? breach.routeObjective : 0;
            char fields[640];
            std::snprintf(fields, sizeof(fields),
                "reason=%s policy=%s native_function=004FDC50 route=%s objective=%s target_x=%u target_y=%u operation=%s %s "
                "door_x=%u door_y=%u door_health=%d fighters_wanted=%u fighters_dropped=%u fighters_lost=%u escalations=%u "
                "call_to_arms=%u repeats=%u %s",
                name, policy, routes[routeKind], objectiveName(objectiveKind),
                known ? unsigned(breach.routeX) : unsigned(keeper->objectiveX),
                known ? unsigned(breach.routeY) : unsigned(keeper->objectiveY), device ? "device" : "door", deviceText,
                unsigned(breach.x), unsigned(breach.y), int(breach.health), unsigned(breach.wanted),
                unsigned(breach.dropped), unsigned(breach.losses), unsigned(breach.escalations), unsigned(breach.callCast),
                suppressed, more);
            emitPolicyBranch("EXPANSION_OBJECTIVE", computer, fields);
        }

        // The stall clock of the objective route starts again: a door breach holds the cursor on purpose.
        void objectiveRouteHeld(dk2::MyComputerPlayer &computer) override {
            Keeper *const keeper = keeperOf(computer);
            if (!keeper || !keeper->objectiveActive) return;
            keeper->cursorX = computer.digRoomAtCurrentX;
            keeper->cursorY = computer.digRoomAtCurrentY;
            keeper->cursorTick = tickOf(computer);
        }

        void expansionHoldings(dk2::MyComputerPlayer &computer, unsigned portals, unsigned vaultTiles,
                               unsigned gemFaces, unsigned specials) override {
            Keeper *const keeper = keeperOf(computer);
            if (!keeper) return;
            if (keeper->holdingsKnown) {
                const struct { const char *objective; unsigned before, now; } rises[] = {
                    {"portal", keeper->portals, portals}, {"mana_vault", keeper->vaultTiles, vaultTiles},
                    {"infinite_gold", keeper->gemFaces, gemFaces}, {"magic_item", keeper->specials, specials}};
                for (const auto &rise : rises) {
                    if (rise.now <= rise.before) continue;
                    char fields[260];
                    std::snprintf(fields, sizeof(fields),
                        "reason=ACQUIRED policy=objectives objective=%s before=%u now=%u portals=%u vault_tiles=%u "
                        "gem_faces=%u specials=%u",
                        rise.objective, rise.before, rise.now, portals, vaultTiles, gemFaces, specials);
                    emitPolicyBranch("EXPANSION_OBJECTIVE", computer, fields);
                }
            }
            keeper->holdingsKnown = true;
            keeper->portals = portals;
            keeper->vaultTiles = vaultTiles;
            keeper->gemFaces = gemFaces;
            keeper->specials = specials;
        }

    private:
        // A record of the objective last started: SELECTED, ROUTE_ENDED or STALLED (never limited: one per route).
        static void objectiveRecord(dk2::MyComputerPlayer &computer, const Keeper &keeper, const char *reason,
                                    const char *more) {
            char fields[420];
            std::snprintf(fields, sizeof(fields),
                "reason=%s policy=objectives objective=%s target_x=%u target_y=%u task_phase=%u next_phase=%u %s",
                reason, objectiveName(keeper.objectiveKind), unsigned(keeper.objectiveX), unsigned(keeper.objectiveY),
                phaseOf(computer.flags), (uint32_t(computer.flags) >> 26) & 0xF, more);
            emitPolicyBranch("EXPANSION_OBJECTIVE", computer, fields);
        }
    };

    KeeperMemory keeperMemory;
}

void aao::economy::reset() {
    keepers = {};
    for (auto &tiles : capturedTiles) std::vector<uint16_t>().swap(tiles);
}

recon::Memory *aao::economy::memory(const Settings &settings) {
    keeperMemory.settings = settings;
    return &keeperMemory;
}

bool aao::economy::plotHeld(const dk2::MyComputerPlayer &computer) {
    const Keeper *const keeper = keeperOf(computer);
    return keeper && keeper->plot.held;
}

void aao::economy::untagStalledGold(dk2::MyComputerPlayer &computer, const Settings &settings, const recon::Use &use) {
    if (settings.stallReleaseTicks <= 0) return;
    Keeper *const keeper = keeperOf(computer);
    if (!keeper) return;
    dk2::CPlayer &player = *computer.cplayer;
    dk2::MyTaskStack &tasks = *player.taskStack;
    const unsigned count = tasks.numberInTaskList[digTaskList];
    const int mined = player.statictics.goldMined;
    const unsigned tick = tickOf(computer);
    if (!count) {
        keeper->watching = false;
        return;
    }
    // Progress: gold was mined, or a dig task was added or finished (a dug tile, or the native timer's one untag). A
    // mark that is being worked shows progress, so it is never given up.
    if (!keeper->watching || count != keeper->tasks || mined != keeper->mined || tick < keeper->watchTick) {
        keeper->watching = true;
        keeper->watchTick = tick;
        keeper->tasks = count;
        keeper->mined = mined;
        return;
    }
    // Only where the original tests its gold triggers (task phases 0 and 4): while the keeper digs a plot, builds or
    // routes, its dig tasks are work in progress.
    const unsigned phase = phaseOf(computer.flags);
    if (phase != 0 && phase != 4) {
        keeper->watchTick = tick;
        return;
    }
    if (tick - keeper->watchTick < unsigned(settings.stallReleaseTicks)) return;
    // The keeper needs gold: the threshold test of the tick's gate, or a room (or the next tile of an unfinished plot)
    // it cannot pay for, reported by room planning.
    const bool belowThreshold = uint32_t(player.money) < uint32_t(computer.tendancyMoney);
    const bool priceBlocked = keeper->priceBlocked && tick >= keeper->priceBlockTick &&
        tick - keeper->priceBlockTick <= priceBlockWindow;
    if (!belowThreshold && !priceBlocked) return;

    // The pending dig tasks, for the record: how many lie on gold, and the first of them.
    unsigned onGold = 0, firstX = 0, firstY = 0, walked = 0;
    dk2::MyTask task;
    if (tasks.getTaskByListHeadIdx(digTaskList, reinterpret_cast<char *>(&task))) {
        do {
            if (!walked) {
                firstX = task.positionX;
                firstY = task.positionY;
            }
            if (computer.world->v_testCoordsInBounds_509090(task.positionX, task.positionY) &&
                computer.world->v_sub_509450(task.positionX, task.positionY)->f185 != 0) {
                if (!onGold) {
                    firstX = task.positionX;
                    firstY = task.positionY;
                }
                ++onGold;
            }
        } while (++walked < 500 && tasks.getTaskByIdx(task.id, &task));
    }

    const unsigned stalledTicks = tick - keeper->watchTick;
    // 004FA7C0 or its reconstruction, as configured. The native untag timer's loop looks up the next task by the index
    // of the task the action just freed, so in the game it may end after the first task; whether 004FA7C0 does the same
    // is not settled. The routine is therefore called until the list is empty or stops shrinking;
    // each call is the unchanged native routine. untag_calls in the record keeps the question observable.
    int result = 1;
    unsigned left = count, calls = 0;
    while (left && calls < untagCallLimit) {
        result = recon::untagGold(computer, use);
        ++calls;
        const unsigned now = tasks.numberInTaskList[digTaskList];
        if (now >= left) break; // nothing was removed: the handler refused, and another call would refuse again
        left = now;
    }
    bool depositFailed = false;
    if (keeper->hasTarget && onGold) {
        ++keeper->stalls;
        if (keeper->stalls >= stallsToFail && settings.failedDepositRetryTicks > 0) {
            markFailed(*keeper, keeper->targetX, keeper->targetY, tick);
            depositFailed = true;
            keeper->stalls = 0;
        }
    }
    keeper->watching = false;
    char fields[600];
    std::snprintf(fields, sizeof(fields),
        "reason=GOLD_STALL_RELEASE policy=gold_stall_release_ticks native_function=004FA7C0 stalled_ticks=%u "
        "limit_ticks=%d need=%s money=%d threshold=%u phase=%u dig_tasks_before=%u dig_tasks_after=%u "
        "tasks_on_gold=%u first_x=%u first_y=%u untag_calls=%u untag_result=%d target_x=%u target_y=%u "
        "target_stalls=%u deposit_failed=%u failed_deposits=%u",
        stalledTicks, settings.stallReleaseTicks, belowThreshold ? "BELOW_THRESHOLD" : "ROOM_PRICE", int(player.money),
        unsigned(computer.tendancyMoney), phase, count, left, onGold, firstX, firstY, calls, result,
        keeper->hasTarget ? unsigned(keeper->targetX) : 0u, keeper->hasTarget ? unsigned(keeper->targetY) : 0u,
        keeper->stalls, unsigned(depositFailed), failedCount(*keeper));
    emitPolicyBranch("ECONOMY_CORRECTION", computer, fields);
}

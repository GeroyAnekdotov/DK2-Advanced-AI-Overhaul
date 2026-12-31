// Created and maintained by GeroyAnekdotov.
// Copyright (c) 2026 GeroyAnekdotov.
#include "catalog.h"

#include "lang.h"
#include "names.h"

#include "ui_texts.inc"

#include <algorithm>
#include <array>
#include <cctype>
#include <set>
#include <string_view>
#include <tuple>

// The texts below are written for players: what a setting controls, how a change plays, what it depends on. They are
// not copies of the TOML comments, which stay the technical reference. Every value range, unit and "Original" value the
// interface shows comes from the schema (behavior_config.h), not from these texts.
// The window shows the language file's texts (lang.h): applyTexts() below replaces every page and group title and
// introduction, every setting's texts and the labels of every choice list here by their keys. The English of this file
// is shown only for a key no language file has (the model test reports a page, group or setting without its text).

namespace aaocm {
    namespace {
        namespace B = aao::behavior;

        struct Catalog {
            std::vector<PageInfo> pages;
            std::vector<GroupInfo> groups;
            std::vector<SettingInfo> settings;
            std::array<int, B::Count> index{};
        };

        class Ref {
        public:
            explicit Ref(SettingInfo &setting) : s_(setting) {}
            Ref &native(std::string text) { s_.nativeText = std::move(text); return *this; }
            Ref &dep(B::Id id) { s_.dependsOn = int(id); return *this; }
            Ref &choices(std::vector<std::string> names) { s_.choices = std::move(names); return *this; }
            Ref &item(int value) { s_.item = value; return *this; }
        private:
            SettingInfo &s_;
        };

        constexpr Tier E = Tier::Everyday, A = Tier::Advanced, D = Tier::Developer;

        struct Builder {
            Catalog c;
            std::string group;

            void G(std::string key, Page page, Layout layout, std::string title, std::string intro = {}) {
                c.groups.push_back({key, page, layout, std::move(title), std::move(intro)});
                group = std::move(key);
            }

            Ref S(B::Id id, Tier tier, std::string label, std::string summary = {}, std::string details = {},
                  std::string unit = {}) {
                SettingInfo info;
                info.id = id;
                info.group = group;
                info.tier = tier;
                info.label = std::move(label);
                info.summary = std::move(summary);
                info.details = std::move(details);
                info.unit = std::move(unit);
                c.settings.push_back(std::move(info));
                return Ref(c.settings.back());
            }
        };

        std::string_view sectionOf(B::Id id) { return B::descriptors[id].section; }
        std::string_view keyOf(B::Id id) { return B::descriptors[id].key; }

        // ---------------------------------------------------------------------------------------------------------
        void general(Builder &b) {
            b.G("general.overview", Page::General, Layout::Overview, "Keeper profile",
                "These settings shape how every AAO keeper of this profile plays in Skirmish. Campaign levels, "
                "multiplayer and the original computer players are not affected. A setting left at Original behaves "
                "exactly as the original Master Keeper of Dungeon Keeper II 1.7.");

            b.G("general.imps", Page::General, Layout::Rows, "Imps",
                "The keeper's workforce: digging, claiming, mining and carrying.");
            b.S(B::MaxImps, E, "Most Imps", "The largest number of Imps the keeper creates.",
                "More Imps dig, claim and carry gold faster, but each costs mana to create. 0: the keeper creates "
                "no Imps at all. Imps also need enough claimed land (see below).", "Imps");
            b.S(B::TilesPerImp, E, "Claimed tiles per Imp",
                "How much claimed land each Imp needs: a new Imp is created only while the land is larger than the "
                "Imps already cover.",
                "Lower: more Imps on the same land, up to Most Imps. Higher: fewer Imps.", "tiles");
            b.S(B::TickSparringIsNoFight, E, "Keep creating Imps while creatures spar",
                "Sparring in the Combat Pit no longer counts as a battle.",
                "The original keeper treats sparring as fighting: while its creatures spar it creates no Imps and "
                "replaces none it has lost. On: Imps are created as usual unless a creature fights a real enemy.");

            // Experimental: the Developer tier until the settings have shown their effect in matches.
            b.G("scheduler", Page::General, Layout::Rows, "Several tasks at once (experimental)",
                "Natively a Keeper has one task at a time, and everything else waits while its Imps work on it. These settings let it use that time.");
            b.S(B::ScEnabled, D, "Work while other work waits",
                "A task that only waits for the Imps costs no action, and the actions left go to other work.", "Without it the Keeper spends its actions on waiting. Experimental.").native("Off");
            b.S(B::ScParkRooms, D, "Build a room beside other tasks",
                "A marked room is built on its own, so the Keeper can dig routes and mine at the same time.", "One room at a time: no other room is begun, enlarged or repaired until it is finished.").native("Off").dep(B::ScEnabled);
            b.S(B::ScTilesPerTick, D, "Room tiles in a turn",
                "The most tiles of that room placed in one game turn.", "Each costs one action and its price. Gold the running route needs for bridges is left alone.", "tiles").dep(B::ScEnabled);
            b.S(B::ScLoanAfterTicks, D, "Begin a room while a route waits",
                "When a route has waited this long at one tile, the Keeper may begin a room beside it.", "0: never. Not while the army is out, and not with gold the route needs for bridges.", "ticks").dep(B::ScEnabled);
            b.S(B::ScLoanMinimumImps, D, "Spare Imps for a second task",
                "A room is begun beside a route only with this many Imps idle or reinforcing walls.", {}, "Imps").dep(B::ScEnabled);
            b.S(B::ScPrepareRoom, D, "Prepare the ground of the next room",
                "While one room is built, spare Imps dig and claim the ground of the next one, for no gold.", "Only the next room of the order. Portals, routes, the room being built, gold and the army go first. Needs \"Send Imps where work waits\", \"Build a room beside other tasks\" and the room placement around the Heart.").native("Off").dep(B::ScParkRooms);
            b.S(B::ScPrepareMinimumImps, D, "Spare Imps for preparing ground",
                "Ground is prepared only with this many Imps idle or reinforcing walls.", {}, "Imps").dep(B::ScPrepareRoom);
            b.S(B::ScPreparePassageTiles, D, "Longest passage to prepared ground",
                "The most tiles dug or claimed to reach it.", {}, "tiles").dep(B::ScPrepareRoom);
            b.S(B::ScPrepareWithinTicks, D, "Prepare only what can be paid within",
                "The next room must be payable from the gold at hand and the present income of this time.", {}, "ticks").dep(B::ScPrepareRoom);

            b.G("general.advantages", Page::General, Layout::Rows, "Built-in advantages",
                "The original computer player has advantages a human player does not. They stay unless you switch "
                "them off here.");
            b.S(B::ConFreeRoomTiles, E, "Free room tiles when short of gold",
                "A room tile the keeper cannot pay for is built for free, as the original computer player does.",
                "Off: building stops at the first tile it cannot pay; the keeper digs for gold and finishes the room "
                "when it has the money. Fairer, but slower building. A room left unfinished is not resumed after a "
                "saved game is loaded.");
            b.S(B::AdvLevelGrant, E, "Free creature levels",
                "When the keeper checks whether its army is ready, its least trained creatures receive a free level.",
                "Off: creatures gain levels only by training and fighting, like a human player's. Works with the "
                "reconstructed army readiness check (Developer settings).");
            b.S(B::AdvLevelGrantToLevel, E, "Free levels up to",
                "Only creatures below this level receive free levels.",
                "Higher: more creatures receive free levels. No effect while Free creature levels is off.", "level")
                .native("the attack level").dep(B::AdvLevelGrant);

            b.G("general.pace", Page::General, Layout::Rows, "Pace of the keeper",
                "Constants of the original computer player. Leave them at Original unless you are testing.");
            b.S(B::ActionsPerTick, A, "Actions per game tick",
                "How many things the keeper may do in one game tick: lift a creature, mark a tile, lay a room tile.",
                "Higher: room building is no longer held up by other work, and wounded creatures are rescued several "
                "at a time. Digging, mining, training and research do not get faster: the creatures set that pace. "
                "Not yet tried in play above 1.", "actions");
            b.S(B::TaskTimeoutTicks, A, "Task time limit",
                "How long the keeper stays at one task (a room, a gold tunnel, an expansion route, an attack tunnel) "
                "before giving it up.",
                "Higher: long tasks get finished, but a stuck task blocks the keeper longer. Lower: stuck tasks are "
                "dropped sooner, and long ones may never finish.", "ticks");
            b.S(B::TrainingReviewChance, A, "Training check chance",
                "The chance per tick that the keeper checks its army and puts creatures into training.",
                "Higher: creatures are lifted into training more often. 0: never.", "%");
            b.S(B::DefensiveReviewChance, A, "Trap and door check chance",
                "The chance per tick that the keeper considers placing traps and doors.",
                "Matters only while Trap and door use (Defence) is above 0.", "%");
        }

        // ---------------------------------------------------------------------------------------------------------
        void economy(Builder &b) {
            b.G("economy.gold", Page::Economy, Layout::Rows, "Gold mining");
            b.S(B::GoldSearchThreshold, E, "Look for new gold below",
                "The keeper looks for new gold to mine while its treasury holds less than this.",
                "Higher: it keeps opening new gold even when rich: more mining and more digging. Lower: it stops "
                "earlier. 0: it never looks for new gold, though it still digs for gold when it cannot pay for a "
                "room.", "gold");
            b.S(B::EcoGoldMarksByDemand, E, "Mine only the gold it needs",
                "Gold is marked for digging only until it covers the amount above plus the price of the next room.",
                "Off: a gold search marks every gold tile around the deposit. Gem seams are never limited. Leaves "
                "more Imps free for building and claiming.");
            b.S(B::EcoGoldMarkBatchTiles, E, "Mine several deposits at once",
                "The keeper looks for the next gold deposit while fewer than this many gold tiles are marked.",
                "Original: it looks for the next deposit only when nothing is left to dig, which leaves Imps idle "
                "between small deposits. Higher: more deposits are mined side by side.", "tiles")
                .native("only when nothing is marked");
            b.S(B::EcoMiningAreaRadius, E, "Mining area",
                "How far around a deposit the keeper marks gold.",
                "Original 3 (a 7 by 7 square). Higher: small deposits close together are mined as one; very large "
                "areas spread the Imps thin.", "tiles");
            b.S(B::EcoRemarkInfiniteGold, E, "Keep mining gems",
                "A gem seam beside the keeper's floor is marked again when its mark was dropped.",
                "Original: when the treasury is full the marks on gems are dropped and set again only when the "
                "keeper searches that deposit anew, so gem mining can stop for a long time.");
            b.S(B::EcoDepositSizeWeight, A, "Prefer larger deposits",
                "How strongly a large group of gold outweighs a nearer, smaller one.",
                "Original: the nearest deposit first. 100: a deposit with five gold tiles counts as about half as far "
                "away. Higher: larger groups are chosen even when much farther.", "%")
                .native("nearest first");
            b.S(B::EcoSeamTilesPerAction, A, "Tiles checked per action",
                "How many tiles of a mining area the keeper looks at in one action when it marks gold.",
                "Original 1. Higher: an area is marked in a few ticks instead of many.", "tiles");
            b.S(B::EcoConnectingEarthTiles, A, "Dig through earth to reach gold",
                "Gold that no Imp can reach is connected by digging up to this many earth tiles.",
                "Original: none, so with Reachable gold only switched on, gold behind earth stays unmined. Higher: "
                "gold farther behind earth is reached, with more tunnels.", "tiles")
                .native("none");
            b.S(B::EcoRouteDigAhead, A, "Tunnel tiles marked ahead",
                "How many tiles of a tunnel to gold, a Portal or a vault are marked at once.",
                "Original 1: one tile is marked and the keeper waits until it is dug. Higher: several Imps dig one "
                "tunnel together. Not used in attacks.", "tiles");
            b.S(B::EcoRouteWidth, D, "Width of the tunnels",
                "A tunnel to gold, a Portal or a vault is dug this many tiles wide while at least three Imps are spare.", "Earth only. Not used in attacks. Experimental.", "tiles");

            b.G("economy.fixes", Page::Economy, Layout::Rows, "Mining corrections",
                "Corrections of defects of the original computer player's mining.");
            b.S(B::EcoFailedGoldRoute, E, "Recognise failed gold tunnels",
                "A tunnel to gold that cannot arrive (it walks in a circle, or water or lava blocks it without a "
                "bridge) is given up instead of leaving the keeper waiting.",
                "Off: the original, which can wait at an unreachable seam for a long time.");
            b.S(B::EcoGoldSeamAccessCheck, E, "Reachable gold only",
                "A gold tile is marked only when an Imp can reach it.",
                "Off: the original marks gold that Imps can never reach, and those marks then hold back new "
                "searches.");
            b.S(B::EcoCapacityRequestGoldUntag, E, "Room enlargements that stop mining",
                "When a creature asks for more room of one of these, the Imps leave the gold to build it.",
                "Original: every room. Empty: never. Leaving the Treasury in keeps the Imps building more Treasury "
                "when the gold has nowhere to go.");
            b.S(B::EcoGoldStallReleaseTicks, A, "Release stalled gold marks after",
                "When nothing was mined for this long while the keeper needs gold, all its dig marks are removed "
                "and the search starts afresh.", {}, "ticks")
                .native("never");
            b.S(B::EcoFailedDepositRetryTicks, A, "Avoid a failed deposit for",
                "A deposit the keeper failed to reach is ranked last for this long.", {}, "ticks")
                .native("no memory of failures");

            b.G("economy.local_treasury", Page::Economy, Layout::Rows, "Local Treasuries",
                "A small Treasury beside a distant deposit saves the Imps the long walk home with the gold.");
            b.S(B::LtEnabled, E, "Build local Treasuries",
                "The keeper builds a small Treasury beside gold that lies far from its Treasuries.");
            b.S(B::LtMinDistance, E, "When the gold is farther than",
                "The walking distance from the nearest Treasury beyond which a deposit gets its own Treasury.",
                "Lower: more local Treasuries. Higher: only very distant deposits get one. Also decides which "
                "captured Treasuries near gems are kept.", "tiles").dep(B::LtEnabled);
            b.S(B::LtMinTiles, E, "Smallest local Treasury",
                "With less claimed ground than this beside the deposit, the keeper waits for its Imps to claim more.",
                {}, "tiles").dep(B::LtEnabled);
            b.S(B::LtMaxTiles, E, "Largest local Treasury", "The size built when there is ground for it.", {},
                "tiles").dep(B::LtEnabled);
            b.S(B::LtNearHeartDistance, E, "First Treasury at nearby gems",
                "When the keeper needs a new Treasury and a gem seam lies within this distance of its Heart, the "
                "Treasury is built right beside the gems.",
                "The Treasury takes its usual size (Rooms). A short passage connects it when needed.", "tiles")
                .native("not used");
            b.S(B::LtBeforeObjectives, E, "Local Treasury before expansion",
                "A local Treasury that can be built goes before the keeper's expansion goals.",
                "Off: while an expansion goal can be pursued, the Treasury waits, sometimes for thousands of ticks.")
                .dep(B::LtEnabled);
            b.S(B::LtMinDepositTiles, A, "Smallest deposit worth a Treasury",
                "A deposit with less gold than this in its mining area gets no Treasury. Gem seams always count.", {},
                "gold tiles").dep(B::LtEnabled);

            b.G("economy.mining_relief", Page::Economy, Layout::Rows, "Gems and the other work",
                "A gem seam never runs out, so it can keep every Imp busy carrying gold to a far Treasury while "
                "nothing else is dug or claimed.");
            b.S(B::MrEnabled, E, "Pause far gems when rich",
                "While the keeper is rich and other work waits, gems without a nearby Treasury with room are no "
                "longer mined, so the Imps can dig, claim and build.",
                "Gems beside a Treasury with room are always mined. Mining resumes when the gold runs low or no other "
                "work is left. Off: gems are mined whatever else waits.");
            b.S(B::MrHaulDistanceTiles, A, "A Treasury counts as near within",
                "Gems with a Treasury that has room within this distance are never paused.",
                "Lower: more gems count as far and are paused. Higher: longer walks with the gold are accepted.",
                "tiles").dep(B::MrEnabled);
            b.S(B::MrReserveGold, E, "Pause only with at least",
                "Far gems are paused only while the keeper holds this much gold.",
                "Lower: the Imps are freed sooner. Higher: the keeper hoards more first.", "gold").dep(B::MrEnabled);
            b.S(B::MrResumeGold, E, "Resume below",
                "Mining resumes when the gold falls below this. Keep it below the amount above.", {}, "gold")
                .dep(B::MrEnabled);
            b.S(B::MrCheckIntervalTicks, A, "Judge the situation every", {}, {}, "ticks").dep(B::MrEnabled);

            b.G("economy.cover", Page::Economy, Layout::Rows, "Imp safety at gems",
                "Imps mining near enemy creatures are easy targets.");
            b.S(B::CoverEnabled, E, "Don't mine under enemy fire",
                "Gems and gold within the reach of enemy creatures' firing positions are not marked for digging.",
                "Off: Imps are sent to mine there and get shot, as in earlier versions.");
            b.S(B::CoverRangeMarginTiles, A, "Safety margin",
                "Added to an enemy creature's attack range when the keeper judges what is in reach.",
                "Higher: more caution, a safe side is found less often.", "tiles").dep(B::CoverEnabled);
            b.S(B::CoverMemoryTicks, A, "Remember a firing position for",
                "How long a place where an enemy creature was seen keeps counting.",
                "0: only creatures seen at that moment count.", "ticks").dep(B::CoverEnabled);
        }

        // ---------------------------------------------------------------------------------------------------------
        void rooms(Builder &b) {
            b.G("rooms.sizes", Page::Rooms, Layout::RoomSizes, "Room sizes",
                "How many tiles the keeper asks for when it plans each room. Small rooms are cheap and built early; "
                "large ones work better but cost more and need more space. Creatures may later ask for a room to be "
                "enlarged.");
            for (const auto &d : B::descriptors) {
                if (sectionOf(d.id) != "rooms.size") continue;
                const std::string name = itemDisplayName(ItemSpace::Rooms, d.room);
                // The Guard Room is sized like every room; where it stands is in Defence.
                const std::string more = d.room == 9 ? "Also a Guard Room a creature asks for. Where it stands: "
                                                       "Guard Room placement (Defence)." : std::string();
                b.S(d.id, E, name, "The tiles of a new " + name + ".", more, "tiles").native("default size").item(d.room);
            }
            b.S(B::RoomAreaDefault, E, "Default size", "The size of every room above that is left at Original.",
                "Changes all those rooms at once; prefer the sizes of single rooms.", "tiles");

            b.G("rooms.order", Page::Rooms, Layout::BuildOrder, "Building order",
                "The order in which the keeper builds its rooms, and which requests of its creatures it answers.");
            b.S(B::PriOrder, E, "Room order",
                "Rooms are built in this order; a room the map does not allow, or one the keeper already has, is "
                "skipped.",
                "Rooms you leave out follow in the original order. Original: Treasury, Lair, Hatchery, Library, "
                "Training Room, Workshop, Prison, Torture Chamber, Temple, Graveyard, Casino, Combat Pit. The original "
                "never builds a Guard Room from its order: add it here to have one built at its place, up to the "
                "number set in Guard Room placement (Defence).");

            // The answers to creatures' requests, a subsection of their own below the building order. A presentation
            // choice only: the entries and their effect are the same wherever they are shown.
            b.G("rooms.requests", Page::Rooms, Layout::Rows, "Creature requests",
                "Controls how the Keeper responds when creatures request new rooms or more room space.");
            b.S(B::PriBasicRooms, E, "Basic rooms first",
                "While one of these rooms is missing, creatures' requests for any other room wait.",
                "Empty: no room waits for another.");
            b.S(B::PriAllowedCreatureRequests, E, "Build a missing room on request",
                "A creature that wants a room the keeper lacks gets it built only if that room is listed here.",
                "Original: every room. Empty: such requests are ignored and the room order alone decides.");
            b.S(B::PriAllowedExpansionRequests, E, "Enlarge a room on request",
                "A creature that finds a room too small gets it enlarged only if that room is listed here.",
                "Original: every room. Empty: rooms are never enlarged on request.");

            b.G("rooms.construction", Page::Rooms, Layout::Rows, "Construction");
            b.S(B::ConInitialTilesPercent, E, "Start a room when it can pay for",
                "The share of a room's price the keeper must hold before it starts building.",
                "Original 100: the whole room. 50: a room is started with half its price and finished from the "
                "income that follows. With free room tiles (General) a lower share is a larger advantage.", "%");
            b.S(B::ConStartTiles, D, "Start a room with the gold for so many tiles",
                "A room is begun as soon as this many of its tiles can be paid; the rest follows with the gold.", "0: the share above decides. Experimental.", "tiles");
            b.S(B::ConStorageRecovery, E, "Recover from gold storage deadlocks",
                "Build or enlarge the Treasury first when a room needs more gold than the keeper can store.",
                "Gold is kept only in the Dungeon Heart and on Treasury tiles. A room whose starting cost is above "
                "that limit can never be started, and the original computer player then stops building. On: the "
                "keeper builds the Treasury first, or enlarges it by the tiles the room needs, and returns to the "
                "building order; a room nothing can make affordable is skipped. The expansion requests of creatures "
                "are a separate setting and are not asked.");
            b.S(B::ConGuardRoom, E, "Build Guard Rooms",
                "The keeper may build Guard Rooms: at their place in the room order, and when a creature asks.",
                "Off: no Guard Room is built, and one already planned is cancelled; existing ones stay.");

            b.G("rooms.placement", Page::Rooms, Layout::Rows, "Placement");
            b.S(B::PlcHeartCentred, E, "Keep the dungeon around the Heart",
                "New rooms are placed as near the Dungeon Heart as possible.",
                "Off: the original search from a random room, which can make a far-away captured Portal a second "
                "centre of the dungeon.");
            b.S(B::PlcValidatePlots, E, "Only buildable sites",
                "A room site is taken only when every tile of it can be dug and built on.",
                "Off: the original also accepts gems, rock and the map edge, and a room can then wait for such a "
                "tile for ever.");
            b.S(B::PlcExtendedConnectionTiles, E, "Use farther sites, with a passage up to",
                "When no site is free beside the existing rooms, free ground farther away is used and connected by "
                "a passage of at most this length.",
                "The nearest site to the Heart with the shortest passage wins.", "tiles")
                .native("no farther sites");
            b.S(B::PlcPassageHeroLand, E, "Passage over hero land",
                "When no other site exists, the passage may cross hero land where no hostile fighter stands.",
                "The room itself is never placed on hero land. Hero doors and traps on the way are handled by the "
                "Expansion settings.");
            b.S(B::PlcPlotStallTicks, A, "Move a stuck room after",
                "A room site where nothing was dug or built for this long is planned again elsewhere. Waiting for "
                "gold does not count.", {}, "ticks")
                .native("waits without limit").dep(B::PlcValidatePlots);
            b.S(B::PlcOpenHeartRing, A, "Passage through the Heart's walls",
                "Routes to gold, sites and objectives may open one tile of the walls around the Heart.");
            b.S(B::PlcFullSizeSites, E, "Full-size rooms first",
                "A site smaller than the room's size (Room sizes) is not taken while a full-size site exists within "
                "reach, even farther away.",
                "A smaller room is the last resort, and is completed later when Complete undersized rooms is on. "
                "Off: the first site found is taken, even when it is smaller.");
            b.S(B::PlcFarConnectionTiles, E, "Look as far as",
                "Before a smaller room is accepted, the keeper looks for a full-size site this far away, at the end "
                "of a corridor it digs.",
                "Lower: smaller rooms sooner. Higher: full-size rooms farther away, with longer corridors.", "tiles")
                .native("no far search").dep(B::PlcFullSizeSites);
            b.S(B::PlcNeutralRoomClaimTicks, E, "Stop waiting for a free room after",
                "The original keeper builds no room of a type while it tries to claim a neutral room of that type "
                "nearby. When that room cannot be reached, it would wait for ever.",
                "After this long the keeper builds the room itself. Lower: its own rooms sooner, fewer free rooms "
                "claimed.", "ticks").native("waits without limit");
            b.S(B::PlcClearOwnDevices, E, "Sell own doors and traps in the way",
                "A door or trap of the keeper standing on a planned room tile is sold, and the tile is built.",
                "Off: such a tile is never built and cannot be part of a room site.");

            b.G("rooms.narrow", Page::Rooms, Layout::Rows, "Rooms one tile wide (experimental)",
                "Furniture stands along reinforced walls and rock. A room one tile wide along such a wall gives places for a fraction of the gold.");
            b.S(B::NrWorkshop, D, "Workshop one tile wide",
                "Built along the outside of the wall around the Dungeon Heart where there is room, else in a straight line along another good wall.",
                "Without such a place the Workshop is built in its usual size. Needs the room placement around the Heart. Experimental.").native("Off");
            b.S(B::NrTortureChamber, D, "Torture Chamber one tile wide",
                "Built in a straight line along a good wall, never at the Dungeon Heart.",
                "Without such a place it is built in its usual size. Needs the room placement around the Heart. Experimental.").native("Off");
            b.S(B::NrHeartRing, D, "Workshop around the Heart",
                "The Workshop may go on around the corners of the Heart wall.",
                "Off: it stays on one side.").dep(B::NrWorkshop);
            b.S(B::NrFirstTiles, D, "Tiles to begin with",
                "So many tiles are paid for and built first.",
                {}, "tiles");
            b.S(B::NrStepTiles, D, "Tiles in a step",
                "The room grows by this many tiles at a time.",
                {}, "tiles");
            b.S(B::NrLengthTiles, D, "Length of a straight room",
                "The most tiles of a straight one.",
                {}, "tiles");
            b.S(B::NrMaximumTiles, D, "Length around the Heart",
                "The most tiles of a Workshop around the Heart.",
                "32 is the whole way round.", "tiles").dep(B::NrHeartRing);
            b.S(B::NrSparePlaces, D, "Free places to keep",
                "The room grows when it has fewer free places than this for the creatures it attracts.",
                "Trolls and Bile Demons for the Workshop, Mistresses for the Torture Chamber. Also when a creature finds the room full.", "places");
            b.S(B::NrWallWaitTicks, D, "Wait for the wall",
                "The third tile waits this long for Imps to reinforce the wall behind the room.",
                "A wall that is ready needs no wait.", "ticks");

            b.G("rooms.upkeep", Page::Rooms, Layout::Rows, "Repairs and completion",
                "The original keeper never looks at a room again once it is built. With these settings it repairs "
                "rooms that lost tiles and completes rooms that are smaller than their size, one room at a time, at "
                "the ordinary price.");
            b.S(B::UpRestoreDamaged, E, "Repair damaged rooms",
                "A room that lost tiles to an enemy gets its ground back.",
                "Rooms the keeper sells itself are not repaired. Off: a damaged room stays as it is.");
            b.S(B::UpExpandUndersized, E, "Complete undersized rooms",
                "A room smaller or narrower than its size (Room sizes) is completed to it.",
                "Covers partly built rooms and rooms the map gave the keeper. A room is never made smaller. Local "
                "Treasuries keep their own size.");
            b.S(B::UpCheckIntervalTicks, A, "Look at the rooms every", {}, {}, "ticks");
            b.S(B::UpQuietTicks, E, "Repair only after a quiet time of",
                "A room is repaired only when it has lost no tile for this long, so that tiles are not rebuilt under "
                "an attack.",
                "Lower: quicker repairs, more tiles lost again. Higher: the room stays damaged longer.", "ticks")
                .dep(B::UpRestoreDamaged);
            b.S(B::UpSafeDistanceTiles, E, "No work with enemies within",
                "No room is repaired or completed while a hostile fighter stands this close to it.", {}, "tiles");
            // The rooms a growth waits for (0.9.0). The language file gives the texts; these are the fallback.
            b.S(B::UpRequiredRooms, E, "Required rooms before expansion",
                "Build the selected rooms before expanding undersized rooms.")
                .dep(B::UpExpandUndersized);
            b.S(B::UpPreferCombatPit, E, "Wait for a Combat Pit when available",
                "For Training Room or Combat Pit, wait for a Combat Pit while the Keeper can build one.")
                .dep(B::UpExpandUndersized);
            b.S(B::UpRequiredWaitTicks, A, "Maximum wait for required rooms",
                "Stop waiting for a required room that has not been built after this long.", {}, "ticks")
                .dep(B::UpExpandUndersized);
            // Rooms lost completely, rooms the creatures cannot reach. The language file gives the texts.
            b.S(B::UpRebuildDestroyed, E, "Rebuild destroyed rooms",
                "Build a room lost completely again, at its old place when that ground is still the Keeper's, reachable "
                "and safe, otherwise elsewhere after a while.",
                "Only while the room type has fewer tiles than before the loss. Lair, Hatchery and Treasury go first.");
            b.S(B::UpDisposeBridges, E, "Remove unnecessary bridges",
                "Sell the keeper's bridges that no longer lead anywhere.",
                "A bridge stays while it is the way to land, rooms, gold, a goal or an enemy, or saves a long way round.")
                .native("Off");
            b.S(B::UpRestoreAccess, E, "Restore access to cut-off rooms",
                "Dig, bridge or break through to a room the creatures can no longer reach.",
                "A Treasury the Imps still reach is not cut off. A cut-off room is never the start of a new route.");
            b.S(B::UpRebuildIsolated, E, "Rebuild cut-off rooms elsewhere",
                "When access to a room of these types cannot be restored, build one in the connected dungeon if the type "
                "is needed there.");
            b.S(B::UpRebuildElsewhereTicks, A, "Rebuild elsewhere after",
                "How long a destroyed room waits for its old place, and a cut-off room for its access, before it is built "
                "elsewhere.", {}, "ticks");

            b.G("rooms.captured", Page::Rooms, Layout::Rows, "Captured rooms");
            b.S(B::CapSellEnemy, E, "Sell rooms captured from enemies",
                "Rooms taken from hostile keepers or the heroes are sold for gold.",
                "Off: they are kept, as the original keeper keeps them.");
            b.S(B::CapSellNeutral, E, "Sell captured neutral rooms",
                "Neutral rooms the keeper claims are sold. Rooms of a defeated keeper become neutral.");
            b.S(B::CapKeepGoldTreasury, E, "Keep captured Treasuries near gems",
                "A captured Treasury close to a gem seam is kept so the Imps can store the gold they mine there.",
                "How close: the local Treasury distance (Economy).");
            b.S(B::CapCheckIntervalTicks, A, "Look for captured rooms every",
                "A capture is noticed at the next look, and the sale starts at once.", {}, "ticks");
        }

        // ---------------------------------------------------------------------------------------------------------
        void requirementsFor(Builder &b, int objective) {
            for (const auto &d : B::descriptors) {
                const std::string_view section = sectionOf(d.id);
                const std::string_view base = "expansion.requirements";
                if (!section.starts_with(base)) continue;
                const std::string_view suffix = section.size() > base.size() ? section.substr(base.size() + 1) : "";
                if (int(suffix.empty() ? 0 : B::objectiveByName(suffix)) != objective) continue;
                const std::string_view key = keyOf(d.id);
                const char *unit = "";
                std::string label, summary;
                if (key == "required_rooms") {
                    label = "Rooms: all of";
                    summary = "Every listed room the keeper can build must exist.";
                } else if (key == "required_rooms2") {
                    label = "Rooms: one of";
                    summary = "At least one listed room must exist.";
                } else if (key == "required_rooms3") {
                    label = "Rooms: and one of";
                    summary = "At least one room of this second group must exist.";
                } else if (key == "minimum_creatures") {
                    label = "Fighters";
                    summary = "Combat creatures the keeper must have (no Imps, no unconscious or captive ones).";
                    unit = "creatures";
                } else if (key == "minimum_average_level") {
                    label = "Average level";
                    summary = "The average level its fighters must reach.";
                    unit = "level";
                } else if (key == "available_after_ticks") {
                    label = "Not before";
                    summary = "Game ticks since the match began before this goal may start.";
                    unit = "ticks";
                } else if (key == "take_guarded") {
                    label = "Take guarded ones";
                    summary = "Off: a guarded target of this goal is never taken; unguarded ones are.";
                } else if (key == "guarded_minimum_creatures") {
                    label = "Fighters if guarded";
                    summary = "Replaces the fighters a guarded goal needs (Guarded goals) for this goal.";
                    unit = "creatures";
                } else if (key == "guarded_minimum_average_level") {
                    label = "Level if guarded";
                    summary = "Replaces the average level a guarded goal needs for this goal.";
                    unit = "level";
                }
                const bool listing = key.starts_with("required_rooms");
                // Portals: the common requirements do not apply; their rooms are the stages of staged Portals.
                const bool common = objective == 0 || (objective == 1 && (listing || key.starts_with("minimum")));
                const char *native = common
                    ? "nothing asked"
                    : (listing || key == "minimum_creatures" || key == "minimum_average_level") ? "as for every goal"
                    : key == "take_guarded" ? "yes"
                    : key == "available_after_ticks" ? "from the start" : "as for guarded goals";
                b.S(d.id, E, label, summary, {}, unit).native(native).item(objective);
            }
        }

        void expansion(Builder &b) {
            b.G("expansion.goals", Page::Expansion, Layout::ObjectiveRanks, "Expansion goals",
                "What the keeper reaches out for beyond its dungeon, and in which order. Drag goals between the "
                "ranks: rank 1 is pursued first, goals of one rank are equals and the nearest is taken. A goal left "
                "out is never pursued.");
            b.S(B::ExpObjectives, E, "Goals", "The goals the keeper pursues beyond its dungeon.",
                "Original: no expansion step; the keeper reaches Portals and gold only by the original rules. "
                "Gold is served by the original gold search: leaving it out stops that search.");
            const std::pair<B::Id, const char *> ranks[] = {
                {B::PrPortal, "Portals"}, {B::PrInfiniteGold, "Gem seams"}, {B::PrFiniteGold, "Gold"},
                {B::PrManaVault, "Mana Vaults"}, {B::PrNeutralCreature, "Neutral creatures"},
                {B::PrMagicItem, "Magic items"}};
            for (const auto &[id, name] : ranks)
                b.S(id, E, std::string("Rank of ") + name, "1 is the highest rank.", {}, "rank")
                    .native("its place in the list").item(int(B::objectiveByName(keyOf(id))));
            b.S(B::PrAttack, E, "Rank of attacks",
                "Where an attack stands among the goals: goals of a better rank are started before an attack is "
                "planned.",
                "Original (or 1): an attack goes before everything, as in the original game. 7: economy and "
                "expansion before any attack. A goal waiting for its requirements holds no attack back.", "rank")
                .native("before every goal");

            b.G("expansion.distances", Page::Expansion, Layout::Rows, "How far",
                "Measured from the nearest room of the keeper.");
            b.S(B::ExpPortalMaxDistance, E, "Portals within", "A neutral Portal farther away is not a goal.", {},
                "tiles");
            b.S(B::ExpInfiniteGoldMaxDistance, E, "Gem seams within", "A gem seam farther away is not a goal.", {},
                "tiles");
            b.S(B::ExpInfiniteGoldDeposits, E, "Gem seams to work",
                "The keeper connects gem seams until it works this many.", "All: every seam in range.");
            b.S(B::ExpManaVaultMaxDistance, E, "Mana Vaults within", "Imps claim an unclaimed Mana Vault this near.",
                {}, "tiles");
            b.S(B::ExpNeutralCreatureMaxDistance, E, "Neutral creatures within",
                "The keeper extends its land toward a neutral creature this near; the game converts it once the "
                "land reaches it. A neutral creature held in a Prison is freed by capturing the Prison.", {},
                "tiles");
            b.S(B::ExpMagicItemMaxDistance, E, "Magic items within",
                "Imps carry home an unclaimed magic item this near. Only while the keeper has a Library.", {},
                "tiles");

            b.G("expansion.timing", Page::Expansion, Layout::Rows, "Expansion and building",
                "The keeper has one task at a time for routes and rooms.");
            b.S(B::ExpYieldTicks, E, "Give room building a turn after",
                "When an expansion route has kept the keeper busy this long, it pauses so that rooms can be planned "
                "and built. The route is taken up again afterwards.", {}, "ticks")
                .native("never; a route runs to its end");
            b.S(B::ExpYieldAfterWall, E, "Finish a wall first",
                "A route whose Imps are digging through a hostile wall pauses only once the wall is open, waiting at "
                "most as long again as the turn above.").dep(B::ExpYieldTicks);
            b.S(B::ExpCheckIntervalTicks, A, "Look at the goals every",
                "Between two looks the keeper plans rooms as the original does. Gold is not delayed by it.", {},
                "ticks");
            b.S(B::ExpRetryTicks, A, "Retry a failed goal after",
                "A goal whose route failed is passed over for this long.", {}, "ticks");

            b.G("expansion.portals", Page::Expansion, Layout::PortalStages, "Rooms before more Portals",
                "Before taking another Portal, the keeper builds the rooms listed for the number of Portals it "
                "already owns. Its first Portal is never held back.");
            b.S(B::ExpStagedPortals, E, "Build rooms before taking more Portals",
                "Each further Portal waits for the rooms of its stage.",
                "Off: every reachable Portal is taken at once. A room the keeper cannot build yet is not waited for, "
                "and gold, gems and Mana Vaults are never held back by a stage.");
            for (const auto &d : B::descriptors) {
                const std::string_view section = sectionOf(d.id);
                if (!section.starts_with("expansion.portal_requirements.owned_")) continue;
                const int stage = section.back() - '0';
                const std::string_view key = keyOf(d.id);
                const std::string when = stage == 1 ? "with one Portal" : stage == 2 ? "with two Portals"
                                                                                       : "with three or more Portals";
                if (key == "required_rooms")
                    b.S(d.id, E, "All of", "Every listed room must exist, " + when + ".").item(stage).dep(B::ExpStagedPortals);
                else if (key == "required_rooms2")
                    b.S(d.id, E, "One of", "At least one listed room must exist, " + when + ".").item(stage).dep(B::ExpStagedPortals);
                else
                    b.S(d.id, E, "And one of", "At least one room of this second group, " + when + ".").item(stage).dep(B::ExpStagedPortals);
            }

            b.G("expansion.requirements", Page::Expansion, Layout::Requirements, "Requirements per goal",
                "What the keeper must have before it starts a goal. The first column applies to every goal; a value "
                "of a goal replaces it. The rooms for Portals are set above, and gold follows the original rules.");
            for (int objective : {0, 1, 2, 4, 5, 6}) requirementsFor(b, objective);

            b.G("expansion.guarded", Page::Expansion, Layout::Rows, "Guarded goals",
                "A goal guarded by hostile creatures needs an army.");
            b.S(B::ExpGuardedObjectives, E, "Check the guards first",
                "A guarded goal is attempted only when the keeper's army is ready for it.",
                "Off: guards are not looked at.");
            b.S(B::ExpGuardedMinCreatures, E, "Fighters needed (at least)", "Combat creatures the keeper must have.",
                "6 needs 6, unlike \"Attack with more than\", where 5 needs 6.", "creatures")
                .dep(B::ExpGuardedObjectives);
            b.S(B::ExpGuardedMinAverageLevel, E, "Average level needed",
                "The average level of its strongest fighters, as many as are needed above.",
                "Weaker newcomers do not lower it. Attack routes past heroes and traps are judged the same way.",
                "level").dep(B::ExpGuardedObjectives);
            b.S(B::ExpGuardedRoomsAll, E, "Rooms needed: all of", "Every listed room must exist.")
                .dep(B::ExpGuardedObjectives);
            b.S(B::ExpGuardedRoomsAny2, E, "Rooms needed: one of", "At least one listed room must exist.")
                .dep(B::ExpGuardedObjectives);
            b.S(B::ExpGuardedRoomsAny3, E, "Rooms needed: and one of",
                "At least one room of this second group must exist.").dep(B::ExpGuardedObjectives);
            b.S(B::GpKeepReady, E, "Keep going while strong enough",
                "Once started, an operation goes on while the keeper still has enough fighters, the unconscious "
                "ones included.",
                "Off: the operation stops the moment the numbers drop, even when nobody was lost.")
                .dep(B::ExpGuardedObjectives);
            b.S(B::GpKeepFightersPercent, E, "Keep going with",
                "A running operation goes on while this share of the needed fighters remains, whatever their level.",
                "Lower: operations are seen through more often. Real losses still trigger the retreat rules.",
                "% of fighters").native("strong enough only").dep(B::ExpGuardedObjectives);
            b.S(B::ExpGuardWalkTiles, A, "Guard distance",
                "How far from the goal or its path a hostile creature may stand and still count as a guard.", {},
                "tiles").dep(B::ExpGuardedObjectives);
            b.S(B::GpRetryTicks, A, "Try an unready goal again after",
                "How long a goal that the army was not ready for is passed over. Short keeps its rank.", {}, "ticks")
                .native("the general retry time").dep(B::ExpGuardedObjectives);

            b.G("expansion.route", Page::Expansion, Layout::Rows, "Route planning",
                "How the keeper finds its way to a goal, to gold and to an enemy.");
            b.S(B::RtPlanner, E, "Plan routes",
                "Routes are planned over the whole map, weighing digging, walking, bridges, hostile doors and walls.",
                "Off: the original walks a straight line and follows the walls it meets.");
            b.S(B::RtTileLength, E, "Prefer short routes",
                "A cost added for every tile of a route, the keeper's own floor too.",
                "Original: none, so a long way over the keeper's own land is almost free. Higher: shorter ways, with "
                "more digging and more doors and walls broken on them.", "cost per tile")
                .native("none").dep(B::RtPlanner);
            b.S(B::RtPassageDetour, E, "Use a passage instead of breaking a wall",
                "When a route would break a hostile wall, a way round it through doors and open ground is taken if "
                "it is at most this many tiles longer.", {}, "tiles")
                .native("the costs alone decide").dep(B::RtPlanner);
            // The progress limit of every route, the attack routes with their bridges included, sits with the route
            // planning.
            b.S(B::ExpStallTicks, A, "Give up a route that stands still for",
                "A route whose front has not moved for this long is given up and counts as failed.", {}, "ticks");
            const std::tuple<B::Id, const char *, const char *> costs[] = {
                {B::RtOpenGround, "Cost: open ground", "Walkable ground that is not the keeper's."},
                {B::RtEarth, "Cost: earth", "A tile that has to be dug. Lower: more shortcuts through earth."},
                {B::RtGold, "Cost: gold", "Gold on the way; a little cheaper than earth, since digging it pays."},
                {B::RtWaterBridge, "Cost: water", "Water that needs a bridge tile."},
                {B::RtLavaBridge, "Cost: lava", "Lava that needs a stone bridge tile."},
                {B::RtHostileFloor, "Cost: hero floor", "Floor of the heroes (with Break through hero doors)."},
                {B::RtHostileDoor, "Cost: hero door", "Higher: longer ways round before a door is broken."},
                {B::RtHostileWall, "Cost: hostile wall",
                 "A destructible wall of the heroes or of the attacked keeper. Original: such walls are closed."},
                {B::RtGuardedTile, "Cost: near hostile fighters",
                 "Ground within the reach of a garrison. Original: garrisons are not seen."},
                {B::RtGuardReachTiles, "Reach of a garrison", "Tiles around a hostile fighter that count as near."},
                {B::RtBend, "Cost: a bend", "A turn on a dug or bridged tile. Higher: straighter tunnels."},
                {B::RtBesideOwnFloor, "Cost: beside own floor",
                 "A dug tile alongside the keeper's own floor; keeps it from digging a second corridor beside one "
                 "it has."}};
            for (const auto &[id, label, summary] : costs) {
                auto ref = b.S(id, A, label, summary).dep(B::RtPlanner);
                if (id == B::RtHostileWall) ref.native("closed");
                if (id == B::RtGuardedTile) ref.native("no cost");
                if (id == B::RtGuardReachTiles) b.c.settings.back().unit = "tiles";
            }

            b.G("expansion.door_breach", Page::Expansion, Layout::Rows, "Hero doors",
                "Goals behind hero land: fighters are dropped at the doors on the way.");
            b.S(B::DbEnabled, E, "Break through hero doors",
                "Routes may enter hero land; fighters are dropped to break the doors on the way.",
                "Off: hero land is never entered, and a goal beside it is not started.");
            b.S(B::DbFightersUndefended, E, "Fighters for an undefended door", {}, {}, "creatures").dep(B::DbEnabled);
            b.S(B::DbFightersDefended, E, "Fighters for a defended door", "At least this many.", {}, "creatures")
                .dep(B::DbEnabled);
            b.S(B::DbFightersMax, E, "Most fighters per door", "Reinforcements included.", {}, "creatures")
                .dep(B::DbEnabled);
            b.S(B::DbSuperiorityPercent, E, "Strength wanted",
                "The fighters' strength should reach this share of the defenders'; more are added up to the most "
                "per door.",
                "If that is not enough, the fighters at hand go anyway. The same share decides a retreat.", "%")
                .dep(B::DbEnabled);
            b.S(B::DbMinimumHealthPercent, E, "Fighters' health at least", {}, {}, "%").dep(B::DbEnabled);
            b.S(B::DbEscalations, E, "Reinforcements",
                "How many times one more fighter is sent when the door takes no damage.").dep(B::DbEnabled);
            b.S(B::DbCallToArms, E, "Call to Arms at the door",
                "After the last reinforcement fails, the keeper may cast Call to Arms beside the door once.")
                .choices({"Never", "After the last reinforcement"}).dep(B::DbEnabled);
            b.S(B::DbFullParty, E, "Send the full party",
                "The planned number of fighters is sent: those at hand at once, the others as soon as they are free, "
                "from training and jobs too.",
                "Off: only the fighters at hand when the operation starts.").dep(B::DbEnabled);
            b.S(B::DbMilitaryWaitWhenShort, E, "Wait for the army only when short",
                "While an attack or a Call to Arms runs, an operation waits only if its party cannot be completed.",
                "Off: once the keeper has planned its first attack, every operation waits.").dep(B::DbEnabled);
            b.S(B::DbDefenceSteps, A, "Defender distance",
                "Heroes that can walk to the door within this many steps count as its defenders.", {}, "tiles")
                .dep(B::DbEnabled);
            b.S(B::DbEngageTicks, A, "Reinforce after",
                "When the door has taken no damage for this long, one more fighter is sent.", {}, "ticks")
                .dep(B::DbEnabled);
            b.S(B::DbLimitTicks, A, "Longest wait at one door", {}, {}, "ticks").dep(B::DbEnabled);
            b.S(B::DbMilitaryWaitTicks, A, "Wait for the army at most",
                "While an attack, a Call to Arms or a defence runs, an operation waits this long, then goes on with "
                "the fighters left free.", {}, "ticks")
                .native("without limit").dep(B::DbEnabled);
            b.S(B::DbIdleRedropTicks, A, "Drop idle fighters again after",
                "Fighters of the party that stand idle this long are dropped beside the target again.", {}, "ticks")
                .native("never").dep(B::DbEnabled);

            b.G("expansion.devices", Page::Expansion, Layout::Rows, "Hostile traps and magic doors");
            b.S(B::DevAvoid, E, "Avoid traps on routes", "Routes go round the reach of hostile traps.");
            b.S(B::DevSuspendMining, E, "Don't mine within trap reach",
                "Gold and gems a hostile trap covers are not marked for digging.");
            b.S(B::DevRemoval, E, "Destroy traps in the way",
                "Fighters are sent to destroy a hostile trap whose reach covers the route.",
                "Off: no trap is attacked, and a route through a trap's reach walks on.");
            b.S(B::DevAttackingDoors, E, "Treat magic doors as traps",
                "A hostile magic door guards like a trap: routes avoid it and heroes' magic doors are destroyed.");
            b.S(B::DevDeviceDefence, E, "Full party against traps",
                "Every fighter at hand goes against a trap; against a Fear Trap fearless creatures go first.",
                "Off: the party is sized by the door rules alone.");
            b.S(B::DevBridgeToDevice, E, "Bridge to traps across water",
                "A route goes on building its bridge until fighters can be dropped at a trap beyond water.");
            b.S(B::DevDropInSight, E, "Drop fighters within sight of the trap",
                "Fighters are dropped only where they and the trap see each other: within 4 tiles, with no rock, "
                "gold or closed door between. Until then the route keeps digging, bridging and claiming towards it.",
                "Off: fighters may be dropped behind a wall, where they never notice the trap.")
                .dep(B::DevRemoval);
            b.S(B::DevThreatenedTile, A, "Cost: within trap reach",
                "Added for a step inside a trap's reach. 0: no detour.").dep(B::DevAvoid);
            b.S(B::DevDropSteps, A, "Drop distance",
                "Fighters are dropped on the keeper's tile nearest the trap, at most its reach plus this many steps.",
                {}, "tiles").dep(B::DevRemoval);
            b.S(B::DevWorkingPositions, A, "Protect gem mining positions",
                "The tiles from which Imps would mine a gem seam are judged for guards and traps too.");
            b.S(B::DevPlannedGround, A, "Judge planned tunnels",
                "A trap that will see a tunnel once it is dug counts as guarding it already.");
        }

        // ---------------------------------------------------------------------------------------------------------
        void creatures(Builder &b) {
            // What both rule sets share: the pace of removals.
            b.G("creatures.removal", Page::Creatures, Layout::Rows, "Unwanted creatures: shared settings",
                "These settings apply to both rule sets below: Portal expulsions and Temple sacrifices.");
            b.S(B::ExpelReplenishTicks, E, "Time between removals",
                "After a creature is expelled or sacrificed the keeper waits this long, or until the army is back to "
                "its previous size.",
                "Holds for the Portal and for the Temple. The first removal does not wait, and neither does an "
                "offering that completes a recipe or continues one whose other ingredients are at hand.", "ticks")
                .native("no wait");

            b.G("creatures.expel", Page::Creatures, Layout::CreatureRules, "Creature removal before the Temple",
                "Creatures the keeper sends away through the Portal: always, once certain rooms exist, or when there are "
                "too many of a kind. The weakest go first; a creature in a fight stays until it is over.");
            b.S(B::ExpelAlways, E, "Always expel", "Creatures of these kinds are sent away as soon as they come.");
            for (const auto &d : B::descriptors) {
                const std::string_view section = sectionOf(d.id);
                if (section == "creatures.expel.if_rooms_exist")
                    b.S(d.id, E, "Expel once these rooms exist",
                        "When all these rooms exist, creatures of this kind are expelled; Keep says how many stay.")
                        .native("no rule").item(d.room);
                else if (section == "creatures.expel.keep")
                    b.S(d.id, E, "Keep", "How many stay when the room rule applies.", {}, "creatures")
                        .native("none").item(d.room);
                else if (section == "creatures.expel.maximum")
                    b.S(d.id, E, "At most", "Only the creatures above this number are expelled, whatever the rooms.",
                        {}, "creatures").native("no limit").item(d.room);
            }
            b.S(B::ExpelCheckIntervalTicks, A, "Check for unwanted creatures every",
                "Lower: several unwanted creatures leave in quicker succession.", {}, "ticks");

            // The rules that replace the ones above while the keeper has a working Temple. The language file gives the texts.
            b.G("creatures.sacrifice", Page::Creatures, Layout::TempleRecipes, "Creature removal with a Temple",
                "These rules replace the ones above while the keeper has a working Temple. Unwanted creatures that an "
                "enabled recipe uses are offered in the Temple; the others leave through the Portal.");
            b.S(B::SacEnabled, E, "Enable Temple sacrifices",
                "Offer surplus creatures in the Keeper's own Temple to obtain the creatures of the enabled recipes.")
                .native("Off");
            b.S(B::SacAlways, E, "Creatures set to Remove", "Creatures of these kinds are removed while there is a Temple.")
                .native("none").dep(B::SacEnabled);
            b.S(B::SacExchangeOnly, E, "Creatures set to Exchange only",
                "Creatures of these kinds are offered only to complete an enabled recipe.")
                .native("none").dep(B::SacEnabled);
            for (const auto &d : B::descriptors) {
                if (sectionOf(d.id) == "creatures.sacrifice.maximum")
                    b.S(d.id, E, "Maximum / Keep at least",
                        "Keep: creatures above this number are removed. Exchange only: this many are never exchanged.", {},
                        "creatures")
                        .native("no limit").dep(B::SacEnabled).item(d.room);
                if (sectionOf(d.id) == "creatures.sacrifice.recipes")
                    b.S(d.id, E, d.key, "A Temple recipe.").native("Off").dep(B::SacEnabled).item(d.room);
            }
            b.S(B::SacMaximumLevel, A, "Highest level offered", "Creatures above this level are never offered.", {},
                "level").dep(B::SacEnabled);

            b.G("creatures.rescue", Page::Creatures, Layout::Rows, "Rescue",
                "Unconscious creatures die unless an Imp carries them home.");
            b.S(B::RescueEnabled, E, "Rescue unconscious creatures", "Imps are sent to carry them home.",
                "Off: Imps find them only by chance.");
            b.S(B::RescueDuringCombat, E, "Also during battles",
                "Off: no Imp is sent while any creature of the keeper fights; fewer Imps die, more creatures are "
                "lost.").dep(B::RescueEnabled);
            b.S(B::RescueImpsPerCreature, E, "Imps per creature", {}, {}, "Imps").dep(B::RescueEnabled);
            b.S(B::RescueKeepImps, E, "Imps kept at work", "Imps that are never taken from their work for a rescue.",
                {}, "Imps").dep(B::RescueEnabled);
            b.S(B::RescueMaxDistance, E, "Reach",
                "A body farther than this from the keeper's own ground is not tried.", {}, "tiles")
                .dep(B::RescueEnabled);
            b.S(B::RescueRetryTicks, A, "Send another Imp after",
                "When the body still lies there after this long, another Imp is sent.", {}, "ticks")
                .dep(B::RescueEnabled);

            b.G("creatures.imp_relocation", Page::Creatures, Layout::Rows, "Imps at the work",
                "An Imp looks for work where it stands, so the Imps of a distant gold site do not come back for a "
                "room or a route at the other end of the dungeon.");
            b.S(B::IrEnabled, E, "Carry Imps to the work",
                "When too few Imps are near the room or route the keeper is working on, the hand carries one there.",
                "An idle Imp first, else the farthest. Imps carrying gold or bodies are left alone, and none is "
                "dropped beside an enemy. Off: Imps are never moved for work.");
            b.S(B::IrImpsAtWork, E, "Imps wanted at the work",
                "Higher: more Imps are carried there, fewer stay at the gold.", {}, "Imps").dep(B::IrEnabled);
            b.S(B::IrWorkDistanceTiles, A, "An Imp counts as at work within", {}, {}, "tiles").dep(B::IrEnabled);
            b.S(B::IrCheckIntervalTicks, A, "Look every",
                "One Imp is carried per look. Lower: Imps arrive faster, the hand is busier.", {}, "ticks")
                .dep(B::IrEnabled);

            // Experimental: the Developer tier until the settings have shown their effect in matches.
            b.G("creatures.imp_logistics", Page::Creatures, Layout::Rows, "Imps where work waits (experimental)",
                "The hand fills the free places at every tile that waits for the Imps.");
            b.S(B::IlEnabled, D, "Send Imps where work waits",
                "The hand carries Imps to every tile that waits to be dug or claimed and has room for one more.", "Takes the place of \"Carry Imps to work\". Only idle Imps, Imps on a long way to that tile and spare wall builders are taken. One action of each turn is left for other work. Experimental.").native("Off");
            b.S(B::IlPerImpTicks, D, "Leave a carried Imp alone for",
                "The same Imp is not carried again before this time has passed.", {}, "ticks").dep(B::IlEnabled);
            b.S(B::IlMinimumWalkTiles, D, "Shortest way worth a lift",
                "An Imp nearer to the work than this walks.", {}, "tiles").dep(B::IlEnabled);
            b.S(B::IlMinimumReinforcing, D, "Imps left at the walls",
                "This many Imps go on reinforcing walls.", {}, "Imps").dep(B::IlEnabled);
            b.S(B::IlMovesPerTick, D, "Imps carried in a turn",
                "The most Imps the hand carries in one game turn.", "Each costs one action.", "Imps").dep(B::IlEnabled);
            b.S(B::IlClaimObjectives, D, "Claim Portals to the end",
                "Once the way to a Portal or a Mana Vault is open, Imps are sent to claim it before any other work, until it is taken.", "Without it nobody asks for the claim once the way is open. Only ground an attack waits for goes first.").native("Off").dep(B::IlEnabled);
            b.S(B::IlRealCapacity, D, "Count the work that is really there",
                "An Imp leaves a wall only for work with a free place, close enough to be found at once and not nearly done.", "Idle Imps near the work are left to come by themselves.").native("Off").dep(B::IlEnabled);
            b.S(B::IlMinimumWorkTicks, D, "Least work worth leaving a wall for",
                "The time the work must still last, as estimated from its tiles and the Imps at it.", {}, "ticks").dep(B::IlRealCapacity);
            b.S(B::IlGoldFromWalls, D, "Mine instead of reinforcing when short of gold",
                "While the next room waits for its gold, marked gold takes Imps from the walls as well.", {}).native("Off").dep(B::IlEnabled);

            b.G("creatures.welfare", Page::Creatures, Layout::Rows, "Hunger and pay",
                "A creature eats and takes its pay by itself, but only when it is not busy. Creatures the hand keeps "
                "lifting into training go hungry and unpaid, grow angry and leave. No food, gold or happiness is "
                "created by these settings: the keeper's own chickens and gold are used.");
            b.S(B::WfEnabled, E, "Look after hunger and pay",
                "The keeper notices creatures that are hungry or owed their pay.",
                "Off: the original keeper, which never looks at these needs. The settings below need this.");
            b.S(B::WfHoldNeedy, E, "Leave needy creatures alone",
                "A hungry or unpaid creature is not lifted into training or other jobs while food or gold exists.",
                "Off: such creatures are lifted like any other, again and again.").dep(B::WfEnabled);
            b.S(B::WfCarryHungry, E, "Carry hungry creatures to food",
                "A creature hungry for long is dropped into the nearest Hatchery with chickens.",
                "Off: it walks there when it can.").dep(B::WfEnabled);
            b.S(B::WfCarryUnpaid, E, "Carry unpaid creatures to their pay",
                "A creature owed pay for long is dropped on the nearest Treasury with gold.",
                "Off: it walks there when it can.").dep(B::WfEnabled);
            b.S(B::WfKeepAngryWithRemedy, E, "Feed or pay angry creatures",
                "An angry creature whose main grievance is hunger or pay is carried to food or gold instead of "
                "being thrown out.",
                "Off: the original answer, which on several maps throws it out.").dep(B::WfEnabled);
            b.S(B::WfNeedTicks, E, "Carry after",
                "A creature is carried only when its need has lasted this long; one already walking to its food or "
                "pay gets twice the time.",
                "Lower: the hand helps sooner and more often. Higher: creatures are left to walk.", "ticks")
                .dep(B::WfEnabled);
            b.S(B::WfHoldLimitTicks, A, "Leave alone for at most",
                "A creature whose need lasts longer than this cannot be helped and goes back to training and jobs.",
                {}, "ticks").dep(B::WfEnabled);
            b.S(B::WfCheckIntervalTicks, A, "Look at the creatures every",
                "One creature is carried per look.", {}, "ticks").dep(B::WfEnabled);
            b.S(B::WfCriticalRecovery, E, "Let creatures close to leaving recover",
                "An angry creature, or one about to leave, is not sent into attacks or defence until it has recovered; "
                "a hungry or unpaid one is carried to food or gold at once.",
                "Ordinary dissatisfaction does not count. Off: such creatures are deployed like any other.")
                .dep(B::WfEnabled);

            // A standard mechanic of every profile, off until the player turns it on: the switch and one switch for each
            // elite creature on the page, the conditions among the Advanced settings. The file holds a number for each
            // creature, the order of recruitment; the page sets it by itself (eliteRank).
            b.G("creatures.elite", Page::Creatures, Layout::Rows, "Elite creatures",
                "The game sends one elite creature of each kind to a Keeper whose rooms stand in a certain pattern.");
            b.S(B::ElEnabled, E, "Recruit elite creatures",
                "Arrange rooms in the pattern of each elite creature selected below, and restore them afterwards.",
                "The Keeper pays for every tile, and first needs an ordinary creature of the same kind.").native("Off");
            b.S(B::ElMinimumOrdinary, A, "Ordinary creatures first",
                "Ordinary creatures of the same kind the Keeper has before it builds the pattern.", {}, "creatures").dep(B::ElEnabled);
            b.S(B::ElMinimumCreatures, A, "Smallest army",
                "Creatures the Keeper has before it builds a pattern. Imps do not count.", {}, "creatures").dep(B::ElEnabled);
            b.S(B::ElAfterTicks, A, "Not before",
                "No pattern is begun before this time of the match.", {}, "ticks").dep(B::ElEnabled);
            b.S(B::ElRequiredRooms, A, "Rooms first",
                "Rooms the Keeper has before it builds a pattern.", "A room it may not build on the map is not waited for.").native("none").dep(B::ElEnabled);
            b.S(B::ElGoldReserve, A, "Gold to keep",
                "Gold that must be left after the pattern and the rebuilding are paid.", {}, "gold").dep(B::ElEnabled);
            b.S(B::ElMaximumCost, A, "Highest cost",
                "The most gold a pattern and the rebuilding may cost, refunds counted.", "0: no limit.", "gold").native("no limit").dep(B::ElEnabled);
            b.S(B::ElMaximumDigTiles, A, "Tiles to dig",
                "The most tiles that may have to be dug or claimed for a pattern.", {}, "tiles").dep(B::ElEnabled);
            b.S(B::ElReusedTilesPercent, A, "Existing rooms in the pattern",
                "How much of the pattern must already stand as rooms of its kinds.", {}, "%").dep(B::ElEnabled);
            b.S(B::ElFreeBeds, A, "Free Lair places",
                "Free Lair places there must be while the pattern stands.", "With more creatures without a bed than free places the game sends nobody.", "tiles").dep(B::ElEnabled);
            b.S(B::ElPortalWaitTicks, A, "Portal due within",
                "A pattern is begun only when a Portal is due within this time.", "0: no limit.", "ticks").native("no limit").dep(B::ElEnabled);
            b.S(B::ElWaitLimitTicks, A, "Wait for the creature",
                "How long a finished pattern waits before the rooms are built back.", {}, "ticks").dep(B::ElEnabled);
            b.S(B::ElPrepareLimitTicks, A, "Wait for digging or gold",
                "How long digging, or waiting for gold, may go on without progress.", {}, "ticks").dep(B::ElEnabled);
            b.S(B::ElAttempts, A, "Attempts",
                "Patterns without success that are tried for one elite creature.", {}, "patterns").dep(B::ElEnabled);
            b.S(B::ElRetryTicks, A, "Try again after",
                "The wait before the same pattern is tried again.", {}, "ticks").dep(B::ElEnabled);
            b.S(B::ElDuringAttack, A, "Also during attacks",
                "Begin a pattern also while the army attacks.", {}).native("Off").dep(B::ElEnabled);
            b.S(B::ElCheckIntervalTicks, A, "Look every",
                "How often the Keeper looks for a pattern to build.", {}, "ticks").dep(B::ElEnabled);
            for (const auto &d : B::descriptors)
                if (sectionOf(d.id) == "creatures.elite.priority")
                    b.S(d.id, E, std::string("Elite ") + d.key, "The rooms of its pattern.", "The order of recruitment is set "
                        "automatically.").native("Off").dep(B::ElEnabled).item(d.room);

            b.G("creatures.care", Page::Creatures, Layout::Rows, "Care and discipline");
            b.S(B::FnMakeHappy, E, "Look after unhappy creatures",
                "The keeper answers an unhappy creature by paying, feeding or moving it.",
                "It pays with gold it does not spend: a built-in advantage. Off: unhappy creatures are left alone.");
            b.S(B::FnSlap, E, "Slap working creatures", "Now and then the keeper slaps a working creature.",
                "Off: it never slaps.");
        }

        // ---------------------------------------------------------------------------------------------------------
        void training(Builder &b) {
            b.G("training.main", Page::Training, Layout::Rows, "Training");
            b.S(B::TrnTrainToLevel, E, "Train fighters to level",
                "Fighters are trained until they reach this level.",
                "Separate from the level an attack asks for (Military).", "level")
                .native("the attack level");
            // The Combat Pit's settings are a subsection of their own.
            b.G("training.combat_pit", Page::Training, Layout::Rows, "Combat Pit",
                "How fighters spar in the Combat Pit and when they are taken out of it.");
            b.S(B::TrnCombatPitFirst, E, "Combat Pit before Training Room",
                "A fighter goes to the Combat Pit instead of the Training Room while the keeper has one.",
                "Wounded fighters are not sent to the Pit.");
            b.S(B::TrnPitEvacuateBelowPercent, E, "Evacuate fighters below",
                "Carry wounded fighters out of the Combat Pit when their health falls below this level.",
                "Works during real battles too. Unconscious fighters are rescued separately.", "% HP")
                .native("half health");
            b.S(B::TrnPitPairs, E, "Pair melee fighters in the Combat Pit",
                "Melee fighters are put into the Pit in pairs, ranged fighters in a group of their own, as far apart as "
                "the Pit allows.",
                "Off: each fighter is dropped where there is room.").native("Off");
            b.S(B::TrnPitHeal, E, "Heal fighters in Combat Pit",
                "Cast Heal on wounded fighters during Combat Pit training.",
                "Off: Heal is kept for real combat and prisoners.");
            b.S(B::TrReturnHealthPercent, D, "Return healthy fighters sooner",
                "A fighter with at least this share of its health may be carried to training again before the usual 300 ticks have passed.", "0: never. Experimental.", "% HP");
            b.S(B::TrRedropTicks, D, "Time between two training drops",
                "How long such a fighter is left alone after a drop.", {}, "ticks").dep(B::TrReturnHealthPercent);

            b.G("training.research", Page::Training, Layout::Rows, "Research before training",
                "Researchers train a little, then study until the spells and rooms the keeper needs are known. "
                "Research that is impossible or makes no progress never holds training back for good.");
            b.S(B::ResEnabled, E, "Research before training", "Researchers are kept in the Library.");
            b.S(B::ResCreatures, E, "Researchers", "The creatures that study instead of training.",
                "List only creatures that can research: others would be held back from training for nothing.")
                .dep(B::ResEnabled);
            b.S(B::ResTrainToLevel, E, "Train researchers to level",
                "Below this level a researcher trains; at it, it studies. 1: study from the start.", {}, "level")
                .dep(B::ResEnabled);
            b.S(B::ResRequiredSpells, E, "Spells to research first", {}, {}).dep(B::ResEnabled);
            b.S(B::ResRequiredUpgradedSpells, E, "Spell upgrades to research first",
                "The second research of a spell.").dep(B::ResEnabled);
            b.S(B::ResRequiredRooms, E, "Rooms to research first").dep(B::ResEnabled);
            b.S(B::ResStallTicks, A, "Release researchers when research stalls for",
                "When no research was finished for this long, training goes on until the next one is.", {}, "ticks")
                .dep(B::ResEnabled);
        }

        // ---------------------------------------------------------------------------------------------------------
        void military(Builder &b) {
            b.G("military.readiness", Page::Military, Layout::Rows, "When to attack");
            b.S(B::AttackMinimumCreatures, E, "Attack with more than",
                "The keeper attacks only with more combat-ready creatures than this.",
                "15 needs 16. Higher: larger, later attacks. Lower: earlier, smaller ones.", "creatures");
            b.S(B::AttackMinimumCreatureLevel, E, "Attack level",
                "The level a creature needs to count for an attack.", {}, "level");
            b.S(B::AtkCountCombatReady, E, "Count only ready fighters",
                "Only conscious, free creatures at the attack level count; creatures about to be expelled do not.",
                "Off: the original, which waits until every creature reaches the level.");
            b.S(B::AttackAfterAllRooms, E, "Attack only after all rooms are built");
            b.S(B::AttackAfterResearch, E, "Attack only after all spells are researched");
            b.S(B::AttackOnlyAttackers, E, "Attack only those who attacked it");
            b.S(B::AttackWaitBeforeAgain, A, "Pause between attacks",
                "The pause after an attack, in units of four game ticks. 0: no pause.", {}, "x4 ticks");
            b.S(B::AttackThreatSuperiority, A, "Strength needed against a rival",
                "A rival is attacked only when the keeper's strength reaches this share of the rival's.",
                "100: at least as strong. 200: twice as strong. The Master Keeper's 20 attacks rivals up to five "
                "times stronger. 0: anybody.", "%");

            b.G("military.targets", Page::Military, Layout::Rows, "Where to attack");
            b.S(B::AttackTargetRoom, E, "Target", "The enemy room the attack heads for.")
                .choices({"Dungeon Heart", "A random room", "Its weakest room", "Its strongest room"});
            b.S(B::AttackStartRoom, E, "Start from", "The keeper's own room the attack tunnel starts from.")
                .choices({"Room farthest from own Heart", "A random room", "Own Dungeon Heart",
                          "Room nearest the target"});
            b.S(B::AttackBreachPoints, E, "Tunnels per enemy",
                "How many attack tunnels the keeper digs to one enemy before it reuses them.",
                "Higher: attacks from more sides, more digging.");
            b.S(B::AtkPrimaryOpponent, E, "One enemy at a time",
                "The keeper attacks one rival until it is defeated, and digs no attack tunnels towards the others.",
                "Off: the original, which may attack several rivals at once.");
            b.S(B::AtkPrimaryUnreachableTicks, A, "Change the enemy after no progress for",
                "Only when the attacks make no progress for this long; digging and bridge building count as progress.",
                {}, "ticks").dep(B::AtkPrimaryOpponent);

            b.G("military.routes", Page::Military, Layout::Rows, "Attack routes");
            b.S(B::AtkRoutePlanner, E, "Plan attack tunnels",
                "Attack tunnels are planned to the enemy's border, avoiding the land of other players and heroes.",
                "Off: the original straight tunnel.");
            b.S(B::AtkRouteHeroLand, E, "Attack through hero land",
                "The attack route may cross hero land when that is the cheapest way.").dep(B::AtkRoutePlanner);
            b.S(B::AtkUseOpenRoute, E, "Walk when the way is open",
                "When creatures can already walk to the enemy's Heart, the army goes instead of a new tunnel.");
            b.S(B::AtkFailedRouteRefund, E, "Try again after a failed tunnel",
                "A tunnel that fails is not counted; the keeper pauses and tries another way.");
            b.S(B::AtkPlanResumedTunnels, A, "Plan resumed tunnels",
                "A stored tunnel that is resumed follows the planner's path instead of a straight line.")
                .dep(B::AtkRoutePlanner);
            b.S(B::AtkResumeFirstTunnel, A, "Use a stored tunnel at once",
                "Off: stored tunnels wait at the border until the last one is dug, then all break through together.");

            // The army's settings in subsections of their own: gathering, the frontline, reinforcements, the Call to Arms
            // of an attack, retreat and recovery.
            b.G("military.army", Page::Military, Layout::Rows, "Army gathering",
                "The keeper's hand carries its fighters to the front and gathers them there.");
            b.S(B::ArmyEnabled, E, "Lead the army by hand",
                "The keeper carries its fighters to the front before casting Call to Arms.",
                "Off: Call to Arms alone gathers the army, as in the original.");
            b.S(B::ArmyMinimumLevel, E, "Fighter level", "Weaker creatures stay at home.", {}, "level")
                .native("the attack level").dep(B::ArmyEnabled);
            b.S(B::ArmyMinimumHealthPercent, E, "Fighter health at least", {}, {}, "%").dep(B::ArmyEnabled);
            b.S(B::ArmyMinimumFighters, E, "Fighters an attack needs",
                "With fewer fit fighters (less the reserve) the army waits.", {}, "creatures")
                .native("more than the attack number").dep(B::ArmyEnabled);
            b.S(B::ArmyReserveFighters, E, "Kept at home", "This many fit fighters, the weakest, stay home.", {},
                "creatures").dep(B::ArmyEnabled);
            b.S(B::ArmyMusterPercent, E, "Gathered before the call",
                "Call to Arms is cast when this share of the fighters has arrived.", {}, "%").dep(B::ArmyEnabled);
            b.S(B::ArmyWithoutCall, E, "Attack without Call to Arms",
                "When the spell is not available, the fighters are still carried to the front and attack.",
                "Off: a keeper without the spell never attacks with an army.").dep(B::ArmyEnabled);
            b.S(B::ArmyMusterLimitTicks, A, "Gather at most", "The call is cast after this long in any case.", {},
                "ticks").dep(B::ArmyEnabled);

            b.G("military.frontline", Page::Military, Layout::Rows, "Frontline",
                "Where the army is dropped, with or without Call to Arms.");
            b.S(B::ArmyDropInSight, E, "Drop the army only at a frontline",
                "Fighters are dropped only where they can reach and fight the enemy.",
                "Off: fighters are dropped on the ground nearest the front, even far from any enemy.")
                .dep(B::ArmyEnabled);
            b.S(B::ArmyFrontTiles, A, "Front depth",
                "A fighter this close to the front walks the rest itself.", {}, "tiles").dep(B::ArmyEnabled);
            b.S(B::ArmyContactLimitTicks, E, "Give up an attack without a fight after",
                "An attack in which nobody has fought for this long ends and the army returns.",
                "Lower: a drop that leads nowhere is given up sooner.", "ticks")
                .native("never").dep(B::ArmyEnabled);
            b.S(B::ArmyContactRetryTicks, A, "Do not drop there again for",
                "After an attack without a fight, the army is not dropped at the same place again for this long, "
                "unless a place nearer the enemy or Call to Arms is available.", {}, "ticks")
                .native("no wait").dep(B::ArmyContactLimitTicks);

            b.G("military.reinforcements", Page::Military, Layout::Rows, "Reinforcements",
                "Fighters brought to a running attack.");
            b.S(B::ArmyReinforce, E, "Send reinforcements", "Fighters keep being brought after the call is cast.")
                .dep(B::ArmyEnabled);
            b.S(B::ArmyRedeployTicks, A, "Leave a dropped fighter for",
                "A fighter dropped at the front is not lifted again for this long.", {}, "ticks").dep(B::ArmyEnabled);
            b.S(B::ArmyHandRedeployTicks, A, "Drop idle fighters again after",
                "Without a call nothing leads the fighters on; an idle one is dropped at the front again.", {},
                "ticks").dep(B::ArmyWithoutCall);

            b.G("military.call_to_arms", Page::Military, Layout::Rows, "Call to Arms in attacks",
                "The banner of the keeper's own attack. Its removal rules: Defence, Call to Arms.");
            b.S(B::ArmyCallHoldTicks, A, "Keep the call during battle for",
                "While fighters are engaged, the call is not removed by its timer before this. 0: the timer alone.",
                {}, "ticks").dep(B::ArmyEnabled);

            b.G("military.retreat", Page::Military, Layout::Rows, "Retreat and recovery",
                "Operations against doors, traps and guarded goals, and full offensives against rival keepers.");
            b.S(B::RetEnabled, E, "Retreat from failing operations",
                "After losses the party is compared with the enemy; when it is too weak, the fighters are carried "
                "home.", "Off: the fighters stay where they are.");
            b.S(B::RetAfterLosses, E, "Losses before comparing", {}, {}, "creatures").dep(B::RetEnabled);
            b.S(B::RetHoldTicks, E, "Leave the target alone for",
                "How long the target of a retreat is passed over.", {}, "ticks").dep(B::RetEnabled);
            b.S(B::RetLimitTicks, A, "Collect fighters for at most", {}, {}, "ticks").dep(B::RetEnabled);
            b.S(B::ArmyReturn, E, "Carry survivors home", "Off: survivors walk home by themselves.")
                .dep(B::ArmyEnabled);
            b.S(B::ArmyReturnLimitTicks, A, "Collect survivors for at most", {}, {}, "ticks").dep(B::ArmyReturn);

            b.G("military.force", Page::Military, Layout::Rows, "Size of the army (experimental)",
                "The Keeper sends as many fighters as the enemy's defence calls for and leaves the others at home to train, study and recover.");
            b.S(B::AfEnabled, D, "Send only as many fighters as needed",
                "The Keeper compares its army with the enemy's defence, chooses a group for the attack and judges it all through the battle.",
                "Needs \"Lead the army by hand\", \"Attack without Call to Arms\" and \"Drop the army only at a frontline\". The defence of the dungeon never waits for it: an enemy that can walk to the Heart is met at once. Experimental.").native("Off");
            b.S(B::AfStartPercent, D, "Attack when the army has",
                "The strength of all fighters that can go, as a share of the defence at the point of attack. 100 is as strong as the defence.",
                "Strength counts a creature's type, level and health. That defence is the enemy's fighters and traps near the front.", "%").dep(B::AfEnabled);
            b.S(B::AfSendPercent, D, "Send up to",
                "Fighters are chosen until the group has this share of the whole defence expected, the strongest and most content first.",
                "Everybody who is content goes when the target is beside the enemy Heart, or when the army started below the share above.", "%").dep(B::AfEnabled);
            b.S(B::AfMinimumPercent, D, "Never attack below",
                "The Keeper never attacks with less than this share of the whole defence it expects, however long it has waited.",
                "The whole defence is the one at the front and a part of the enemy's other fighters. An attack under way is given up when even the fighters at home could not bring it back to this share.", "%").dep(B::AfEnabled);
            b.S(B::AfDistantPercent, D, "Count distant enemies as",
                "The share of the enemy's fighters away from the front that is expected to join the battle.",
                "The fighters and traps near the front always count in full. 100: the enemy's whole army is expected.", "%").dep(B::AfEnabled);
            b.S(B::AfGatherPercent, D, "Gathered before the attack begins",
                "This share of the group's strength must stand at the front first.",
                "Takes the place of the number gathered before the call.", "%").dep(B::AfEnabled);
            b.S(B::AfWaitLimitTicks, D, "Accept less after waiting",
                "When the army has not become stronger against the defence for this long, the lowest share is enough.",
                {}, "ticks").dep(B::AfEnabled);
            b.S(B::AfReassessTicks, D, "Judge the battle every",
                "How often the group is compared with the defenders at the front.",
                "Too weak: more fighters are sent together. Hopeless twice in a row and without progress: the army retreats.", "ticks").dep(B::AfEnabled);
            b.S(B::AfProgressTicks, D, "Progress must be this recent",
                "Progress is an enemy loss as great as the own, a door or trap destroyed, or ground gained.",
                {}, "ticks").dep(B::AfEnabled);
            b.S(B::AfContinueWhenAhead, D, "Keep a successful attack going",
                "An attack that is ahead and makes progress is not ended by the clock.").dep(B::AfEnabled);
            b.S(B::AfBannerForAllOnly, D, "Call to Arms only for the whole army",
                "The spell calls every fighter that can reach it, so a group attacks without it.",
                "Off: it is cast for a group too and calls those left at home.").dep(B::AfEnabled);
            b.S(B::AfGuardedByStrength, D, "Judge guarded goals by strength",
                "A guarded goal also needs an army as strong against its guards as an attack does.",
                "Only the guards that can reach the goal or the way to it count.").dep(B::AfEnabled);
            b.S(B::AfGuardedStrengthOnly, D, "Strength alone decides for guarded goals",
                "The number of creatures and their average level are not asked.",
                "The rooms the goal needs still are.").dep(B::AfGuardedByStrength);
        }

        // ---------------------------------------------------------------------------------------------------------
        void defence(Builder &b) {
            b.G("defence.heroes", Page::Defence, Layout::Rows, "Fights with heroes",
                "Attacks of other keepers are always answered.");
            b.S(B::HcEnabled, E, "Fight heroes only when it matters",
                "Against heroes, fighters and Call to Arms are sent only where rooms, gems, a route, an operation or "
                "the army are at stake.",
                "Off: every hero attack is answered, wherever it is.");
            b.S(B::HcAssetTiles, E, "Around rooms and gems", "Heroes this near are fought.", {}, "tiles")
                .dep(B::HcEnabled);
            b.S(B::HcRouteTiles, E, "Around routes and the army", "Heroes this near are fought.", {}, "tiles")
                .dep(B::HcEnabled);

            b.G("defence.response", Page::Defence, Layout::Rows, "Answering attacks");
            b.S(B::DefRecallUnreinforced, E, "Recall creatures when outnumbered",
                "At a place the keeper cannot hold, its nearby creatures are carried to the Dungeon Heart.");
            b.S(B::DefenceThreatSuperiority, A, "Weight of the enemy",
                "How heavily enemy strength counts when the keeper decides to send fighters to an attacked place.",
                "Higher: it answers even when its creatures there are stronger. Lower: only when the enemy clearly "
                "outweighs them.", "%");
            b.S(B::DefResponseFix, A, "Defend own ground",
                "Fighters are dropped at threats on the keeper's own ground.",
                "Off: the retail game's reversed test, under which the computer player never drops a fighter on its "
                "own ground.");
            b.S(B::DefBlockingResponseFix, A, "Skip creatures that cannot be lifted",
                "Off: the retail game tries the same creature again and again.");
            b.S(B::DefHomeRadiusTiles, A, "Home area during an attack",
                "While the keeper attacks its enemy, it defends only this area around its Dungeon Heart.",
                "Attacks on remote territory are accepted. The attacking army is called back only when the Heart "
                "itself is threatened.", "tiles").dep(B::AtkPrimaryOpponent);

            b.G("defence.wounded", Page::Defence, Layout::Rows, "Wounded creatures");
            b.S(B::DefenceRetreatHealth, E, "Rescue the wounded below",
                "A creature below this share of its health is carried to a Lair.", {}, "%");
            b.S(B::DefEvacuateWounded, E, "Lift wounded fighters out of battle",
                "On: the original, which lifts a fighting creature as soon as it is wounded.",
                "Off: fighters fight on; wounded creatures elsewhere are still rescued.");

            b.G("defence.call_to_arms", Page::Defence, Layout::Rows, "Call to Arms");
            b.S(B::RemoveCallToArmsOwn, E, "Call to Arms needs at least",
                "The call is removed while the keeper has fewer creatures than this, Imps not counted.",
                "Original 10 ends an attack of a smaller army the moment it begins.", "creatures");
            b.S(B::CallToArmsValue, A, "Call against enemy strength above",
                "In a battle the keeper calls its army only against an enemy stronger than this.", {},
                "strength");
            b.S(B::RemoveCallToArmsAfter, A, "Call to Arms lasts", {}, {}, "ticks");
            b.S(B::RemoveCallToArmsEnemy, A, "Enemies a call needs",
                "The call is removed when fewer enemies than this are near it. 0: never for this reason.", {},
                "creatures");
            b.S(B::RemoveCallToArmsRange, A, "Counted within", {}, {}, "tiles");
            b.S(B::DefCallToArmsConfirmTicks, A, "Confirm the removal after",
                "A call that should have ended but still stands is removed again.", {}, "ticks")
                .native("no confirmation");

            b.G("defence.guard_room", Page::Defence, Layout::Rows, "Guard Room placement",
                "Where the keeper puts its Guard Rooms and how many it builds from the room order. Far from the Heart "
                "it adds a Lair and a Hatchery beside one. Size, order and price: Rooms.");
            b.S(B::GrStrategicPlacement, E, "Place at the approaches",
                "A Guard Room goes where rivals' ways enter the keeper's land, whole; without a site there it is placed "
                "like any room.", "Off: placed like any other room, and no Lair or Hatchery beside it.");
            b.S(B::GrMaximum, E, "How many",
                "Built from the room order; each further one covers another approach.",
                "Guard Rooms built on a creature's request count too.");
            b.S(B::GrHeartDistance, E, "Outpost beyond",
                "A Guard Room farther than this from the Heart gets its own Lair and Hatchery.", {}, "tiles")
                .dep(B::GrStrategicPlacement);
            b.S(B::GrSupportLairTiles, E, "Outpost Lair size", "0: no Lair.", {}, "tiles").dep(B::GrStrategicPlacement);
            b.S(B::GrSupportHatcheryTiles, E, "Outpost Hatchery size", "0: no Hatchery.", {}, "tiles")
                .dep(B::GrStrategicPlacement);
            b.S(B::GrSupportDistance, A, "Outpost rooms within", {}, {}, "tiles").dep(B::GrStrategicPlacement);
            b.S(B::GrSiteDistance, A, "Guard Room within", "How near the point it guards.", {}, "tiles")
                .dep(B::GrStrategicPlacement);
            b.S(B::GrConnectionTiles, A, "Longest connecting corridor",
                "For a Guard Room at an approach and its Lair and Hatchery.", {}, "tiles").dep(B::GrStrategicPlacement);
            b.S(B::GrSharedApproachValue, A, "Value: shared approach",
                "For every further rival whose way comes through the point. Only the ratios of the values matter.")
                .dep(B::GrStrategicPlacement);
            b.S(B::GrDepthCost, A, "Value: depth",
                "Taken off for every tile the point lies inside the keeper's land.").dep(B::GrStrategicPlacement);
            b.S(B::GrNarrowValue, A, "Value: narrow passage",
                "For every tile the passage is narrower than 8.").dep(B::GrStrategicPlacement);
            b.S(B::GrCrossingValue, A, "Value: just crossed water or lava",
                "When the way has just crossed water, lava or a bridge.").dep(B::GrStrategicPlacement);
            b.S(B::GrCheckIntervalTicks, A, "Look for approaches every",
                "How often a missing Lair or Hatchery is looked for.",
                "Also how long a Guard Room is placed like any room after no approach had a site.", "ticks")
                .dep(B::GrStrategicPlacement);

            b.G("defence.traps", Page::Defence, Layout::Rows, "Doors and traps");
            b.S(B::TrapAndDoorUsage, E, "Trap and door use",
                "The chance that the keeper places traps and doors when it considers them.",
                "0: it places none, the AAO choice until an improved placement exists. Workshop production is not "
                "affected.", "%");
        }

        // ---------------------------------------------------------------------------------------------------------
        void magic(Builder &b) {
            b.G("magic.spells", Page::Magic, Layout::Rows, "Spells and magic items",
                "The keeper uses these by the original rules.");
            b.S(B::FnSightOfEvil, E, "Cast Sight of Evil", "The original use of the spell on hostile land.");
            b.S(B::SplHealImps, E, "Allow healing Imps", "The keeper may cast Heal on wounded Imps in battle.",
                "Off: Heal is kept for its fighters.").native("On");
            b.S(B::FnSpecials, E, "Use magic items", "The keeper activates the magic items it holds.");
        }

        // ---------------------------------------------------------------------------------------------------------
        void prisoners(Builder &b) {
            b.G("prisoners.handling", Page::Prisoners, Layout::Rows, "Prisoners");
            b.S(B::PrisonerAction, E, "What to do with a prisoner",
                "What the keeper does with a hostile prisoner it picks from its Prison.",
                "Torture converts some prisoners; the Combat Pit and the Temple use them up.")
                .choices({"Torture", "Leave in Prison", "Combat Pit", "Temple"});
            b.S(B::ImprisonPercentage, A, "Enemies marked for capture",
                "When attacked, the share of enemy creatures the keeper marks to be taken prisoner.", {}, "%");
            b.S(B::PrisKillUnwanted, E, "Kill unwanted prisoners for the Graveyard",
                "With a Graveyard, prisoners marked Never convert are slapped to death in the Prison.",
                "Their bodies can become a Vampire. Without a Graveyard they stay in the Prison and may become Skeletons.")
                .native("Off").dep(B::PrisConversionPriorities);

            b.G("prisoners.conversion", Page::Prisoners, Layout::ConversionBoards, "Whom to convert",
                "Drag creatures between categories. The prisoner tortured first is the one of the highest category, "
                "then the highest level. Creatures in Never convert are not tortured.");
            b.S(B::PrisConversionPriorities, E, "Choose whom to convert",
                "Off: the original choice of the prisoner to torture.");
            for (const auto &d : B::descriptors) {
                const std::string_view section = sectionOf(d.id);
                if (section != "prisoners.heroes" && section != "prisoners.keepers") continue;
                const std::string_view key = keyOf(d.id);
                const char *const names[] = {"Very high", "High", "Medium", "Low", "Minimal", "Never convert"};
                const char *const keys[] = {"very_high", "high", "medium", "low", "minimal", "do_not_convert"};
                int category = 0;
                for (int i = 0; i < 6; ++i)
                    if (key == keys[i]) category = i;
                b.S(d.id, E, names[category],
                    section == "prisoners.heroes" ? "Hero prisoners of this category." : "Prisoners of rival keepers.")
                    .item(category).dep(B::PrisConversionPriorities);
            }

            b.G("prisoners.heal", Page::Prisoners, Layout::Rows, "Healing tortured prisoners",
                "A prisoner that dies under torture is not converted.");
            b.S(B::PrisHealTortured, E, "Heal tortured prisoners",
                "The keeper casts Heal on a tortured prisoner, the most valuable first.",
                "Needs the spell researched and ready.");
            b.S(B::PrisHealBelowHealthPercent, E, "Heal below", "Healed only below this share of its health.",
                "Higher: healed sooner, more mana spent.", "%").native("never").dep(B::PrisHealTortured);
            b.S(B::PrisHealManaReserve, E, "Keep mana in reserve",
                "Heal is cast only when this much mana is left afterwards, for the keeper's own spells.", {}, "mana")
                .dep(B::PrisHealTortured);
            b.S(B::PrisHealRepeatTicks, E, "Wait before healing the same prisoner again", {}, {}, "ticks")
                .native("no wait").dep(B::PrisHealTortured);
        }

        // ---------------------------------------------------------------------------------------------------------
        std::string humanize(std::string_view key) {
            std::string text(key);
            for (auto &c : text)
                if (c == '_') c = ' ';
            if (!text.empty()) text[0] = char(std::toupper(static_cast<unsigned char>(text[0])));
            return text;
        }

        void developer(Builder &b) {
            b.G("developer.functions", Page::Advanced, Layout::Rows, "Parts of the computer player",
                "Switching a part off removes that behaviour completely. For testing only.");
            const std::pair<B::Id, const char *> functions[] = {
                {B::FnRoomPlanning, "Off: the keeper plans no rooms."},
                {B::FnGoldSearch, "Off: the keeper never looks for new gold."},
                {B::FnImpCreation, "Off: the keeper creates no Imps."},
                {B::FnReadinessAndTraining, "Off: no army check, no free levels and no training drops by the tick."},
                {B::FnPrisoners, "Off: the keeper does nothing with its prisoners."},
                {B::FnResearch, "Off: the keeper makes no room for researchers and moves no creature to a job."},
                {B::FnOffensivePlanning, "Off: the keeper never starts an attack."},
                {B::FnDefensivePlacement, "Off: the keeper never considers traps and doors."}};
            for (const auto &[id, summary] : functions) b.S(id, D, humanize(keyOf(id)), summary);

            b.G("developer.reconstruction", Page::Advanced, Layout::Rows, "Native code",
                "Which code runs each part of the computer player: AAO's verified reconstruction or the game's "
                "original machine code. Both play the same under original settings, but most AAO settings act only "
                "inside the reconstruction. Do not switch these back unless you are comparing code.");
            for (const auto &d : B::descriptors)
                if (sectionOf(d.id) == "reconstruction")
                    b.S(d.id, D, humanize(keyOf(d.id)), "On: AAO's reconstruction. Original: the game's machine code.");
        }

        // The texts of the language file (lang.h), applied by the exact TOML key: the label, the label in lists, the
        // description, the tooltip details, the unit, what Original means and the option labels; the page and group
        // titles and introductions follow too. The tier comes from texts::tiers where it replaces the catalogue's own.
        // Everything else (the place, the layout, the item, the dependency) stays the catalogue's own. A setting without
        // a text, or an English text without a setting, is recorded in textProblems() and fails the model test.
        std::vector<std::string> &problemList() {
            static std::vector<std::string> list;
            return list;
        }

        const char *const pageKeys[] = {"launch", "general", "economy", "rooms", "expansion", "creatures", "training",
                                        "military", "defence", "magic", "prisoners", "advanced", "cheats"};
        static_assert(std::size(pageKeys) == size_t(Page::Count));

        std::string settingKey(const SettingInfo &setting) {
            return std::string(sectionOf(setting.id)) + "." + std::string(keyOf(setting.id));
        }

        // The TOML text of a choice without its quotes: the last part of its option key.
        std::string optionValue(std::string toml) {
            if (toml.size() >= 2 && toml.front() == '"' && toml.back() == '"') toml = toml.substr(1, toml.size() - 2);
            return toml;
        }

        void applyTexts(Catalog &c) {
            auto &problems = problemList();
            for (auto &page : c.pages) {
                const std::string base = page.page == Page::Launch ? std::string("launcher.page")
                                                                   : std::string("page.") + pageKeys[int(page.page)];
                if (!lang::has(base + ".title")) {
                    problems.push_back("no text for the page " + std::string(pageKeys[int(page.page)]));
                    continue;
                }
                page.title = lang::text(base + ".title");
                page.intro = lang::optional(base + ".intro");
            }
            std::set<std::string> groupKeys;
            for (auto &group : c.groups) {
                groupKeys.insert(group.key);
                if (!lang::has("group." + group.key + ".title")) {
                    problems.push_back("no text for the group " + group.key);
                    continue;
                }
                group.title = lang::text("group." + group.key + ".title");
                group.intro = lang::optional("group." + group.key + ".intro");
            }
            std::set<std::string> settingKeys, optionKeys;
            for (auto &setting : c.settings) {
                const std::string key = settingKey(setting);
                const std::string base = "setting." + key + ".";
                settingKeys.insert(key);
                if (!lang::has(base + "label")) {
                    problems.push_back("no text for the setting " + key);
                    continue;
                }
                setting.label = lang::text(base + "label");
                setting.listLabel = lang::has(base + "list_label") ? lang::text(base + "list_label") : setting.label;
                setting.summary = lang::optional(base + "description");
                setting.details = lang::optional(base + "details");
                setting.unit = lang::optional(base + "unit");
                // By the English unit, so that a translated unit keeps its game time.
                const std::string_view englishUnit = lang::english(base + "unit");
                setting.tickScale = englishUnit == "ticks" ? 1 : englishUnit == "x4 ticks" ? 4 : 0;
                setting.nativeText = lang::optional(base + "original");
                for (const auto &tier : texts::tiers)
                    if (key == tier.key) {
                        const std::string_view name = tier.text;
                        setting.tier = name == "Everyday" ? Tier::Everyday
                                       : name == "Advanced" ? Tier::Advanced
                                                            : Tier::Developer;
                    }
                // Option labels by the TOML text of each value.
                std::vector<std::string> labels;
                const auto values = setting.choices.empty() ? choiceValues(setting.id) : setting.choices;
                bool named = false;
                for (int i = 0; i < int(values.size()); ++i) {
                    Value value;
                    value.native = false;
                    value.number = i;
                    const std::string option = "option." + key + "." + optionValue(encode(setting.id, value));
                    optionKeys.insert(option);
                    if (lang::has(option)) {
                        labels.push_back(lang::text(option));
                        named = true;
                    } else {
                        labels.push_back(values[size_t(i)]);
                    }
                }
                if (named) setting.choices = labels;
            }
            // English texts that name nothing the catalogue has.
            for (const auto &key : lang::englishKeys()) {
                const auto last = key.rfind('.');
                if (key.starts_with("setting.")) {
                    const std::string setting = key.substr(8, last - 8);
                    if (!settingKeys.count(setting)) problems.push_back("a text names no setting: " + key);
                } else if (key.starts_with("option.")) {
                    if (!optionKeys.count(key)) problems.push_back("an option text names no value: " + key);
                } else if (key.starts_with("group.")) {
                    if (!groupKeys.count(key.substr(6, last - 6))) problems.push_back("a text names no group: " + key);
                } else if (key.starts_with("page.")) {
                    const std::string name = key.substr(5, last - 5);
                    bool known = false;
                    for (const auto &page : c.pages)
                        known = known || (page.page != Page::Launch && name == pageKeys[int(page.page)]);
                    if (!known) problems.push_back("a text names no page: " + key);
                }
            }
            for (const auto &tier : texts::tiers)
                if (!settingKeys.count(tier.key)) problems.push_back(std::string("a tier names no setting: ") + tier.key);
        }

        Catalog build() {
            Builder b;
            b.c.pages = {
                // The Launch game chip with a Play triangle, and the application icon for General.
                {Page::Launch, "Launch game", "", "@AAO_LAUNCH"},
                {Page::General, "General and AI behaviour", "The keeper's workforce and its built-in advantages.",
                 "@AAO_APP_SMALL"},
                {Page::Economy, "Economy and gold mining", "How the keeper finds, mines and stores gold.",
                 "GUI\\Rooms\\Treasury.png"},
                {Page::Rooms, "Rooms and construction",
                 "Room sizes, the order of building, and where rooms are placed.", "GUI\\Rooms\\hatchery.png"},
                {Page::Expansion, "Expansion and routing",
                 "What the keeper reaches out for beyond its dungeon, and how it gets there.",
                 "GUI\\Rooms\\portal.png"},
                {Page::Creatures, "Creatures and recruitment", "Which creatures stay, which are sent away, and how they are cared for.",
                 "GUI\\Creatures\\Evil\\goblin.png"},
                {Page::Training, "Training and research", "How far creatures train, and when researchers study.",
                 "GUI\\Rooms\\training.png"},
                {Page::Military, "Military operations", "When, where and how the keeper attacks.",
                 "GUI\\Creatures\\Evil\\black_knight.png"},
                {Page::Defence, "Defence and evacuation",
                 "Answering threats, rescuing the wounded, guarding the approaches.", "GUI\\Rooms\\guard_room.png"},
                {Page::Magic, "Spells and mana", "The keeper's own use of spells and magic items.",
                 "GUI\\Rooms\\temple.png"},
                {Page::Prisoners, "Prisoners and conversion",
                 "What happens to captured enemies, and whom the keeper converts.", "GUI\\Rooms\\prison.png"},
                {Page::Advanced, "Advanced engine settings",
                 "Fine tuning and constants of the original code. Leave them at Original unless you are testing.",
                 "GUI\\Rooms\\workshop.png"},
                {Page::Cheats, "Cheats & Sandbox",
                 "The original Dungeon Keeper II cheats for your own single-player games.", "GUI\\Rooms\\casino.png"},
            };
            general(b);
            economy(b);
            rooms(b);
            expansion(b);
            creatures(b);
            training(b);
            military(b);
            defence(b);
            magic(b);
            prisoners(b);
            developer(b);
            applyTexts(b.c);
            for (auto &setting : b.c.settings) {
                const std::string_view section = sectionOf(setting.id);
                setting.advancedAi = section == "scheduler" || section == "creatures.imp_logistics" ||
                    section == "rooms.narrow" || section == "attack.force" || setting.id == B::ConStartTiles ||
                    setting.id == B::EcoRouteWidth || setting.id == B::TrReturnHealthPercent || setting.id == B::TrRedropTicks;
            }
            b.c.index.fill(-1);
            for (size_t i = 0; i < b.c.settings.size(); ++i)
                if (b.c.index[b.c.settings[i].id] < 0) b.c.index[b.c.settings[i].id] = int(i);
            return b.c;
        }

        const Catalog &catalog() {
            static const Catalog instance = build();
            return instance;
        }
    }

    const std::vector<PageInfo> &pages() { return catalog().pages; }

    const std::vector<std::string> &textProblems() {
        catalog();
        return problemList();
    }

    const char *copyText(const char *key) {
        if (!lang::has(key)) problemList().push_back(std::string("no text ") + key);
        return lang::text(key);
    }

    const char *optionalCopyText(const char *key) { return lang::optional(key); }

    const char *pageKey(Page page) { return pageKeys[int(page)]; }

    const PageInfo &pageInfo(Page page) { return catalog().pages[size_t(page)]; }

    const std::vector<GroupInfo> &groups() { return catalog().groups; }

    const GroupInfo *findGroup(const std::string &key) {
        for (const auto &group : catalog().groups)
            if (group.key == key) return &group;
        return nullptr;
    }

    const std::vector<SettingInfo> &settings() { return catalog().settings; }

    const SettingInfo &settingInfo(EntryId id) {
        static const SettingInfo missing{};
        const int at = catalog().index[id];
        return at < 0 ? missing : catalog().settings[size_t(at)];
    }

    std::string secondsText(long long ticks) {
        const long long whole = ticks / ticksPerSecond, quarters = ticks % ticksPerSecond;
        static const char *const fractions[] = {"", ".25", ".5", ".75"};
        const long long part = quarters < 0 ? -quarters : quarters;
        return (ticks < 0 && whole == 0 ? "-" : "") + std::to_string(whole) + fractions[part];
    }

    std::string unitText(const SettingInfo &setting, int number) {
        std::string text = setting.unit;
        // "1 tiles" reads "1 tile".
        if ((number == 1 || number == -1) && text.size() > 1 && text.back() == 's' && text.front() != 'x') text.pop_back();
        if (setting.tickScale)
            text += " " + lang::format("ui.value.seconds", {secondsText(1LL * number * setting.tickScale)});
        return text;
    }

    Page editingPage(const SettingInfo &setting) {
        if (setting.tier != Tier::Everyday) return Page::Advanced;
        const GroupInfo *group = findGroup(setting.group);
        return group ? group->page : Page::Advanced;
    }

    std::string tierName(Tier tier) {
        return tier == Tier::Everyday ? "Everyday" : tier == Tier::Advanced ? "Advanced" : "Developer";
    }
}

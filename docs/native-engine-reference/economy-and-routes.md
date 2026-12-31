# Gold economy and dig routes

This chapter documents how the original computer player of Dungeon Keeper II 1.7 finds gold, digs a route to it and
marks the seam for its Imps, and the route dig (task phase 7) that every keeper route shares: gold routes, the joining
passage of a room plot, the claim of a neutral Portal and the attack tunnel. It also covers the engine services these
functions call (the navigation query, the executable's operator new and delete), the terrain data they read and the
dig and untag actions they issue, and the defects of the native gold economy that AAO confirmed. How Imps mine, carry
and store the gold is engine behaviour outside the keeper AI; it is summarised here only as far as it explains these
functions and is documented in [engine mechanics: the world](engine-mechanics-world.md).

All statements are AAO's own reading of the pinned `DKII-DX.exe` unless an entry says otherwise. Statuses and
provenance follow the [conventions of the reference](README.md#how-to-read-an-entry); the equivalence test and its
limits are described in the [verification method](verification-method.md).

## Contents

| Address | Function | Status |
|---|---|---|
| [`004FD590`](#004fd590--gold-search) | Gold search (start of task phase 5) | Reconstructed and equivalence-verified |
| [`00501C10`](#00501c10--gold-deposit-scan) | Gold deposit scan | Reconstructed and equivalence-verified |
| [`004FD660`](#004fd660--gold-route-start-task-phase-5) | Gold route start (task phase 5) | Reconstructed and equivalence-verified |
| [`004FDC50`](#004fdc50--route-dig-task-phase-7) | Route dig with bridges (task phase 7) | Reconstructed and equivalence-verified |
| [`004FDB90`](#004fdb90--enemy-land-test) | Enemy land around the route cursor | Reconstructed and equivalence-verified |
| [`004FD750`](#004fd750--gold-seam-dig-task-phase-6) | Gold seam dig (task phase 6) | Reconstructed and equivalence-verified |
| [`00502230`](#00502230--line-and-wall-walker) | Line and wall walker of the route dig | Native, read by AAO |
| [`005027D0`](#005027d0--wall-following-side-chooser) | Wall-following side chooser | Native, read by AAO |
| [`00452970`](#00452970--navigation-query) | Navigation query (engine) | Native, read by AAO; contradicts Flame's declaration |
| [`00634E80`, `006341B0`](#00634e80-and-006341b0--operator-new-and-operator-delete) | Operator new and delete (engine) | Verified statically |

Further sections: [the gold cycle](#the-gold-cycle), [terrain data and the gold value](#terrain-data-and-the-gold-value),
[the dig and untag actions](#the-dig-and-untag-actions), [step tables](#step-tables),
[bridges](#bridges-on-the-route), [gold economy defects confirmed by AAO](#gold-economy-defects-confirmed-by-aao),
[mining and the Treasury](#mining-and-the-treasury), [sources](#sources).

## The gold cycle

Verified statically in the listings and in AAO's reconstructions, and observed in AAO's match logs for both the AAO
keeper and the stock computer player.

- **The dig lists.** The dig action sorts a mark by its terrain: a tile whose terrain holds gold (the terrain's word
  `+0x185` is not 0) goes into task list 2 of the player's task stack, every other tile, of a room plot or a route
  alike, into task list 1 (`00512D20`; Verified statically, see [engine mechanics](engine-mechanics-world.md#57-how-an-imp-rescues-an-unconscious-creature)).
  The engine's task stack has 500 entries. "The dig list" below is list 2, the gold marks.
- **Two starts of a gold dig, both only with an empty dig list.**
  - The tick `00500C20` (Flame's C++ of the original) in task phases 0 and 4: while the player's money is below the
    profile's gold search threshold (Flame: `tendancyMoney`) and task list 2 is empty, it calls the gold search
    `004FD590`.
  - The price test of room planning (`004FC965`, in the [construction](construction.md) chapter): when the room's price
    (price per tile × room area) is above the money, room planning takes a deposit itself.
  - Either copies the site of the deposit slot named by the deposit index `+0x9A` to the dig target `+0x72`/`+0x74`
    and rescans the deposits with `00501C10`. The index is 0 there, so the target is the nearest of the four seams the
    scan keeps.
- **The task phases.** The task phase is bits 22 to 25 of the keeper's flags `+0x00`, the next phase bits 26 to 29.
  Phase 5 (`004FD660`) puts the route's cursor `+0x76`/`+0x78` on the keeper's room nearest the target and sets phase 7
  with phase 6 next. Phase 7 (`004FDC50`) moves the cursor to the target, marking earth for digging and placing bridge
  tiles. When it ends, the next phase (6) becomes the phase and phase 4 the next. Phase 6 (`004FD750`) marks the gold
  around the target on a square spiral and then clears the phase (phase 0).
- **The untag timer.** Every dig action the keeper issues sets its untag counter `+0x4F7` to `0xF0` (240). When the
  counter runs out, the tick untags the first task of the dig list (see [RC3](#gold-economy-defects-confirmed-by-aao)).
- **The task timeout.** The tick resets the task to phase 0 when the task time counter `+0x04` exceeds 1,680 ticks
  (`MCPF_TimesOut` is set). The route dig does not reset the counter while it makes progress, so a long route can be
  ended by the timeout. Verified statically (Flame's tick).
- **No map knowledge test.** The deposit scan reads every tile of the map, and the route dig and the line walker read
  the real terrain of tiles the keeper has never opened. AAO found no read of the revealed bit or the fog of war
  setting in any function of the keeper AI. Verified statically.

## Terrain data and the gold value

The keeper AI reads a tile's terrain through world virtual slot `0x6C` (`00509450`: the terrain record of the tile's
terrain type); the deposit scan and the enemy-land test also read the map in place (map element array of the world at
`CWorld +0x9E6`, width at `+0x9EE`; terrain records through the array `006DA4A8`). Fields of the terrain record used in
this chapter (Verified statically, caller listings):

| Field | Meaning |
|---|---|
| dword `+0x17B`, bit `0x1` | Solid |
| bit `0x2` | Impenetrable; never the site of a seam |
| bit `0x8` | Diggable (taggable for a dig) |
| bit `0x80` | Water |
| bit `0x100` | Lava |
| word `+0x185` | Gold value of one tile; non-zero means "gold" to the deposit scan and the seam dig |

In the game's `Terrain.kwd` (record id = map terrain index + 1) the same flags are at record `+0x190` and the gold
value at `+0x19A`. Gold (terrain 6, flags `0x11840009`) and Gems (terrain 7, flags `0x1100000B`) hold 3,000 per tile;
Gems carry flag 2, so they are never a seam's site, and flag 8, so they are diggable and never run out. Verified
statically (data file). A mining strike yields about 273 gold (3,000 / 11): observed at runtime in AAO's match logs,
which agree with the per-tile value (13 tiles giving 39,000 on Small, 91 tiles 285,000 on Bottleneck).

## The dig and untag actions

The keeper issues its tile marks through `CWorld::callActionHandler` (`0050E5C0`), with a `GameAction` of which it
writes five fields: the tile (x in the low word, y in the high word) twice, 0, the action id and the keeper's player
tag. The answer is tested as a whole 32-bit value; 0 is a refusal.

| Action | Id | Issued by |
|---|---|---|
| Dig mark | `0x28` (40) | the room plot dig `004FD030`, the room tile build `004FD2B0`, the route dig `004FDC50`, the seam dig `004FD750` |
| Gold untag | `0x29` (41) | the tick's untag step, and the gold untag `004FA7C0` of the message handler (room capacity requests, message 42) |

Verified statically (caller listings). What the handler does inside (whether it frees a task at once, whether it moves
anything) is **Open**: the handler itself was not read for these cases.

The engine's dig path (`005129A0` → `00512A20` → `00512D20` → `00507BB0` to mark, `00507EF0` to remove) asks only for
terrain flag 8, not who owns the tile nor whether it is reinforced. Verified statically; observed at runtime for a
keeper's walls (on Furnace one keeper's dig marks on another keeper's walls, which became its floor). Not observed for
walls of the hero player. Because Gems carry flag 8, the gold untag removes the marks of gem tiles together with those
of finite gold, and only a later deposit search that chooses the deposit sets them again.

## Step tables

| Address | Contents | Used by | Status |
|---|---|---|---|
| `006BC350` | `g_deltaLocs` (Flame's name): four (x, y) steps of two dwords, north, east, south, west | the deposit scan's flood | Verified statically (data dump; compared with Flame's table at start-up of the test) |
| `006BC3B0` | Nine (x, y) steps of two dwords: the eight neighbours from north clockwise, then the tile itself (0, 0). No Flame symbol (`g_aroundDeltaLocs` at `006BC370` ends where it begins) | the enemy-land test, read in place | Verified statically (data dump; pinned in AAO's equivalence test) |

## Bridges on the route

The route dig is the only path of the stock computer player that builds bridges (Verified statically). The room
selection `004F93B0` excludes the bridge types 8, 17 and 22, so a bridge is never a construction objective.

- On a water tile it places a Wooden Bridge (room type 8) when the player's availability of that room
  (`CPlayer::fun_4BAB20`) is 3, otherwise a Stone Bridge (type 17, `0x11`) when its availability is 3; on lava only a
  Stone Bridge. Availability 3 is "available"; 2 is "to be researched".
- The tile must pass the world's placement test (slot `0x22C`, `00509280` → `0044F630`): the terrain is not 31 to 34
  or 37, no room stands on the tile, the room type's liquid flags (room data `+0x43D` bit 1 water, bit 2 lava) match
  the terrain, an orthogonal neighbour is the player's non-solid claimed floor (`00453B30`, terrain flag 4), and
  `0044F800` finds no foreign creature, door or trap on the tile. A bridge therefore grows one tile at a time from the
  keeper's own claimed ground. Verified statically (callee listing).
- The tile is built by `CPlayer::fun_4C5B40(x, y, type, 0, 0)`. When the room data's price word `+0x43F` is above the
  player's money `+0x7E`, it builds the tile free of charge (it calls `004C5C30` with the free flag); the comparison
  does not look at the room type, so it applies to every room tile the keeper places. Verified statically; not
  observed in a match (no record of free tiles).
- The game's map variable files list each bridge's availability per keeper: on most stock Skirmish maps both bridges
  are available from the start; Alcatraz and Hopping list no bridge at all (not available). What the file's values
  become in a Skirmish is in
  [Availability in a Skirmish](engine-mechanics-world.md#availability-in-a-skirmish-and-the-research-order). The runtime
  availability decides. Verified statically (data files).

---

### 004FD590 — Gold search

| | |
|---|---|
| Flame name | `fun_4FD590`, member of `MyComputerPlayer` |
| Extent | `004FD590`–`004FD659`, 202 bytes |
| Native signature | `int __thiscall fun_4FD590(MyComputerPlayer *this)` — from Flame's map. AAO's reconstruction returns nothing; whether the original's `eax` carries a meaningful value is not recorded. AAO's machine check: not recorded (the contract check covers engine callees only) |
| AAO C++ | `aao::recon::goldSearch`, through the dispatcher `aao::recon::searchGold` ([source](../../src/native_ai_reconstruction.cpp)) |
| Called by | `00500C20` tick, task phases 0 and 4 (calls at `00501167` and `005011DC`) |
| Calls | AI: `00501C10` deposit scan (at `004FD5C2` and `004FD5E7`); engine: `004BAFA0` keeper spell state (contract-verified), `004BBD30` keeper spell cast, `004C5F50` Heart position (contract-verified) |
| Keeper fields | `+0x2E` deposit slots, `+0x9A` deposit index (a byte), `+0x72`/`+0x74` target, `+0x04` task time counter, `+0x00` task flags |
| AAO configuration | `[reconstruction] gold_search`; `[functions] gold_search` (skips the tick's call); the tick's gate reads `[profile] gold_search_threshold`; policy entry `[economy] failed_deposit_retry_ticks` |
| Status | Reconstructed and equivalence-verified (5 of 5 blocks; mutation check passed) |
| Provenance | Origin: AAO research. Names and declarations: Flame's map (DiaLight). Cross-reference: Netherhold record [`ComputerPlayer_GoldStep`](https://github.com/franjom/netherhold/blob/b4a1049bc43d05e2d89db489e4c0b0a8c1bc478f/docs/research/functions/004FD590.md) (its confidence: HYPOTHESIS) |

**Purpose.** Starts a dig towards the keeper's current gold deposit (task phase 5). Without a deposit it rescans, and
casts keeper spell 13 (Create Gold) beside the Dungeon Heart when that spell is available.

**Algorithm.**

1. Reads the deposit slot named by the deposit index: eight bytes at `+0x2E` + 8 × `+0x9A` (x word, y word, gold value
   dword). The index is not bounded.
2. If the slot's gold value is not 0:
   - copies the slot's x and y words to the target `+0x72`, `+0x74`;
   - sets the deposit index to 0 and calls the deposit scan `00501C10`;
   - clears the task time counter and sets the task phase to 5 (`flags & 0xFD7FFFFF | 0x01400000`); the next phase is
     not written.
3. Otherwise:
   - sets the deposit index to 0 and calls the deposit scan;
   - asks the keeper spell state of spell 13 (`004BAFA0`); unless it is 3, returns;
   - asks the Heart position twice (`004C5F50`): y from the first answer, x from the second;
   - casts spell 13 through `004BBD30(13, position, 0)` at the centre of the tile (Heart x + 1, Heart y + 1), as a
     20.12 fixed-point position with z 0.

No random draw.

**Known defects of the original.** All kept by the reconstruction.

- Create Gold is cast at the Heart tile + (1,1) (`004FD619`..`004FD64E`). Also recorded by Netherhold as DK2-031; see
  [its record](https://github.com/franjom/netherhold/blob/b4a1049bc43d05e2d89db489e4c0b0a8c1bc478f/docs/research/functions/004FD590.md)
  for its account of the consequence, which AAO has not verified.
  Observed in AAO's matches on one map: no such cast brought gold, while casts on the keeper's own floor without a room,
  which the cast test `004BB8A0` accepts, did. The engine's rule for the target is **Open**. AAO's `[spells] create_gold`
  casts there and leaves the native cast out.
- The deposit index is a byte used without a bound against a table of four entries; an index above 3 would read the
  fields behind the slots. In the native gold cycle the index is 0 whenever the search reads it, so the defect is
  latent there. Netherhold records the empty-slot case only.
- The search takes its target from the slots as the previous scan left them and rescans afterwards
  ([RC6](#gold-economy-defects-confirmed-by-aao)): the first target after a long pause can be a seam that has since
  been mined. Minor; observed at runtime as search targets missing from the rescanned table.

**AAO policy branches.** With `[economy] failed_deposit_retry_ticks`, a slot that holds a seam AAO remembers as failed
is passed over: the search rescans and takes the nearest slot. Under `"native"` the function is equivalent to the
machine code.

### 00501C10 — Gold deposit scan

| | |
|---|---|
| Flame name | `fun_501C10`, member of `MyComputerPlayer` |
| Extent | `00501C10`–`00502229`, 1,562 bytes |
| Native signature | `void __thiscall fun_501C10(MyComputerPlayer *this)` — from Flame's map. AAO's machine check: not recorded |
| AAO C++ | `aao::recon::goldDepositScan`, through `aao::recon::scanGoldDeposits` ([source](../../src/native_ai_reconstruction.cpp)) |
| Called by | `004FC690` room planning (at `004FC9D1`), `004FD590` gold search |
| Calls | Engine, at their image address: `00634E80` operator new, `006341B0` operator delete; world slots `0x6C` (terrain data), `0x1FC` (bounds), `0x1CC`, `0x1D0` (map width and height) |
| Data read in place | `006BC350` `g_deltaLocs`; `006DA4A8` terrain records; the map elements; `006EE540` `sceneObjects` (rooms by tag) |
| Keeper fields | `+0x2E`: four deposit slots of eight bytes (x word, y word, gold value dword); the player's room list and the rooms' centres `+0x27` |
| AAO configuration | `[reconstruction] gold_deposit_scan` (acts only while `room_planning` or `gold_search` is reconstructed: the original callers call the original scan); policy entries `[economy] deposit_size_weight`, `gold_mark_batch_tiles`, `failed_deposit_retry_ticks`, `remark_infinite_gold`, `[expansion.route] planner` |
| Status | Reconstructed and equivalence-verified (63 of 64 blocks; the other, `005021B2`, the exit of the insertion loop below slot 0, is proven unreachable; mutation check passed) |
| Provenance | Origin: AAO research. Names and declarations: Flame's map (DiaLight). Cross-reference: Netherhold record [`ComputerPlayer_ScanGoldDeposits`](https://github.com/franjom/netherhold/blob/b4a1049bc43d05e2d89db489e4c0b0a8c1bc478f/docs/research/functions/00501C10.md) (its confidence: HYPOTHESIS) |

**Purpose.** Rescans the whole map for gold seams and keeps the four seams nearest to the keeper's rooms, with their
total gold value, in the keeper's deposit slots.

**Algorithm.**

1. Clears the four deposit slots.
2. Allocates a tile stack of width × height × 4 bytes and a block of tile marks of (width × height) / 4 bytes (two bits
   per tile: 2 "looked at", 1 "gold") through the executable's operator new, and clears both. A failed allocation ends
   the scan (the stack is freed when the second allocation fails); the slots then stay empty.
3. Walks every tile of the map, row by row. A tile whose terrain has a gold value (slot `0x6C`, word `+0x185`) and is
   not yet looked at starts a seam:
   - a flood over the four neighbours of `g_deltaLocs` (north, east, south, west) collects the 4-connected gold tiles,
     reading the neighbours' terrain from the map in place and marking every tile it looks at; the marks' index uses the
     width read at the start;
   - the seam's gold value is the unsigned sum of its tiles' gold words; the sums of its tiles' x and y are kept.
4. The seam's site is its mean tile (signed division of the sums by the tile count) when that tile is in the map (slot
   `0x1FC`) and its terrain has no flag 2. Otherwise a square spiral starting one tile right of the mean, with a column
   leg first, looks for the first such tile; it gives up when a leg's length reaches 2 × the larger of the map's width
   and height (slots `0x1CC` and `0x1D0`, compared unsigned).
5. The seam's distance is the squared tile distance from the site to the centre `+0x27` of the keeper's room nearest
   to the site.
6. Insertion: after four seams, a seam whose distance is not below the largest distance inserted so far is skipped.
   Otherwise it is inserted so that the slots stay ordered nearest first (signed comparison; the first of equal
   distances stays in front), the shifted slots being read from the keeper's memory.
7. Frees both blocks through operator delete.

No visibility, ownership or reachability test: the scan sees every seam of the map, whether or not the keeper has
explored it or can reach it. Observed at runtime: on Alcatraz with fog of war on, the stock keeper's deposits included
a seam behind unexcavated ground, and its route was sent there.

**Known defects of the original.** All kept by the reconstruction; none is mentioned in Netherhold's record of this
function.

- A seam whose site spiral gives up keeps x 0 and, as y, the **sum** of its tiles' y coordinates (`00502095` resets only
  the x slot); its distance and its slot use that point.
- The distance limit for a fifth and later seam is the largest distance ever inserted, never lowered when a nearer seam
  pushes the farthest out of the four slots (`0050215A`, `00502165`): a seam between the current fourth distance and
  that maximum is still inserted and evicts the fourth.
- No test for a keeper without a room: the nearest room is then a null pointer and its centre is read from address
  `0x27` (`00502127`). Latent: the Dungeon Heart is a room.
- The marks block has (width × height) / 4 bytes, rounded down (`00501C91`): on a map whose tile count is not a
  multiple of 4 the last tiles' marks lie beyond the block. The flood reads the four neighbours of a gold tile without
  a bounds test. Latent: the map's border is rock, never gold, as far as known.

**AAO policy branches.** `[economy] deposit_size_weight` shortens the distance of a seam with more gold tiles around its
site; `gold_mark_batch_tiles` ranks a seam that already carries a mark behind every unmarked one;
`failed_deposit_retry_ticks` ranks a remembered failed seam behind every seam that has not failed;
`[expansion.route] planner` measures from the keeper's nearest dungeon room (not a map room such as a Hero Gate);
`remark_infinite_gold` marks gem tiles beside the keeper's floor again. Under `"native"` the function is equivalent to
the machine code.

**Open questions.** The equivalence test generates maps of at most 32 × 32 tiles; real maps larger than that and maps
whose tile count is not a multiple of 4 are not exercised. A mechanical survey of the test found one blind spot here:
the initial value of the largest distance (0, `00501C1D`) matters only when four seams at distance 0 are followed by a
fifth, which the test does not generate; the reconstruction was compared with the instruction by hand.

### 004FD660 — Gold route start (task phase 5)

| | |
|---|---|
| Flame name | `fun_4FD660`, member of `MyComputerPlayer` |
| Extent | `004FD660`–`004FD74C`, 237 bytes |
| Native signature | `char __thiscall fun_4FD660(MyComputerPlayer *this, char actionsLeft)` — from Flame's map; returns the action budget left. AAO's machine check: not recorded |
| AAO C++ | `aao::recon::goldRouteStart`, through `aao::recon::startGoldRoute` ([source](../../src/native_ai_reconstruction.cpp)) |
| Called by | `00500C20` tick, task phase 5 |
| Calls | Engine: `004C5F50` Heart position (twice, only without a room) |
| Data read in place | `006EE540` `sceneObjects` |
| Keeper fields | `+0x72`/`+0x74` target, `+0x76`/`+0x78` cursor, `+0x04` task time counter, `+0x00` flags |
| AAO configuration | `[reconstruction] gold_route_start`; policy entry `[expansion.route] planner` |
| Status | Reconstructed and equivalence-verified (9 of 9 blocks; mutation check passed) |
| Provenance | Origin: AAO research. Names and declarations: Flame's map (DiaLight). Cross-reference: Netherhold record [`ComputerPlayer_Task5_RouteToGold`](https://github.com/franjom/netherhold/blob/b4a1049bc43d05e2d89db489e4c0b0a8c1bc478f/docs/research/functions/004FD660.md) (its confidence: STRONGLY INFERRED) |

**Purpose.** Places the route's cursor at the keeper's room nearest to the gold target and hands over to the route dig,
with the seam dig to follow.

**Algorithm.**

1. Walks the keeper's rooms and takes the one whose centre `+0x27` is nearest to the target (squared tile distance,
   signed comparison, the first of equals). Any room of the room list counts, whatever its type or function: the Heart,
   a bridge, or a special room a map assigns to the keeper (for example a Hero Gate). The same walk is used by room
   planning.
2. The room's centre becomes the cursor `+0x76`/`+0x78`. Without a room, the cursor is the Heart's tile (x from the
   second call of the Heart getter, y from the first).
3. Clears the task time counter and sets phase 7 with next phase 6 (`flags & 0xD9FFFFFD | 0x19C00000`), which also
   clears flag bit 1, the line walker's wall-walk bit.
4. Returns the budget minus one.

**Known defects of the original.** None identified. The route starts from the nearest room by straight distance, not
from a room the target can be reached from; the consequences are listed under the
[gold economy defects](#gold-economy-defects-confirmed-by-aao).

**AAO policy branches.** With `[expansion.route] planner` the route starts at the nearest of the keeper's dungeon rooms
(rooms of a buildable type, its Heart or its Portals). Under `"native"` the function is equivalent to the machine code.

### 004FDC50 — Route dig (task phase 7)

| | |
|---|---|
| Flame name | `fun_4FDC50`, member of `MyComputerPlayer` |
| Extent | `004FDC50`–`004FE0AB`, 1,116 bytes |
| Native signature | `char __thiscall fun_4FDC50(MyComputerPlayer *this, char actionsLeft)` — from Flame's map; returns the budget left. AAO's machine check: not recorded |
| AAO C++ | `aao::recon::routeDig`, through `aao::recon::digRoute` ([source](../../src/native_ai_reconstruction.cpp)) |
| Called by | `00500C20` tick, task phase 7 |
| Calls | AI: `004FDB90` enemy-land test, `00502230` line walker (native); engine: `00452970` navigation query (at its image address), `004BAB20` room availability, `004C5B40` room tile build, `00508290` task lookup of a tile, `0050E5C0` action handler; world slots `0x6C` (terrain data), `0x22C` (placement test) |
| Keeper fields | `+0x72`/`+0x74` target, `+0x76`/`+0x78` cursor, `+0x12`..`+0x1E` build area, `+0x4BA` low nibble (attack), `+0x9F` stored tunnels (`0x41` bytes per player, eight slots of eight bytes), `+0x4F7` untag counter, `+0x04`, `+0x00` |
| AAO configuration | `[reconstruction] route_dig`; policy entries `[economy] failed_gold_route_handling`, `route_dig_ahead`, `[expansion.route]` (`planner` and its cost entries), `[expansion.door_breach]`, `[expansion] stall_ticks`, `[attack] route_planner` |
| Status | Reconstructed and equivalence-verified (50 of 50 blocks; mutation check passed) |
| Provenance | Origin: AAO research. Names and declarations: Flame's map (DiaLight). Cross-reference: Netherhold record [`ComputerPlayer_Task7_DigRoute`](https://github.com/franjom/netherhold/blob/b4a1049bc43d05e2d89db489e4c0b0a8c1bc478f/docs/research/functions/004FDC50.md) (its confidence: HYPOTHESIS) |

**Purpose.** Moves the route cursor from its start to the target, one tile at a time: it marks diggable tiles for the
Imps, places bridge tiles over water and lava, and asks the engine's navigation whether the target can already be
walked to. During an attack it stores the tunnel where the route first meets enemy land. Every keeper route uses it:
gold routes (next phase 6), the joining passage of a room plot (handed over by `004FD030`), the claim of a neutral
Portal by room planning, and the attack planner's tunnel (`004FAEF0` sets phase 7 with next phase 4).

**Algorithm.**

1. **Build area.** When the target lies outside the build area `+0x12`..`+0x1E` (signed comparison) and the next phase
   is neither 0 nor 4, the task ends at once with budget 0: phase 4, next phase 4, task time counter 0
   (`flags & 0xD13FFFFF | 0x11000000`, `004FDCA8`).
2. With a budget left, one pass per unit of the budget, the unit spent at the top of the pass:
   1. **Arrival.** A cursor equal to the target ends the task.
   2. **Enemy land.** When the attack nibble (`+0x4BA & 0xF`, the attacked player's index + 1) is set and `004FDB90`
      finds enemy land in the 3 × 3 square around the cursor: the nibble is decremented; the first of that player's
      eight tunnel slots whose first word is 0 receives the cursor and the target (none free: nothing is stored); the
      nibble is cleared; the task ends.
   3. **Terrain.** The cursor tile's terrain flags are asked once (slot `0x6C`):
      - **water** (`0x80`): a Wooden Bridge when its availability is 3, else a Stone Bridge when that is 3, else the
        task ends. A bridge tile needs the placement test (slot `0x22C`) and the build (`004C5B40(x, y, type, 0, 0)`);
        then the line walker `00502230` moves the cursor, and its answer 0 ends the task. A refused placement or build
        leaves the cursor where it is;
      - **lava** (`0x100`): a Stone Bridge when available, else the task ends; the same steps;
      - **diggable** (`0x8`): unless the tile already carries a dig or claim task of the keeper (`00508290` answers 1
        or 2), it needs at least 51 free task entries (`500 − free < 450`, unsigned, `004FDEB7`..`004FDEC4`) and the
        handler's acceptance of the dig action `0x28`; otherwise the call ends with budget 0 and the task goes on. After
        an accepted dig the untag counter `+0x4F7` becomes `0xF0`. **The cursor does not move**: the next pass looks at
        the same tile, so the route waits until the Imps have dug it;
      - **open ground** (anything else): the navigation query `00452970` is asked for a walk between the tile centres of
        the target and the cursor (20.12 fixed point, z 0; options 1, 0, 0, 0). Found: the cursor jumps to the target
        and the task ends. Not found: the line walker moves the cursor, and its answer 0 ends the task.
3. Every end of the task is the same code (`004FE026`, `004FE04D`, `004FE074`): the phase takes the next phase, the next
   phase becomes 4, the task time counter 0. For a gold route the seam dig therefore runs next, wherever the cursor
   stopped.
4. Returns the budget left when it is spent or the task has ended.

The terrain is read from the real map, explored or not. The C++ exception frame of the original (`0064D0E8`, the
compiler's bookkeeping for the action object) is not reproduced; it has no effect on the result.

**Known defects of the original.** All kept by the reconstruction.

- **A failed route ends like a successful one** ([RC1](#gold-economy-defects-confirmed-by-aao)): water or lava without an
  available bridge, and the walker's give-up, end the task as an arrival does, so the seam dig runs from wherever the
  cursor stopped. Verified statically and observed at runtime.
- A bridge whose placement the world refuses, or whose build fails, is tried again on the next pass as the same type: a
  refused Wooden Bridge never falls back to the Stone Bridge, and each pass spends a unit of the budget. Also recorded
  by Netherhold (no defect number in AAO's record).
- The free-task test `500 − free ≥ 450` is unsigned: a free count above 500 would wrap and also count as "short".
  Latent: the task list has 500 entries.
- A target outside the build area ends the route at once with phase 4; the next gold search chooses the same nearest
  deposit again, without end (Verified statically).
- A route that ends without storing a tunnel leaves the attack nibble set, so the enemy-land test runs on every later
  phase-7 route of the keeper (Verified statically: the nibble is set only by the attack planner's launches and cleared
  only by the initialiser, the planner's resumes and this function's store).
- The route has no detour around water or lava: it is one straight line with a wall walk around undiggable rock. Until
  the keeper has the needed bridge, a seam behind a lake is out of reach. A map limitation, made worse by RC1 and RC4.

**AAO policy branches.** `[economy] failed_gold_route_handling` tells a gold route's arrival over open ground from a
failed route (using the walker's wall-walk bit) and gives a failed route up without the seam dig; `route_dig_ahead`
marks several tiles of the line at once; `[expansion.route] planner` replaces the walker's step by a planned least-cost
path for the routes AAO plans, with door breaching (`[expansion.door_breach]`) and a stall limit (`[expansion]
stall_ticks`); `[attack] route_planner` does the same for attack routes. Under `"native"` the function is equivalent to
the machine code; the line walker stays native either way.

**Open questions.** The real engine callees (the walker, the navigation query, the placement and build calls, the
action handler) are stubs in the equivalence test; maps larger than 32 × 32 are not generated. Why the navigation query
answered "no route" for routes whose deposit had already been mined (observed for four gold routes in AAO's match logs)
is not established.

### 004FDB90 — Enemy-land test

| | |
|---|---|
| Flame name | `fun_4FDB90`, member of `MyComputerPlayer` |
| Extent | `004FDB90`–`004FDC45`, 182 bytes |
| Native signature | `int __thiscall fun_4FDB90(MyComputerPlayer *this, int position)` — from Flame's map; `position` holds x in the low word and y in the high word. AAO's machine check: not recorded |
| AAO C++ | `aao::recon::enemyLandTest`, through `aao::recon::testEnemyLand` ([source](../../src/native_ai_reconstruction.cpp)) |
| Called by | `004FDC50` route dig |
| Calls | Engine: `004BF390` hostility test by player tag (contract-verified); world slots `0x1CC`, `0x1D0` |
| Data read in place | `006BC3B0` step table; the map elements (the owning player's tag: low 12 bits of word `+8`) |
| AAO configuration | `[reconstruction] enemy_land_test` (acts only with `route_dig` reconstructed); policy entry `[attack] route_hero_land` (in the route dig) |
| Status | Reconstructed and equivalence-verified (8 of 8 blocks; mutation check passed) |
| Provenance | Origin: AAO research. Names and declarations: Flame's map (DiaLight). Cross-reference: Netherhold record [`ComputerPlayer_EnemyTileNearCursor`](https://github.com/franjom/netherhold/blob/b4a1049bc43d05e2d89db489e4c0b0a8c1bc478f/docs/research/functions/004FDB90.md) (its confidence: HYPOTHESIS) |

**Purpose.** Answers 1 when a tile of the 3 × 3 square around the route cursor belongs to a player the keeper is
hostile to.

**Algorithm.**

1. For the nine steps of the table `006BC3B0` in order (the eight neighbours from north clockwise, then the tile
   itself), adds the step to the position.
2. Looks at the tile only when its x is below the map width (slot `0x1CC`) and then its y below the height (slot
   `0x1D0`); both are asked afresh for each tile and compared unsigned, so a step to −1 is outside the map.
3. Passes the tag of the tile's owning player to `CPlayer::fun_4BF390`: 0 for the player's own tag; otherwise 1 exactly when the byte
   of the player's alliance table at `+0x1AE`, indexed by the other player's number (`+0x10FC` of the player the tag
   names), is 0 (contract-verified). The first non-zero answer (tested as a whole register) returns 1.
4. Otherwise returns 0.

**Known defects of the original.** None identified.

**AAO policy branches.** None in this function. With `[attack] route_hero_land` the route dig asks a different
question for a planned attack route (only the attacked keeper's land ends it) and does not call this test there.

### 004FD750 — Gold seam dig (task phase 6)

| | |
|---|---|
| Flame name | `fun_4FD750`, member of `MyComputerPlayer` |
| Extent | `004FD750`–`004FDB83`, 1,076 bytes |
| Native signature | `char __thiscall fun_4FD750(MyComputerPlayer *this, char actionsLeft)` — from Flame's map; returns the budget left. AAO's machine check: not recorded |
| AAO C++ | `aao::recon::goldSeamDig`, through `aao::recon::digGoldSeam` ([source](../../src/native_ai_reconstruction.cpp)) |
| Called by | `00500C20` tick, task phase 6 (call at `00501216`) |
| Calls | Engine: `0050E5C0` action handler; world slots `0x1FC` (bounds), `0x6C` (terrain data) |
| Keeper fields | `+0x72`/`+0x74` target, `+0x76`/`+0x78` cursor, spiral state `+0x8F` (x step), `+0x90` (y step), `+0x91` (leg kind), `+0x92`, `+0x93` (leg lengths), `+0x4F7` untag counter, `+0x04`, `+0x00` |
| AAO configuration | `[reconstruction] gold_seam_dig`; policy entries `[economy] gold_seam_access_check`, `connecting_earth_tiles`, `mining_area_radius`, `seam_tiles_per_action`, `gold_marks_by_demand`, `[economy.infinite_gold_cover]`, `[economy.mining_relief]`, `[expansion.devices] suspend_mining` |
| Status | Reconstructed and equivalence-verified (42 of 42 blocks; mutation check passed) |
| Provenance | Origin: AAO research. Names and declarations: Flame's map (DiaLight). Cross-reference: Netherhold record [`ComputerPlayer_Task6_MineSeam`](https://github.com/franjom/netherhold/blob/b4a1049bc43d05e2d89db489e4c0b0a8c1bc478f/docs/research/functions/004FD750.md) (its confidence: HYPOTHESIS) |

**Purpose.** Marks the gold around the target for digging, on a square spiral that starts at the target and ends when a
column leg reaches 7 tiles (a 7 × 7 area), one tile per unit of the action budget.

**Algorithm.**

1. Runs while the task phase is 6 (`flags & 0x3C00000` equal to `0x1800000`), tested at the start and before each leg,
   not between the tiles of a leg. The cursor is read from memory for every tile.
2. **A tile is marked** when it is in the map (slot `0x1FC`), its terrain has a gold value (word `+0x185`), its terrain
   (asked a second time) is diggable (flag 8), and the task list has more than 20 free entries (unsigned). Then the dig
   action `0x28` is issued and the untag counter `+0x4F7` becomes `0xF0`. A tile that fails a test costs its unit and is
   passed over.
3. **On the target tile** (cursor equal to the target): spends a unit, tries the tile, steps x by one and starts the
   spiral: `+0x8F` = 0, `+0x90` = 1, `+0x92` = `+0x93` = 1, `+0x91` = 2.
4. **Otherwise the legs alternate.** `+0x91` equal to 2 is a column: y steps by `+0x90` for `+0x93` tiles; at its end
   `+0x92` grows by one, `+0x93` takes it, `+0x8F` = −`+0x90` and `+0x91` = 1. Any other value is a row: x steps by
   `+0x8F` for `+0x92` tiles; at its end `+0x92` = `+0x93`, `+0x90` = `+0x8F`, `+0x91` = 2, and a column length of 7 or
   more (signed) ends the task: the phase bits and the task time counter are cleared.
5. A refusal of the action handler (the whole 32-bit answer 0) ends the call: on the target tile with the unit already
   spent, on the spiral with budget 0.

The spiral restarts only when the cursor stands on the target; otherwise it continues with the leg state the last seam
left. No random draw. The original's C++ exception frame (`0064D0C8`) is not reproduced; it has no effect on the
result.

**Known defects of the original.** All kept by the reconstruction.

- **The spiral marks gold it has no access to** ([RC2](#gold-economy-defects-confirmed-by-aao)): every gold tile of the
  square is marked, also tiles that earth nobody marks separates from the route's end. It marks no earth itself.
  Verified statically and observed at runtime.
- After a failed route (RC1) it runs from wherever the cursor stopped, with the leg state of the previous seam, and marks
  gold the Imps cannot reach.

**AAO policy branches.** `[economy] gold_seam_access_check` marks a gold tile only when one of its four neighbours is
ground an Imp can stand on or carries a dig or claim task of the keeper; `connecting_earth_tiles` then marks the short
line of earth to such a tile; `mining_area_radius` changes the spiral's end (native 3, the 7 × 7 area);
`seam_tiles_per_action` spends one unit per several tiles; `gold_marks_by_demand` stops marking finite gold the keeper
does not need yet; `[economy.infinite_gold_cover]`, `[economy.mining_relief]` and `[expansion.devices] suspend_mining`
leave out tiles under threat or while the Imps are needed elsewhere. Under `"native"` the function is equivalent to the
machine code.

### 00502230 — Line and wall walker

| | |
|---|---|
| Flame name | `fun_502230`, member of `MyComputerPlayer` |
| Extent | `00502230`–`005027C4`, 1,429 bytes |
| Native signature | `int __thiscall fun_502230(MyComputerPlayer *this)` — from Flame's map. AAO's machine check: not recorded; the reconstructed route dig calls the original through this declaration |
| AAO C++ | none (native) |
| Called by | `004FDC50` route dig (after a bridge tile and on open ground) |
| Calls | AI: `005027D0` side chooser; engine: `00453D10` (`MyMapElement::sub_453D10`); world slot `0x208` |
| Data read in place | `0069A070`, `0069A074` (not identified), `006DA4A8` terrain records |
| Keeper fields | `+0x76`/`+0x78` cursor (moved), `+0x72`/`+0x74` target, `+0x7A` start of a wall walk, `+0x00` bit 1 (wall-walk bit) |
| AAO configuration | none; AAO's route planner (`[expansion.route] planner`, `[attack] route_planner`) replaces its step for the routes AAO plans, and it stays the fallback |
| Status | Native, read by AAO |
| Provenance | Origin: AAO research (the parts below). Names: Flame's map (DiaLight). Cross-reference: Netherhold record [`ComputerPlayer_LineWalk`](https://github.com/franjom/netherhold/blob/b4a1049bc43d05e2d89db489e4c0b0a8c1bc478f/docs/research/functions/00502230.md) (its confidence: HYPOTHESIS) |

**Purpose.** Moves the route dig's cursor to the next tile the route must deal with: along the straight line to the
target, or around an obstacle by following its wall.

**What AAO read and observed.** AAO did not reconstruct this function; only the following is AAO's own reading.

- **Straight mode** (flag bit 1 of `+0x00` clear). The step moves along x only when |dy| < |dx|, otherwise along y
  (AAO's reading of a decompilation). Open floor is passed over. A tile with the blocking terrain bits (`0x81`, or lava
  `0x100`) without the diggable path switches to a wall-following walk. The walker reads terrain flags `+0x17B`
  (`0x81`, `0x100`, `0x8`) and `00453D10` from the real map, explored or not. Verified statically.
- **Answer 0, first place** (`0050225E`, straight mode only): the walk position equals the target, every tile of the
  straight line from the cursor to the target (the target included) being open ground (no `0x81` or `0x100` flag). The
  cursor is not moved. Verified statically.
- **Answer 0, second place** (`00502710`, wall mode only): the wall walk came back to its start `+0x7A`. Verified
  statically.
- **The wall-walk bit.** Bit 1 of `+0x00` is set at `00502420` when a wall walk starts and cleared only at `005027A1`,
  on reaching the walk's exit, which answers 1. After an answer 0 the bit therefore tells an open line (clear) from a
  wall walk that gave up (set). The route dig ends the task on either answer 0. Verified statically.
- **Known defect: a search without an end.** The loop at `00502353`–`00502412`, which looks for the far side of an
  obstacle, steps towards the target until it meets a tile that can be dug, is not solid, or is lava. It does not test
  for having arrived, and at the target its step still moves by one tile. When the target itself is solid and
  impenetrable (terrain flag `0x2`, no lava) and nothing on the line ends the loop earlier, it swings between the target
  and the tile before it for ever, and the game stands still. Verified statically, and observed at runtime in the memory
  of a hung game.
- **How such a target arises.** The site search `005012A0` takes any solid tile with the diggable flag `0x8` for the end
  of a room's passage. A gem tile carries both `0x8` and `0x2`, so a room planned from a room beside a gem seam can get a
  passage that ends inside the seam. Verified statically; observed at runtime once.
- **Runtime match.** In one of AAO's matches, the predicted straight-mode walk of a stock gold route from a Workshop at
  (41,6) to the target (47,9) matched every logged dig mark. Observed at runtime. The same straight-line walk was
  observed for the stock attack planner's tunnels: an attack route dug through the keeper's own reinforced walls on
  the line from its start room. Observed at runtime.
- **Route shapes.** AAO attributes the staircase and zigzag dig routes it saw in play to this walker. Observed at
  runtime; the mechanism was not analysed further. Routes ending on the first answer 0 were seen in play for deposits that had already been
  mined, after the navigation query had answered "no route"; the reason for that answer is **Open**.

For the side choice, the wall walk's details and the walker's other branches, see Netherhold's records of this function
and of `005027D0`; AAO has not verified them.

**Known defect: a walk that never ends.** The search for the far side of an obstacle (`00502353`–`00502412`) ends on a tile that can be dug (`00453D10`), that is open (world slot `0x208`) or that is lava. It does not ask whether it has reached the target. When the target is solid and impenetrable, no tile on the line before it ends the search, and the tile (x, y + 1) behind it does not either, it goes back and forth between these two tiles and the game stands still. The game makes such targets itself: the site search `005012A0` lets a passage to a new room end in a gem seam, whose terrain has both the diggable and the impenetrable flag. Verified statically, in the memory image of a match that hung, and by running the original code on random ground. AAO follows the same steps before it calls the walker and gives such a passage up; every other walk is the original's.

### 005027D0 — Wall-following side chooser

| | |
|---|---|
| Flame name | `fun_5027D0`; Flame's map lists it as a thiscall member of `CWorld` with six further arguments, returning `BOOL`, and Flame's C++ has no declaration of it. AAO has not checked this declaration against the machine code |
| Extent | `005027D0`–`00502E80`, 1,713 bytes |
| AAO C++ | none (native) |
| Called by | `00502230` line walker |
| Calls | Engine: `00453D10` (`MyMapElement::sub_453D10`); world slot `0x208` |
| Data read in place | `0069A070`, `0069A074` (not identified), `006DA4A8` terrain records |
| Status | Native, read by AAO (call graph and data references only) |
| Provenance | Names: Flame's map (DiaLight). Cross-reference: Netherhold record [`ComputerPlayer_WallHugChooseSide`](https://github.com/franjom/netherhold/blob/b4a1049bc43d05e2d89db489e4c0b0a8c1bc478f/docs/research/functions/005027D0.md) (its confidence: HYPOTHESIS) |

**Purpose.** Chooses the side on which the line walker follows the wall of an obstacle. Its callers, callees and data
references above are AAO's reading of the call graph; how it chooses is a third-party reading that AAO has not
verified (Third-party reading): see
[Netherhold's record](https://github.com/franjom/netherhold/blob/b4a1049bc43d05e2d89db489e4c0b0a8c1bc478f/docs/research/functions/005027D0.md).

### 00452970 — Navigation query

| | |
|---|---|
| Flame name | `MyGlobNav_route4_452970` (Flame's map, 46 bytes) |
| Extent | `00452970`–`0045299D`, 46 bytes (Flame's map) |
| Flame's declaration | A free `stdcall` function of seven arguments returning `BOOL`: two `int` pointers, a 16-bit integer and four `int` |
| Native signature (AAO's reading) | A **thiscall** of the world's map object (`ecx` = `CWorld +0x9DA`, read at `+0x18`) with seven stack arguments, which it removes (`ret 0x1C`). AAO's machine check: **contradicts** Flame's declaration (the only one of the 62 engine callees of the keeper AI that does) |
| Called by | `004FDC50` route dig (open ground); `00503060` battle step (a route query from the Heart) |
| Status | Native, read by AAO (callee listing and machine check); not contract-verified: the equivalence test answers it from a stub |
| Provenance | Origin: AAO research. Name and declaration: Flame's map (DiaLight) |

**Purpose.** Answers whether a walking route exists between two positions on the map.

**How the keeper AI calls it.** The route dig passes the 20.12 fixed-point centres of the target and of the cursor
tile (z 0), a tag argument and the options 1, 0, 0, 0; a non-zero answer means a route was found. The original pushes
the tag argument as a dword whose low word is the keeper's player tag and whose high word is the high word of the
cursor centre's x, left in the register. In the battle step the tag argument's high word is that of (Heart y << 12) +
`0x800`, not 0 for a Heart on row 16 or beyond. Whether the query reads that high word is **Open**; AAO's
reconstructions push the same dword.

**Calling it from C++.** Flame's declaration cannot make this call, because it has no map object. AAO's reconstructions
call `0x00452970` at its image address through a pointer with the listing's signature (a `__fastcall` whose second,
`edx`, argument is unused, which enters a thiscall correctly). The game runs the same code as the original call.

### 00634E80 and 006341B0 — Operator new and operator delete

| | |
|---|---|
| Names | None in Flame's map |
| What they are | The executable's `operator new` (`00634E80`, a thin wrapper of the C runtime's `__nh_malloc(size, 1)`) and `operator delete` (`006341B0`, a thin wrapper of `_free`) |
| Called by (in this chapter) | `00501C10` deposit scan, for its tile stack and tile marks |
| Status | Verified statically (callee listings) |
| Provenance | Origin: AAO research |

AAO's reconstruction of the deposit scan calls both at their image address (`address + imageDelta`, 0 in the game), so
it allocates from the same heap through the same code as the original, and the equivalence test reaches its models of
them at the same entries.

## Gold economy defects confirmed by AAO

Origin: AAO research, from AAO's match logs, the listings and the reconstructions. Every cause below is in the original
algorithm: AAO's reconstructions reproduce it, the reconstruction switched off (`"native"`) shows it, and the stock
computer player, which runs only original code, shows it in the same matches. It is not a task timeout: no task phase
lasted longer than about 780 ticks in the logs examined, and the stalls are in phases 0 and 4, which have no timeout.

| # | Cause | Where | Status |
|---|---|---|---|
| RC1 | **A failed route ends like a successful one.** On water or lava without an available bridge, or when the line walker's wall walk gives up, the route dig ends its task exactly as on arrival (`004FE026`, `004FE04D`, `004FE074`). The seam dig then runs from wherever the cursor stopped (with the leg state of the last seam) and marks gold the Imps cannot reach. | `004FDC50`, `004FD750` | Verified statically; observed at runtime (Alcatraz: gold marks on a lava island, never dug, the route's cursor stopped on lava) |
| RC2 | **The seam spiral marks gold it has no access to.** It marks every gold tile of its square around the target, also tiles separated from the route's end by earth nobody marks. A seam is a set of 4-connected gold tiles, so a single gold tile is its own seam and gets no route while a nearer seam exists. | `004FD750`, `00501C10` | Verified statically; observed at runtime (Small: one pending mark on an isolated gold tile until the end; both keepers ended with gold 0) |
| RC3 | **The untag timer removes one mark and stops.** Every dig action sets the untag counter to 240; on expiry the tick untags the first task of the dig list. The task is freed at once, so the loop's lookup of the next task by the freed task's index fails: one mark per expiry, and the counter is not set again unless the handler refuses. | tick `00500C20` | Verified statically (Flame's tick and AAO's reconstruction of it); observed at runtime (six expiries in one match, each removing exactly one of two or three pending marks) |
| RC4 | **One dead mark blocks every gold search.** Both starts of a gold dig need an empty dig list. A mark that is never dug (RC1, RC2) and never untagged (RC3) stops the gold search for the rest of the match while the keeper pays wages from a shrinking reserve. | tick, `004FC690` | Observed at runtime (Alcatraz: gold falling to 0 for the last 1,900 ticks with the gate held by a pending list; the same state for 1,800 ticks for the stock keeper on Small) |
| RC5 | **The price gate.** A room's price is its price per tile × its area (a 25-tile Temple: 3,000 × 25 = 75,000, a full 25-tile Treasury). The native room selection never passes over a room it cannot pay for, so the rooms after the Temple in the room order wait until the keeper holds that sum at once. | `004FC690` price test `004FC965` | Native behaviour, not a defect; documented in [construction](construction.md) |
| RC6 | **The search reads its deposit before it rescans.** | `004FD590`, room planning's price branch | Verified statically; minor |
| — | **A target outside the build area** ends the route at once with phase 4; the next search chooses the same deposit again, without end. | `004FDC50` (`004FDCA8`) | Verified statically |
| — | **Lava and water without a bridge.** The route has no detour around a lake; a seam behind it stays out of reach until the bridge is available. | `004FDC50`, `00502230` | Map limitation, made worse by RC1 and RC4 |

**The route-access defect.** In play both keepers, the stock computer player included, were seen to mark a gold
deposit without marking the earth between their dungeon and the deposit. The route start `004FD660`, the route dig and
the walker were candidates. AAO resolved it: the marks without access come from RC1 (the seam dig running after a
failed route) and RC2 (the seam spiral's reach), not from the route start or the walker's side chooser. Verified
statically and observed at runtime.

**The first route and the walls of the Heart.** Neither the route dig nor the walker asks whether a tile belongs to the
ring of walls around the keeper's own Heart: a gold route digs through it as through any other diggable wall. On maps that
close the ring and give less gold than the first room costs, this is how the original keeper gets out. Verified statically.
AAO's route planner gives a tile of that ring an extra cost instead, so that an existing way out is preferred
(`[rooms.placement] open_heart_ring`).

The keeper also knows only the four nearest seams (the deposit scan's four slots); when all four have failed, the
nearest is tried again. AAO's corrections of RC1 to RC4 and RC6 are policy branches of the reconstructions named in the
entries above (`[economy]`); under `"native"` every function is the original.

## Mining and the Treasury

Engine behaviour outside the keeper AI, summarised only as far as it explains the functions above; the full mechanics
are in [engine mechanics: the world](engine-mechanics-world.md). Verified statically unless marked.

- The keeper only marks tiles; Imps take the marks as work through the engine's worker job selection (`00469AF0`) and
  dig, claim and mine them in their own creature states.
- **Where a keeper's gold is kept.** Gold is stored only on the tiles of its Treasuries and on the 16 tiles of the ring
  of its standing Dungeon Heart; gold that finds no room stays on the floor and is not the keeper's money. The limit per
  tile is a level value: `Obj6F2550 +0x54` for a Treasury tile and `+0x58` for a Heart tile. The standard values are
  **3,000** for a Treasury tile and **1,000** for a Heart tile, so a Heart stores 16,000 and a keeper's whole store is
  16,000 + 3,000 x its Treasury tiles. Status: the two fields Verified statically; the standard values from the game's
  data (`GlobalVariables.kwd`, variables 24 and 25; that a variable's number gives its field is an inference, consistent
  for both) and from runtime observation: keepers without a Treasury stop at exactly 16,000, and keepers with 18 and 49
  Treasury tiles at 70,000 and 163,000. An earlier edition of this reference gave 1,000 for a Treasury tile; that was
  wrong.
- **A room above the store can never be started.** Room planning (`004FC690`) starts a room only while the keeper holds
  its whole price, and a keeper never holds more than its store. A 25-tile Temple costs 75,000: with a Heart and a
  16-tile Treasury (64,000) the price test fails for ever. The room selection (`004F93B0`) keeps choosing the first
  missing room of the order, so the rooms after it are not built either. Status: Verified statically (both functions
  are reconstructed and equivalence-tested); the consequence is an inference from them, not observed in play.
- An Imp carrying gold delivers it to a store of its keeper (`00464400`): it walks the keeper's rooms, keeps the
  Treasuries (type 1) and the Heart (type 5) when it is not flagged, that have room (`004F4700`) and can be reached
  (`00471630`), and takes the one with the smallest squared straight-line distance to the room's reference tile
  (`+0x2D`, `+0x2E`). A Treasury nearer the deposit therefore receives the deliveries while it has room. The carried
  gold is moved into storage by `004F3C60` (called at `00466B5D`).
- A Treasury tile costs 200 gold.
- The player's money is reconciled from the gold stored in Treasuries and the Heart by the player tick (`004B9EC0`,
  `004B9F60`..`004B9FA4`).

## Sources

Public sources for this chapter:

- AAO's reconstructions: [`src/native_ai_reconstruction.cpp`](../../src/native_ai_reconstruction.cpp) (functions
  `goldSearch`, `goldDepositScan`, `goldRouteStart`, `goldSeamDig`, `enemyLandTest`, `routeDig` and their dispatchers),
  [`src/native_ai_reconstruction.h`](../../src/native_ai_reconstruction.h).
- AAO's equivalence test: [`tests/native_ai_equivalence.cpp`](../../tests/native_ai_equivalence.cpp) and its model
  [`tests/native_ai_equivalence_model.inc`](../../tests/native_ai_equivalence_model.inc); method in
  [verification-method.md](verification-method.md).
- AAO's configuration: [`config/AAO_Behavior_Normal.toml`](../../config/AAO_Behavior_Normal.toml) (the `[reconstruction]`,
  `[economy]` and `[expansion.route]` sections), [`src/behavior_config.h`](../../src/behavior_config.h).
- Flame (DiaLight): the address map
  [`mapping/DKII_EXE_v170.sgmap`](https://github.com/DiaLight/Flame/blob/f6e2a3d385bf2e6e95dc70cab88aa387bb7659d9/mapping/DKII_EXE_v170.sgmap)
  (names and declarations) and the reconstructed tick in
  [`src/dk2/MyComputerPlayer.cpp`](https://github.com/DiaLight/Flame/blob/f6e2a3d385bf2e6e95dc70cab88aa387bb7659d9/src/dk2/MyComputerPlayer.cpp)
  (upstream version; AAO patches this file).
- Netherhold, an independent reading of the same executable: the
  [keeper AI overview](https://github.com/franjom/netherhold/blob/b4a1049bc43d05e2d89db489e4c0b0a8c1bc478f/docs/KEEPER_AI.md)
  and the function records linked in each entry. AAO's statements stand on AAO's own verification.

---

Part of the [Dungeon Keeper II — Native Engine Reference](README.md) by GeroyAnekdotov, Advanced AI Overhaul. Text
licensed under [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/); see [Licence](README.md#licence) for what it covers.

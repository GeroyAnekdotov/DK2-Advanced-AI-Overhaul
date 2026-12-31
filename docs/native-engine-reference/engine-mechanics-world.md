# Engine mechanics: map, rooms, economy and creatures

This chapter collects what AAO's research established about the game world the computer keeper acts in: terrain and
liquids, what a player knows of the map, rooms and their limits, gold and creature supply, creature needs, research,
training, torture and prisoners, the attraction of the unique (elite) creatures, and the per-map replacement of keeper
presets. It is organised by finding, not by function. The keeper AI's own functions are described in the other
chapters ([construction](construction.md), [economy and routes](economy-and-routes.md), [creatures](creatures.md),
[defence](defence.md), [attacks](offence.md)); this chapter names them only where an engine mechanic explains what they
do.

Each finding gives what the engine does, the addresses and data involved, its evidence status (the labels of the
[README](README.md#status-labels)) and its provenance. Unless a finding says otherwise:

- **Provenance** is AAO research: AAO's static reading of the pinned `DKII-DX.exe` (Ghidra and Capstone) or of the
  game's own data files in the installation (`Data\editor\*.kwd`, the map files `*.kld`), and AAO's match logs.
- **Names** of functions and fields written in Flame's style (`CCreature::fun_48EBF0`, `CPlayer::takeThingInHand`,
  `MyTerrainDataObj`, `Obj6F2550`, `stateFlags`) come from Flame's address map
  ([`DKII_EXE_v170.sgmap`](https://github.com/DiaLight/Flame/blob/f6e2a3d385bf2e6e95dc70cab88aa387bb7659d9/mapping/DKII_EXE_v170.sgmap),
  DiaLight). Flame's automatic names are not always meaningful; where AAO found one misleading, the text says so.
- **Data file layouts** (record sizes and field offsets of the KWD files) were read by AAO; where the sources say so,
  OpenKeeper's [KWD readers](https://github.com/tonihele/OpenKeeper) served as a format reference (no code taken).
  Values are quoted from the files of the original 1.7 installation; no file of the game is reproduced.
- A third-party reading that AAO did not verify is not stated as content; the text points to the third party instead.

`Obj6F2550` is the global block of game variables at `006F2550` (loaded from the level's variables); `Obj6F2550 +0x54`
is therefore the dword at `006F25A4`.

## Contents

| Section | Findings |
|---|---|
| [1. Map, terrain and liquids](#1-map-terrain-and-liquids) | Terrain data and flags; map file layout; navigation bytes; who may cross which liquid; bridges; digging and hostile walls; gems |
| [2. Map knowledge and fog of war](#2-map-knowledge-and-fog-of-war) | The revealed bit; level-start reveals and landmarks; readers of the bit; the reveal circle and the renderer; what the stock computer player knows |
| [3. Rooms](#3-rooms) | Room types and room data; the buildable tile rule; sale and cleanup; captured rooms; Library storage; Workshop crates; Graveyard bodies; room slots and positions; room area limits; special map rooms |
| [4. Economy](#4-economy) | Gold in the map; carrying and storing gold; the Treasury; the creature pool; the Portal generator, attraction and weights; the Portal creature limit |
| [5. Creatures](#5-creatures) | Needs, pay and anger; alignment and mixed company; research; research-capable creatures; training; torture; prisoners and Heal; how an Imp rescues an unconscious creature; elite creature attraction |
| [6. Keeper presets on maps](#6-keeper-presets-on-maps) | The per-map preset exception table `006A30A0`; lobby and profile facts |

## 1. Map, terrain and liquids

### 1.1 Terrain data and terrain flags

**`Terrain.kwd`.** Records of 552 bytes, the first at byte 56 of the file (the common KWD header is 56 bytes, the item
count a uint32 at byte 20). The terrain flags are the dword at record offset 400; the engine's loaded terrain data
(`MyTerrainDataObj`) holds them at `+0x17B`, and at runtime they equal the file's value (for example terrain 8
`0x1000A424`, terrain 9 `0x1003286D`). Status: Verified statically (file parse), Observed at runtime (logged flags).

| Terrain flag | Meaning as the engine uses it | Where read | Status |
|---|---|---|---|
| `0x1` | Solid | site search `005012A0`; `00453D10` (solid tile without `0x2`) | Verified statically |
| `0x2` | Impenetrable (a solid tile with it cannot be dug) | `00453D10` | Verified statically |
| `0x4` | Claimed floor (the "player's non-solid claimed floor" test `00453B30`) | buildable rule `0044F630` | Verified statically |
| `0x8` | Diggable | the dig path `005129A0` → `00512A20` → `00512D20`; site search `005012A0`; route walk | Verified statically |
| `0x80` | Water | route walk `004FDC50` / `00502230` (tests `0x81`) | Verified statically |
| `0x100` | Lava | route walk | Verified statically |
| `0x200` | Revealed to the local player at level start whatever its owner (`00451FD0`) | level start | Verified statically; **no terrain of the 1.7 data carries it** |

The site search also tests the terrain data field `+0x1CB`; its meaning is not recorded.

**Gold value.** Gold and Gems hold 3,000 gold per tile in the data (offset 410 of a record, ten bytes after the flags).
The engine's gold deposit scan reads a terrain's gold value from `MyTerrainDataObj +0x185`, ten bytes after the flags
at `+0x17B`; that this is the same field is an **Inference** from the matching distance. AAO's match logs agree with
3,000 per tile (13 tiles holding 39,000 on one map, 91 tiles holding 285,000 on another), and one mining strike yields
about 273 gold (3,000 / 11). Status: Verified statically (data), Observed at runtime (totals and the strike size).

**Gems are diggable for ever.** Gems carry the diggable flag `0x8` and never fall (they are infinite gold). Status:
Verified statically. A consequence for the computer player's room site search, which accepts a solid tile by that flag,
is described in [1.6](#16-digging-marks-hostile-walls-and-gems).

**Terrain ids** named by the sources: 1 Impenetrable Rock, 8 Claimed Path, 9 Reinforced Wall, 12 Portal (flags
`0x20000034`), 33 `Hero Gate [ 2x2 ]` (flags `0x800014`). The hero settlement terrains are ids 28, 29, 33, 34, 35, 37
and 40. Status: Verified statically (data).

### 1.2 Map file layout

- **Map tiles** (`Data\editor\maps\<Name>Map.kld`): four bytes per tile from byte `0x24` (terrain id, owner, bridge
  terrain, a filler byte); the Onslaught map is 80 × 80 tiles. Status: Verified statically (file parse of one map).
- **Things** (`<Name>Things.kld`): action points are things of type 197, 56 bytes, with their flags at payload offset
  52 (`0x14` on the two action points of Bottleneck). Status: Verified statically (file parse).
- **Variables** (`<Name>Variables.kld`): 16-byte records; id 1 holds the creature pool, id 2 availability (creatures and
  rooms). Status: Verified statically (file parse). The runtime availability, not the file value, decides
  ([3.1](#31-room-types-room-data-and-availability)).

### 1.3 The navigation byte

The map keeps one navigation byte per tile (`CMap +0x18`, row-major; the map is at `world + 0x9DA`). `0044FC40` writes
it from the terrain: solid → `8`, water → `1`, lava → `3`. The high nibble is used for doors (its writer `004A66F0` is
a third-party reading: see [Netherhold's records](https://github.com/franjom/netherhold/blob/b4a1049bc43d05e2d89db489e4c0b0a8c1bc478f/docs/research/functions/INDEX.md)).
Bit `0x08` always blocks a line of sight in `004511A0`; **water and lava never block a line**. Status: Verified
statically. The line-of-sight walk itself is described in [Engine mechanics: play](engine-mechanics-play.md).

The world slot `CWorld` vtable `+0x208` (`00509200`) answers the navigation bit 8 of a tile for the AI.
Status: Verified statically.

### 1.4 Creatures in water and lava: who may cross which liquid

**The navigation setup.** `CCreature::fun_48EBF0` (`0048EBF0`) prepares every path search of a creature:

1. It sets the global `006EC9DC` when the creature definition's flag `0x20` (`MyCreatureDataObj +0x686`, tested at
   `0048EC20`) is set, or when the creature flies (virtual slot `0x88`, `CCreature::fun_48ED40`).
2. It sets the global `006EC9E4` for the definition's flag `0x10` (tested at `0048EC4D`), or flight.
3. It calls the step test `sub_4C8BD0` (`004C8BD0`).

**The step test** `004C8BD0` refuses a step into a navigation cell of kind 3 from a cell of another kind unless
`006EC9DC` is set (`004C8C9C`–`004C8CBD`), and a step into a cell of kind 1 from another kind unless `006EC9E4` is set
(`004C8CBE`–`004C8CDF`). A step **within one kind is never refused**: a creature that stands in a liquid it may not
enter can still move inside that pool and leave it.

That kind 3 is lava and kind 1 is water is an **Inference**: they match the values `0044FC40` writes for lava and water
([1.3](#13-the-navigation-byte)) and the creature flags below.

**Which flag is which liquid.** In `Creatures.kwd` (records of 5,449 bytes from byte 56; the movement flags dword at
record byte 3,836):

| Flag | Set on | Liquid |
|---|---|---|
| `0x20` | Salamander, Firefly, Giant, Fairy, Horned Reaper, and their unique forms | Lava (**Inference**, consistent) |
| `0x10` | Every creature except the Vampire and its unique form | Water (**Inference**, consistent) |
| `0x2000` | Firefly, Fairy | Flight (both also carry `0x10` and `0x20`) |

OpenKeeper's readers name the flags the same way (`CAN_WALK_ON_WATER` `0x10`, `CAN_WALK_ON_LAVA` `0x20`, `CAN_FLY`
`0x2000`; format reference, no code taken). The Imp carries `0x10` and not `0x20`: it walks on water and not on lava.
The computer player's attack front agrees: its front walker (`004FB69D`–`004FB6CF`) passes over creatures that carry
both `0x10` and `0x20`, so that the front is walked by a creature the liquids stop ([attacks](offence.md)).

Status: Verified statically (machine code and data). Provenance: AAO research; format reference: OpenKeeper.

**Lava damage.** The damage a creature takes on lava was not verified by AAO; for a third-party reading see
[Netherhold's records](https://github.com/franjom/netherhold/blob/b4a1049bc43d05e2d89db489e4c0b0a8c1bc478f/docs/research/functions/INDEX.md).

### 1.5 Bridges

- **Bridge rooms.** Wooden Bridge (room 8) and Stone Bridge (room 17) both have the room flags `0x1083` in `Rooms.kwd`:
  placeable on water and on lava. The Hero Stone Bridge is room 22. Status: Verified statically (data).
- **Where a bridge tile may stand.** The buildable rule `0044F630` ([3.2](#32-the-buildable-tile-rule-and-the-construction-request))
  requires the room's liquid flags to match the terrain and an orthogonal neighbour that is the player's own non-solid
  claimed floor, so **a bridge grows one tile at a time from the keeper's own claimed ground**. Status: Verified
  statically.
- **A sold bridge tile** reverts to the water or lava beneath; the sale tests no creature on the tile. Status: Verified
  statically (no test in the sale).
- **Bridge availability on the stock maps** (map variables, id 2, rooms; file values, a guide only): most Skirmish maps
  list both bridges with value 3 (available from the start); Islands has the Wooden Bridge 3 and the Stone Bridge 4;
  Warrens has no Wooden Bridge record and the Stone Bridge 4; Alcatraz and Hopping have no bridge record (not available).
  What the values mean is in [5.2](#availability-in-a-skirmish-and-the-research-order). Status: Verified statically (file
  parse).
- **The computer player** builds bridges only inside its route dig `004FDC50` (a Wooden Bridge on water when it is
  available, else a Stone Bridge; on lava only a Stone Bridge) ([economy and routes](economy-and-routes.md)).
- **Claiming beyond a liquid.** The native claim rule beyond water or lava was not traced. Status: Open.

#### Ways a level's script opens

A level's script can replace the terrain of single tiles, for example lava by a path (trigger action 22,
`ALTER_TERRAIN_TYPE` in OpenKeeper's naming). Thirteen original levels use it. Of the Skirmish maps, Siege changes one tile
and Hopping forty: neither bridge can be built there, and the ways between its islands open when keeper 3 or 4 claims
certain single tiles. Status: the data is **Verified statically** in the level files. That the script reacts to a computer
keeper's claim is **Observed** in two AAO matches: the number of tiles no way leads to fell right after the keeper's claims.

### 1.6 Digging: marks, hostile walls and gems

- **The dig path has no owner test.** A dig mark goes `005129A0` → `00512A20` → `00512D20` → `00507BB0` (mark) and
  `00507EF0` (remove). It asks for the terrain flag `0x8` (diggable), not whose tile it is and not whether it is
  reinforced. The Imp's dig `00496E00` has branches for its own keeper, for neutral ground and for any other owner;
  `00453D10` asks only for a solid tile without the impenetrable flag `0x2`. Status: Verified statically.
  **Observed at runtime** for another keeper's walls: two reinforced walls of one keeper carried another keeper's dig
  mark and later became its floor (AAO's match logs). Not observed for walls of the hero player.
- **How long it takes.** In one match of AAO's logs, opening a hostile wall took the Imps 139 to 210 ticks as a rule (up
  to 746), a door 43 to 85 ticks (some 290 to 545). Status: Observed at runtime (one match).
- **The Imp's work selector** `00469AF0` calls the tile predicate, the release helper and the assignment helper;
  `00512A20` calls `00512D20` on two paths and the removal helper `00507EF0`. Status: Verified statically.
- **The untag action** of a dig mark is player action `0x29`. Status: Verified statically.
- **Gems in room planning.** The computer player's room site search `005012A0` accepts a solid tile by its diggable flag.
  Gems carry it and never fall, so a plot laid over a gem tile waits for a tile that can never be claimed; this was seen
  to end a keeper's room development on one map (a Combat Pit plot over a gem). Status: Verified statically, Observed at
  runtime ([construction](construction.md)).
- **Gem marks are untagged with gold marks.** The computer player's gold untag `004FA7C0` removes the marks of gem tiles
  too; only a deposit search that chooses the deposit sets them again. Status: Verified statically
  ([economy and routes](economy-and-routes.md)).

## 2. Map knowledge and fog of war

### 2.1 The revealed bit

The only per-tile fog state is the "revealed" bit of the **local (rendering) player**: `MyMapElement +8`, bit `0x2000`
(byte `+9`, bit `0x20`). Computer keepers keep no visibility state of their own. The global `gameCfg.fogOfWar`
(`0075AE8B`) is read only by `0050C800` and `buildLevelConfig`. The local player is the world's virtual slot `+0x264`
(`CWorld +0x7243`). Status: Verified statically (Capstone scan of every access to the word `+8` and the byte `+9`).

### 2.2 Level-start reveals and visible landmarks

| Address | What it reveals | Status |
|---|---|---|
| `00451FD0` (fog on) | The local player's own tiles and their four neighbours, and every non-own tile whose terrain flags hold `0x200` (none in the 1.7 data) | Verified statically |
| `00451EF0` (fog off) | Every tile | Verified statically |
| `0050B5B0` (level set-up) | When `(world + 0x7239 & 0x40) == 0`: walks the action point list from `world + 0x12` (next at `CThing +8`) and reveals the inclusive rectangle `+0x38`..`+0x3C` (`Pos2us`) of every action point whose flags `+0x32` hold `0x10`. **No player condition**: the area is map design, the same for whichever player sits in a seat | Verified statically |

On Bottleneck the two action points with flags `0x14` cover (3,26)–(5,28) and (90,4)–(92,6), each over a Portal: two of
the four Portals are visible from the start under fog. A visual check in a test game showed exactly those two, and the
Imps at the far one could be heard. Portals and hero gates are not revealed by terrain (no terrain carries `0x200`).
Status: Verified statically (decompilation, file parse), Observed at runtime (visual check). Not verified at runtime:
that the live action point flags equal the file's after level set-up, and the `world + 0x7239` bit on other maps.

`00454B80` (10 callers) reveals one tile for the local player: the local player's claims (`0044FC40`), creature vision
(`0049D150`), an owner-wide reveal (`004BFF60`), the room reveal of event `0xB` (`004F2370`) and the script reveal of an
action point (`00518AD0`). None of them has a per-keeper equivalent. Status: Verified statically.

**The reveal cheat.** Player action `0x4B` → `00505D70` → `00451EF0` sets the bit on every tile only when the actor is
the local player, then rebuilds the render caches with bridge command 6. The change is persistent map state, saved with
the map. The reveal object (`004A3FC0`, case `0x76`) does the same. Status: Verified statically.

### 2.3 Who reads the bit

Simulation and interface code reads the bit, so writing it is **not** isolated from gameplay: `CCreature::tick` sets a
one-shot "seen" flag (creature `+0x3EA` bit `0x20000`) and the player record `[+3]`; creature and Casino sounds play only
on revealed tiles; the local player's creature vision reveals tiles (`00454B80`); hand drop permission checks it; so do
the hand check (`CPCEngineInterface::actWithObjUnderHand`), the "unexplored" tooltip and the minimap markers. Readers:
`0048A18D`, `00487B9B`, `004D6701`, `0048CC90`, `00517CB0`/`00517DE0`/`00517F10`, `0042D1F0`/`0042D4A0`, `0041CC50`.
Status: Verified statically.

### 2.4 The reveal circle and the renderer

- **The timed reveal circle (Sight of Evil)** is `00441B00`, `CBridge` vtable `+0xDC`. Fields: `+0x139F` start (0 =
  inactive), `+0x13A3` end, rectangle `+0x13A7`/`+0x13AB`/`+0x13AF`/`+0x13B3`, ticked by `MyGameSession::gameTick`
  through `CEngineInterface +4`. The radius grows to 1,280 fixed-point units (5 tiles) and shrinks again (integer square
  root `0065FAE0`; constants at `0066CC58`–`0066CC78`, seed table `0065FB14`); a tile is revealed while its fade byte is
  below 255. Every call through the slot `+0xDC` in the executable is inside a `CBridge` render function. Status: Verified
  statically.
- **The renderer** (`0043E320`, `0044DB70`) draws a tile as revealed when the bit is set, or `+0xDC` returns non-zero,
  or the camera mode is 2, 10 or 11; when `+0xDC` is non-zero the mesh builder also computes the Sight of Evil fade.
  Status: Verified statically.
- **Bridge command 6** → `00447CE0` → `004484A0` rebuilds the meshes of a tile rectangle and recomputes the local minimap
  colour (`00451C60` → `00451C90`, `CMap +0x20`) from tile data; it does nothing while `CBridge +0x12E3` is 0 (no 3D
  engine). Status: Verified statically.
- **Consequence (Inference, used by AAO's Observer view):** a render-only full-map view can be had without touching map
  state by answering "revealed" from the slot `+0xDC`, which only render code calls. AAO's Observer view replaces
  `00441B00` with its own C++ that answers 1 for every tile in full-map mode and the native answer otherwise. The minimap
  colour comes from the bit and keeps the player's own vision. A view of one computer keeper's vision has no native
  source, because no per-keeper visibility exists. Not verified at runtime: the appearance of full-map tiles drawn
  through the fade path, and its interaction with a real Sight of Evil.

### 2.5 What the stock computer player knows

The computer player's 51 member functions (and the 583 functions they reach by direct calls, to depth 6) never test the
revealed bit and never read `gameCfg.fogOfWar`. The only readers of the bit in that closure run after an action and
decide nothing: the minimap colour `00451C90`, the room neighbour masks `004EFCE0` / `004EFDE0` on room placement
(`004FD2B0` → `004C5B40` → `004F04F0`), the creature placement update `0048CC90` on a hand drop (`004BC710`) and the
creature initialisation `004872A0`. Status: Verified statically (Capstone scans).

| What the AI reads | How | Status |
|---|---|---|
| Terrain, map elements, bounds, the navigation bit, buildable tiles | World slots `+0x6C` `00509450`, `+0x1D4`/`+0x1D8`, `+0x1FC` `00509090`, `+0x208` `00509200`, `+0x22C` `00509280` → `0044F630`: raw tile data | Verified statically |
| Gold | The deposit scan `00501C10` walks **every tile of the map**, flood-fills clusters of terrain with a gold value from the raw map, and keeps the four clusters nearest to an owned room; no owner, visibility or fog test | Verified statically; Observed at runtime (with fog on, the cached deposits included one behind unexcavated ground, which the route walk then targeted) |
| Routes | The route walk `00502230` / `004FDC50` steps through raw terrain flags (`0x81`, `0x100`, `0x8`) and `00453D10`: water, lava and rock of tiles the keeper never opened | Verified statically |
| Room sites | The site search `005012A0` tests every tile of the candidate square from the raw map array (solid, diggable, `+0x1CB`, owner, room id); it is bounded only by the profile's build rectangle (`+0x12`..`+0x1E`) | Verified statically |
| Portals | Room planning `004FC690` (rooms 3 and `0x19`) takes the neutral Portal or Hero Portal nearest to the Heart from `004C61C0` with no discovery test | Verified statically |
| Sight of Evil | `005003A0` casts it at a random map position (2 % a call, profile mode 1) or at a tile whose owner passes `004BF390` (20 %, mode 2; `+0x4B6` bits 20–21). No AI function reads the result | Verified statically |

**Inference.** Fog of war is a presentation state of the local human player. The stock computer player plans gold,
routes, room sites and Portal targets from the complete real map whatever the fog setting, and its attack planner reads
other players' creatures, levels and Heart positions the same way ([attacks](offence.md)). Its limits are rules of
execution, not of knowledge: the build rectangle, the four-deposit cache, reachability of marked work, ownership,
adjacency and the price checks of the native actions. Not verified: virtual and computed calls other than the world
slots listed; the spell `004FD590` casts as keeper spell 13 (Create Gold) when no deposit is cached.

## 3. Rooms

### 3.1 Room types, room data and availability

Room type ids (`Rooms.kwd`, id = record index + 1), as the sources name them:

| Id | Room | Id | Room |
|---|---|---|---|
| 1 | Treasury | 14 | Graveyard |
| 2 | Lair | 15 | Casino |
| 3 | Portal (Entrance) | 16 | Combat Pit |
| 4 | Hatchery | 17 | Stone Bridge |
| 5 | Dungeon Heart | 18 | Hero Gate [ Final ] |
| 6 | Library | 19 | Hero Gate [ Tile ] |
| 7 | Training Room | 20 | Hero Gate [ 2x2 ] |
| 8 | Wooden Bridge | 21 | Hero Gate [ FrontEnd ] |
| 9 | Guard Post (Guard Room) | 22 | Hero Stone Bridge |
| 10 | Workshop | 23 | Hero Gate [ 3x1 ] |
| 11 | Prison | 24 | Mercenary Gate |
| 12 | Torture Chamber | 25 (`0x19`) | Hero Portal |
| 13 | Temple | 26 | Crypt |

**`Rooms.kwd` layout.** Records of 1,055 bytes; flags at record byte 880 (`0x1` placeable on water, `0x2` placeable on
lava, `0x4` placeable on land, and bit 7 `0x80` Buildable); room id at byte 914. The engine holds these flags in the room
definition at `+0x43D` (the buildable rule reads the liquid flags there, the room sale the Buildable flag `0x80`). The
room price word is `+0x43F`; the manufacturing furniture catalogue `+0x431`. Status: Verified statically (data and
machine code). Format reference: OpenKeeper (no code taken).

**Availability.** `CPlayer::fun_4BAB20(type)` (`004BAB20`) answers a player's room status: 3 available to build, 2
researchable, 1 not available on this map. The room sale also refuses 4, which the sources describe as a type the map
does not allow; in the map files, however, the value 4 means "available from the start" (a file value, not the runtime
status). Status: Verified statically for 1, 2 and 3; the runtime meaning of 4 is **Open**.

### 3.2 The buildable tile rule and the construction request

- **`0044F630`** (`CWorld` vtable `+0x22C`) accepts a room tile when: the terrain id is not 31 to 34 or 37; no room is
  on the tile; the room's liquid flags match the terrain; an orthogonal neighbour is the player's non-solid claimed
  floor (`00453B30`, terrain flag `0x4`); and `0044F800` finds no foreign creature on it and **no door or trap of any
  owner, the player's own included** (things of type 3 trap or 4 door). Status: Verified statically.
- **The construction request.** Player action `0x2F` goes through `00512882` → `004C6EF0` into the construction queue;
  it is validated by `004C5A20` and charges the price. The single-tile placement `004C5B40` used by the computer player
  builds a tile without payment when the price exceeds the player's money ([construction](construction.md)). Status:
  Verified statically.
- **Selling devices.** The player's sale is action `0x33` for a door and `0x35` for a trap, the tile in the first datum
  (`x | y << 16`). Status: Verified statically.

### 3.3 Selling a room and the room cleanup

- **Selling a room tile.** Action `0x30` (handler `00512890`, data `x | y << 16`) calls `004C5DB0(x, y, 1)` on the
  player; the handler always answers 1. The paid sale refuses a tile that is not the seller's, a room type without the
  Buildable flag (Portal, Heart, the Hero Gates, Hero Stone Bridge, Hero Portal, Crypt) and a type whose availability
  for the seller is 1 or 4; it accepts 2 (researchable) and 3. The refund is `moneyCost × 50 / 100` per tile
  (`004EBF20`). Each sale re-forms the rest of the room into new rooms with new tags. Mana Vaults are not rooms. Status:
  Verified statically.
- **Selling an area.** Action `0x31` (`sell_room_area`) takes two corner points; a human sale of an area was observed to
  succeed (`handler_result=1`). Status: Observed at runtime.
- **The room cleanup.** Removal and re-splitting (`004ED7B0` → `004ECD00` → `004E39C0`) run the per-type cleanup
  callback; then every stored object of the room (list `room +0x0C`) is unstored with `004E6130` and **stays in the
  world**; furniture is destroyed (`004E6BC0` walks the furniture list `room +0x0E`, unlinks each object with
  `004E62D0` and destroys it with `004B7B10`) and creatures are evicted. Status: Verified statically.
- **Storage links.** `004E5FF0` adds an object to a room's stored list (links object `+0x124`/`+0x126`, sets object
  `+0x138` to the room tag, adds its storage size to the room's totals); `004E6130` is the inverse. Its 17 callers
  include the Library (`004E12A0`, `004E1590`) and the Workshop (`004F5860`, `004F58A0`, `004F5940`). Status: Verified
  statically.
- **The Library's books on a sale.** `004E1590` unstores a book, changes its owner field through vtable `+0x24` and, for
  a ResearchBook (object type 4), returns the researched item to state 2 unless another stored copy exists; `004E12A0`
  sets state 3 again when a book is stored in a Library. Status: Verified statically. **Inference:** the books of a sold
  Library lie on its former tiles as loose ResearchBooks (which matches the observation that Imps collect them). Whether
  state 2 or the owner change removes the spell from the keeper until the book is stored again is **Open**.
- **The Workshop's crates on a sale.** `004F58A0` evicts creatures, unstores every crate, changes its owner field and
  calls `004B3AD0` and `004F5040`. The crates stay in the world. The effect on manufacturing progress is **Open**.

### 3.4 Captured rooms

A capture changes the owner of the whole room in `004E5650` (`room +0x1D`, and every tile's `+8`). It posts message 35
to the old owner and message 32 to the new one (33 when the old owner is neutral), with the room type and tag as data.
**No field remembers an earlier owner.** A defeated keeper's rooms pass to the neutral player. The native computer player
never sells a room: its code has no caller of `004C5DB0`, and the profile flag `+0x4B6` bit 7 ("sell a recently taken
over room") has no reader. Status: Verified statically. That these messages are lossy (duplicates within a time window
suppressed) is a third-party reading not re-verified by AAO
([Netherhold](https://github.com/franjom/netherhold/blob/b4a1049bc43d05e2d89db489e4c0b0a8c1bc478f/docs/research/functions/INDEX.md)).

**The objects of a captured room, and a capture that never ends.** A known defect of the original engine.

- A capture hands the first object of the room's list to the new owner until the list is empty (`004E5814`..`004E5836`),
  and then files every loose room object on the room's tiles under the room (`004E59B0`: things of class 2 with the mark
  `+0x133` and no room at `+0x138`). The collection does not ask whose the object is.
- An object's owner changes through its virtual `+0x24`, `0049C850`. When the new owner is its owner already, the
  function returns at once, before it takes the object out of its room's list.
- When a keeper is defeated, `004DAA10` makes one object of type 100 for every room that stays in his list (the Heart
  and the special map rooms, types 18 to 23) and files it under that room, but places all of them at the Heart. Its
  twin `004DAE40` holds the same loop.
- So this sequence hangs the game: a defeated keeper owned a special map room; keeper A captures that room, and its
  object, lying at the dead Heart, becomes A's and loose; keeper B captures the Heart, and the collection files A's
  object under it; A captures the Heart. The handover of the first object returns at once, and the loop never ends.

Status: Verified statically; Observed at runtime in one match on Circlet with three computer keepers, played twice
with the same result (a Hero Stone Bridge as the special room). **Open**: what the object of type 100 is for, and how
often the sequence arises on other maps.

**AAO's replacement of the capture.** AAO replaces `004E5650` by a reconstruction, with its collection `004E59B0` (whose
only caller it is) as a part of it ([source](../../src/engine_guards.h)). The capture has five callers (`004DA833`,
`004DAB09`, `004DAF7D`, `004E5323`, `00519860`); none reads its answer. In the order of the machine code it:

- lowers the old owner's room count (`CPlayer +0x10F9`), takes the room out of his lists (`004E3E30`), links it into
  the new owner's room list (`CPlayer +0x36`; room `+6`, `+8`), sets the owner (`+0x1D`) and raises his count;
- sets the owner of every tile of the room (`004559D0`) and tells the map (`00451C60`, `00454B80`, `00455030`);
- hands the furniture over and collects the loose things, as described above;
- calls the room kind's callback for types 1 to 0x1A (table `006A1E9F`, 41 bytes a kind, `+0xD`), adjusts the
  players' counters `+0x14E` (not for types 8, 0x11 and 0x16) and `+0x152`, posts the messages and walks the tiles
  once more (`004EDC10`).

Two things differ from the original, and nothing else:

- the collection files only things whose owner is the room's owner, so another player's thing no longer comes into a
  room's list this way;
- a piece the handover leaves in the list is taken out as the handover does it for every other piece (`004E62D0`), so
  the loop also ends for a list that already holds such a piece. A list that still does not move is moved on, and no
  list is walked more than 0x1000 times.

Status: Reconstructed and compared with the machine code by AAO's equivalence test on 9,000 generated captures (equal
calls and memory without a foreign thing; with one, equal to the original run without it; with a piece of the new
owner in the list, equal to the original run with that piece beside the list). Not yet observed in play.

### 3.5 Library storage and research completion

1. **Completion needs storage.** When a research item completes (`004C2DC0` → `00507040` → `004C6CF0` → `004E0870`), a
   Library with storage and occupants is chosen and `004E0870` must store the result. When it fails, the research does
   not complete and its progress keeps accumulating. Status: Verified statically; Observed at runtime (a keeper whose 8
   of 8 slots were used completed nothing more).
2. **The storage test.** Storing needs a free eligible slab with fewer than two room-owned books (`004E1AC0`: two slots
   per slab) and fewer stored books than twice the bookcases (object type `0x40`, `004E11A0`); otherwise, after a delay,
   the Library-full event `0x19` is raised. Dispatch by research category: 1 room `004E0D70`, 2 door `004E0BE0`, 3 trap
   `004E0A50`, 4 spell `004E0F00`. Status: Verified statically.
3. **Every category takes a book.** `004E12A0` stores a ResearchBook (object type 4, kind at `+0x14A`, id at `+0x14E`)
   and sets the item to state 3 for the kinds 1 to 4 (`004BAAD0`, `004BAC80`, `004BADE0`, `004BAF40`); a spell book for a
   spell already researched is destroyed. Rooms, doors and traps therefore occupy Library storage like spells. A spell
   upgrade is granted by `004E0F00` without a book, but only after `004E0870` found a free slot. Status: Verified
   statically.

**Inference.** A full Library blocks every further research completion: rooms, doors, traps and spell upgrades as well
as spells. Not modelled by AAO: the total-capacity condition of crates and the bookcase condition of books.

### 3.6 Workshop crates

`004F6140` accepts a crate while (stored objects of `room +0x0C`, next at object `+0x126`) / 3 is below the room's tiles
(`+0xA7`) minus its manufacturing furniture (furniture list `room +0x0E` matched against the catalogue at room data
`+0x431`): a limit of 3 × (tiles − furniture), separate from the furniture that limits the manufacturers. Its caller
`004E53B0` adds the condition used + size ≤ total capacity; `004F57F0` tries another Workshop (`004E69B0`). Observed at
runtime: a 9-tile Workshop with 4 furniture objects held no crate. Status: Verified statically.

### 3.7 Graveyard bodies

A body is delivered to a Graveyard only while the used dead-body capacity (`+0x71`) plus the creature's body size
(creature data `+0x672`) is at most the total capacity (`+0x67`) (`00467C04`, `00467C65`). The native total capacity
matched an interior estimate (24 tiles → 8, a 3 × 3 room → 1). Status: Verified statically, Observed at runtime.

- **Which creatures leave a body** (`004B321B`): the types with definition flag `0x8000`. Vampire, Skeleton, Stone
  Knight, Imp and Horned Reaper leave none. Status: Verified statically.
- **Vampires** (`004DD470`): 1000 points of decomposed bodies make one; a level 1 body of most types gives 200. Status:
  Verified statically.
- **Killing a captive.** A slap (action `0x3E`, `0048B8A0`) in the slapper's own Prison takes 100 to 182 health and costs
  nothing. In a Prison or Torture Chamber the damage routine kills at zero health instead of knocking out (`004B2F61`), so
  the captive leaves its body. Status: Verified statically.
- **Starving captives.** The Prison takes 12 health per 4 seconds (`0047B7C0`; types that never eat are exempt); a
  captive that dies of it becomes a Skeleton of the jailer while that keeper is below its Prison capacity (`004E30F0`).
  Status: Verified statically.

### 3.8 Room slots and room positions

**`00454110`, the room slot predicate.** The tile must belong to a room and its element byte `+0x0C` must be `0xFF`;
then by room type:

| Room types | Result |
|---|---|
| 9 Guard Post, 10 Workshop, 15 Casino | A checkerboard parity |
| 14 Graveyard | Walks the room's thing list (`+0x0E`, next `+0x12A`) and answers 0 when a thing on the tile has the byte `+0x12C` = `0x4B` |
| 3 Portal, 5 Heart, 8 Wooden Bridge, 17 Stone Bridge, 22 Hero Stone Bridge | False |
| Every other type (Prison 11 and Torture Chamber 12 included) | True |

Status: Verified statically. **Open:** the meaning of the element byte `+0x0C`, and which kind of thing the Graveyard
test looks for (read by AAO as a creature in state `0x4B`; another reading takes it for an object).

**`00454230`, the wall place of a room tile.** It tries north, east, south and west in this order (table `006BC370`) and
returns the first direction that fits. A direction fits when:

- the neighbour there and the two outer diagonals beside it are solid and their terrain has the flag `0x10000`: in the 1.7
  data Impenetrable Rock, Reinforced Wall and Edge of Map;
- the tile's two neighbours along that wall belong to the same room, so the ends of a row never fit;
- the parity is right: x for walls to the north and south (`CRoom +0x92`), y for walls to the east and west
  (`+0x96`). The first tile with a fitting wall sets it.

The furnishing of a room (`004EDFC0`) asks once per tile and places one wall object. So every second tile of a wall carries a
piece, and a corridor one tile wide between two such walls carries no more pieces than along one; where one wall has a gap, the
other one still gives the place. Status: Verified statically; the places of rooms one tile wide also by running the original
`00454230` on generated rooms against AAO's count of them. The furnishing loop was not run in it. Observed in play: rooms one tile wide had the capacity this rule gives (a Workshop one more than its wall places, a Torture Chamber as many) in the 54 steps recorded; three of them, Torture Chambers, showed one more, unexplained. A Workshop whose walls were lost fell to capacity 0 and regained it when walls stood again, without new tiles. Its use as a transfer target is Open.

**`004E8210`, a random room position.** Walks the room's tile chain, counts the tiles for which `00454110` (first
argument set) or `00454230` (second argument set; wall positions with a direction) holds, picks one at random and
returns its centre (`(x << 12) + 0x800`). Status: Verified statically. The computer player's prisoner step calls it with
both arguments set for the Torture Chamber, refuses the tile when a thing on it passes `00485210`, and drops the
prisoner with direction 0 ([creatures](creatures.md)).

**Torture drops.** A prisoner dropped on an interior Torture Chamber tile started torture 21 times of 22; one dropped on
an edge tile never did (0 of 35) and walked free inside the dungeon. Status: Observed at runtime (AAO's match logs, two
maps). The cause is the torture device: only a drop on the tile of a free device starts torture
([torture](engine-mechanics-play.md)). Status of the cause: Verified statically.

### 3.9 Room area limits in the computer player's planning

- **Where the area is read.** The keeper's room area is the byte `MyComputerPlayer +0x4BF` (Flame: `defaultRoomSize`). It
  is read at `004FC98A` (the price test, room price × area in 32 bits), `004FCE82` and `004FCE99` (site selection),
  `005039F5` (the keeper's checksum) and `00504839` (a debug text), and nowhere else. Status: Verified statically.
- **The site search limits it.** `005012A0` plans a square of side ⌊√area⌋ (`0065FAE0`), with one more row or column
  when the square is smaller than the area and the openness flags `buildFlags & 0x3C` are set: **side × (side + 1)
  tiles at most**. An area of 12 gives a 3 × 3 plot, 20 a 4 × 4. It counts the plan's tiles in the **signed bytes**
  `+0x94` and `+0x95` and compares the count with the area. Side 10 (areas 100 to 120) plans at most 110 tiles; side 11
  (an area of 121 or more) passes 127, and the count and its comparison wrap. **120 is therefore the largest area the
  native planning handles.** Status: Verified statically; AAO's equivalence test runs the reconstructed site search,
  site selection and room planning with areas up to 120 with no difference from the machine code.
- **The expansion reads no area.** `004FBE00` plans the room's rectangle with one strip on each side, also in signed
  bytes of the sides: 12 × 13 for a 10 × 11 room, within range. Status: Verified statically.
- **AAO's use.** AAO's configuration accepts room areas up to 120 and offers 9 to 100 in its configuration manager; no
  engine counter was changed ([configuration](../../config/AAO_Behavior_Normal.toml)).

### 3.10 Special map rooms a keeper owns

- **Rooms that are not land.** Several map objects are rooms in a keeper's room list. On Onslaught, tiles (43..44,73..74)
  are terrain 33 `Hero Gate [ 2x2 ]` owned by player 5; the engine makes them a room of type 20 in that keeper's room
  list, never functional. Around it lies the heroes' base (their Reinforced Wall at y = 72 and 75, their Claimed Path,
  Impenetrable Rock below). It is the gate the heroes' invaders come through. Status: Verified statically (map and data
  files), Observed at runtime (the room in the keeper's room list).
- **The Buildable flag tells them apart.** The special map rooms (Hero Gates 18 to 21 and 23, Hero Stone Bridge 22,
  Mercenary Gate 24, Crypt 26) lack the room definition's Buildable flag (`+0x43D` bit `0x80`, the flag the native room
  sale `0044F770` reads; bit 7 of record byte 880). Of the rooms without the flag, only the Portal (3), the Dungeon
  Heart (5) and the Hero Portal (`0x19`) belong to a keeper's dungeon. Status: Verified statically.
- **The native nearest-room helpers take them.** The nearest-own-room searches of the computer player (`004FD660`,
  `004FCBD8`, `00501C10`) take every room of the keeper, a gate included. The native keeper is not misled in practice
  on Onslaught, because it claims a Portal only when room planning schedules one, choosing the Portal nearest to its
  Heart, and the room nearest to that Portal is the Heart. Status: Verified statically. AAO's own route origins
  consider only buildable rooms, the Heart and Portals (`dungeonRoom` in
  [`native_ai_reconstruction.cpp`](../../src/native_ai_reconstruction.cpp)); the native paths are unchanged.

## 4. Economy

### 4.1 Gold: marking, carrying and storing

- **Marking.** See [1.6](#16-digging-marks-hostile-walls-and-gems). The computer player's gold choice, routes and seam
  dig are in [economy and routes](economy-and-routes.md) (the gold search `004FD590` and the deposit scan `00501C10`,
  the gold route start `004FD660`, the seam dig `004FD750`, the route dig `004FDC50`).
- **Carrying gold into storage.** `00466AC0` calls `004F3C60` at `00466B5D` to move carried gold into a store. Status:
  Verified statically.
- **Where an Imp delivers gold.** `00464400`: an Imp carrying gold iterates its keeper's rooms, takes the Treasuries
  (type 1) and the Heart (type 5) when it is not flagged, keeps those with stored gold below capacity (`004F4700`) and
  reachable (`00471630`), and takes the one with the **smallest squared straight-line distance** to the room's
  reference tile (`+0x2D`, `+0x2E`). A local Treasury nearer a deposit therefore receives the deliveries while it has
  room. Status: Verified statically.
- **The Treasury.** A Treasury tile costs 200 and, with the standard level values, stores 3,000 gold; the capacity per
  tile is the dword `Obj6F2550 +0x54`. A tile of the Heart's ring stores 1,000 (`+0x58`), 16,000 for the Heart
  ([economy and routes](economy-and-routes.md#mining-and-the-treasury)). Status: the fields Verified statically; the
  values from the game's data and runtime observation. An earlier edition gave 1,000 for a Treasury tile, which was
  wrong.
- **Gold taken by creatures.** The pay state takes gold from an own Treasury (type 1) or the Heart (type 5) whose gold
  `+0x49` is above 0 ([5.1](#51-needs-pay-and-anger)). Status: Verified statically.
- **Maximum gold carried** (candidate field of `Creatures.kwd` at record byte 3,892): the Imp and the keeper creatures
  500, heroes 0, the Thief 750. Status: Verified statically (data); the field's meaning is a candidate, not confirmed.

### 4.2 The creature pool

`CPlayer +0x1109` is a `CCreaturePool` (`0x14` bytes): an opened flag, the world, the type count and a pointer to 5-byte
records `{uint8 type, int32 count}`.

| Function | What it does |
|---|---|
| `00506150` (`open`) | Creates one record per type with count 0; the level script fills the counts |
| `00506400` | Answers count ≠ 0 |
| `00506460` | Adds a delta (callers `0050C800`, `0051C9C0` twice, `00487C70`; their meaning is not mapped) |
| `005064B0` | Subtracts when enough remains (the spawn `004DC9A0` takes 1) |
| `00506520` | Zeroes a count |

Status: Verified statically. Example (`SmallVariables.kld`): players 3 and 4 have Bile Demon, Mistress, Warlock, Dark Elf,
Goblin, Troll, Black Knight and Rogue 40 each, Dark Angel and Maiden of the Nest 20, Firefly 10, with the availability
value 3 for those types. Status: Verified statically (file parse).

### 4.3 The Portal generator, attraction and weights

`004DBBE0` (`tickEntranceOrHeroPortal`, the Portal's virtual tick; not a function entry in the Ghidra project) calls the
generator `004DBF90` on two paths. Status: Verified statically.

1. **Candidates.** For each of the 46 creature types, in order: the pool count is non-zero; the creature flags allow the
   Portal (`+0x686` bit `0x400` for a keeper's Portal, room 3; `+0x68A` bit `0x8` for a Hero Portal, room 25), and
   `+0x686` bit `0x8000000` is clear; the attraction test `004DC810` passes.
2. **Attraction** `004DC810` reads up to `+0x788` three-byte conditions at creature `+0x5DA`. Kind 1: the keeper's total
   tiles of that room type (`004C6EB0`, room `+0xA7`) at least the minimum. Kinds 2 and 3: the keeper fields `+0x7E` and
   `+0x82` at least the value (their meaning is not mapped). Kind 4 is evaluated but its result is discarded. In
   `Creatures.kwd` the attraction array is at record byte 3,500: two entries `{int32 kind, uint16 room, uint16 minimum}`;
   for example the Black Knight needs kind 1, room 16 (Combat Pit), minimum 0.
3. **Weight.** When the first attraction room is the Lair (2): 1.0, or 3.0 when creature `+0x771` is `0x16`. Otherwise
   the sum of `004DCE70` over the keeper's rooms of that type, minus 1.0 per own creature of the type. `004DCE70`: the
   Combat Pit and the Prison count their tiles for which `00454110` holds; the Temple returns 2 when an object 'B'
   exists; other rooms return room `+0x67`.
4. **Modifiers** per type in `creatureEntranceInfo` (`CPlayer +0xB57`, 46 × 18 bytes): `+6` equal to 10.0 multiplies the
   weight by 200, otherwise by max(1, value); `+14` equal to 10.0 excludes the type, otherwise divides by max(1, value);
   both decay by 1.0 at each generation attempt that has a candidate (`004DC694` to `004DC735`). **`+14` is set to 10.0
   when a creature of the type leaves through a Portal**, sent away or on its own (`0045A0D0` calls `004DC7E0`): the type
   cannot come at the next attempt, comes with a ninth, an eighth and so on of its weight after it, and as before from
   the tenth attempt. The creature returns to the pool (`00488377`). An offering in the Temple does not set it. Who sets
   `+6` is not mapped.
5. **Choice.** One type is chosen by weighted random and spawned by `004DC9A0`. Before this ordinary choice the Portal
   tick tries the elite attraction ([5.8](#58-elite-unique-creature-attraction)).

**Inference.** Permanent restrictions on a creature type are the map's pool and availability (level variables) and the
creature's Portal flags; temporary ones are the attraction conditions, the Portal limit, the pool decreasing with each
spawn and the decaying entrance modifiers. A type that is allowed can still arrive late because of the weighted choice
(the Combat Pit weight counts only free Pit tiles and falls by 1.0 per creature of the type owned).

**Not mapped:** the callers of the pool delta `00506460` (script actions, creatures returning), the keeper fields
`+0x7E` and `+0x82`, who sets the entrance modifier `+6`, the spawn interval, and whether a creature that dies returns its
count to the pool.

### 4.4 The Portal creature limit

A Portal spawn needs fewer own creatures with `stateFlags` (`+0x3E6`) bit `0x2` (Flame:
`StateFlags1_ContributesToPortalLimit`) than

> (Portals + Hero Portals − 1) × `Obj6F2550 +0x365` + `Obj6F2550 +0x364`

and is 0 without a Portal. The rooms are counted by `004DCE30(3)` and `004DCE30(0x19)`. The two values are the globals
`006F28B4` (`+0x364`) and `006F28B5` (`+0x365`), written by `0051CD90`; they were logged as 15 and 5. When the limit is
reached the generator stops and the keeper gets the limit message (`0xF` or `0x10`). The flag is read at `00488377`,
`004DBE3C` and `004DC0B8`. Human and computer keepers have the same limit: neither the count nor the two values depend
on the keeper's kind. Status: Verified statically, Observed at runtime (the two values).

**Who carries the flag.** Bit `0x2` has exactly one setter, the Portal spawn `004DC9A0` (`or al, 2` at `004DCA79`, stored
at `004DCA7D`, after `createCreature2` and the pool decrement `005064B0`), and one clearer, `CCreature::init`
(`and ecx, 0xFFFFFFE0` at `00487531`), which every creation through `createCreature` (`004B7900`) passes. A change of
owner (`CCreature::fun_48D050`) unlinks and relinks the creature and leaves the flag. So:

| Creature | Counts against the limit |
|---|---|
| A Portal arrival | yes |
| An Imp, a Temple reward, a Graveyard Vampire, a Skeleton, a creature of the map or of a trigger, a hero | no |
| A converted creature | as before its conversion: a converted Portal arrival of another keeper counts, a converted hero does not |

When a creature is removed (`removeCreature` `004B7A20` → `CCreature::_reset` `00487C70`), it leaves its owner's list
and, if it carried the flag and the owner has a creature pool, the pool record of its type gets one back (`00506460`,
the current owner's pool). Status: Verified statically (every write of displacement `+0x3E6` in the code section
checked); the creation routes of Create Imp, cheats and the elite attraction were not followed one by one.

- **`CPlayer +0x10F6` is not the limit.** Flame names it `maxCreatures`, but `CPlayer` initialisation (`004B8640`)
  writes it as 0 and the only other access is a read in a debug dump (`004BD88F`); it stays 0 during a match. Status:
  Verified statically (Capstone scan of the displacement), Observed at runtime.
- **Open:** how the Skirmish setting `max_creatures` (32 in the lobby) relates to the limit.

## 5. Creatures

### 5.1 Needs, pay and anger

- **The needs routine** `00477C20` is called by the state dispatcher `00476FC0` at every tick of a creature that is no
  worker, before the mood job. Each of its tries (eat, sleep, pay) is made at most once per 4 ticks.
  - **Hunger:** the dword creature `+0x29A` against the fill byte `+0x66D` of its definition (0: never hungry). The eat
    job needs an own Hatchery whose object list `+0xC` is not empty. Every hunger interval (180 to 220 seconds for the
    keeper creatures) adds one meal to the need, **without a cap**: a creature that could not eat for three intervals
    owes three meals. Meal sizes in 1.7: Goblin, Dark Elf, Salamander 1; Warlock, Mistress, Firefly, Black Knight, Dark
    Angel 2; Troll 3; Bile Demon 5; Vampire, Skeleton, Imp 0.
  - **Pay:** the dword `+0x470` is the gold owed, the byte `+0x474` counts failed takes; payday is `004BE1A0` (every 600
    seconds, global variable 33). The pay state takes gold from an own Treasury or the Heart whose gold `+0x49` is above
    0. After two arrivals at a room without gold a creature does not try again until the next payday.
- **States.** State group (`00478050`) 8 is eating or going to food, 20 taking pay or going to it. A state of kind 7
  (eating, sleeping, taking pay) is never picked up. A creature dropped on a Hatchery enters state 92, on a Lair 79, on
  a Treasury or the Heart state 188 then 189 (see "A creature dropped on a room" below).
- **Anger.** The record at `+0x26E` holds six integer buckets (1 hunger, 2 no Lair, 4 no pay), the threshold at `+0x286`
  and the mood at `+0x28A` (0, 1, 2; `00478A20` also reads it as a job class override). The largest bucket is the
  grievance (`004871B0`, the first of equal values). A creature that leaves has the state flag `0x4000` (`+0x3E6`), set by
  the leaving state 194.

Status: Verified statically.

**How anger grows.** `00478D00` runs at every tick of a creature that is no worker.

- **Never while**: the state has flag 2 (prison, torture, fight, joining); the creature is a captive, a rebel (flag
  `0x8`) or in a fight (state group 22); its definition has flag `0x4000`; or `004888C0` answers true (below).
- **Bucket 2, no Lair**: the creature has no bed (`+0x3B7` is 0), its type has a bed (definition `+0x771`), and its
  owner may build a Lair or owns one. Nothing else is asked: not sleepiness, not whether a Lair has room. A creature
  without a bed gains the amount at every tick.
- **Bucket 1, hunger**: the hunger need is at least one meal, and a Hatchery may be built or is owned.
- **Bucket 4, no pay**: pay is owed and the type has a wage.
- **Amounts**: the creature data's anger words divided by the ticks per second (`006F2590`). At 4 ticks a second: 22 to
  37 a tick for hunger and the Lair, 15 for pay, so a creature is unhappy (16383) after 443 to 745 ticks and angry (above
  32767) after 886 to 1490 ticks; for pay 1093 and 2185.
- **The mood** (`00487030`): taken from the largest bucket: below the threshold 0, above `0x7FFF` 2, otherwise 1. The
  threshold is 16383 for all 46 creature types of 1.7.

Status: Verified statically; the tick rate of 4 is an Observed-at-runtime value of AAO's logs, so the tick counts are
Inference.

**What lowers a bucket.** Buckets 1, 2 and 4 never decay; they are only set to 0 (`00486F80`):

- bucket 1 when a chicken is eaten (the first chicken zeroes it, whatever is still owed) or a chicken is dropped on the
  creature;
- bucket 2 when a bed is made, and at every tick asleep on a bed;
- bucket 4 when the pay state leaves nothing owed, or when gold is dropped on the creature (which clears the whole debt);
- praying lowers all six buckets once a second (global variable 102, −275).

Sleeping, a slap and the hand change bucket 5 only. Status: Verified statically.

**Leaving.** Mood 2 is the whole condition; there is no further timer, threshold or roll.

- The angry job `004784C0` runs within 5 seconds of the first tick at which the creature is not eating, sleeping,
  taking pay, fighting, called to arms or in a hand. A creature without a bed first tries to make a home (`0046F390`);
  otherwise one random draw over its type's angry jobs follows: Leave 50 / Rebel 50 for most keeper creatures.
- Leave (`00459FD0`) enters state 194, which sets flag `0x4000` and walks to the nearest Portal. Rebel (`00475170`) sets
  flag `0x8` and, for a keeper that owns a Portal, also walks there and enters state 194; it carries `0x4000` only from
  the Portal on.
- **The leaving flag is sticky.** It is cleared only by the rebel conversion (`00475137`) and on entering torture
  (`0047B53F`). Eating, sleeping, pay, a pick-up and a drop do not clear it.

Status: Verified statically. Open: what a picked-up rebel does after a drop.

**Self-service and what blocks it.** Being unhappy or angry blocks nothing by itself. The needs routine starts the eat,
sleep and pay jobs only from a state group they may interrupt (idle, wandering, Imp work, research, manufacture,
sulking, guarding, praying, training, the Casino, the Combat Pit), and never while the test `00477B40` answers
"blocked":

- a captive; flags `0x8000`, `0x8` (rebel) or **`0x4000` (leaving)**; a fight; the casino timer `+0x3F2`;
- **fewer than 5 seconds since a landing on a room tile** (flag `0x4000000`, counter `+0x46D`);
- **`004888C0` true**: the owner's `CPlayer +0x76` has bit `0x4` (a Call to Arms of the player stands), or the creature
  carries flag `0x100000`, or its state is 190 to 192.

So a creature with the leaving flag that a remedy has calmed stays in the dungeon, but never again eats, sleeps, makes a
home or takes its pay by itself. And while a player's Call to Arms stands, **none of its creatures gains anger and none
serves itself**, wherever it is; the hunger need keeps growing, and the payday adds no wage for such a creature
([Call to Arms](engine-mechanics-play.md#23-how-it-recruits)). When the call ends, every debt starts its bucket at once.

Status: Verified statically. Consistent at runtime: in an AAO match log with long calls, creatures left with hunger or
Lair anger just above 32767 soon after a call ended.

**A creature dropped on a room.** On landing (state 76) `004E8DA0` gives the drop state of the room under the creature
(room definition table `006A1E9F`). No need is asked by the drop.

- **Hatchery, state 92**: needs the owner's Hatchery and no more eaters than the room has tiles; the creature takes the
  nearest free chicken and eats (bucket 1 = 0, need − 1), hungry or not; with need left it takes the next one.
- **Lair, state 79** (`0046F4F0`): with a bed in this room, to bed. Otherwise a free spot is looked for; with one, a bed
  in another room is given up and the home is made here (bucket 2 = 0). This path has no blocked test, so it works for
  a creature with the leaving flag. Without a free spot: message `0x2A` to the owner and nothing else.
- **Treasury or Heart, state 188 then 189**: gold is taken from the room, starting at the creature's tile and going
  round the room's tiles; bucket 4 = 0 only when nothing is owed afterwards. A room without gold counts as a failed
  take.

Status: Verified statically.

**Lair capacity.** `CRoom +0x67` is the capacity, for a Lair its tile count; `+0x6B` the used units. Every creature bed
of 1.7 has size 1, so **a Lair holds one creature per tile**, and a room has a place while used + 1 is not above the
capacity (`004E53B0`). Every creature above the number of Lair tiles therefore gains its Lair anger at every tick. A
bed is lost when its object is gone or its tile leaves the room. Status: Verified statically (code and data).

**Alignment and mixed company.** DK2 1.7 has no table of creature types that hate each other; the one compatibility
rule is alignment, the definition dword `+0x686`: bit `0x80` Is Evil (every keeper creature) and bit `0x100` Is Good
(every hero). Every 1.7 creature has exactly one of the two, and a converted hero or a Temple reward keeps its type's.

- **The mixed-room step** `004E8C60` is called only by the update steps of the Guard Room, Library, Training Room and
  Workshop. Once every 32 turns (`(tick + room id) & 31 == 0`) it walks the room's users; when an Evil and a non-Evil
  user are both there, every user gains anger in bucket 5: global variable 78 (150 in 1.7) × 8 through `00478B80`,
  selector 7. A creature with definition bit `0x1000000` (Jack) is skipped; the Skeleton and Jack (definition `+0x68A`
  bit `0x4`) never gain anger.
- **Room choice**: the Lair finder `004E0470` and the Training Room finder `004F3560` take a room with space whose
  occupants include none of the other alignment (the test `0045C640`), else the nearest room with space; the other
  room finders follow the same pattern. A creature is never refused a room for its alignment.
- **No in-fighting**: the hostility test `004BF390` never answers for a creature of the same player. The anger ends in
  the angry jobs of the creature data (keeper creatures mostly Leave or Rebel, heroes Rebel); Rebel `00475170` walks
  first to the keeper's own Portal.
- **The computer player** reads no alignment bit; its make-happy step answers a grievance of bucket 5 with a wage gold
  drop, as for bucket 0 and 4.

Status: Verified statically (the step, its callers, the two finders, the test `0045C640`, the hostility test, the
computer player's flag reads). Inference: that variable 78 is the editor's "anger in company of hated creatures per
second" (+150 a second at 4 turns a second), and that with two rooms of a type the finders keep the alignments apart.
Open: how much a gold drop lowers bucket 5 (`def+0x6E1`), the Lair's drain cadence, what a rebel with no Portal does.

**The computer player's answer** to message 18 (an angry creature) is the disposal `004F9520` when the flag `0x20000` of
the profile field `+0x4B6` is set, and the make-happy step `004F9710` otherwise ([creatures](creatures.md)). On Clover
and Caverns the logged profile of every keeper had the flag set (`flags2=0x19220872`): there an angry creature is carried
to a Portal. Those two maps replace the Master Keeper preset by the Psychotic preset ([6.1](#61-the-per-map-preset-exception-table-006a30a0)),
so the logged value is the Psychotic's. Whether the Master Keeper preset itself sets the flag is **Open** (an earlier
AAO reading recorded it as clear). Status: Verified statically (flag test), Observed at runtime (logged profile).

### 5.2 Research

- **Research state.** `004BAFA0(spell)` and `004BAB20(room)` answer 3 (available), 2 (researchable) or 1 (not available
  on this map). A player's spell records: `CPlayer +0x72` points to `+0x6E` records of 17 bytes (spell id `+0`, state
  `+1`, the tick of the last cast at `+5` and again at `+9`); `004BAFA0` searches back from index id − 1 and answers 1
  when the id has no record. `004BB0D0(spell)` is the upgrade flag, byte `+0xD` of the record; an upgrade exists when the
  spell data `+0x4B` is set. `CPlayer +0x213` is the research point. Status: Verified statically.
- **Research order.** `004C3000` / `004C30F0`: the next item has state 2 (`004BAB20` rooms, `004BACD0` doors, `004BAE30`
  traps, `004BAFA0` spells; bounded record searches over player `+0x56`/`+0x5E`/`+0x66`/`+0x6E`), or is a spell upgrade
  (state 3, upgrade flag clear, spell data `+0x4B` set; spell data through `CWorld` vtable `+0x110`, `0050DD60`). The
  order is one list for the level ([below](#availability-in-a-skirmish-and-the-research-order)). Status: Verified
  statically.
- **Completion** needs Library storage ([3.5](#35-library-storage-and-research-completion)).
- **Research productivity.** The research step `0047B000` takes the creature data value `+0x6BB` and scales it by a
  per-level percentage from `Obj6F2550 +0x201`: 100, 125, 175, 250, 300, 350, 400, 450, 550 and 700 % for levels 1 to 10.
  A level 4 Warlock researches 2.5 times as fast as a level 1 Warlock, a level 10 Warlock 7 times as fast. Status:
  Verified statically (machine code and the stock `GlobalVariables.kwd`); map-specific overrides of the table are
  Open.
- **State groups.** Research is group 4 (states 53 to 59), training 13, Combat Pit 16 and 31, fight 22; job class 5 is
  idle. Status: Verified statically.

#### Availability in a Skirmish and the research order

A map's variable file (`<Name>Variables.kld`, records of kind 2) gives each keeper's rooms and spells a value. What a
Skirmish makes of it:

| Value | Room | Spell |
|---|---|---|
| 3 | available | available |
| 2 | **available at once** | to be researched |
| 1 or 4 | not available | not available |
| no record | not available; Treasury, Lair, Hatchery and Library are always available | to be researched |

Status: Observed at runtime at the first tick, on five stock maps and on changed copies of one of them. On Siege, whose
file gives the two keepers different values, both had the first keeper's. **Exception:** on a map whose keepers have
different values, the one with value 2 had its rooms closed (state 2) from the first tick in some matches and open in
others. **Open:** what decides between the two.

- **The research order** is one list for the level, `CWorld +0x72EC` (`CResearchOrder` in Flame: items of 12 bytes at
  `+0xC`, their number at `+0x14`; item types 1 room, 2 door, 3 trap, 4 spell). It is filled only by variable records of
  kind 17 (type, id, time; handler `0051DB00`). The 1.7 `GlobalVariables.kwd` lists 12 spells, 6 doors and 11 traps and
  **no room**, and no stock map has such a record. Status: Verified statically.
- **So no room is researched in 1.7.** Rooms put into state 2 during a match stayed there after every spell and upgrade
  was complete. This is what [Flame issue 45](https://github.com/DiaLight/Flame/issues/45) asks to bring back. Status:
  Observed at runtime.
- **The engine still can.** With kind 17 records for rooms in a map's variable file, and the rooms in state 2, they were
  completed one after another. Status: Observed at runtime. **Open:** which code makes a room's value 2 available at the
  start of a Skirmish.
- **A level's files.** `<Name>.kwd` names its data files by path, in records of 72 bytes (id, 0, 64 characters). A
  renamed level therefore loads the files of its old name. Status: Observed at runtime.
- **First triggers must exist.** A record of `<Name>Players.kld` names the player's first trigger. When the trigger file
  does not hold it, the walk `004C79A0` need not end and the level stops at its first tick. Status: Verified statically,
  observed at runtime.

### 5.3 Research-capable creatures

The creatures whose jobs in `Creatures.kwd` include job class 3 (research):

| Id | Creature | Id | Creature |
|---|---|---|---|
| 5 | Warlock | 42 | Vampire (unique form) |
| 8 | Vampire | 44 | Dark Angel (unique form) |
| 23 | Dark Angel | 45 | Maiden of the Nest |
| 34 | Warlock (unique form) | 16 | Wizard (hero) |
| | | 20 | Fairy (hero) |

A keeper can own the two heroes through a Mercenary Portal or by conversion. Status: Verified statically (data). The
computer player's own research mover `004FA8D0` moves a researcher to the Library when a spell has status 2 and reads no
creature level ([creatures](creatures.md)).

### 5.4 Training

- **Standard training** `00485310` reads the level cap `006F28FC` at `00485338`, compares it with `CCreature.level` and
  ends training at the cap; `0051D193` loads the value. At `0048534C` it reads the signed word at `006F291D`, negates it
  and compares it with `CPlayer::money` at `00485358` (the training cost). `0048536D` → `004539B0` checks room type 7
  and its owner, and `004853A0` → `004F2FF0` looks for a work object or position. Status: Verified statically. The
  amount and interval of the charge are **Open**.
- **The Combat Pit** has its own states and tick at `004D7A60`. Status: Verified statically (address only).

### 5.5 Torture

**`0047B590`, the torture state tick** (state class 15, states 130 to 132). Status: Verified statically.

1. Every `Obj6F2550 +0x40` ticks (the word at `006F2590`; the state's countdown is `+0xAC`) it adds that word to the
   creature's torture duration (word `+0x4F6`) and gives the damage routine `004B2CE0` the creature data word `+0x79F`
   (signed; a negative amount takes health).
2. It reads the creature's room (`sceneObjects[roomId]`) and the room's owner at `+0x1D` **without a NULL check**.
3. An own creature in an own room gets the mood change `+0x7A1`.
4. A hostile prisoner whose virtual slot `+0x28` answers true (health gone) goes to `004F2370` and the step ends.
5. Otherwise, once `+0x4F6` exceeds the threshold (unsigned compare), it is reset to 0 and, for a hostile prisoner, a
   draw `randomInt(100)` below the byte `Obj6F2550 +0x49D` kills it (virtual slot `+0x20`); any other draw converts it
   to the room's owner (`004F2800`).
6. The threshold is the creature data dword `+0x76C` at level 1, otherwise the word `Obj6F2550 +0x27F + level × 2`
   times it / 100. The creature type matters only through these per-type values.

Flame's automatic name `gameTick` for the field `+0x40` is misleading; the field is the interval described above.

**In custody,** the damage routine `004B2CE0` does not knock a creature out at zero health inside a Prison or Torture
Chamber (room types 11 and 12). The creature word `+0x3CB` (Flame: `prisonOwner`) is not zero while the creature is
held; a Combat Pit also writes its owner into it for the keeper's own fighters. Status: Verified statically.

**Known defect of the original: the missing NULL check.** A crash (`C0000005` at `0047B5FD`, the room read, with a NULL
room) occurred in the creature state tick inside `CWorld::tick`, not in the computer player's tick. The creature, an
own Vampire, had stood in state 131 on its own keeper's torture device and was losing about 2.6 health a tick; at that
rate its health ran out at about the tick of the crash. Status: Verified statically (the missing check), Observed at
runtime (crash report and match log). **Inference:** the room link was cleared inside the damage call when the creature's
health ran out; not traced.

**Outcomes observed.** In AAO's match logs every non-Mistress prisoner whose end was recorded died under torture
(Goblins, Fireflies, Black Knights, Salamanders, a Warlock, a Bile Demon, levels 1 to 8); all five conversions were
Dark Mistresses, whose health stays constant under torture. Status: Observed at runtime. **Inference:** healing a
tortured prisoner lengthens its survival. **The death roll is 0 in the stock data** (`Obj6F2550 +0x49D`, `006F29ED`),
so the prisoners above died of the torture's damage, and one kept alive to the threshold converts. Status: Verified
statically. **Open:** the value of `Obj6F2550 +0x40` and the per-type torture data in the stock files; the exact removal
path of a prisoner without health.

### 5.6 Prisoners and Heal

- **Heal is keeper spell 10** (flag byte `0x08`, friendly target, in `KeeperSpells.kwd`). Status: Verified statically.
- **The creature-target check `004BBA40`:** the spell exists; its mana cost (spell data `+0x58`) is affordable
  (`004C1740`); the recharge (`004BE390`, spell data `+0x3E`) has elapsed; the target exists and its `+0x12` is 0; the
  position rule `005176B0` (table `006FCDD8` by spell data `+0x76`) and the target rule `00517730` (table `006FCE40` by
  spell data `+0x77`) accept it. Status: Verified statically.
- **The cast `004BBF90`** rechecks, **refuses a heal-type shot at a target whose health is at or above its level-scaled
  maximum** (nothing cast, no mana taken), deducts the mana (`004C19C0`), stamps the recharge and always answers 0, so
  its result says nothing about success. Status: Verified statically.
- **Target rule 1** `00517800` (registered by `00517580` at `006FCE52`) accepts a creature in a room the caster owns, a
  Combat Pit fighter (`stateFlags` `0x8000`) in a caster-owned room, or (definition `+0x686` bit `0x4000` clear) a
  creature the caster owns. **A prisoner in the caster's Prison or Torture Chamber is therefore a legal Heal target.**
  Status: Verified statically. That Heal uses rule 1 is an **Inference** from the byte order of `KeeperSpells.kwd`, not a
  traced read.
- **Observed:** Heal cast at tortured prisoners through `004BBA40` and `004BBF90` raised their health (for example 701 →
  5,875, 323 → 2,000, 804 → 10,400), and a healed Bile Demon later converted. Status: Observed at runtime.
- **The native computer player never heals a prisoner.** Its only creature-target cast is the battle step `00503060`,
  whose Heal target walks the keeper's own creature list; a prisoner stays in its original owner's list
  ([defence](defence.md)). Status: Reconstructed and equivalence-verified (the battle step).

The computer player's prisoner step (`005006D0`: a 5 % roll per hostile prisoner in list order, the destination taken
from the profile field `+0x4B6` bits 28–29, gates on the time in the Prison `+0x46D`) is described in
[creatures](creatures.md).

### 5.7 How an Imp rescues an unconscious creature

| Subject | Finding |
|---|---|
| The job | `0046D810` gives a worker an unconscious creature: `+0x3E6` bit `0x200000`, `+0x3B9` = 0, not dragged (vtable `+0x74`, dword `+0x3C7`), **on a tile owned by the worker's keeper**. Enemies marked for the Prison come first, then the keeper's own creatures (these need a Lair place `+0x3B7` or a Lair), then other enemies. Task id `0xD`; a nearer worker takes the job over |
| The drag | `0046E610` starts it: an own creature goes to the Lair (state `0x2D`), an enemy to the Prison (`0x2B`). `0048B4A0` begins and `0048B500` ends the dragging |
| Without a drop | A worker asks its jobs in the order of the table `00698658` = {14, 8, 9, 1, 3, 13, 12}; bodies (kind 13, `0046E390`, which walks the owner's rooms) come near the end |
| After a drop | State `0x4C` (`0046EAB0`) leads to state 11 (`00463DC0` sets the state's byte `+0x99`); the idle step `00463DF0` then first scans the jobs around it (distance argument `0x2000`; `00468D10` with the evaluator `00469240`); the nearest tile that gives a job decides (next rows) |
| Rooms | The Workshop (10) and room types 12 and 13 give a dropped worker another order first; a Treasury and the Heart take its gold |
| Places at a job | A task (`MyTask`, 0x24 bytes) holds twelve worker tags at `+5`: four sides of three (`00508110` reads, `00508160` writes `side × 3 + place`). The dig evaluator `0046A550` tries three places on each open side (`0046AA48` "cmp di, 3", `0046AA67` "cmp ecx, 4"), so a tile open on one side takes three workers; the claim evaluator `0046AB50` uses one (`0046ACED`). A newcomer that is clearly nearer takes a place over and sets the holder idle (`0046A9CE`, `0046A9D6`; claim `0046AE05`, `0046AE34`). The job is written into the worker's state: kind `+0x98` (1 dig, 2 mine, 3 claim), tile `+0x8C`/`+0x90` |
| Order after a drop | **Tile by tile, not job by job.** `00468D10` asks the worker's own tile, then goes outward in diamond rings, the tiles one step away first, up to three steps; each ring begins at one of its four sides by a random draw. At each tile the evaluator `00469240` asks a dig (`0046A550`), a claim (`0046AB50`), a wall to reinforce (`0046C1A0`), a body (`0046D810`), a repair (`0046AEA0`), and the first job ends the scan. A solid tile can only give a dig and an open one only a claim, so the nearer of the two wins, and at equal distance chance decides. Status: Verified statically |
| Marks and their lists | The dig action `0x28` (`00512A20`, `00512D20`) asks for terrain flag 8 and more than 20 free tasks. Terrain that holds gold (word `+0x185` not 0) gives a task in list 2, all other terrain one in list 1. Action `0x29` takes the same branch (`00512C41`) and frees the tile's task of either list at once (`00507EF0`), whoever marked it and whoever works at it |
| Claims | The claim tasks are in list 3, one worker a tile (`0046AB50`). A tile can be claimed when one of its four neighbours is the keeper's own, not solid and of an ownable terrain (`00453B30`). Three kinds: a path (worker state 15, `00453FC0`), an enemy's or neutral ground of the second kind (state 19, `00454000`), a tile of a room (states 17 and 18, `00454040`, the room's flag `+0x9A` bit 1), a neutral Portal included. A room changes its owner as a whole (`004E5650`). An ally's tile is refused (`004BF3D0`) |

Status: Verified statically.

### 5.7.1 What a creature does where the hand sets it down

| Subject | Finding |
|---|---|
| The stun of a drop | State 255. `004810F0` compares the ticks since the drop with the dword `+0x74C` of the creature's definition; when they have passed the creature gets up (state 257). The pause is a value of the type |
| Set down in a Lair | State 79. A creature with a bed (`+0x3B7`) goes to it (81), lies down (82) and sleeps (83); one without makes its home there (80) when a place is free |
| Set down in a Hatchery | State 92: it eats when it is hungry |
| Set down in a Treasury or on the Heart | State 188, then 189: it takes its pay when it is owed any |
| An Imp with gold set down on its own Treasury or the Heart | `0046F0D1` asks for the worker with gold (`00464360`) and enters state 29 (`00466AC0`), which hands the gold in |

Status: Verified statically; the states after a drop also observed at runtime.

### 5.7.2 What a slap does to a creature

Action `0x3E`, handled by `0048B8A0`, on a creature that is no captive:

- **Speed.** The walking speed is set to 150% (`0048BBE3` to `0048BC01`), at least a quarter of the type's own speed and at
  most one tile a tick, for 100 seconds (`0048BBCB` to `0048BBDA`, counted in the word `+0x459`). `0048E1AA` counts it down and
  gives the type's speed (definition `+0x5B4`) back. A further slap meanwhile adds nothing (`0048BBC1`). Only the speed
  changes: the handler touches neither digging, training nor research.
- **Cost.** Health: the word `+0x61A` of the definition. Anger: the word `+0x6C9` of the definition, into bucket 5
  ([5.1](#51-needs-pay-and-anger)). A sleeping creature is woken and owes a quarter of its sleep again.
- **No effect** on a creature that is being dropped, is leaving or is stunned (states 76, 101, 193, 209, 255).

Status: Verified statically. The two costs are not decoded per type here.

### 5.8 Elite (unique creature) attraction

The thirteen unique creatures (types 32 to 44) come through a separate check of the Portal: each is attracted by a fixed
pattern of rooms, and a per-player flag for each id records that its pattern was matched.

**External observation (Smart AI fork of Flame, as described in an external report):** the report located a table of 13
records of `0x3F` bytes at `006A1998`, describing for each unique creature an anchor room, an anchor size compared with
`CRoom +0xA7`, a window and a 7 × 7 grid of room types; it read zeros in the grid as "any room", stated that the
"already attracted" flag `CPlayer +0xFCE + id × 4` is set after the creature is created, and noted that `createCreature`
replaces unique types by their base type (`004B7917`, flag `0x08000000` of `+0x686`).

**AAO's independent verification in the pinned EXE:**

- **The caller.** `004DCF50` is called from the Portal tick `004DBBE0` (at `004DBC3F`) when the Portal is due to produce
  a creature, **before** the ordinary choice of [4.3](#43-the-portal-generator-attraction-and-weights).
- **Conditions the report did not record.** The check is skipped while the global byte `0075AD4B` is 1 (read in many
  places; its meaning is Open), and when `004C6DD0(owner)` is negative. `004C6DD0` is the free capacity of the owner's
  Lairs (`+0x67 − +0x6B` of each room of type 2) less the beds of its creatures that have no Lair yet. It does not ask
  whether a creature is held captive: creatures in an enemy's or the heroes' Prison count as creatures without a bed, and
  they never ask for a larger Lair themselves.
- **Order.** For ids 32 to 44 in order, with the flag `CPlayer +0xFCE + id × 4` clear, the matcher `004DD130(id)` tests
  the pattern. The first match gives that elite: at most one per call.
- **Creation and the flag: correction of the report.** The match creates the creature at the Portal
  (`createCreature2`, `004B78D0`) and sets the flag at `004DD10C`. **A failed creation sets the flag as well**: the
  failure branch `004DD006` jumps to `004DD0FF`, which sets it. A matched pattern uses up that elite whether or not it
  was created.
- **The table** at `006A1998` (confirmed: 13 records, stride `0x3F`): id, anchor room type, anchor area (dword), width,
  height (dwords), a 7 × 7 grid of room types.
- **The anchor area is exact.** The anchor room's area (`CRoom +0xA7`) must equal the record's (`004DD1D6`, `jne`).
- **The matcher.** `004DD130` walks the owner's rooms. For an anchor room of the right type and area it climbs from the
  room's position upwards while the tile above belongs to the same room, else leftwards, and takes that tile as the
  top-left corner of a width × height window. Every tile of the window must hold a room (`+2 & 0xFFF`) whose type equals
  the grid's. **No rotation and no mirror**: the pattern matches in one orientation only.
- **No "any" cells: correction of the report.** Only the window is read. A window tile without a room fails the pattern;
  the zeros of the grid lie outside the window and are never read. Tiles outside the window are not looked at, so the
  inner room may extend beyond it (a Library larger than 5 × 5 to the right or below still matches if the window's tiles
  are right). Rooms of the pattern other than the anchor are tested by type only, not by area.
- **The base type.** `createCreature` (`004B7900`) replaces the type by the definition byte `+0x5B3` when the
  definition's `+0x686` has `0x08000000` (`004B7917`); in `Creatures.kwd` that flag is set exactly on the 13 unique
  creatures. `+0x5B3` holds the type of the ordinary kind, which the created creature carries at `+0x36F`; its own number
  stays in its definition's byte `+0x770`. So a live count of an elite type by `+0x36F` reads 0, as the report said, and a count of
  the ordinary kind includes the elite.
- **When creation fails.** `createCreature` returns nothing when the world holds `0x1C0` (448) creatures (`CWorld +0x26`).
- **Only the first anchor room is climbed.** After a window has failed, the climb is not made again (`004DD336`): the window of every
  further room of the anchor's type and area begins at that room's own first tile. A second room of the same type and size can
  therefore keep a correct pattern from being found.

Status: Verified statically (Native, read by AAO; not reconstructed). Provenance: located by the external report on the
Smart AI fork; decoded, verified and corrected by AAO in the pinned EXE.

**The 13 patterns as AAO read them** (window = width × height; room types as in [3.1](#31-room-types-room-data-and-availability)):

| Id | Unique creature | Window | Anchor room (area) | Pattern |
|---|---|---|---|---|
| 32 | Firefly | 3 × 3 | Lair (1) | Lair corners, Hatchery cross |
| 33 | Goblin | 3 × 3 | Hatchery (1) | Hatchery corners, Lair cross |
| 34 | Warlock | 5 × 5 | Lair (1) | Library, Lair corners |
| 35 | Troll | 5 × 5 | Lair (1) | Workshop, Lair corners |
| 36 | Dark Elf | 5 × 5 | Training Room (16) | Training Room ring round a 3 × 3 Guard Post |
| 37 | Skeleton | 5 × 5 | Treasury (1) | Prison, Treasury corners |
| 38 | Mistress | 5 × 5 | Torture Chamber (16) | Torture Chamber ring round a 3 × 3 Prison |
| 39 | Salamander | 5 × 5 | Lair (1) | Training Room, Lair corners |
| 40 | Rogue | 5 × 5 | Treasury (1) | Casino, Treasury corners |
| 41 | Bile Demon | 7 × 7 | Workshop (24) | Workshop ring round a 5 × 5 Hatchery |
| 42 | Vampire | 7 × 7 | Library (32) | Library with a Graveyard of 17 tiles in an S shape |
| 43 | Black Knight | 7 × 7 | Training Room (24) | Training Room ring round a 5 × 5 Combat Pit |
| 44 | Dark Angel | 7 × 7 | Treasury (7) | A 5 × 5 Temple; left column Treasury, top row Lair, right column Training Room, bottom row Torture Chamber |

Status: Verified statically (the table and the matcher).

## 6. Keeper presets on maps

### 6.1 The per-map preset exception table `006A30A0`

The computer player's preset loader `setAiLevel` (`004F8C60`) does not always use the personality chosen in the lobby
([architecture](keeper-ai-architecture.md)).

**External observation (Smart AI fork of Flame, as described in an external report):** the report found a per-map table
at `006A30A0`, read it as entries of nine dwords, and left it undecoded.

**AAO's independent verification in the pinned EXE** (the loop at `004F8D19`, the replacement at `004F9371`–`004F93AA`):

1. The table at `006A30A0` has entries of `0x28` bytes: a pointer to a map name, the replacement preset, and up to eight
   preset numbers ended by 10.
2. The world's map name at `+0x9D80` is compared with each entry's name until "End Of List".
3. When the requested preset is in the matching entry's list, the replacement preset is used instead.

Presets: 0 Master Keeper, 1 Conqueror, 2 Psychotic, 3 Stalwart, 4 Greyman, 5 Idiot, 6 Guardian, 7 Thick Skinned,
8 Paranoid.

| Map (as named in the table) | Presets replaced | Played as |
|---|---|---|
| Spiral, Pass | Master Keeper, Stalwart, Greyman | Conqueror |
| Caverns | Master Keeper, Conqueror, Stalwart, Greyman, Guardian, Thick Skinned | Psychotic |
| Clover | Master Keeper, Conqueror, Stalwart, Guardian, Thick Skinned | Psychotic |
| Olympia | Psychotic | Master Keeper |
| OnSlaught | Every preset but Master Keeper and Conqueror (2 to 8) | Master Keeper |
| Siege | Idiot, Thick Skinned, Paranoid | Master Keeper |
| Frosty's Castle | Greyman, Guardian, Paranoid | Master Keeper |
| Frosty's Lair | Greyman, Idiot | Master Keeper |
| Frosty's Realm, Furnace | Guardian | Master Keeper |
| No Mans Land | Greyman, Guardian | Master Keeper |

**Observed at runtime** (the keeper profile AAO logs at tick 1; the presets are told apart by the gold search threshold,
the room area and the attack's minimum creatures: Master Keeper 9,000 / 25 / 15, Conqueror 6,000 / 16 / 10, Psychotic
6,000 / 9 / 5):

- Spiral: both the original keeper and AAO's keeper, given the Master Keeper, played with the Conqueror's values;
- Caverns and Clover: every keeper played with the Psychotic's values;
- Olympia and Circlet: the Master Keeper's values.

**Consequences.** On Spiral, Pass, Caverns and Clover a keeper given the Master Keeper plays another preset, AAO's keeper
included: AAO applies its configuration over the native profile, so every `"native"` value there is the replaced
preset's. Status: Verified statically, Observed at runtime. Provenance: located by the external report on the Smart AI
fork; decoded and verified by AAO in the pinned EXE and its match logs. **Open:** whether the name compared at
`world + 0x9D80` is the map file's name or the map's title (the four maps above match by either).

### 6.2 Lobby and profile facts

- **The lobby.** The personality of a computer slot is changed by `005475A0` (left click) and `00547720` (right click),
  drawn by `005445F0` and listed by `005445D0`; a window has 30 label pictures, 15 of them used (`00546F00`). Status:
  Verified statically.
- **The player list `005445F0`.** It walks the rows of the lobby's player table (0x3F bytes each; flags `+0x3A` bits 0
  to 2: 0 empty, 1 computer, 2 or 3 human), records the occupied rows in `CFrontEndComponent +0x477` (list item to
  row) and draws each name in the colour of player row + 3, read from the keeper colour table `006E5058` (twelve bytes
  per player 0 to 7, red, green and blue first). The multiplayer list draws two further columns and one alliance mark
  per other player; the Skirmish list draws the name only, which leaves the column between the name and the two
  narrow columns empty. Status: Verified statically.
- **Room for four keepers.** The table under the list is a picture, `BG-Skirmish-00` (332 x 135 pixels), drawn by `00545C80` at (16, 75) of the
  640 x 480 screen with four rows of 17 pixels at the tops 60, 79, 98 and 117. The list draws one item every 19 pixels
  (its `+0x8C`) whatever its own height is, so a fifth keeper's name appears below the picture; a click counts only
  within the list's height (`CGadget +0x10` and `+0x20`), which ends with the fourth row.
  Status: Verified statically.
- **Rows.** Kicking a computer keeper (`00545610`) clears its row in place; adding one (`00545FC0`) fills the lowest
  empty row. Status: Verified statically.
- **Clicks.** A list box (`0052B160`) reports only a left click, with the item under the cursor, on release; a click
  button (`00528610`) calls its left handler on press and its right handler on the right button's press. The GUI
  manager (`0052BC50`) walks a window's buttons in table order and gives a click to the first one under the cursor.
  Status: Verified statically; the order was also seen in play.
- **Entering the Skirmish lobby** (button action 21, also the way back from a match): the rows are emptied
  (`00545E40`) and a map is chosen at random among the maps with a fitting keeper count and the Skirmish flag
  (`0053EF60`). Only afterwards does the caller (`00538AC0`) make row 0 the human's, set the player counts
  (`0073FC18` humans, `0073FC10` computer players) and add one computer keeper; the add (`00545FC0`) refuses once the
  counts reach the map's keeper count. Status: Verified statically; the order was also seen in play.
- **Changing to a smaller map** (`0053FC40`). The computer keepers the new map has no seat for are removed, lowest
  row first. **Known defect:** the loop spends its budget (humans + computer players − map keepers + 1) on every row
  it passes, so the human's row uses the extra one and an empty row before a computer keeper, left by a kick, uses
  another: a keeper too many then stays in the lobby. Status: Verified statically; seen in play (three rows on a map
  of two keepers).
- **List slider** (`00529000`). Sets a list's first visible item, clamped between the slider's fields `+0x84` and
  `+0x88`. The upper bound is the one of the list's last drawing, so in a GUI made anew a value set before the first
  drawing is cut short. Status: Verified statically; seen in play.
- **Skirmish map list.** A click (`005416E0`) stores the entry and loads its preview; confirming (`0053FAA0`) takes
  the stored entry and loads no preview. **Known defect:** opening the list calls the multiplayer list's click
  handler (`005415D0` at `005310AC`) with entry 0, so the preview shown belongs to the first map of the multiplayer
  list while the highlighted entry is the Skirmish list's last selection. Status: Verified statically; the wrong
  preview was also seen in play.
- **A free profile byte.** `+0x4D6` ("flexibility") is written by the two profile loaders, is 0 in every preset, and is
  read only by the checksum `005039F0` and the debug dump `00503F50`. Status: Verified statically.

## Open questions of this chapter

- Claiming beyond water or lava: the native rule was not traced.
- The object of type 100 a defeated keeper's rooms get, and the other callers of the object handover `0049C850`.
- The runtime meaning of room availability 4.
- The element byte `+0x0C` of `00454110` and the kind of thing its Graveyard branch looks for.
- Whether a Library sale removes a spell until its book is stored again; the effect of a Workshop sale on manufacturing.
- The keeper fields `+0x7E` and `+0x82` of attraction kinds 2 and 3; who sets the Portal entrance modifier `+6`; the
  spawn interval; the callers of the pool delta.
- Whether Imps, captured and converted creatures carry the Portal-limit flag; the relation of the lobby's
  `max_creatures` to the limit.
- The amount and interval of the training charge.
- The torture interval and per-type torture values of the stock data.
- Whether the Master Keeper preset sets the angry-creature disposal flag.
- Needs and anger: the ticks per second (`006F2590`) read from a level file; the creature flags `0x100`, `0x200` and
  `0x8000` in the anger and self-service tests; what a picked-up rebel does after a drop.
- The global byte `0075AD4B` (elite attraction).
- Whether the preset table matches the map file name or the map title.

## Sources

- Flame's address map (names and declarations):
  [`mapping/DKII_EXE_v170.sgmap`](https://github.com/DiaLight/Flame/blob/f6e2a3d385bf2e6e95dc70cab88aa387bb7659d9/mapping/DKII_EXE_v170.sgmap)
  (DiaLight).
- Netherhold, an independent reading of the same executable:
  [keeper AI overview](https://github.com/franjom/netherhold/blob/b4a1049bc43d05e2d89db489e4c0b0a8c1bc478f/docs/KEEPER_AI.md),
  [function records](https://github.com/franjom/netherhold/blob/b4a1049bc43d05e2d89db489e4c0b0a8c1bc478f/docs/research/functions/INDEX.md).
- OpenKeeper (format reference for the KWD files; no code taken): <https://github.com/tonihele/OpenKeeper>.
- AAO's reconstruction and its test: [`src/native_ai_reconstruction.cpp`](../../src/native_ai_reconstruction.cpp),
  [`src/native_ai_reconstruction.h`](../../src/native_ai_reconstruction.h),
  [`tests/native_ai_equivalence.cpp`](../../tests/native_ai_equivalence.cpp); AAO's configuration:
  [`config/AAO_Behavior_Normal.toml`](../../config/AAO_Behavior_Normal.toml).
- The game's own data files (`Data\editor\*.kwd` and the map files of the 1.7 installation) were read in place; none of
  them is reproduced here.

---

Part of the [Dungeon Keeper II — Native Engine Reference](README.md) by GeroyAnekdotov, Advanced AI Overhaul. Text
licensed under [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/); see [Licence](README.md#licence) for what it covers.

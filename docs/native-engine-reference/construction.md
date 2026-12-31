# Room construction

How the computer keeper chooses a room, finds a place for it, digs the plot and builds the tiles, and how it claims
neutral rooms and Portals and grows an existing room. All eight functions of this chapter are reconstructed by AAO and
equivalence-verified; none carries a decision of AAO's own under the native configuration. The tick that calls them,
the action budget and the task phases are described in [the keeper architecture](keeper-ai-architecture.md).

The work runs through the task phases of the keeper ([tick](keeper-ai-architecture.md#00500c20--the-keeper-tick)):

| Phase | Function | Work |
|---|---|---|
| 0 | `004FC690` room planning (with `004F93B0` room selection) | Choose the room; claim a neutral room or Portal, or test the price, or start the site search |
| 1 | `004FCE70` site selection (with `005012A0` site search) | Find a plot |
| 2 | `004FD030` plot dig | Mark the plot's tiles for digging |
| 3 | `004FD2B0` tile build | Build the room tile by tile |
| 4 | the tick | End the task |

| Address | Name | Status |
|---|---|---|
| [`004F93B0`](#004f93b0--room-selection) | Room selection | Reconstructed and equivalence-verified, 42/42 |
| [`004FC690`](#004fc690--room-planning) | Room planning | Reconstructed and equivalence-verified, 73/73 |
| [`004FCE70`](#004fce70--site-selection-task-phase-1) | Site selection (task phase 1) | Reconstructed and equivalence-verified, 29/29 |
| [`005012A0`](#005012a0--site-search) | Site search | Reconstructed and equivalence-verified, 125/125 |
| [`004FD030`](#004fd030--plot-dig-task-phase-2) | Plot dig (task phase 2) | Reconstructed and equivalence-verified, 22/22 |
| [`004FD2B0`](#004fd2b0--tile-build-task-phase-3) | Tile build (task phase 3) | Reconstructed and equivalence-verified, 28/28 |
| [`004FBE00`](#004fbe00--room-expansion) | Room expansion | Reconstructed and equivalence-verified, 81/81 |
| [`004FC3B0`](#004fc3b0--nearest-owned-tile-on-a-ring) | Nearest owned tile on a ring | Reconstructed and equivalence-verified, 39/39 |

"n/n" is the number of the original's basic blocks AAO's equivalence test executes; every function of this chapter
executes all of its blocks, and each passed its mutation check ([method](verification-method.md)).

## Room tokens

The keeper names the room to build with a one-byte token at `+0x98` (current) and `+0x99` (next):

- a room type (1 Treasury, 2 Lair, 4 Hatchery, 6 Library, 7 Training Room, 10 Workshop, 11 Prison, 12 Torture Chamber,
  13 Temple, 14 Graveyard, 16 Combat Pit, and so on);
- 3 or `0x19` (25): a Portal to claim;
- the room type with bit `0x80`: an expansion of an existing room of that type;
- `0xE5`: a plot that is dug but not built (see [room selection](#004f93b0--room-selection)). Its low bits (`0x65`) are no
  room type. The engine's room test `00509280` and its room data `0050D0B0` check no limit, so asking them about `0x65`
  reads past the room table and can crash (`0044F73C`). The original computer player never does: its site search tests
  terrain only, and the plot dig ends the task before the tile build. Verified statically; the crash was observed at
  runtime in an AAO build that asked, and is corrected.

After every plan, the next-room slot holds the Portal token 3, so a neutral Portal is considered between two rooms.

## The room order

The keeper's room order is 15 bytes at `+0x4C6`. The preset setter `004F8C60` fills it in the loop
`004F8E75`–`004F8EDE` with the types of the first 15 room definitions that carry bit 7 of the definition byte `+0x43D`
or are room 3 or 25. The loop does not depend on the preset, so every preset has the same order. Verified statically.
For the Master Keeper the order read at runtime is 1, 2, 3, 4, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16. Observed at
runtime. A level-authored keeper may carry its own order (`004F8750`).

The order holds rooms the selection never picks (3, 8, 9); see the selection's exclusions below.

### The one-byte-late second scan

The room selection reads the order twice ([below](#004f93b0--room-selection)). The first scan reads `+0x4C5 + i` for
i = 1..15, which are the entries 0 to 14. The second scan reads `+0x4C6 + i`, one byte later: it skips entry 0 and, at
i = 15, reads the byte after the order, `+0x4D5` (`specialFindChance`), as a room type. Verified statically and kept by
AAO's reconstruction. Also recorded by Netherhold as DK2-028.

### 004F93B0 — Room selection

| | |
|---|---|
| Flame name | `fun_4F93B0` |
| Extent | `004F93B0`–`004F951C`, 364 bytes, 137 instructions |
| Native signature | `int __thiscall MyComputerPlayer::fun_4F93B0()` |
| AAO C++ | `recon::roomSelection`; dispatcher `recon::selectRoom` ([source](../../src/native_ai_reconstruction.cpp)) |
| Called by | room planning `004FC690`, the message handler `004FA400` (message 35) |
| Calls | `004BAB20` room availability (contract not verified), `004C6460` find a room of a type (contract-verified) |
| Profile fields read | `+0x4C6` room order, `+0x4D5`, `+0x98`, flags bits 4–5 |
| AAO configuration | `[reconstruction] room_selection`; policy: `[rooms.priority] order` (writes the field), a `guard_room` entry of that order with `[defence.guard_room] maximum`, `[expansion] staged_portals` |
| Status | Reconstructed and equivalence-verified: 42 of 42 original blocks executed; mutation check passed |
| Provenance | Origin: AAO research. Names and declarations: Flame's address map (DiaLight). Cross-reference: Netherhold record [ComputerPlayer_ChooseRoom](https://github.com/franjom/netherhold/blob/b4a1049bc43d05e2d89db489e4c0b0a8c1bc478f/docs/research/functions/004F93B0.md) (its confidence: STRONGLY INFERRED) |

#### Purpose

Chooses the next room to build and writes it to `+0x99`.

#### Algorithm

1. With "next room set" (flag bit 4) already set, returns 0.
2. **First scan**, positions 1 to 26: positions 1 to 15 read the order (`+0x4C5 + i`), positions 16 to 26 stand for the
   room types 16 to 26. A room is taken when its type is not 0, its availability `004BAB20` is 3, the keeper has no room
   of the type (`004C6460`), the type is not one of 3, 5, 8, 9, 17 and 22, and it is not the room being built now
   (`+0x98 & 0x7F`). It is written to `+0x99`, flag bit 4 is set and the scan ends.
3. **Second scan**, only when the first found nothing: the same, reading the order at `+0x4C6 + i`
   ([one byte late](#the-one-byte-late-second-scan)) and asking for availability 2. A match writes the token `0xE5`.
4. When neither scan found a room, the token 3 (Portal) is written and both "next room set" and "all rooms built"
   (flag bit 5) are set; returns 0. Otherwise returns 1.

Availability 3 means the keeper may build the room. The meaning of availability 2 is not established here; Inference
from the token's use: the `0xE5` plot is dug in advance for a room the keeper cannot build yet (the plot dig ends the
task without building, [below](#004fd030--plot-dig-task-phase-2)).

#### Known defects of the original

- The second scan reads the order one byte late ([above](#the-one-byte-late-second-scan)). Also recorded by Netherhold
  as DK2-028.

#### AAO policy branches

A `guard_room` entry in `[rooms.priority] order` lets the selection take the Guard Room at its place in the order while
fewer Guard Rooms stand than `[defence.guard_room] maximum`; natively the Guard Room is never selected.
`[expansion] staged_portals` makes the selection schedule the first missing room of a Portal stage while a Portal waits
for it.

### 004FC690 — Room planning

| | |
|---|---|
| Flame name | `fun_4FC690` |
| Extent | `004FC690`–`004FCE64`, 2,004 bytes, 657 instructions; one random draw |
| Native signature | `void __thiscall MyComputerPlayer::fun_4FC690()` |
| AAO C++ | `recon::roomPlanning`; dispatcher `aao::planRoom` |
| Called by | the tick `00500C20`, task phase 0 |
| Calls (AI) | `004F93B0` room selection, `004FBE00` room expansion, `004FC3B0` nearest owned tile on a ring, `00501C10` gold deposit scan |
| Calls (engine) | `004C5F50` Heart position (contract-verified), `004C61C0` nearest room of a type of a player (not verified), `004C63D0` a random room of the keeper (contract-verified), `004C6460` find a room of a type (contract-verified), `005558D0` random number; world slot `0x98` (room data) |
| Data read | `006A3088` ideal neighbour table, `006A3348` file name of the random draw, `006EE540` scene objects, `006F2548` the neutral player's id |
| Profile fields read | `+0x4BF` room area (at `004FC98A`), `+0x4B2` bit 6, `+0x4E0`, `+0x4E1`, flags bits 10–13, `+0x9A`, the deposit slots `+0x2E` |
| AAO configuration | `[reconstruction] room_planning` (also needed for `room_expansion` and `claim_route_tile` to act); policy: see below |
| Status | Reconstructed and equivalence-verified: 73 of 73 original blocks executed; mutation check passed |
| Provenance | Origin: AAO research. Names and declarations: Flame's address map (DiaLight). Cross-reference: Netherhold record [ComputerPlayer_PlanRoom](https://github.com/franjom/netherhold/blob/b4a1049bc43d05e2d89db489e4c0b0a8c1bc478f/docs/research/functions/004FC690.md) (its confidence: STRONGLY INFERRED) |

#### Purpose

Takes the selected room and starts its task: the claim of a neutral Portal or room, the gold route when the room is too
expensive, an expansion, or the site search for a new room.

#### Algorithm

1. `+0x98` is cleared and the room selection runs. The selected token becomes current. When it is the Portal token 3,
   "next room set" is cleared; otherwise the next-room slot is set to 3.
2. **Portal tokens (3, `0x19`).** The neutral player's room of type 3, else `0x19`, nearest the Heart is looked up
   (`004C61C0`). Without one, the token lapses. For a Portal outside the build area `+0x12` nothing is started.
   Otherwise the task becomes the route dig of task phase 7 (next phase 4), with the Portal's centre as target and
   the centre of the keeper's room nearest it as start. The claim stands when the squared distance from the Portal's
   first slab to that room is at most the square of `+0x4E0` (the neutral room range from the Heart; Master Keeper 25
   tiles), or when `004FC3B0` finds a tile of the keeper's on the ring of size 2 × `+0x4E1` + 3 around the Portal
   (Master Keeper 11); the found tile becomes the start. Otherwise the token lapses.
3. **A neutral room of the type** (`004FC742`). The neutral player's room of the token's type nearest the Heart is
   looked up, with the whole token as the type. When it lies in the build area, the keeper has a room, and either the
   squared distance from the Heart to it is below the square of `+0x4E0` or `004FC3B0` accepts it as in step 2: the
   planning waits while task list 1 is not empty, then starts the claim as in step 2.
4. **Price** (`004FC965`). For any token but `0xE5`: price per tile (room data `+0x43F`) × room area `+0x4BF`. When it is
   above the keeper's gold: with gold dig tasks pending, the planning waits; otherwise the deposit slot `+0x9A` becomes
   the target, the deposit scan `00501C10` runs and the task becomes the gold route start of task phase 5
   ([economy](economy-and-routes.md)).
5. **Expansion token** (bit `0x80`, `004FC9F0`). A room of the type (`004C6460`, a random one) is handed to the room
   expansion `004FBE00`. Without such a room or when the expansion refuses, bit `0x80` is cleared and a new room is
   planned.
6. **Site search start** (`004FCA24`). When a task is running, returns. Otherwise task phase 1 begins and the search
   direction (flag bits 8–9) is set: for tokens up to 5 the start direction of bits 10–11 (the Heart's side, away from
   the map centre), for later tokens the direction of bits 12–13 (toward the centre) turned by a random draw of 3
   (−1, 0 or +1). The start directions are written by `004F85F0`
   ([architecture](keeper-ai-architecture.md#004f85f0--keeper-initialisation-and-start-directions)).
7. **Search start tile** (`004FCA9A`). With `+0x4B2` bit 6 clear and a non-zero ideal neighbour for the token in
   `006A3088`, the search starts at the centre of a room of the keeper's of that type (`004C6460`), or, without one, at
   a random room of the keeper (`004C63D0`; a Wooden Bridge, type 8, is drawn again up to ten times, and when the last
   draw is still a bridge the Heart is used). With bit 6 set or no ideal neighbour, it starts at a random room. Without
   any room, it starts at the Heart.

#### Known defects of the original

- The ideal neighbour table is indexed by the whole token (`004FCA9A`): an expansion token (`0x80` and above) and the
  token `0xE5` read past its 27 entries into the data that follows.
- The neutral room search of step 3 receives the whole token as the room type, bit `0x80` included (`004FC784`).
  Netherhold also records this.
- `+0x9A` indexes the four deposit slots without a bound. Netherhold records the empty-slot case.
- A branch at `004FCE4A` handles a selection that leaves "next room set" clear, which the original selection never
  does. Kept; AAO's test covers it with a failing selection.

#### AAO policy branches

- `[construction] initial_tiles_percent` asks the price test for a share of the room's tiles instead of all of them;
  `[construction] free_room_tiles` set to false makes the planning resume a plot whose tile build stopped at a tile the
  keeper could not pay.
- `[economy] gold_mark_batch_tiles` and `failed_deposit_retry_ticks` change the gold wait and the deposit chosen in step 4.
- `[rooms.placement] heart_centred` sends an expansion to the room of the type nearest the Heart and leaves the start
  tile and direction to the site selection; `neutral_room_claim_ticks` limits how long a neutral room claim is wanted.
- `[rooms.construction] guard_room` set to false lets a Guard Room token lapse; `[expansion] objectives` leaves the
  Portal tokens to AAO's expansion step.

### 004FCE70 — Site selection (task phase 1)

| | |
|---|---|
| Flame name | `fun_4FCE70` |
| Extent | `004FCE70`–`004FD025`, 437 bytes, 169 instructions; one random draw |
| Native signature | `char __thiscall MyComputerPlayer::fun_4FCE70(char)`: the action budget in, the budget left out |
| AAO C++ | `recon::roomSiteSelection`; dispatcher `aao::selectRoomSite` |
| Called by | the tick `00500C20`, task phase 1 |
| Calls | `005012A0` site search; `0065FAE0` integer square root (runs as the original in AAO's test); `004C63D0` a random room (contract-verified); `005558D0` random number |
| Profile fields read | `+0x4BF` room area (at `004FCE82`, `004FCE99`), flags bits 8–13, `+0x98` |
| AAO configuration | `[reconstruction] room_site_selection` (also selects the site search); policy: `[rooms.placement]`, `[defence.guard_room] strategic_placement`, `[rooms.size]` |
| Status | Reconstructed and equivalence-verified: 29 of 29 original blocks executed; mutation check passed |
| Provenance | Origin: AAO research. Names and declarations: Flame's address map (DiaLight). Cross-reference: Netherhold record [ComputerPlayer_SiteSearchTask](https://github.com/franjom/netherhold/blob/b4a1049bc43d05e2d89db489e4c0b0a8c1bc478f/docs/research/functions/004FCE70.md) (its confidence: STRONGLY INFERRED) |

#### Algorithm

1. The site search `005012A0` is asked from the search start `+0x76` for the room area `+0x4BF`, with the integer square
   root of the area as the side.
2. A site found: task phase 2 begins and the budget less one is returned.
3. No site: the start tile is restored and the direction is turned, relative to the start direction (bits 10–11 for
   tokens up to 5, else 12–13): from the start direction to +1, from +1 to −1, from −1 to −2. The function returns 0.
4. After the turn to −2 has also failed, a random draw of 100 (line `0xD1E`): at 5 or above, the direction goes back to
   the start direction and the search starts again from a random room of the keeper (`004C63D0`); below 5, or without a
   room, the task ends and the room is given up.

#### Known defects of the original

- AAO's defect record lists one retry that repeats the same direction; Netherhold's record lists four distinct steps.
  The case in which a direction repeats is not described here (see Open questions).

#### Open questions

- Which sequence of turns repeats a direction. The turn rule above is read from the reconstruction; with the random
  first direction of later rooms (room planning, step 6) the walk does not always start at the start direction.

### 005012A0 — Site search

| | |
|---|---|
| Flame name | `fun_5012A0` |
| Extent | `005012A0`–`00501C02`, 2,402 bytes, 699 instructions |
| Native signature | `int __thiscall MyComputerPlayer::fun_5012A0(int position, int area, char side)` |
| AAO C++ | `recon::roomSiteSearch` (reached through the site selection) |
| Called by | site selection `004FCE70` |
| Calls | `00508290` task list of a tile (not verified); world slots `0x6C` terrain, `0x1D8` map element, `0x1FC` bounds, `0x208` tile test |
| Data read | `006A32A8` search direction table, `006DA4A8` terrain data |
| Profile fields read | `+0x4B2` bits 2–5 (the gap between rooms), `+0x4E4` openness, `+0x12` build area, flags bits 8–9 |
| AAO configuration | `[reconstruction] room_site_selection` |
| Status | Reconstructed and equivalence-verified: 125 of 125 original blocks executed; mutation check passed; areas up to 120 covered |
| Provenance | Origin: AAO research. Names and declarations: Flame's address map (DiaLight). Cross-reference: Netherhold record [ComputerPlayer_FindRoomSite](https://github.com/franjom/netherhold/blob/b4a1049bc43d05e2d89db489e4c0b0a8c1bc478f/docs/research/functions/005012A0.md) (its confidence: HYPOTHESIS; its status: PARTIAL) |

#### Purpose

Looks for a room plot from a tile in the keeper's current search direction and, when it finds one, writes the plan of
the dig and of the passage that joins it to the dungeon.

#### Algorithm

The direction (flag bits 8–9) selects four signed bytes of `006A32A8`: step x, step y and the signs of the room's
extent in x and y.

1. From the start tile it walks forward over tiles that carry a dig or claim task (task lists 1 and 2) or a room, at
   most 2 × side steps.
2. The tile reached must lie in the map and not be solid rock; the walk then steps over the configured gap between
   rooms.
3. A side × side square beside that tile is tested: free terrain, or the keeper's own ground without a room. The share
   of open tiles around it, in percent, must not exceed the profile's openness `+0x4E4` (for the square this test is
   made only when a gap is configured).
4. When side × side is smaller than the area asked for and the gap is configured (`+0x4B2 & 0x3C`), one more row or
   column is tested.
5. A failed extra row repeats the whole search from the tile reached, in the same direction.
6. On success it writes the plot (`+0x72`), the cursor, the joining passage (`+0x82`, `+0x86`), the steps and extents
   (`+0x8F`–`+0x93`) and the tile counters (`+0x94`, `+0x95`), with the cursor left at 0 so that the plot dig first
   digs the passage. Both corners of the plan must lie inside the build area `+0x12` (`00501B81`); otherwise it
   returns 0.

#### Known defects of the original

- The sideways shift before the square adds the y step to x and the x step to y (`005014DE`). Netherhold records it as
  the offset rule.
- With no gap configured (`+0x4B2 & 0x3C` = 0) the extra row is tested but never recorded (`00501934`), so the plot is
  side × side.
- The extra row's openness divides by the side without a test for zero.

#### AAO policy branches

None inside the function. AAO's heart-centred placement (`[rooms.placement] heart_centred` and its companions
`validate_plots`, `full_size_sites`, `extended_connection_tiles`, `far_connection_tiles`, `open_heart_ring`,
`passage_hero_land`) and the Guard Room's strategic site (`[defence.guard_room] strategic_placement`) choose among the
sites this search finds, or search further when it finds none of the full size, in the site selection phase.

## Room area limits

- **The area.** The room area is the profile byte `+0x4BF` (`defaultRoomSize`), one value for every room; Master Keeper
  has 25. It is read by the price test (`004FC98A`), the site selection (`004FCE82`, `004FCE99`), the checksum and the
  dump. AAO's `[rooms.size]` sets it per room type around the two decision readers; `[profile] room_area_default` sets
  the byte itself.
- **What is planned.** The site selection passes the whole integer root of the area as the side: area 12 gives 3 × 3,
  area 20 gives 4 × 4. The site search adds one row when the square is smaller than the area and a gap is configured,
  so a plot has at most side × (side + 1) tiles. An area that is not a square comes out smaller than asked.
- **The limit of 120.** The site search counts the plan's tiles in the signed bytes `+0x94` and `+0x95`. With side 10
  (areas 100 to 120) a plot has at most 110 tiles. With side 11 (areas from 121) side × (side + 1) is 132, beyond the
  127 a signed byte holds, and the count wraps. So 120 is the largest area the engine plans safely. Verified statically;
  the site search, the site selection and the room planning are equivalence-verified for areas up to 120.
- **Expansion.** The room expansion `004FBE00` reads no area. It plans the room with one strip on each side, in signed
  byte sides: a 10 × 11 room becomes a plan of 12 × 13.
- **AAO's limits.** AAO accepts areas of 9 to 120 and treats 100 as the verified safe maximum: its own plot, full-size
  site and completion policies are verified up to 100.

### 004FD030 — Plot dig (task phase 2)

| | |
|---|---|
| Flame name | `fun_4FD030` |
| Extent | `004FD030`–`004FD2A3`, 627 bytes, 167 instructions; exception frame (handler `0064D078`) |
| Native signature | `char __thiscall MyComputerPlayer::fun_4FD030(char)`: the action budget in, the budget left out |
| AAO C++ | `recon::roomPlotDig`; dispatcher `aao::digRoomPlot` |
| Called by | the tick `00500C20`, task phase 2 |
| Calls | `0050E5C0` action handler (not verified) |
| Fields read and written | `+0x72`–`+0x95`, `+0x98`, `+0x4F7` |
| AAO configuration | `[reconstruction] room_plot_dig`; policy: `[rooms.placement] validate_plots` |
| Status | Reconstructed and equivalence-verified: 22 of 22 original blocks executed; mutation check passed; equivalence run on two random seeds |
| Provenance | Origin: AAO research. Names and declarations: Flame's address map (DiaLight). Cross-reference: Netherhold record [ComputerPlayer_Task2_DigRectangle](https://github.com/franjom/netherhold/blob/b4a1049bc43d05e2d89db489e4c0b0a8c1bc478f/docs/research/functions/004FD030.md) (its confidence: HYPOTHESIS) |

#### Algorithm

1. With no budget, returns.
2. **The joining passage.** With the cursor's x at 0 (as the site search leaves it), the plot and the joining passage
   are exchanged and the task becomes the route dig of task phase 7 with phase 2 next, the budget unchanged: the
   passage from the keeper's room to the plot is dug first ([route dig](economy-and-routes.md)). Back in phase 2 with
   `+0x82` at 0, the plot start and the cursor are restored from `+0x86`.
3. **The plot.** The rectangle is walked from the cursor (steps `+0x8F`, `+0x90`; signed extents `+0x92`, `+0x93`;
   `+0x91` = 1 walks a row first). While more than 20 entries of the task list are free (`004FD0A4`), each tile is given
   the dig action `0x28` (the tile twice, 0, the keeper's tag); an accepted dig sets the untag timer `+0x4F7` to `0xF0`.
   A refusal ends the call with the budget unchanged, so the tick calls it again. With 20 or fewer free entries the tile
   is passed over without a dig.
4. The walk spends no budget. When the rectangle is finished, one unit is spent: the cursor returns to the plot start
   and task phase 3 begins; for the token `0xE5` the task ends instead, and the plot stays dug.

#### Known defects of the original

- The end test compares the zero-extended 16-bit cursor with the 32-bit sum extent × step + start. A rectangle walked in
  the negative direction down to coordinate 0 has the sum −1, which the cursor never equals: that walk does not end.
  Latent: coordinate 0 is the map's border rock.

#### AAO policy branches

`[rooms.placement] validate_plots` passes over a tile the handler refuses instead of ending the call; the tile build
then judges the tile.

### 004FD2B0 — Tile build (task phase 3)

| | |
|---|---|
| Flame name | `fun_4FD2B0` |
| Extent | `004FD2B0`–`004FD58C`, 732 bytes, 214 instructions; exception frame (handler `0064D098`) |
| Native signature | `char __thiscall MyComputerPlayer::fun_4FD2B0(char)` |
| AAO C++ | `recon::roomTileBuild`; dispatcher `aao::buildRoomTiles` |
| Called by | the tick `00500C20`, task phase 3 |
| Calls | `004C5B40` build a room tile (not verified), `00508290` task list of a tile (not verified), `0050E5C0` action handler (not verified); world slots `0x1D8` map element, `0x208` tile test, `0x22C` room placement test |
| Data read | `006DA4A8` terrain data; the map, read in place through the world (`+0x9E6`, `+0x9EE`) |
| AAO configuration | `[reconstruction] room_tile_build`; policy: `[construction] free_room_tiles`, `[rooms.placement] clear_own_devices`, `plot_stall_ticks`, `[economy.local_treasury]` |
| Status | Reconstructed and equivalence-verified: 28 of 28 original blocks executed; mutation check passed; equivalence run on two random seeds |
| Provenance | Origin: AAO research. Names and declarations: Flame's address map (DiaLight). Cross-reference: Netherhold record [ComputerPlayer_Task3_BuildRoomTiles](https://github.com/franjom/netherhold/blob/b4a1049bc43d05e2d89db489e4c0b0a8c1bc478f/docs/research/functions/004FD2B0.md) (its confidence: HYPOTHESIS) |

#### Algorithm

One pass per unit of budget; the unit is spent at the top of the pass.

1. When world slot `0x22C` says the room can be placed on the cursor tile, the keeper builds it there (`004C5B40`) and
   the call returns; the cursor does not move.
2. Otherwise a tile that is solid (slot `0x208`) or not the keeper's is held: a dig action is issued for it when it is
   not already a dig or claim task, its terrain is diggable and the task list has room, and the next pass looks at the
   same tile.
3. An own, open tile moves the cursor.
4. At the end of the rectangle the cursor returns to its start, task phase 4 begins and the call returns 0.

The dig action takes the cursor as it was at the start of the pass; every other use reads the cursor again after a
world call. The room placement test refuses a tile with a trap or a door (`0044F630`, through `0044F800`).

#### Known defects of the original

- The terrain of the cursor tile is read from the map array without a bounds test (`004FD39D`). Latent for the same
  reason as the plot dig's end test.
- The end test of the plot walk is shared with the plot dig (above).

#### AAO policy branches

`[construction] free_room_tiles` set to false stops the build at a tile the keeper cannot pay and remembers the plot
(room planning resumes it). `[rooms.placement] clear_own_devices` sells a door or trap of the keeper's that blocks a
plot tile; `plot_stall_ticks` passes over a tile the build has waited at too long. `[economy.local_treasury]` builds an
irregular Treasury inside its rectangle.

## The computer player's free room tile

`CPlayer::fun_4C5B40` `004C5B40` builds one room tile for the keeper. At `004C5B8A`–`004C5B8C` it compares the tile's
price with the player's gold and, when the price is higher, passes 1 to the build call that follows: the tile is built
without payment. Every room tile of task phase 3 passes here, so the computer keeper never stops building a room for
lack of gold once the plot is dug. Verified statically. AAO counts it among the native advantages of the computer
player; `[construction] free_room_tiles` (native: true) switches it off for AAO's keeper inside the reconstructed tile
build. `004C5B40` has three call sites in the executable and is never used as a value in a table: `004FD56E` in the
room tile build `004FD2B0`, and `004FDD79` and `004FDE44` in the route dig `004FDC50`, which places a bridge tile with
it. A route's bridge tile is therefore also built without payment when its price is above the keeper's gold; with
`free_room_tiles` set to false AAO's route waits on that tile until the keeper can pay it. Verified statically (every direct call and every use of the address as a value in
the pinned executable).

### 004FBE00 — Room expansion

| | |
|---|---|
| Flame name | `fun_4FBE00` |
| Extent | `004FBE00`–`004FC3A1`, 1,441 bytes, 425 instructions |
| Native signature | `int __thiscall MyComputerPlayer::fun_4FBE00(int room)` |
| AAO C++ | `recon::roomExpansion`; dispatcher `recon::expandRoom` |
| Called by | room planning `004FC690`, for an expansion token |
| Calls | `00508290` task list of a tile (not verified); world slots `0x6C` terrain, `0x1FC` bounds |
| Data read | `006DA4A8` terrain data; the room's slab chain in the map |
| AAO configuration | `[reconstruction] room_expansion` (acts only with `room_planning` reconstructed) |
| Status | Reconstructed and equivalence-verified: 81 of 81 original blocks executed; mutation check passed; equivalence run on two random seeds |
| Provenance | Origin: AAO research. Names and declarations: Flame's address map (DiaLight). Cross-reference: Netherhold record [ComputerPlayer_ExpandRoom](https://github.com/franjom/netherhold/blob/b4a1049bc43d05e2d89db489e4c0b0a8c1bc478f/docs/research/functions/004FBE00.md) (its confidence: STRONGLY INFERRED) |

#### Algorithm

1. **Corners.** The room's slab chain is walked from its first slab (`+0x2D`) through each map element's next-slab link
   (`+4`, `+5`) while the tile has a room: the first tile with the smallest x + y and the first with the largest become
   the corners.
2. **Strips.** One strip of tiles beyond each side is tested, north, south, west and east. A tile of a strip passes
   when it is in the map and its terrain is diggable and not impenetrable (flag 8 without flag 2), or its terrain data
   byte `+0x1CB` has bit 0, or it is the keeper's own tile without a room; the tile beyond it must lie in the map. At
   most one outer tile per strip may be a dig or claim task (`00508290` answers 1 or 2) or terrain without flag 8.
3. The west and east strips span the rows from the north to the south edge as the first two strips left them.
4. When any strip passed, task phase 2 begins over the combined rectangle (start at the north-west corner, steps +1,
   row first) and 1 is returned; otherwise 0, and room planning builds a new room instead.

#### Known defects of the original

- The north and south strips test the columns from the smaller corner's x up to, but not including, the larger
  corner's x (`004FBFBE`, `004FC0DA`: `jb`), and a strip whose loop runs zero times passes. The column of the larger
  corner is never tested, yet the new rectangle includes it; a room whose two corners share their x passes north and
  south without a test.
- A room whose first slab has no room keeps the start values `0x3FFFFFFF` and 0 as its corners and passes with a
  rectangle made of them (`004FBE4C`). Latent: the caller passes a room it found by type.
- The corners are the extremes of x + y, not the bounding box; for a room that is not a rectangle the strips start
  from those two tiles. Netherhold records the x + y extremes. The chain is followed without a bounds test until a tile
  without a room.
- For such a room the tile of the greatest x + y can lie left of or above the tile of the least one. The strips then
  have no length and the planned rectangle has a width or height of 0. Status: from the reconstruction, reproduced in
  AAO's tests. AAO's policy (with its plot rules or storage recovery) takes the rectangle round all tiles of the room
  in that case; under the native policy the original's plan stays.

#### AAO policy branches

None inside the function. `[rooms.placement] heart_centred` makes room planning hand it the room of the type nearest
the Heart. AAO's `[rooms.upkeep]` completes damaged and undersized rooms through the plot dig and tile build with an
expansion token.

### 004FC3B0 — Nearest owned tile on a ring

| | |
|---|---|
| Flame name | `fun_4FC3B0` |
| Extent | `004FC3B0`–`004FC684`, 724 bytes, 233 instructions |
| Native signature | `int __thiscall MyComputerPlayer::fun_4FC3B0(int position, int size, uint16_t *tile)` |
| AAO C++ | `recon::claimRouteTile`; dispatcher `recon::findClaimRouteTile` |
| Called by | room planning `004FC690` |
| Calls | none; the map is read in place |
| AAO configuration | `[reconstruction] claim_route_tile` (acts only with `room_planning` reconstructed) |
| Status | Reconstructed and equivalence-verified: 39 of 39 original blocks executed; mutation check passed; equivalence run on two random seeds |
| Provenance | Origin: AAO research. Names and declarations: Flame's address map (DiaLight). Cross-reference: Netherhold record [ComputerPlayer_NearestOwnedTileOnRing](https://github.com/franjom/netherhold/blob/b4a1049bc43d05e2d89db489e4c0b0a8c1bc478f/docs/research/functions/004FC3B0.md) (its confidence: STRONGLY INFERRED) |

#### Purpose

The claim-route test of a neutral room or Portal: is there a tile of the keeper's near it, and which one is nearest.

#### Algorithm

1. The ring of a square of the given size around the tile (x in the low word of `position`, y in the high word) is
   walked: the left column, the right column, the top row and the bottom row, in that order. The half size is
   size / 2 rounded toward zero; each column and row has size + 1 tiles.
2. Each tile is tested against the map's bounds and the owning player (`+8 & 0xFFF` of the map element) against the keeper's
   player tag.
3. The nearest such tile by squared tile distance wins, the first of equals.
4. With a tile found and a non-null output pointer, the tile is written there and 1 is returned; otherwise 0.

Room planning always passes an odd size (2 × `+0x4E1` + 3), so the columns run one tile below the bottom row and the
rows one tile right of the right column. That is the original's ring and is kept.

## Data tables read in place

AAO's reconstruction reads these tables at their original addresses, because the original reads past their end.

| Address | Content | Reader |
|---|---|---|
| `006A3088` | Ideal neighbour room type per room type (27 meaningful bytes, indexed by the token) | room planning `004FC690` |
| `006A32A8` | Four search directions of four signed bytes: step x, step y, sign of the extent in x, in y (`006A32A8`–`006A32B7`) | site search `005012A0` |
| `006A3348` | The source file name passed to every random draw of the keeper | the tick, room planning, site selection |

The ideal neighbours recorded by AAO: Treasury, Training Room and Workshop → Dungeon Heart; Lair → Hatchery; Hatchery
and Library → Lair; Prison → Training Room; Torture Chamber and Combat Pit → Prison; Temple and Graveyard → Torture
Chamber; Casino → Treasury. A neighbour is a place to start the search from, not a prerequisite.

## Engine callees

| Callee | Use here | Contract status |
|---|---|---|
| `004BAB20` | Availability of a room type to the player (3: may build) | Not verified |
| `004C5F50` | Heart position | Contract-verified engine function |
| `004C6460` | A room of the player of a type (random among the rooms not destroyed; draws a random number) | Contract-verified engine function |
| `004C63D0` | A random room of the player | Contract-verified engine function |
| `004C61C0` | The player's room of a type nearest a point (called on the neutral player) | Not verified |
| `004C5B40` | Build one room tile (see the free tile above) | Not verified |
| `00508290` | Which task list a tile is in | Not verified |
| `0050E5C0` | The action handler | Not verified |
| `005558D0` | Random number | Modelled in AAO's test; the model was checked against the original |
| `0065FAE0` | Integer square root | Runs as the original in AAO's test |
| World slots `0x6C`, `0x98`, `0x1D8`, `0x1FC`, `0x208`, `0x22C` | Terrain, room data, map element, bounds, tile test, room placement test | Modelled in AAO's test; see [engine interfaces](engine-interfaces.md) |

"Not verified" means AAO's test replaces the callee with a recording stub: both implementations are shown to call it
with the same arguments in the same order and to react alike to its answers, but the callee itself is not checked.

## Sources

- Flame by DiaLight: [address map `mapping/DKII_EXE_v170.sgmap`](https://github.com/DiaLight/Flame/blob/f6e2a3d385bf2e6e95dc70cab88aa387bb7659d9/mapping/DKII_EXE_v170.sgmap).
- Netherhold: [overview of the keeper AI](https://github.com/franjom/netherhold/blob/b4a1049bc43d05e2d89db489e4c0b0a8c1bc478f/docs/KEEPER_AI.md)
  and the function records linked in the entries.
- AAO: [`src/native_ai_reconstruction.cpp`](../../src/native_ai_reconstruction.cpp),
  [`src/native_ai_reconstruction.h`](../../src/native_ai_reconstruction.h), the equivalence test
  [`tests/native_ai_equivalence.cpp`](../../tests/native_ai_equivalence.cpp) and
  [`tests/native_ai_equivalence_model.inc`](../../tests/native_ai_equivalence_model.inc), and the configuration
  [`config/AAO_Behavior_Normal.toml`](../../config/AAO_Behavior_Normal.toml).

---

Part of the [Dungeon Keeper II — Native Engine Reference](README.md) by GeroyAnekdotov, Advanced AI Overhaul. Text
licensed under [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/); see [Licence](README.md#licence) for what it covers.

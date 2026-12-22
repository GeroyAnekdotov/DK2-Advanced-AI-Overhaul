# Attacks

This chapter covers how the original computer keeper chooses a victim, digs towards it and leads its army there: the
attack planner and its four helpers, the attack front, the attack management that casts the Call to Arms, and the
Call to Arms removal test.

The functions fit together as follows. In task phase 0 the keeper tick `00500C20` calls the attack planner `004FAEF0`.
When the keeper's army is ready (the readiness test `004FAB10`, described in
[Creature management](creatures.md#004fab10--army-readiness-test)), the planner picks a hostile player, chooses a
target room of that player and a start room of its own, and hands the route between them to the route dig (task
phase 7, described in [Gold economy and dig routes](economy-and-routes.md)). It marks the player as attacked. While
any player is marked, the tick calls the attack management `004FECE0`, which asks the attack front `004FE9C0` for a
point beside the attacked player's Heart that the keeper's creatures can reach, and casts the Call to Arms there. The
creatures then answer the banner on their own. While the Call to Arms stands, the tick calls the removal test
`004FEFC0`, which removes it when the counter runs out, when too few enemies stand near it or when the keeper has too
few fighters left. The original computer player has no other mover of its army: it selects no creature for an attack.

| Address | Function | Status |
|---|---|---|
| [`004FAEF0`](#004faef0--attack-planner) | Attack planner | Reconstructed and equivalence-verified |
| [`004FADF0`](#004fadf0--furthest-room) | Keeper's room furthest from its Heart | Reconstructed and equivalence-verified |
| [`004FBD80`](#004fbd80--tile-position) | Centre of a tile | Reconstructed and equivalence-verified |
| [`004FBDB0`](#004fbdb0--level-threat) | Threat of a creature type at a level | Reconstructed and equivalence-verified |
| [`004FE9C0`](#004fe9c0--attack-front) | Attack front | Reconstructed and equivalence-verified |
| [`004FECE0`](#004fece0--attack-management) | Attack management | Reconstructed and equivalence-verified |
| [`004FEFC0`](#004fefc0--call-to-arms-removal-test) | Call to Arms removal test | Reconstructed and equivalence-verified |

The local strength `004FAC40`, which the planner uses to rank target rooms, is described in
[Defence and combat](defence.md#004fac40--local-strength). Offsets named `+0x...` without a class are offsets of the
computer player structure (`MyComputerPlayer` in Flame's map). Positions are 20.12 fixed point.

## Shared state and engine services

### The attack fields of the profile

The profile loader `004F8C60` (`setAiLevel`) copies a row of the table at `0066E050` (31 bytes per row; the Master
Keeper's row is the first) into the computer player; `004F8750` does the same from a level's own record.
**Verified statically.**

| Row byte | Field | Meaning | Master Keeper |
|---|---|---|---|
| `+0x00` | `+0x4D7` | Minimum army (read only by the readiness test `004FAB75`) | 15 |
| `+0x01` | `+0x4B2` bits 19–22 | Attack level (capped by `006F2976`) | 8 |
| `+0x06` | `+0x4D8` | Attack threat superiority, a percentage | 20 |
| dword `+0x0B` bit 0 | `+0x4B2` bit 23 | Attack only after all rooms are placed | 0 |
| dword `+0x0F` | `+0x4B2` bit 24 | Attack only after all spells are researched | 0 |
| `+0x13` | `+0x4B6` bits 5–6 | Target room of the first attack | 2 (weakest room) |
| `+0x14` | `+0x4B6` bits 3–4 | Start room of the first attack | 3 (own room nearest the target) |
| `+0x15` | `+0x4B6` bits 11–14 | Tunnels per player (the breach budget) | 2 |
| `+0x16` | `+0x4E2` | "Use creatures"; no reader that decides anything was found | 50 |
| dword `+0x17` | `+0x4B2` bit 25 | Attack only players that attacked the keeper | 0 |
| dword `+0x1B` | `+0x4B6` bit 30 | Never attack | 0 |

Other fields the attack functions read: `+0x4B6` bits 26–27 (the profile's use of the Call to Arms), `+0x4E9` (the
Call to Arms counter start), `+0x4EB`, `+0x4EC`, `+0x4ED` (the removal thresholds, Master Keeper 1, 5 and 10) and
`+0x4EE` (the wait before attacking again, in units of 4 ticks).

### Attack state of the computer player

| Field | Meaning | Status |
|---|---|---|
| `+0x9B` | One bit per attacked player (bit n names element n − 1 of the player array); set by the planner | Verified statically |
| `+0x9D` | One bit per player already attacked once; the first attack uses the profile's room choices, later attacks random rooms | Verified statically |
| `+0x9F + 0x41 × number` | The breach record of a player number: eight tunnel slots of 8 bytes (a non-zero word at +0 marks a recorded tunnel; the dword at +0 is a start cursor, the dword at +4 a target) and, at `+0x40` (so `+0xDF + 0x41 × number`), the byte "tunnels left" | Verified statically |
| `+0x4BA` bits 0–3 | The attacked player's number plus 1, set by a launch; read by the route dig | Verified statically |
| `+0x4E` | Three dwords: the Call to Arms position, also the planner's staging point | Verified statically |
| `+0x4EF` | The Call to Arms removal counter | Verified statically |
| `+0x4F3` | The wait before the next attack; set to `+0x4EE` × 4 | Verified statically |
| `+0x72`, `+0x76` | The route's target and start (cursor) tiles, two words each | Verified statically |
| `+4` | The task time counter | Verified statically |

### The breach budget and the attack route

- **Tunnels left.** Both profile loaders fill all 16 slots with the profile's tunnels per player (`004F8993`,
  `004F906F`). The only other writes are the decrements of the planner's two launches (`004FB5E6` ordinary,
  `004FBA5C` attacker mode). **Nothing refunds it.** **Verified statically.**
- **Stored tunnels.** The eight slots per player are written only by the route dig's store (`004FDFFC`, `004FE018`)
  and read and cleared by the planner's resumes (`004FB2E2`, `004FBD10`). A resume in the search mode sets the wait
  `+0x4F3` (`004FB2F7`) and clears it again when another slot of that player is still filled (`004FB31D`).
  **Verified statically.**
- **The attack nibble.** `+0x4BA` bits 0–3 are set by the launches (`004FB5FE`, `004FBA7B`) and cleared only by the
  initialisation (`004F85D1`), the resumes (`004FB228`, `004FBC6B`) and the store (`004FE01F`). A route that ends
  without a store leaves it set. Its readers at `00503B2F` and `005047FD` were not studied. **Verified statically.**
- **The launch rooms.** First attack: the target room by the jump table `004FBD54` on `+0x4B6` bits 5–6, the start
  room by `004FBD64` on bits 3–4 (see `004FAEF0`). Later attacks: a random room of the keeper, then a random room of
  the player (`004C63D0`). **Verified statically.**
- **The task timeout.** The tick resets the task to 0 when its time counter exceeds 1,680 ticks; the route dig does not
  reset the counter while it makes progress. **Verified statically** (Flame's C++ of the tick).
- **Observed at runtime** in AAO's match logs: a launched attack route that never came within a tile of the enemy's
  land ended by the task timeout; with a budget of two tunnels and no stored tunnel, the keeper then planned no further
  attack on that player, and without a reachable point by the player's Heart the attack management cast nothing.

### The player list and other engine data

| Item | Finding | Status |
|---|---|---|
| `CPlayer +0x10FD` | The player list: its +0 holds the tag of the first player, its `+0xA` an array of players of `0x1125` bytes each (`sizeof(CPlayer)`); the next player of the list is the tag at `CPlayer +0x3A` | Verified statically |
| `CPlayer +0x10FC`, `+0x19A` | A player's number and status; the planner passes over status 1 and 3 and numbers 1 and 2 (the hero and the neutral player) | Verified statically |
| `CThing +0x16` | A dword; things whose value is 2 are passed over by the strength sums and the removal test. Its meaning is not identified | Verified statically (meaning **Open**) |
| `CPlayer +0x138` | The tag of the keeper's Call to Arms object. Written only by the player's initialisation (`004B8703`) and by the recruit walk `004BDDA0` (`004BDE4C`); **never cleared**. Whether a call stands is bit `0x4` of `CPlayer +0x76` | Verified statically |
| `004C6010` (`sub_4C6010`) | The player's room nearest a point: skips room types 8, `0x11` and `0x16`, compares the squared distance unsigned from `0xFFFFFFFF`, takes the first of equals and answers 1 only when it wrote a room. A thiscall of the player with two stack arguments; Flame has no C++ declaration, so AAO calls it at its image address | Contract-verified engine function |
| `004C63D0` (`CPlayer::fun_4C63D0`) | A random room of the player | Contract-verified engine function |
| `004D0E60` (`CCreature_route2`) | Whether a creature can route to a point; the planner passes flags 0 or 1, the attack front 1 | Verified statically |
| `004D0E10` (`MyGlobNav_route2`) | A route query between two points in 1/256 of a tile; fills a `0x814`-byte record whose `+0x10` says whether a route was found and whose `+0x14`, `+0x18` hold its next point | Verified statically |

### The Call to Arms banner

- **Who sets and clears flag `0x80`.** Set only by the attack management (`004FED6D`) and the battle step
  (`0050327B`); cleared only by the removal test (`004FF1F9`). **Verified statically.**
- **Removing is slapping.** Action `0x3F` (handler `005136E0`) starts player operation 6 (`004C09F0` → `004C0FE0`) for
  an existing object; the operation table `004C06F0` marks all seven operations interruptible, so a running operation
  does not refuse it. Operation 6 checks that the object belongs to the player and calls the object's slap
  `0049C2A0`. The handler always answers 1. **Verified statically.**
- **The banner object.** Object type 10 ("Call To Arms"). States: 12 creation (`0049FBA0`: calls `004BDDA0`, which
  writes the tag, the position and bit `0x4` of `CPlayer +0x76`, and moves on to 13 only when the object's
  `+0xF1 & 6` is set, taken to be "landed"); 13 (`0049FC50`); 14 standing (`0049FCB0`: calls `004BDDA0` again at
  every interval, re-recruiting); 15 removed (`0049FD80`: the release `004BDFC0` and the object's destruction); 20 and
  19 replaced by a new call (`0049FDC0`, `0049FE40`). **Verified statically**; the meaning of `+0xF1` bits `0x6` is
  **Open**.
- **A slap that is ignored.** `0049C2A0` does nothing for type 10 in states 12, 15, 19 and 20 or when the banner was
  already slapped (`+0x14F`). A removal that reaches a banner still in its creation state is therefore lost, while the
  removal test has already cleared flag `0x80`. **Verified statically.** That this happened in a match where a banner
  stood and recruited to the end after an early removal is an **Inference** from AAO's match logs (they hold no banner
  state).
- **A new call replaces the old.** `004BDDA0`, given a new tag while bit `0x4` is set, puts the old banner into
  state 20 (`004BDE0C`). **Verified statically.**
- **Who answers.** The recruit walk `004BDDA0` takes every creature of the keeper that is not a worker, can route to the
  banner, is not in state `0xC1` or state group `0x16` or `0x1A`, and accepts state 190. It sets that state and bit
  `0x100000` of `CCreature +0x3E6`. There is no count, radius, level or health test. The release `004BDFC0` clears the
  bit only for a creature whose `+0x3CB` is 0, whose state is not `0xC1` and which accepts state 1. **Verified
  statically.**

## Functions

### 004FAEF0 — Attack planner

| | |
|---|---|
| Flame name | `fun_4FAEF0` (member of the computer player class) |
| Extent | `004FAEF0`–`004FBD50`, 3,681 bytes |
| Native signature | `int __thiscall fun_4FAEF0(MyComputerPlayer *this)` — from Flame's map; AAO's machine check: consistent (answers 1 when a route was handed to the route dig, else 0) |
| AAO C++ | `aao::recon::attackPlanning` ([source](../../src/native_ai_reconstruction.cpp)) |
| Called by | `00500C20` tick, in task phase 0 |
| Calls | AI: `004FAB10` readiness test, `004FA8D0` researcher room, `004FAC40` local strength, `004FADF0` furthest room, `004FBD80` tile position, `004FBDB0` level threat; engine: `004BAFA0` spell state, `004BF390` hostility, `004C5F50` Heart position, `004C6010` nearest room, `004C63D0` random room, `004C6460` `findRoomOfType`, `004D0E60` route test; world slot `0x114` (spell count); jump tables `004FBD54`, `004FBD64`; data `006E4154` (level table) |
| Profile fields read | `+0x4B6` bit 30, bits 5–6, bits 3–4, bits 26–27; `+0x4B2` bits 23, 24, 25 (read at `004FAF3F` and `004FAF89` only); `+0x4D8` (`004FAFBC`, zero-extended word); `+0x4EE` (`004FB2EE`). State: flags bits 5, 6, 7; `+8`; `+0x4F3`; `+0x9B`, `+0x9D`; the breach records |
| AAO configuration | `[reconstruction] attack_planning` (and `furthest_room`, `tile_position`, `level_threat`, `local_strength` for its helpers); `[attack] threat_superiority`, `wait_before_attacking_again`, `after_all_rooms`, `after_research`, `only_attackers`, `target_room`, `start_room`, `breach_points`; `[functions] offensive_planning` |
| Status | Reconstructed and equivalence-verified (145 of 149 blocks; the other four, `004FB075`, `004FB10A`, `004FB838`, `004FB8CC`, are null tests that cannot fail; mutation check passed) |
| Provenance | Origin: AAO research. Names and declarations: Flame's address map (DiaLight). Cross-reference: Netherhold record [ComputerPlayer_PlanAttack](https://github.com/franjom/netherhold/blob/b4a1049bc43d05e2d89db489e4c0b0a8c1bc478f/docs/research/functions/004FAEF0.md) (its confidence: HYPOTHESIS) |

**Purpose.** Chooses whom to attack and from where, and starts the attack route, or resumes a recorded tunnel.

**Algorithm.**

1. **Gates** (answer 0): `+0x4B6` bit 30 (never attack); the wait `+0x4F3` not 0; flag `0x80` (the keeper's Call to
   Arms stands).
2. **Readiness.** Call `004FAB10`. When it answers 0, or `+0x4B2` bit 23 is set while flag `0x20` ("all rooms built",
   a byte test) is clear, or `+0x4B2` bit 24 is set and a keeper spell awaits research (state 2 of `004BAFA0` for any
   number from 1 to the world's spell count), the planner answers 0; in the last case the researcher room `004FA8D0`
   runs before that when the keeper has a Library. Otherwise the percentage is `+0x4D8` and `+0x4B2` bit 25 chooses the mode:
   clear, the search; set, the attacker mode with the player of flag `0x40` and tag `+8` (both cleared when read), or
   no attack without one.
3. **Threats.** The keeper's threat is the sum over its creatures of their threat at their levels (the inline form of
   `004FBDB0`); a player's is compared after multiplying by the percentage and dividing by 100 (32-bit, signed). The
   keeper goes on only when its own threat is not below that.
4. **Search mode.** Walk the keeper's player list, passing over status 1 and 3, numbers 1 and 2 and players that
   `004BF390` does not call hostile.
   - A player whose tunnels left are 0 resumes its first recorded tunnel: the nibble `+0x4BA` is cleared, the task
     phases are set (below), `+0x72` and `+0x76` are taken from the slot, the slot is cleared, the wait `+0x4F3` is set
     to `+0x4EE` × 4 and cleared again when another slot is filled; the planner answers 1. Without a recorded tunnel the
     player is passed over.
   - Of the others whose threat the keeper's matches, take the one whose Heart is nearest the keeper's (squared 20.12
     distance; the first of equals).
5. **Rooms.** For the chosen player n, set bit n of `+0x9B`. On the first attack (bit n of `+0x9D` clear, set now) the
   target is, by `+0x4B6` bits 5–6: 0 the player's Heart, 1 a random room, 2 its room with the least local strength
   within 5 tiles of the room's centre (`004FAC40`, radius `0x5000`, no traps; start `0x7FFFFFFF`), 3 the room with
   the most (start 0). With a target, the start is, by bits 3–4: 0 the keeper's room furthest from its Heart
   (`004FADF0`), 1 a random room of the keeper, 2 the keeper's Heart, 3 the keeper's room nearest the target's first
   slab (`004C6010`; the answer is not used). On a later attack both rooms are random (`004C63D0`). Without a start or
   a target, answer 0.
6. **Hand-over.** The task time counter `+4` = 0; flags bit 1 cleared, task phase (bits 22–25) 7 and next task phase
   (bits 26–29) 4 (`& 0xD1FFFFFD | 0x11C00000`); `+0x72` the target room's centre, `+0x76` the start room's centre;
   tunnels left minus 1; the nibble = number + 1.
7. **Attacker mode.** The attacker resumes its first recorded tunnel when its tunnels are used up (answer 1, or 0
   without one; no wait set). Otherwise bit n of `+0x9B` is set, the same threat comparison is made, the attacker's
   room nearest the keeper's Heart (`004C6010`) is the target (`+0x72` its first slab) and the keeper's room nearest
   that slab the start (`+0x76` its centre); then the hand-over as above.
8. **Tail** (answer 1 on every path). Unless the profile uses the Call to Arms (`+0x4B6` bits 26–27), tunnels are left
   for the player or flag `0x80` is set: the staging point `+0x4E` becomes the keeper's Heart tile plus 2 tiles in x
   and y (the Heart asked twice: y from the first answer, x from the second). It is given to the route test `004D0E60`
   of the keeper's first creature without both definition flags `0x20` and `0x10` (flags 0 in the search mode, 1 in
   the attacker mode). When the creature cannot route there, the staging point stays. When it can, the start's centre
   and then every slab of the start room's chain are tried with flags 1 until one passes; `+0x4E` keeps the last point
   tried.

**Known defects of the original.**

- When no creature of the keeper passes the walker test (all carry both flags `0x20` and `0x10`), the head of the
  creature list tests the route anyway (`004FB6E1`, `004FBB5E`). Kept. Also recorded by Netherhold.
- In the attacker mode the answer of the second `004C6010` (the keeper's room nearest the target, `004FBA33`) is not
  tested: without such a room the start stays the attacker's own room and `+0x76` becomes its centre. Kept. Also
  recorded by Netherhold.
- The strongest-room choice starts from 0 with a strict "greater" (`004FB4D8`, `jle`), so a player whose rooms all have
  no strength around them gives no target; the bits of `+0x9B` and `+0x9D` stay set, so the next attack on that player
  uses random rooms. Kept. Recorded by Netherhold as the rule, not called a defect.

**AAO policy branches.** `[attack] count_combat_ready` replaces the readiness call by a count of combat-ready
creatures; `[attack] resume_first_tunnel` resumes a recorded tunnel before a new one is dug; `[operations.retreat]`
holds new offensives after a retreat. Under the native policy the readiness test and the researcher room are reached
with their native behaviour, and the reconstruction is equivalent to the machine code.

**Open questions.** The readers of the nibble at `00503B2F` and `005047FD`; whether any callee of the planner reads the
attack level or `+0x4D7` (only the readiness test is known to).

### 004FADF0 — Furthest room

| | |
|---|---|
| Flame name | `sub_4FADF0` |
| Extent | `004FADF0`–`004FAEE0`, 241 bytes |
| Native signature | `CTag * __thiscall sub_4FADF0(int this)` — from Flame's map; AAO's machine check: `this` is the computer player and the answer a room pointer. Flame has no C++ declaration; AAO calls it at its image address |
| AAO C++ | `aao::recon::furthestRoom` ([source](../../src/native_ai_reconstruction.cpp)) |
| Called by | `004FAEF0` |
| Calls | engine: `004C5F50` `getDungeonHeartPosition` (twice) |
| Profile fields read | none |
| AAO configuration | `[reconstruction] furthest_room` |
| Status | Reconstructed and equivalence-verified (7 of 7 blocks; mutation check passed) |
| Provenance | Origin: AAO research. Names and declarations: Flame's address map (DiaLight). Cross-reference: Netherhold record [ComputerPlayer_RoomFurthestFromHeart](https://github.com/franjom/netherhold/blob/b4a1049bc43d05e2d89db489e4c0b0a8c1bc478f/docs/research/functions/004FADF0.md) (its confidence: HYPOTHESIS) |

**Purpose.** The keeper's room furthest from its Dungeon Heart, the default start of a first attack in some profiles.

**Algorithm.**

1. Ask the Heart position twice; x is taken from the second answer and y from the first, both read after the second
   call.
2. Over every room of the keeper (any type, destroyed ones too), compute the squared 20.12 distance of the room's
   centre tile (`+0x27`, `+0x29`) from the Heart's tile centre.
3. Keep the largest, compared signed from 0 (`jle`), the first of equals. Answer null when no room lies at a positive
   distance.

**Known defects of the original.** None recorded.

**AAO policy branches.** None.

**Open questions.** None recorded.

### 004FBD80 — Tile position

| | |
|---|---|
| Flame name | `sub_4FBD80` |
| Extent | `004FBD80`–`004FBDA7`, 40 bytes |
| Native signature | `int __thiscall sub_4FBD80(int *this, int, int)` — from Flame's map; AAO's machine check: `this` is the output point (three dwords), the arguments the tile x and y. Flame has no C++ declaration |
| AAO C++ | `aao::recon::tilePosition` ([source](../../src/native_ai_reconstruction.cpp)) |
| Called by | `004FAEF0` |
| Calls | none |
| Profile fields read | none |
| AAO configuration | `[reconstruction] tile_position` |
| Status | Reconstructed and equivalence-verified (1 of 1 block; mutation check passed) |
| Provenance | Origin: AAO research. Names and declarations: Flame's address map (DiaLight). Cross-reference: Netherhold record [TileToFixedPoint](https://github.com/franjom/netherhold/blob/b4a1049bc43d05e2d89db489e4c0b0a8c1bc478f/docs/research/functions/004FBD80.md) (its confidence: STRONGLY INFERRED) |

**Purpose.** Writes the centre of a tile as a 20.12 point.

**Algorithm.** x = `(x << 12) + 0x800`, y = `(y << 12) + 0x800`, z = 0, in 32 bits without a bound.

**Known defects of the original.** None.

**AAO policy branches.** None.

**Open questions.** None.

### 004FBDB0 — Level threat

| | |
|---|---|
| Flame name | `sub_4FBDB0` |
| Extent | `004FBDB0`–`004FBDF8`, 73 bytes |
| Native signature | `int __thiscall sub_4FBDB0(int16_t *this, char level)` — from Flame's map; AAO's machine check: `this` is the creature definition; only the low byte of the level is read. Flame has no C++ declaration |
| AAO C++ | `aao::recon::levelThreat` ([source](../../src/native_ai_reconstruction.cpp)) |
| Called by | `004FAEF0` (several other functions compute the same value inline: `004FAC40`, `004FECE0`, `004FE0B0`, and the planner's own threat sums) |
| Calls | none; data `006E4154` (the level table) |
| Profile fields read | none |
| AAO configuration | `[reconstruction] level_threat` |
| Status | Reconstructed and equivalence-verified (3 of 3 blocks; mutation check passed) |
| Provenance | Origin: AAO research. Names and declarations: Flame's address map (DiaLight). Cross-reference: Netherhold record [CreatureDef_ThreatAtLevel](https://github.com/franjom/netherhold/blob/b4a1049bc43d05e2d89db489e4c0b0a8c1bc478f/docs/research/functions/004FBDB0.md) (its confidence: HYPOTHESIS) |

**Purpose.** The threat of a creature type at a given level.

**Algorithm.** At level 1, the definition's base threat (`+0x698`, zero-extended). At any other level, the level
table's signed word (`006E4154 +0x105 + 2 × level`) times the base threat, divided by 100 (signed, truncated).

**Known defects of the original.** None recorded.

**AAO policy branches.** None in the function.

**Open questions.** None recorded.

### 004FE9C0 — Attack front

| | |
|---|---|
| Flame name | `fun_4FE9C0` (member of the computer player class) |
| Extent | `004FE9C0`–`004FECDB`, 796 bytes |
| Native signature | `int __thiscall fun_4FE9C0(MyComputerPlayer *this)` — from Flame's map; AAO's machine check: consistent (answers 1 when a front was taken, else 0) |
| AAO C++ | `aao::recon::attackFront` ([source](../../src/native_ai_reconstruction.cpp)) |
| Called by | `004FECE0` only |
| Calls | engine: `004C6460` `findRoomOfType`, `004D0E60` route test, `004D0E10` route query, `005558D0` `randomInt` (two draws) |
| Profile fields read | `+0x4B6` bits 26–27. State: `+0x9B`, flags bit 7, `+0x4E` |
| AAO configuration | `[reconstruction] attack_front` (acts only with `attack_management`) |
| Status | Reconstructed and equivalence-verified (35 of 35 blocks; mutation check passed) |
| Provenance | Origin: AAO research. Names and declarations: Flame's address map (DiaLight). Cross-reference: Netherhold record [ComputerPlayer_FindAttackFront](https://github.com/franjom/netherhold/blob/b4a1049bc43d05e2d89db489e4c0b0a8c1bc478f/docs/research/functions/004FE9C0.md) (its confidence: HYPOTHESIS) |

**Purpose.** Finds the point where the keeper's army should gather against an attacked player: a corner two tiles off
that player's Heart that the keeper's creatures can reach, or moves an existing Call to Arms forward along the route.

**Algorithm.**

1. Without an attacked player (`+0x9B` = 0), answer 0.
2. For each set bit n of `+0x9B` (the word read again for each bit), take element n − 1 of the keeper's player list's
   array (`0x1125` bytes per player). A null element clears its bit.
3. A player without a Dungeon Heart (`004C6460`, type 5; the room pointer is tested, not the answer) is passed over.
4. Two `randomInt(2)` (source lines `0x10FE`, `0x10FF`) choose the corner: a draw of 1 is 2 tiles towards the top or
   the left of the Heart's centre tile, a draw of 0 2 tiles towards the bottom or the right. The point is that tile's
   centre.
5. The walker is the keeper's first creature that does not carry both definition flags `0x20` and `0x10`. When the
   walker cannot route to the point (`004D0E60`, flags 1), try the next player.
6. When it can:
   - with a Call to Arms use bit of `+0x4B6` (bits 26–27), the point becomes `+0x4E` (z 0) and the answer is 1;
   - without flag `0x80`, the answer is 1 and `+0x4E` is not written;
   - otherwise count the keeper's fighters (non-workers) and those within 10 tiles of the Call to Arms (squared 20.12
     distance below `0x64000`, unsigned), and ask the route query `004D0E10` from the Call to Arms to the point (mode
     `0x2000`). With a route, and 5/4 of the nearby fighters (integer) at least the number of fighters, the route's next
     point (`+0x14`, `+0x18` of the record, shifted left by 4 into 20.12) becomes the Call to Arms position and the
     answer is 1; else try the next player.
7. Answer 0 when no player was taken.

**Known defects of the original.**

- When no creature passes the walker test, the head of the creature list walks the route anyway (`004FEB1C`). Kept.
  Also recorded by Netherhold.

**AAO policy branches.** None in the function. AAO's army operation may later replace the cast point it produced
(`[attack.army]`), outside the function.

**Open questions.** None recorded.

### 004FECE0 — Attack management

| | |
|---|---|
| Flame name | `fun_4FECE0` (member of the computer player class) |
| Extent | `004FECE0`–`004FEFB1`, 722 bytes |
| Native signature | `char __thiscall fun_4FECE0(MyComputerPlayer *this, char actionsLeft)` — from Flame's map; AAO's machine check: consistent (answers the low byte of the budget the tick pushes, unchanged or one less) |
| AAO C++ | `aao::recon::attackManagement`, tick wrapper `aao::manageAttack` ([source](../../src/native_ai_reconstruction.cpp)) |
| Called by | `00500C20` tick, while `+0x9B` holds an attacked player |
| Calls | AI: `004FE9C0` attack front, `004FEFC0` removal test; engine: `004BAFA0` spell state, `004BBD30` cast at a position; world slots `0x1FC` (bounds) and `0x208` (navigation bit) |
| Profile fields read | `+0x4B6` bits 26–27, `+0x4E9`. State: flags, `+0x4F3`, `+0x4E`, the event task fields |
| AAO configuration | `[reconstruction] attack_management`; `[defence] remove_call_to_arms_after` (`+0x4E9`, read at `004FED70`) |
| Status | Reconstructed and equivalence-verified (33 of 33 blocks; mutation check passed) |
| Provenance | Origin: AAO research. Names and declarations: Flame's address map (DiaLight). Cross-reference: Netherhold record [ComputerPlayer_ManageAttack](https://github.com/franjom/netherhold/blob/b4a1049bc43d05e2d89db489e4c0b0a8c1bc478f/docs/research/functions/004FECE0.md) (its confidence: HYPOTHESIS) |

**Purpose.** Leads the native offence: casts the Call to Arms at the attack front. It selects no creature; the
banner is its only mover.

**Algorithm.**

1. With flag `0x80` and a use bit of `+0x4B6` (bits 26–27): run the removal test `004FEFC0` (its answer is not
   used) and answer the budget unchanged.
2. While the wait `+0x4F3` is not 0, or when the attack front `004FE9C0` answers 0, answer the budget unchanged.
3. Ask the state of keeper spell 3 (the Call to Arms); from here on one action is spent on every path.
4. With state 3, cast it at `+0x4E` (`004BBD30`, the spell argument being the state just compared). Without a cast,
   answer the budget minus 1.
5. After a cast: read the use bits again; the counter `+0x4EF` takes `+0x4E9` (zero-extended word); set flag `0x80`.
6. When the use bits are exactly `0x4000000` and the keeper has fewer than three event tasks, search the keeper's tile
   nearest the Call to Arms tile in a square of 5 tiles each way (in bounds, slot `0x208` answering 0, owned by
   the keeper; start limit `0x19000`) by the defective distance below. When found, add a "respond to attack" event task
   (kind 1) in slot (count + current) modulo 3, with half the threat of all the keeper's creatures (workers included)
   at their levels, and that tile (see [the event tasks](defence.md#the-respond-to-attack-event-tasks)).
7. Answer the budget minus 1.

**Known defects of the original.**

- The distance of a tile (x, y) from the Call to Arms tile (cx, cy) is y × cy × (cy − y) + (cx − x)²
  (`004FEE07`–`004FEE1A`), not the squared distance; the 32-bit product wraps and is compared signed, so every row
  beyond the Call to Arms row wins over the rows before it, the farthest first. Kept. Netherhold records the
  expression but does not call it a defect.
- A site on row 0 or column 0 is taken for "no site" (`004FEF5B`, `004FEF63`): no task is added although the action is
  spent. Kept. Also recorded by Netherhold.

**AAO policy branches.** AAO's army operation may supply the cast point (`[attack.army]`) while the front still
decides whether an attack can start. Under the native policy the reconstruction is equivalent to the machine code.

**Open questions.** None recorded.

### 004FEFC0 — Call to Arms removal test

| | |
|---|---|
| Flame name | `fun_4FEFC0` (member of the computer player class) |
| Extent | `004FEFC0`–`004FF252`, 659 bytes |
| Native signature | `int __thiscall fun_4FEFC0(MyComputerPlayer *this)` — from Flame's map; AAO's machine check: consistent (answers `eax`: the action handler's answer after a removal, else the byte `+0x4ED` it compared last; both callers discard it) |
| AAO C++ | `aao::recon::callToArmsRemoval`, tick wrapper `aao::testCallToArmsRemoval` ([source](../../src/native_ai_reconstruction.cpp)) |
| Called by | `00500C20` tick (while flag `0x80` is set), `004FECE0` |
| Calls | engine: `004BF390` hostility, `004C6460` `findRoomOfType`, `0050E5C0` `callActionHandler` |
| Profile fields read | `+0x4EB` (hostile things needed), `+0x4EC` (range in tiles), `+0x4ED` (own fighters needed), `+0x4EE` (wait). State: `+0x4EF`, `+0x4E`, flags |
| AAO configuration | `[reconstruction] call_to_arms_removal`; `[defence] remove_call_to_arms_enemy`, `remove_call_to_arms_range`, `remove_call_to_arms_own`, `call_to_arms_removal_confirm_ticks`; `[attack] wait_before_attacking_again` |
| Status | Reconstructed and equivalence-verified (28 of 28 blocks; mutation check passed) |
| Provenance | Origin: AAO research. Names and declarations: Flame's address map (DiaLight). Cross-reference: Netherhold record [ComputerPlayer_TestCallToArmsRemoval](https://github.com/franjom/netherhold/blob/b4a1049bc43d05e2d89db489e4c0b0a8c1bc478f/docs/research/functions/004FEFC0.md) (its confidence: HYPOTHESIS) |

**Purpose.** Removes the keeper's Call to Arms when it has served its time or no longer has a fight to support.

**Algorithm.**

1. Remove when the counter `+0x4EF` is 0.
2. Otherwise count the hostile things near the Call to Arms: for every player of the keeper's player list that
   `004BF390` calls hostile, each creature whose dword `CThing +0x16` is not 2 and, when it has one, its Dungeon Heart's
   centre, whose squared 20.12 distance from the Call to Arms tile's centre is below (`+0x4EC`)² << 12 (compared
   signed). Remove when the count is below `+0x4EB`.
3. Otherwise count the keeper's creatures that are no workers and whose `+0x16` is not 2, wherever they are. Remove
   when the count is below `+0x4ED`; else answer that byte.
4. **The removal**: clear flag `0x80` first; hand action `0x3F` with the Call to Arms tag (`CPlayer +0x138`,
   zero-extended) as its data to the action handler; set the wait `+0x4F3` to `+0x4EE` × 4. The outcome is not
   checked.

The function has a C++ exception frame (`0064D108`) for the action object on its stack; AAO's reconstruction does not
reproduce the compiler's bookkeeping.

**Known defects of the original.** No defect of the function itself was identified. Because the removal clears flag
`0x80` before the slap, a slap that the banner ignores (in its creation state) leaves a standing banner with the flag
clear (see [the banner](#the-call-to-arms-banner)); AAO's reconstruction keeps this.

**AAO policy branches.** `[defence] call_to_arms_removal_confirm_ticks`: when a removal cleared flag `0x80` but the
call still stands and its banner was not taken, the flag is set back so that the native removal judges the call again,
for at most that many ticks. Under the native policy the reconstruction is equivalent to the machine code.

**Open questions.** How long a fresh banner stays in its creation state; that the Skirmish action path never defers
action `0x3F` (the static path is synchronous).

## Sources

- Flame's address map (names and declarations, DiaLight):
  [`mapping/DKII_EXE_v170.sgmap`](https://github.com/DiaLight/Flame/blob/f6e2a3d385bf2e6e95dc70cab88aa387bb7659d9/mapping/DKII_EXE_v170.sgmap).
- Flame's C++ of the keeper tick (upstream version):
  [`src/dk2/MyComputerPlayer.cpp`](https://github.com/DiaLight/Flame/blob/f6e2a3d385bf2e6e95dc70cab88aa387bb7659d9/src/dk2/MyComputerPlayer.cpp).
- Netherhold's keeper AI overview, an independent reading of the same executable:
  [`docs/KEEPER_AI.md`](https://github.com/franjom/netherhold/blob/b4a1049bc43d05e2d89db489e4c0b0a8c1bc478f/docs/KEEPER_AI.md),
  and the function records linked in each entry. AAO's statements stand on AAO's own verification. Netherhold's
  reading of the route dig's line walker (how its wall walk ends) is described there and was not re-verified by AAO.
- AAO's reconstruction: [`src/native_ai_reconstruction.cpp`](../../src/native_ai_reconstruction.cpp),
  [`src/native_ai_reconstruction.h`](../../src/native_ai_reconstruction.h),
  [`src/native_ai_model.h`](../../src/native_ai_model.h); configuration entries:
  [`config/AAO_Behavior_Normal.toml`](../../config/AAO_Behavior_Normal.toml), [`src/behavior_config.h`](../../src/behavior_config.h).
- AAO's equivalence test: [`tests/native_ai_equivalence.cpp`](../../tests/native_ai_equivalence.cpp),
  [`tests/native_ai_equivalence_model.inc`](../../tests/native_ai_equivalence_model.inc); method:
  [Verification method](verification-method.md).
- Related chapters: [Defence and combat](defence.md), [Creature management](creatures.md),
  [Gold economy and dig routes](economy-and-routes.md), [Engine interfaces](engine-interfaces.md),
  [Engine mechanics: combat, spells, players, matches, heroes and cheats](engine-mechanics-play.md).

---

Part of the [Dungeon Keeper II — Native Engine Reference](README.md) by GeroyAnekdotov, Advanced AI Overhaul. Text
licensed under [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/); see [Licence](README.md#licence) for what it covers.

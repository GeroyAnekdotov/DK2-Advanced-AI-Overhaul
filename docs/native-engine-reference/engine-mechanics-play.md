# Engine mechanics: combat, spells, players, matches, heroes and cheats

This chapter collects the engine mechanics of Dungeon Keeper II that AAO's research established outside the computer
player's own decision functions: how combat is classified and gated, how the Call to Arms banner lives and dies, how
keeper spells are checked and cast, how torture and custody work, how doors and traps attack, how players, slots,
alliances, the random state and an inactive window behave, what a statistics display can read of a keeper and how it
can draw over the frame, how Hero Gates and their invasions are scripted, and what
the eight original cheat codes do. It is organised by theme. Each finding states what the engine does, the addresses or
data involved, its evidence status and its provenance.

All addresses are virtual addresses in `DKII-DX.exe` of Dungeon Keeper II 1.7, English GOG edition (see the
[README](README.md) for the exact binary). Evidence labels follow [the verification method](verification-method.md):
**Verified statically** (read by AAO in the machine code or in the game's data files), **Observed at runtime** (seen in
AAO's game logs or test runs), **Inference** (AAO's reasoned conclusion, not directly verified), **Open** (unknown or
unresolved) and **Third-party reading** (described by another project, not re-verified by AAO; given as a link only).
Unless a finding says otherwise, its origin is AAO's research; names such as `CPlayer::isAlly` or
`MyComputerPlayer::tick` come from Flame's address map and sources by DiaLight
([map](https://github.com/DiaLight/Flame/blob/f6e2a3d385bf2e6e95dc70cab88aa387bb7659d9/mapping/DKII_EXE_v170.sgmap)).
Field offsets of the computer player structure are written `MyComputerPlayer +0x…` (Flame's name for it); offsets of
the player structure are written `CPlayer +0x…`.

Functions of the computer player that this chapter only summarises have full entries in the other chapters: the
battle step `00503060` and the attack response `004FE0B0` in [defence.md](defence.md); the readiness test `004FAB10`,
the attack planner `004FAEF0`, the assault step `004FECE0` and the Call to Arms removal `004FEFC0` in
[offence.md](offence.md); the route walk `004FDC50` in [economy-and-routes.md](economy-and-routes.md); room data and
special map rooms in [engine-mechanics-world.md](engine-mechanics-world.md).

## Contents

| Section | Main addresses |
|---|---|
| [1. Combat](#1-combat) | fight flag (`MyComputerPlayer +0`, bit 3), `00503060`, `00504F00`, `004512F0`, `0045E8F0`, `004FE0B0`, `004FDC50`, `00502230`, `004FAB10`, `004FAEF0`, `004FECE0`, `00500520` |
| [2. Call to Arms](#2-call-to-arms) | banner object type 10, `004BDDA0`, `004BDFC0`, `004FEFC0`, `005136E0`, `0049C2A0` |
| [3. Spells, torture and custody](#3-spells-torture-and-custody) | `004BAFA0`, `0050DD60`, `004BBA40`, `004BBF90`, `004BBD30`, `004BE390`, `00517800`, `0047B590`, `004B2CE0`, `004E8210`, `00454110` |
| [4. Doors and traps](#4-doors-and-traps) | `004A5070`, door arm `004A6186`–`004A6469`, `004AA440`, `004A9617`, `004B32A0`, `004AE120` |
| [5. Players and matches](#5-players-and-matches) | `004B8640`, `0050C800`, `004BB800`, `004B9EC0`, `004F85F0`, `004BE630`, `004BF3D0`, `004BF390`, `0051DC90`, `005558D0`, `0059D760`, `005090C0`, `004D9A60`, `004BE070`, `0050F830`, `005B5BE0` |
| [6. Hero Gates, hero parties and gate collapse](#6-hero-gates-hero-parties-and-gate-collapse) | `004B0D70`, `004B07E0`, `00519980` |
| [7. Special map rooms a keeper owns](#7-special-map-rooms-a-keeper-owns) | room types 18–24, 26 |
| [8. The original cheat codes](#8-the-original-cheat-codes) | `0040A600`, `0040A680`, `0040A760`, table `0068F550` |
| [9. Temple sacrifices](#9-temple-sacrifices) | `00472930`, `004F1600`, `004F1660`, `004F1780`, `005133A0`, `0049F600`, `00454110`, recipes `CWorld +0x2E70` |
| [Appendix: game data tables](#appendix-game-data-tables) | creature type ids, keeper spell ids and costs, thing types, special objects |

---

## 1. Combat

### 1.1 The keeper's fight flag

- **Storage.** Bit 3 (`0x8`) of the flags dword at `MyComputerPlayer +0` (Flame's `MCPF_FightGoingOn`).
- **Writers.** Set at `004FA520` and `004FA3E3` (both in the message handler `004FA400`), at `004F9FE8`, and at
  `005030AA` inside the battle step `00503060`. Cleared at exactly one place: `00503070`, the start of the battle step.
- **Its one reader.** The computer player's tick `00500C20`, at `00500E8E`–`00500E95`: with the flag set the tick calls
  the battle step `00503060`; with it clear it runs the Imp creation (`00500EB0`–`00500FA8`). No other function of the
  computer player tests the bit: room planning, digging, the gold search, the attack planner `004FAEF0` and the
  assault step `004FECE0` do not read it.
- **Consequence.** While the flag stands, the tick never reaches its Imp creation: a keeper in a long fight creates no
  Imps through this path.

Status: Verified statically. The tick `00500C20` is a Flame reconstruction (DiaLight); the read at `00500E8E` is in the
original machine code.

### 1.2 Combat Pit sparring and the fight states

- **Sparring sets the fight flag.** The Combat Pit posts the keeper's fight message (message 6) for a sparring pair
  (`0045EBFA`), exactly as a real fight does. The message handler sets the fight flag for every message 6. The battle
  step clears the flag, walks the keeper's creatures and sets it again (`005030AA`) for every creature in state group
  `0x16`: the fight states 199 to 203 (`0047F0EB`). It does not test the Combat Pit fighter flag (`0x8000` of
  `+0x3E6`). With a Combat Pit in use the keeper's fight flag therefore stands almost without interruption.
  Status: Verified statically. Observed at runtime: in one of AAO's match logs on U Turn, from the first sparring on,
  the flag of the observed keeper was set at nearly every sample.
- **The battle list.** `00504F00`, which sets a creature's battle flag (`+0x37A`), takes a creature in state group
  `0x16` only when its state flag `0x8000` is clear (`00504F6B`): no Combat Pit fighter joins a battle record, whoever
  it fights. Status: Verified statically.
- **What tells sparring from a battle.** Not the state (199 and 200 occur in both) and not the battle flag alone. The
  attack target (`+0x3F9`, 12 bits of a thing tag, read through `0048F390`) does: a sparring fighter holds its partner's
  tag, a creature of the same keeper. The Pit prefers a hostile creature standing on its floor as the opponent
  (`004D81F0`); such a fighter's target belongs to another player. Status: Verified statically.
- **Floor and rim.** Only the tiles whose eight neighbours belong to the same Pit are fighting floor (`00454110`): a
  5 × 5 Pit has a floor of 3 × 3. A creature dropped on the floor becomes a fighter (`00457A70`: state flag `0x8000`,
  state `0x8B`), one dropped on the rim a spectator (`0x8E`). Status: Verified statically.
- **The floor is enclosed.** The floor tiles carry navigation bit 4 (`004EFEE6`), the rim's do not. The step test
  `004C8BD0` refuses a step across that border unless the walk has the permission `006EC9D8` (`004C8CE0`). A worker's walk
  to an unconscious creature and home with it does not ask for it; the walk that takes a captive into a Prison does. An Imp
  dropped on the floor therefore stays there. Status: Verified statically; that such Imps stay was also seen in match
  records.
- **Knocked out on the floor.** Some 10 ticks after the fall the knocked-out state (`004599D0`) lets the creature sink,
  chooses a random tile of the Pit outside the floor (`004E8430`) and raises it there (`00459A7A`), where Imps can fetch
  it. Status: Verified statically.
- **How a fighter gets its opponent.** `00457B40` asks `004D8100`: among the conscious fighters on the floor below
  level 8 (stock value at `006F2976`) it takes an enemy first, otherwise any other, always the nearest by straight
  distance. There is no radius, no line-of-sight test, no test of melee or ranged and none whether that fighter already
  spars. `0048F390` then orders both against each other, so a newcomer takes the nearest fighter away from its partner.
  Status: Verified statically.
- **Spells in the Pit.** A shot cast in the Pit belongs to the good player (`004989F7`), so it can hit every fighter of
  the keeper but its caster; Grenade and Hail Storm reach 2 tiles, Gas Cloud and Gas Missile 1, the others only their
  target. Damage is 25/128 (19.5 %) of the normal. Status: Verified statically.
- **Hand routines leave fighting and sparring creatures alone.** The routines that move creatures by hand skip a
  creature in state group `0x16`, sparring included: the Call to Arms recruit walk (`004BDEB8`), the attack response
  (`004FE4CF`), the training moves (`004FF790`, `004FF946`) and the wounded retreat (`004FF371`, `004FF431`). The
  wounded retreat's Combat Pit release is the one exception written for sparring fighters. Status: Verified
  statically.
- **Effects of a standing flag.** (1) No Imp creation (1.1). (2) The battle step may cast its defensive Call to Arms at
  the fight's position (see 1.3); for a sparring pair that position is the keeper's own Combat Pit. A cast sets the
  keeper's flag `0x80` (Call to Arms in use), which stops the attack planner (`004FAF24`) and, after the removal, the
  cooldown `+0x4F3` stops the planner (`004FAF16`) and the assault step (`004FED16`). Status: the chain is Verified
  statically; that the battle step's strength comparison actually reaches its threshold for a sparring pair is
  **Inference**, not seen in play.
- **Open.** What `+0x502` (the thing tag whose owner the battle step measures) holds for a sparring creature; the share
  of a match during which an original computer keeper's flag stands while it has a Combat Pit.

### 1.3 The battle step `00503060`: summary

The function has a full entry in [defence.md](defence.md); its equivalence-verified reading (every block executed)
settles these engine-level facts:

1. **Per fighting creature.** It clears the fight flag, walks the keeper's creature list (`CPlayer +6`, next `+0x10`)
   and passes over every creature whose state group (`00478050`) is not `0x16`. For one that is, it sets the flag.
2. **Defensive Call to Arms.** Only while the keeper's flag `0x80` is clear, the cooldown `+0x4F3` is 0 and the tag at
   `+0x502` names a thing with an owner (`+0x2A`, checked through the byte table `006ED540`). The tests, in order: the
   strength `004FAC40` of **the owner of the fighter's target** compared signed with the profile word `+0x4DC`
   (`00503124`); the tile under the fighter not lava (terrain flag `0x100` of `+0x17B`); then the fighter's position is
   written to `MyComputerPlayer +0x4E` (`00503142`); the keeper's mana above the cost of spell 3; the game tick a
   multiple of 40; spell 3 in state 3 (`004BAFA0`); a route (`00452970`) from two tiles beside the keeper's Heart to that
   position; the cast `004BBD30(3, …)`. A cast sets flag `0x80` (`0050327B`), loads `+0x4EF` from `+0x4E9` and ends the
   step with one action spent. Because `+0x4E` is written before the later tests, it changes at any fight that passes
   the first two tests, cast or not; it is the point the assault step and the Call to Arms removal measure from.
3. **Keeper spells.** Otherwise the first fighter whose draw of 4 reaches `+0x4B6` bits 0–2 tries one keeper spell and
   ends the step, cast or not; creatures after it are not examined in that call. A draw of 4 below `+0x4B2` bits 26–28
   chooses healing: among usable healing spells (data flag 8, not `0x10`, state 3, no wait) each becomes the choice
   before its own draw, so the last one is cast when no draw is accepted; an attacking spell (flag 4) is chosen only by
   an accepted draw, with a draw range that grows with the mana cost (cost / 2499 plus 1 or 2) and must reach 4 minus
   `+0x4B6` bits 23–25. Targets: for healing, a creature of the keeper within 5 tiles of the fighter, below half its full
   health, without state flag `0x200000` (unconscious); for attack, a creature of the target's owner within 5 tiles. In
   both walks every fitting creature replaces the choice and a draw of 100 above 75 ends the walk, so the last fitting
   creature of the list is the likeliest target.
4. **Actions.** A thing-target cast (`004BBF90`, world slot `0x250`) costs an action whatever it answers; a position
   cast (`004BBD30`) only when it answers non-zero.
5. **Independence from the cooldown.** The fight-flag upkeep and the keeper spells do not depend on `+0x4F3`; only the
   defensive Call to Arms does.

**Known defect of the original (strength radius).** The strength argument is `0xC000` (12 tiles, `005030EF`).
`004FAC40` squares it in 32 bits (`004FAC57`: `0x90000000`), shifts the product right by 12 as a signed number
(`004FAC62`: `0xFFF90000`) and compares unsigned (`004FACCD`), so the reach is the whole map: every creature of that
player counts, wherever it stands. Traps are not counted (argument 0). Other callers of `004FAC40` (5, 4 and 10 tiles)
do not wrap. There is also no test that the owner of the fighter's target is another player: a target that belongs to
the keeper itself makes the keeper's own creatures the measured strength.

Status: Reconstructed and equivalence-verified (every block of the function executed). Names: Flame's map
(`def_503060`). Cross-reference:
[Netherhold record 00503060](https://github.com/franjom/netherhold/blob/b4a1049bc43d05e2d89db489e4c0b0a8c1bc478f/docs/research/functions/00503060.md).

### 1.4 The combat gates of the computer player

- **No Imps during a fight** (1.1).
- **The attack planner `004FAEF0`** refuses while the never-attack flag is set, while the cooldown `+0x4F3` runs or
  while a Call to Arms is in use (flag `0x80`). It skips the players with logical numbers 1 and 2 (the heroes and the
  neutral player) and every player that is not hostile (`004BF390`). Hero-held positions are therefore never attacked on
  the planner's initiative. Status: Verified statically.
- **The assault step `004FECE0`** returns while the cooldown runs (`004FED16`). Status: Verified statically.

### 1.5 Ranged reach, sight distance and line of sight

**A creature's ranged attacks.** The creature definition (Flame `MyCreatureDataObj`) holds up to three spell slots at
`+0x5E1 + 19 × i` (count `+0x789`): byte 0 the creature spell, byte 1 the level from which it is available. A slot is
usable while its level is at most the creature's level (`CCreature +0x403`; `0045CC79`). The creature spell
definitions are the world array `+0x1614` (stride `0x46`, id `+0x43`, getter `0050DFA0`): flags `+0x27`, range `+0x31`
in 1/4096 tile, shot `+0x44`. The engine compares whole tiles, strictly: `(range >> 12) × range` against
`(dx² >> 12) + (dy² >> 12)` (`0045CCF4`–`0045CD09`, `0045E8F0`). Range is not scaled by level.
Status: Verified statically. (The names "attack" for flag bit 0 and "status" for bit 3 are Netherhold's.)

**Reaches in the 1.7 data** (the `.kwd` files as the loader copies them):

| Creature | Reach (tiles) |
|---|---|
| Elven Archer | 5 at every level (Arrow; Guided Bolt from level 4); the level-8 Grenade 4 |
| Wizard | 5 (Fireball); Firebomb 4 |
| Dark Elf | 5 |
| Warlock | 4 (Fireball) |
| Troll | none |

The largest attacking range in the stock data is 5 tiles. Status: Verified statically (data).

**`.kwd` layouts used** (record sizes match the item counts exactly): every file has a 56-byte header and the item
count as a uint32 at byte 20. `Creatures.kwd` 5,449-byte records: spell slots at 3,524 (24 bytes each; creature spell
id at +22, level available at +23), movement flags at 3,836 (`CAN_WALK_ON_WATER` 0x10, `CAN_WALK_ON_LAVA` 0x20,
`CAN_FLY` 0x2000), creature id at 3,915. `CreatureSpells.kwd` 266-byte records: range at 208 (fixed point / 4096 =
tiles), flags at 212 (`IS_ATTACKING` 0x1), spell id at 230, shot type at 231. `Shots.kwd` 239-byte records: speed at
148, flags at 168 (`DIE_WHEN_HIT_SOLID` 0x1, `THROWN_PROJECTILE` 0x10), shot id at 190. Status: Verified statically
(data). Format reference: OpenKeeper (layouts of the KWD files, no code taken).

**Sight and hearing distance.** The creature data dword `+0x77B` (`DistanceCanSee`) is loaded at `004925A8` as
(record dword + `0x800`) >> 12; the game data gives 4.00 tiles for all 46 creature types. `DistanceCanHear` (`+0x77F`)
is also 4 tiles for every stock creature. Status: Verified statically (data). How a target is acquired from these
distances (seen or heard, then shot while within reach and in line) is a
[third-party reading](https://github.com/franjom/netherhold/blob/b4a1049bc43d05e2d89db489e4c0b0a8c1bc478f/docs/research/combat-acquisition.md),
consistent with AAO's reach test.

**Line of sight `004512F0`.** A tile walk from the shooter's real position to the target's (the map, `CMap`, at
`world + 0x9DA`). The start tile is never tested; every entered tile is, the target's tile included. Where the line
passes exactly through a corner, either side tile blocking blocks the line (`004514A7`, `004514CC`, `004514FC`); only
with both side tiles clear is the diagonal tile tested. Status: Verified statically.

**A tile in a line, `004511A0`.** It reads the navigation byte (`CMap +0x18`, row-major). Bit `0x08` always blocks.
`0044FC40` writes that byte from the terrain: solid → 8, water → 1, lava → 3. Solid terrain in the data is rock,
impenetrable rock, gold, gems, reinforced wall and the map edge. **Water and lava never block a line.** A closed,
completed door (the byte's high nibble) blocks the line when the walk's first flag argument is 0, unless the door is a
barricade (door data `+0x8B` bit `0x40`); with the flag set to 1 only solid terrain blocks. So a shut door is opaque to
a creature's sight, a trap's sight and the spread of fear, but not to its own shot arm (4.2). Status: Verified
statically; the writer of the door nibble (`004A66F0`) is a third-party reading.

**A creature's shot needs the line.** `0045E8F0` fires only within the squared reach **and** with
`004512F0(…, f1 = 1 when a door stands on the target's tile, f2 = 1)` open. Every creature ranged attack needs a clear
line; there is no native class of "thrown or instant" shots that terrain does not stop. Status: Verified statically.
(An earlier AAO assumption to the contrary is withdrawn by this reading.)

**`MyFight::rangeAttackers`.** A creature's fight state lists the creatures attacking it from range (Flame structure).
Open: whether the list holds only current attackers.

### 1.6 Native walk geometry

The route walk `004FDC50` and its line walker `00502230` take an x step when `|dy| < |dx|`, otherwise a y step. From
a start that shares no row or column with its target the walk digs a straight leg of `||dx| − |dy||` tiles and then a
staircase of `2 × min(|dx|, |dy|)` single-tile turns; a start aligned with its target gives a straight corridor.
Status: Verified statically. The line walker answers 0 when the straight line reaches the target (`0050225E`) or when a
wall walk moves back onto its start (`00502710`); the side of a wall walk is chosen by `005027D0` from two trial walks
of 25 segments each, the side that came nearer to the target winning — a
[third-party reading](https://github.com/franjom/netherhold/blob/b4a1049bc43d05e2d89db489e4c0b0a8c1bc478f/docs/research/functions/00502230.md)
consistent with AAO's reconstruction notes. The walk's bridge building is described in
[economy-and-routes.md](economy-and-routes.md).

### 1.7 Defensive reactions: the attack response `004FE0B0`

The computer player's response to an attack event; full entry in [defence.md](defence.md). Engine-level facts:

- It runs in the computer player's tick before the assault step, the development reviews and the task phases, and
  **always returns 0**, so it consumes the rest of the tick's action budget.
- Events (`MyRespondToAttack`: threat level, x, y) sit in a ring of three slots; the threat of slot *n* is the signed
  word `+0x5A + 8 × n`.
- **Threat zero or positive.** The first creature of the keeper's list that passes the pick gates is lifted and dropped
  beside the keeper's free tile nearest the event (at the tile centre plus 256 fixed-point units,
  `(x << 12) + 0x900`). Each drop subtracts the creature's native defence level from the event threat; the event ends
  when the threat is covered or no creature is left. **The test of the event's tile is inverted** (`004FE5AA`): the
  machine code goes on only when that tile is **not** the keeper's, so the original computer player never drops a
  fighter on its own ground.
- **Pick gates.** Not a worker, creature flag `0x4000` clear, not in a blocking state (`004888C0`), `0045A6D0(0)` true,
  health above half the maximum, state entry class not 7 or 3, state group not `0x16` (fighting, Combat Pit sparring
  included: `004FE4CF`), not in the hand, state not 76, `0048F350` false. Room occupancy is not a gate: a creature
  training in the Training Room can be taken.
- **Threat negative (a recall).** Written by the threat readers `004F9B90` and `004FA000` when `+0x4B2` bit 30 is set
  (the Master Keeper's value): the keeper's creatures within 5 tiles of the event (`0x19000` in 20.12 fixed point,
  `004FE166`) are lifted to the Heart.
- **Flame's C++ of this routine** differed from the machine code in its recall radius, which was 0; AAO's
  reconstruction follows the machine code.

Status: Reconstructed by AAO from the machine code (the function entry gives its verification). Names: Flame
(`MyComputerPlayer::tickRespondToAttack`, with `moveCreaturesToThreat` and `moveCreaturesBack`). Cross-reference:
[Netherhold record 004FE0B0](https://github.com/franjom/netherhold/blob/b4a1049bc43d05e2d89db489e4c0b0a8c1bc478f/docs/research/functions/004FE0B0.md).

Observed at runtime (AAO's match logs of an earlier AAO line, which ran Flame's C++ version of this routine): creatures
were moved from the Combat Pit and the Training Room onto the tile of a hero's attack within 24 ticks, without a Call to
Arms, and lost there; the drop offset `0x900` identified the routine.

### 1.8 The native offence: readiness, planner, assault

The functions have full entries in [offence.md](offence.md). Engine-level facts that the rest of this chapter relies on:

- **Readiness test `004FAB10`.** Counts the keeper's non-workers. With `count <= ` the profile's minimum creatures
  (`+0x4D7`, read at `004FAB75`, its only reader) it returns 0 at once. Otherwise it counts those below the profile's
  skill level (`+0x4B2` bits 19–22); when `below <= skill` and `below < count` it raises each of them one level through
  `0048B120`. It returns 1 only when no non-worker is below the skill level. No random number is drawn. It has two
  callers: the tick (after a 50 % roll; answer 0 leads into the training assignment `004FF5C0`) and the attack planner,
  once after its entry gates. Status: Verified statically.
- **Attack planner `004FAEF0`.** Task phase 0 only. Entry gates (1.4), then `004FAB10`, then the profile gates
  "all rooms placed" (`+0x4B2` bit 23) and "all spells researched" (bit 24), then a deliberate target (a keeper with a
  stored breach, otherwise the nearest hostile keeper passing the threat superiority `+0x4D8`), or, for an
  only-attack-attackers profile (bit 25), retaliation against the attacking player. The threat is level-scaled creature
  threat (creature data threat × the level's threat multiplier / 100). A launch sets the target's bit in
  `playersAttackedFlags` and starts task phase 7; **that bit is never cleared afterwards**. Status: Verified statically.
- **Breach budget.** `tunnelsLeft` at `MyComputerPlayer +0xDF + 0x41 ×` the player's compact id; both profile loaders
  fill all 16 slots with the profile's "breach at X points" (`004F8993`, `004F906F`). The only other writes are
  decrements by the planner's two launches (`004FB5E6`, `004FBA5C`): **nothing refunds it**. Stored tunnels: eight
  8-byte slots at `+0x9F` per player, written only by the route walk's store (`004FDFFC`, `004FE018`), read and cleared
  by the planner's resumes. The attack nibble (`+0x4BA`, low 4 bits) is set to the attacked player's compact id + 1 by
  a launch and cleared only by the init, the resumes and the store; a route that ends without a store leaves it set.
  Status: Verified statically.
- **Assault step `004FECE0`.** Runs from the tick while `playersAttackedFlags` is non-zero. With the cooldown 0 and a
  front point from `004FE9C0` it casts the Call to Arms (`CPlayer::fun_4BBD30(3, position, 0)`) at a flagged keeper's
  Heart, sets flag `0x80` (`004FED6D`) and the timer; usage mode 1 also schedules a respond-to-attack drop near the
  target. `004FE9C0` may choose any flagged keeper. It selects no creature itself: its only mover is the Call to Arms.
  Status: Verified statically. The front rule of `004FE9C0` (a point two tiles off one of the target's Hearts to which
  an own creature can route, `004D0E60`) is a
  [third-party reading](https://github.com/franjom/netherhold/blob/b4a1049bc43d05e2d89db489e4c0b0a8c1bc478f/docs/research/functions/004FE9C0.md).

### 1.9 Specials (magic items): ownership and activation

- **Activation `00500520`.** Runs from the tick every tick. It walks the keeper's own objects, keeps the **last** one
  whose object data marks it a special (data flag 4), that lies on a tile the keeper owns and is not being carried, and,
  when its type is 8, 117 to 126, 128 or 129, submits game action `0x58` with the object's tag. Status: Verified
  statically.
- **Action `0x58`.** Action record at `006A56E8` (index 28 of the table written by `00511A80`); handler `00513760`. The
  handler checks that the tag is alive, the thing type is 2 (object) and the data flag 4 is set — no tile or object
  ownership test — calls `004A3FC0(player, arg)` and destroys the object. For object type 117 (Increase Level),
  `004A42C0` raises every creature of the keeper by one level. Status: Verified statically.
- **How a special becomes a keeper's.** Owning the tile is not enough. The map loader `00520BB0` creates each object for
  the player of its map record; in every stock `*Things.kld` all 252 specials belong to player 2, the neutral player.
  An object's owner changes only through its virtual `+0x24` (`0049C850`); the tile-claim code does not call it. The
  Imp job scan `0046B9C0` takes an object of thing type 2 that is neutral-owned, not carried (slot `+0x74`, bit 1 of
  `+0x146`) and has data flag 4 at `+0xF4`, on a tile owned by the Imp's keeper (or whose terrain data `+0x17B` has bit
  `0x80`), when `004C6610(creature, 6, …)` finds a Library of the keeper with free capacity (`004E53B0`). The Imp
  carries it (state `0x1E`) and `00466F30` calls the Library store `004E12A0`: capacity test `004E11A0`, owner set to
  the room's owner (`004E12C7`), object added to the room (`004E5FF0`). Only then can `00500520` see it. Status:
  Verified statically.
- **Dead case.** Object 8 (Torture Wheel) has no data flag 4, so the type-8 case of `00500520` never fires with stock
  data. Status: Verified statically (data).
- **Open.** The meaning of terrain bit `0x80` in the Imp scan (the route walk reads the same bit as water); what each
  special does to its user; whether any path other than `00500520` activates a special for a computer keeper (no other
  user of the immediate `0x58` was found in the computer player's code; the interface users were not all examined).

---

## 2. Call to Arms

### 2.1 Who casts it

- **The assault step `004FECE0`** at a flagged keeper's Heart (1.8), setting flag `0x80` at `004FED6D`.
- **The battle step `00503060`** at the position of its fighting creature (1.3), setting flag `0x80` at `0050327B` and
  storing the position at `MyComputerPlayer +0x4E` (`00503142`).
- These are the only two setters of flag `0x80`; the only clearer is the removal `004FEFC0` (`004FF1F9`).

Status: Verified statically.

### 2.2 The banner object

The Call to Arms is object type 10 (`Objects.kwd` record 10, "Call To Arms"). Its states:

| State | Handler | What it does |
|---|---|---|
| 12 (creation) | `0049FBA0` | calls the recruit walk `004BDDA0`, which writes the tag, the position and bit `0x4` of `CPlayer +0x76`; moves on to 13 only when the object's `+0xF1 & 6` is set |
| 13 | `0049FC50` | not recorded |
| 14 (standing) | `0049FCB0` | calls `004BDDA0` again at every interval of `006F2590`: the banner keeps recruiting |
| 15 (removed) | `0049FD80` | the release `004BDFC0` and the object's destruction |
| 20, 19 (replaced) | `0049FDC0`, `0049FE40` | a new call replaced this banner |

- **A new call replaces the old.** `004BDDA0`, given a new tag while bit `0x4` is set, puts the old banner into state
  20 (`004BDE0C`).
- **The tag is never cleared.** `CPlayer +0x138` (`callToArmsTag`) is written only by the player's init (`004B8703`)
  and by `004BDDA0` (`004BDE4C`). The release `004BDFC0` clears bit `0x4` of `CPlayer +0x76` (`playerFlags`) and the
  mana tick `+0x13E`, not the tag. **A non-zero tag does not mean that a call stands; bit `0x4` of `CPlayer +0x76`
  does.**

Status: Verified statically. **Inference:** `+0xF1 & 6` means "landed". **Open:** the meaning of `CObject +0xF1` bits
`0x6` and how long a fresh banner stays in state 12.

### 2.3 How it recruits

- **The recruit walk `004BDDA0`** walks the owner's creatures and takes every creature that is not a worker, can route
  to the flag, is not in state `0xC1` or in state group `0x16` (fighting, Combat Pit sparring included) or `0x1A`, and
  accepts state 190 (`0xBE`). It sets that state and `+0x3E6 |= 0x100000` (`004BDF79`). There is **no count, radius,
  level or health test**.
- **The states of an answer.** The state table entries 190 to 192 have kind `0x0A` and state group `0x19`
  (`0047EE9F`, `0047EECB`, `0047EEF7`).
- **Release.** `004BDFC0` clears bit `0x100000` (`004BE04B`) only for a creature whose `+0x3CB` (captor) is 0, whose
  state is not `0xC1` and which accepts state 1. The bit can therefore outlive its call.
- **While a call stands.** Idle creatures are sent to the flag by the idle handler (`00477969`), and the job dispatcher
  admits only job classes 10 and 16 (Leave and Rebel).
- **What a standing call suspends, for every creature of the player.** `004888C0` answers true when the owner's
  `CPlayer +0x76` has bit `0x4`, or the creature carries `0x100000`, or its state is 190 to 192. While it does, the
  creature's anger does not grow (`00478D00`), the mood job is skipped, and the needs routine starts no eating,
  sleeping, home-making or pay ([needs, pay and anger](engine-mechanics-world.md#51-needs-pay-and-anger)); the payday
  `004BE1A0` adds no wage for it. The hunger need keeps growing. So a long call freezes the anger of the whole
  dungeon and builds up its debts, which start their buckets together when the call ends.
- **State group table.** `g_stateGroups` (`00699688`, 64-byte entries, job class at `+0x3C`) is filled by a runtime
  initialiser (`00479930` onward), not by static data.

- **The flag and the bit work alone.** With a call standing where no creature could walk to, no creature had the bit, and
  yet none was paid at a payday and no hunger anger grew. After a call some fighters kept the bit: `004BDFC0` passes over
  a creature whose `+0x3CB` is set, and the Combat Pit sets it for the keeper's own fighters. They were not paid at the
  next payday either. The hunger debt went on growing under the call. Status: Observed at runtime. **Open:** what fills
  the anger buckets 0 and 3, which went on growing under a call.

Status: Verified statically, the last point Observed at runtime. **Open:** the time between a cast and the first recruit
walk; the fight radius byte `006F2963`.

### 2.4 The force of the native offence

The assault step selects nobody: the army of an original computer player's attack is whoever the Call to Arms
recruits (2.3). The profile's minimum army (`+0x4D7`) is read only by the readiness test (`004FAB75`). The profile's
"use creatures" value (`+0x4E2`) has no reader that decides anything. The removal `004FEFC0` compares the keeper's
non-worker creatures, wherever they are, with `+0x4ED` (10 for the Master Keeper) and removes the call below it.
Status: Verified statically (the bodies of `004F9B90`, `004FA000` and most of `004FAEF0` were not read for this
finding).

### 2.5 The removal `004FEFC0`

- **When it is called.** The tick calls it only while flag `0x80` is set. A banner that outlives the flag is never
  removed by the computer player.
- **The test.** When the counter `+0x4EF` is 0 it removes the call at once. While the counter runs it keeps the call
  only while at least `+0x4EB` hostile creatures (players hostile by `004BF390`; a hostile Heart within the radius counts
  one) stand within `+0x4EC` tiles of `MyComputerPlayer +0x4E`, and at least `+0x4ED` of the keeper's non-workers exist.
  Master Keeper values: `+0x4EB` = 1, `+0x4EC` = 5 tiles, `+0x4ED` = 10. Setting the counter to 0 is therefore the
  native way to end a call early.
- **The removal.** It clears `0x80` first (`004FF1F9`), submits game action `0x3F` with the banner's tag through
  `callActionHandler` (`0050E5C0`), sets the cooldown `+0x4F3` to `+0x4EE × 4`, and never looks at the outcome.

Status: Reconstructed and equivalence-verified (see the entry in [offence.md](offence.md)); the facts above are
Verified statically. Cross-reference:
[Netherhold record 004FEFC0](https://github.com/franjom/netherhold/blob/b4a1049bc43d05e2d89db489e4c0b0a8c1bc478f/docs/research/functions/004FEFC0.md).

### 2.6 What action `0x3F` does: slapping the banner

- **Handler `005136E0`.** Registered at runtime in the world's action table (`CWorld +0x1684`, stride 16; the static
  table at `006A54B8` is empty in the file). For an existing thing of class 2 it starts player operation 6
  (`004C09F0(6, tag, data2, 0)`) and **always returns 1**.
- **Operation table.** `004C06F0` marks all seven operations interruptible, so a running operation does not refuse
  operation 6. (An earlier AAO reading of `004C0B50` concluded that a non-interruptible running operation could refuse
  it; that reading does not apply to this table.)
- **Operation 6 (`004C0FE0`)** checks that the object belongs to the player and calls the object's slap `0049C2A0`.
  **Removing a Call to Arms is slapping its banner.**
- **When a slap is ignored.** `0049C2A0` does nothing in the generic state 1, and for type 10 (`0049C582`) in states 12,
  15, 19 and 20 or when the banner is already slapped (`+0x14F`). Otherwise it sets state 15 and `+0x14F` at once,
  inside the action. **A removal that reaches a banner still in its creation state is lost without a trace.**

Status: Verified statically. **Open:** whether the Skirmish action path ever defers action `0x3F` (the static path is
synchronous).

### 2.7 Orphaned banners (runtime)

Observed at runtime in AAO's match logs: on Alcatraz a Call to Arms object stood at (10,24) from tick 6,481 to the end
of the match at 14,339 after the "in use" flag and the fight flag had cleared; on Furnace one stood at (51,54) from tick
4,045 to the end of the match; in a later Alcatraz match the removal was taken early (the counter still running, the
cooldown started) and the banner stood at the fighter's tile to the end of the match (tick 9,091), while fighters kept
answering it (states 190–192) and fighters dropped elsewhere returned to it. **Inference:** the removal reached the
banner while it was still in creation state 12 (the logs record no banner state).

---

## 3. Spells, torture and custody

### 3.1 A player's spell records and the spell data

- **Records.** `CPlayer +0x72` points to `CPlayer +0x6E` records of 17 bytes: the spell id (+0), its state (+1; 3 can be
  cast, 2 researchable, 1 unavailable) and the game tick of its last cast (+5, written again at +9). `004BAFA0`
  searches back from index id − 1 and answers 1 when the id has no record. Status: Verified statically.
- **Spell ids.** The engine's id is byte +238 of a `KeeperSpells.kwd` record (+0x75 of the loaded data): 1 Sight Of
  Evil … 11 Chicken, **13 Create Gold, 14 OneShotReaper; no spell has id 12** (see the [appendix](#appendix-game-data-tables)).
  Status: Verified statically (data and code).
- **Spell data.** `0050DD60` finds a spell's data in `CWorld +0x1604` (records of `0x7A`, `+0x160C` of them) from index
  id − 1 downward by the id byte +0x75. Fields: +0x3E recharge, +0x42 shot type (+0x4B for the upgraded spell,
  `004BB010`), +0x43 / +0x4C strength, +0x54 flags (8 friendly target, 4 hostile target, `0x10` never by the battle
  step), +0x58 mana cost. Status: Verified statically.

### 3.2 Checks and casts

- **The creature-target check `004BBA40`.** The spell exists; the mana cost (+0x58) is affordable (`004C1740`); the
  recharge has elapsed; the target exists and its `+0x12` is 0; the position rule `005176B0` (table `006FCDD8`, indexed
  by spell data +0x76) and the target rule `00517730` (table `006FCE40`, indexed by +0x77) accept.
- **The casts** `004BBF90` (at a thing) and `004BBD30` (at a position) re-check, create a shot of the caster
  (`004B7CD0`; at a thing the shot's +0x147 is the target's tag and +0x13D the strength), take the cost from the mana
  (`004C19C0`), add it to the dword `CPlayer +0x10F2` (a running total, never reset by them) and stamp the record's +5
  and +9 with the game tick. `004BBF90` refuses a heal-type shot (shot data +0x6C = 3) at a target whose health is at or
  above its level-scaled maximum: nothing is cast and no mana taken. **`004BBF90` always answers 0**: its result says
  nothing about success.
- **The recharge `004BE390`.** No wait before the first cast (stamp 0); otherwise the spell data's +0x3E minus the
  ticks since the stamp.
- **Spell position rules** `00517CB0`, `00517DE0` and `00517F10` (registered at `005174B2`–`005174CA` in the table
  `006FCDD8`) refuse a tile without the **local** player's revealed bit (`MyMapElement +8`, `0x2000`) when bit 2 of
  their flag argument is set, with no caster check. **Open:** whether a computer player's casts pass that bit; AAO's
  match logs record no refusals for any keeper.

Status: Verified statically. Cross-references:
[Netherhold record 004BBA40](https://github.com/franjom/netherhold/blob/b4a1049bc43d05e2d89db489e4c0b0a8c1bc478f/docs/research/functions/004BBA40.md),
[004BBF90](https://github.com/franjom/netherhold/blob/b4a1049bc43d05e2d89db489e4c0b0a8c1bc478f/docs/research/functions/004BBF90.md),
[004BAFA0](https://github.com/franjom/netherhold/blob/b4a1049bc43d05e2d89db489e4c0b0a8c1bc478f/docs/research/functions/004BAFA0.md).

### 3.3 Heal: the target rule and who casts it

- **Target rule 1 (`00517800`)**, registered by `00517580` at `006FCE52`. A creature is eligible when it is in a room
  (+0x3B9) the caster owns, or is a Combat Pit fighter (`stateFlags` `0x8000`) standing in a caster-owned room, or
  (creature data +0x686 bit `0x4000` clear) is owned by the caster. A prisoner in the caster's Prison or Torture Chamber
  is therefore a legal target. Status: Verified statically. **Inference:** that Heal uses rule 1 follows from the byte
  order of `KeeperSpells.kwd` (Heal 01, Thunderbolt 02, Possession 06), not from a traced read.
- **Who casts Heal.** The only creature-target cast of the original computer player is the battle step `00503060`
  (1.3). Its Heal target walks the keeper's **own** creature list. A prisoner stays in its original owner's list (it is
  not the captor's creature), so **the original computer player never heals a prisoner**. Flame changes nothing here.
  Status: Reconstructed and equivalence-verified (the battle step).
- **The engine heals a prisoner when a keeper casts Heal at it.** Observed at runtime (AAO's match logs of an earlier
  AAO line, which cast Heal at tortured prisoners through `004BBA40` and `004BBF90`): on Furnace prisoners' health rose
  from 701 to 5,875, from 1,650 to 5,875, from 323 to 2,000 and from 804 to 10,400.

### 3.4 Torture and custody

- **The torture state tick `0047B590`** (the handler of state class 15, states 130 to 132). Every word
  `Obj6F2550 +0x40` ticks (the countdown is the state's +0xAC; Flame's name `gameTick` for the word is wrong) it adds
  that word to the creature's word +0x4F6 and gives the damage routine `004B2CE0` the creature data word +0x79F (signed;
  a negative amount takes health). An own creature in an own room gets the mood change +0x7A1. A hostile prisoner whose
  virtual slot +0x28 answers true (health gone) goes to `004F2370` and the step ends. Otherwise, once +0x4F6 exceeds
  the threshold (unsigned compare) it is reset to 0 and, for a hostile prisoner, `randomInt(100)` below the byte
  `Obj6F2550 +0x49D` kills it (virtual slot +0x20); any other draw converts it to the room's owner (`004F2800`).
  Threshold: the creature data dword +0x76C at level 1, else the word `Obj6F2550 +0x27F + level × 2` times it / 100. The
  creature type matters only through these per-type values. Status: Verified statically.
- **The room read without a NULL check.** The same tick reads the creature's room (`sceneObjects[roomId]`) and
  compares the owner at room +0x1D without testing the room pointer (`0047B5FD`); see [crash sites](#510-crash-sites).
- **No knock-out in custody.** The damage routine `004B2CE0` does not knock a creature out at zero health inside a
  Prison or Torture Chamber (room types 11 and 12). Status: Verified statically.
- **The captor.** The creature word +0x3CB (Flame `prisonOwner`) is non-zero while the creature is held. It is not a
  sign of captivity by itself: entering a Combat Pit writes the owner of the Pit into it (`00457B1B`), for a keeper's
  own fighters too, and the hand's lift does not clear it (it is cleared when the creature is next idle, `00477482`).
  A creature is a captive when the word names a player other than its owner. Status: Verified statically.
- **Torture devices.** `004F2180` looks for a free device among the room's placed objects (`CRoom +0x0E`, next
  `CObject +0x12A`): type 8 (Torture Wheel) or `0x3D` (Electric Chair), with no other creature on its tile in state
  `0x83` or `0x88`. A free device on the creature's own tile is answered at once, else the nearest free one; 0 without
  any. On landing in a Torture Chamber `004E8DA0` gives the torture drop state on the tile of the free device; with a
  free device elsewhere the creature gets no room state, and a prisoner walks free; with no free device in the room
  the room's drop state is kept. Status: Verified statically.
- **Torture positions.** The room position routine `004E8210` walks the room's tile chain, counts the tiles for which
  `00454110` (first argument set) or `00454230` (second argument set, wall positions with a direction) is true, picks
  one at random and returns its centre (`(x << 12) + 0x800`). `00454110`: the tile belongs to a room and its element
  byte +0x0C is `0xFF`; then by room type: types 9, 10 and 15 use a checkerboard parity, type 14 needs no creature in
  state `0x4B` on the tile, types 3, 5, 8, 17 and 22 are false, every other type (Prison 11 and Torture Chamber 12
  included) is true. Status: Verified statically. **Open:** the meaning of the element byte +0x0C.
- **Runtime outcomes** (Observed at runtime, AAO's match logs):
  - a prisoner dropped on an interior Torture Chamber tile started torture 21 times of 22; one dropped on an edge tile
    never did (0 of 35) and walked free inside the dungeon (edge tiles hold no torture device);
  - every prisoner whose end was recorded, other than Dark Mistresses, died under torture (Goblins, Fireflies, Black
    Knights, Salamanders, a Warlock, a Bile Demon, levels 1 to 8), its health falling between samples; all five
    recorded conversions were Dark Mistresses, whose health stays constant under torture; a Bile Demon healed twice
    by Heal converted.
- **The death roll is 0 in the stock data** (`Obj6F2550 +0x49D`, `006F29ED`): a prisoner dies of the torture's damage, and
  one kept alive to the threshold converts. Healing therefore decides the outcome. Status: Verified statically.
- **Open.** The stock value of `Obj6F2550 +0x40` and the per-type torture data; the exact removal path of a
  prisoner without health; whether the hero player's creatures are held the same way.

Cross-reference:
[Netherhold record 0047B590](https://github.com/franjom/netherhold/blob/b4a1049bc43d05e2d89db489e4c0b0a8c1bc478f/docs/research/functions/0047B590.md).

### 3.5 Ranged capability

Creature spells, their reach and the line of sight are described in [1.5](#15-ranged-reach-sight-distance-and-line-of-sight).

---

## 4. Doors and traps

### 4.1 Doors as things

- **Thing type.** `CDoor::init` `004A5070` hands 4 to the thing initialiser `004B28D0` (`push 4`), which stores it at
  `CThing +0x12` (`004B4A32`). Thing types are listed in the [appendix](#appendix-game-data-tables).
- **Health.** `004A50EA` writes the door type's starting health (word +0x91 of its data record) to the dword +0x40 of
  the physical thing (Flame `CPhysicalThing::f3C_health`). From `Doors.kwd`: Wooden 2,000, Braced 6,000, Steel 8,000,
  Magic 12,000 (12,000 also observed at runtime when a breach began).
- **Melee reaches a Magic Door.** Observed at runtime: a level-1 Goblin took a hero Magic Door from 12,000 to 11,840
  health within 24 ticks.

Status: Verified statically (data and code) unless marked. **Open:** whether a door is linked in its tile's thing list
like a creature; whether a closed door's tile carries the solid terrain flag; the drop rule `00450910` for a tile beside
a door; how long a hero door stays open.

### 4.2 The Magic Door's shot arm

- **Which doors attack.** The door data byte `MyDoorDataObj +0xB0` (`Doors.kwd` record byte `0x227`, loader `004A778B`)
  names a trap type. In the 1.7 data only the Magic Door (door type 4) names one: trap 12, "Magic Door". Wooden (1),
  Steel (2), Braced (3), Secret (5), Barricade (6), Hero Barricade (7) and Hero Portcullis (8) name none.
- **The arm** (`004A6186` to `004A6469`, in the door update) runs when `+0xB0` is not 0 and the game turn has reached
  the door's reload stamp `+0x105`. It scans the 25 tiles at offsets −2..+2 around the door's tile, rows outer
  (`004A61B8`–`004A628C`). A tile counts when world slot `+0x1FC` accepts it, the line of sight `004512F0` from the
  door's position to the tile centre is open (flags (1, 1): only solid terrain blocks), and `00453A50` finds on it a
  creature that is not the door owner's, not neutral, not dying, with `+0x3EA` bit `0x40`. The first such tile ends the
  scan. An open door (`+0x10D`) does not fire.
- **Mana and shot.** The arm reads the trap data of the named type (world slot `+0x160`). The mana per shot `+0x9A`
  (trap 12: 500) is tested against the owner's mana `CPlayer +0x82` by `004C1740`, **with no exemption for the hero
  player**. Without the mana it plays the no-mana effect `+0xB7`, fires nothing and does not reload. With it, it fires
  shot `+0xBB` (trap 12: shot 57 "Door Fireball") from the door's floor plus half a tile, copies the trap's data words
  `+0x7C` and `+0x80` (150 and 0) into the shot (`+0x13D`, `+0x141`), pays the mana (`004C19C0`, clamped at 0;
  `+0x10F2` credited) and sets the reload stamp to now plus `+0x74` (8.0 s). The trap's own reach `+0x70` (4) is not
  read: the door's reach is the 5 × 5 square.
- **The hero player's mana** read 2,147,483,647 in every sample of AAO's Furnace match logs (Observed at runtime), so a
  hero Magic Door always has its mana.

Status: Verified statically (and data). The arm agrees with Netherhold's independent reading
([doors and traps](https://github.com/franjom/netherhold/blob/b4a1049bc43d05e2d89db489e4c0b0a8c1bc478f/docs/research/doors-and-traps.md)),
checked by AAO on the pinned EXE. **Open:** what the shot data word means for each shot process (that it is the damage
of the Cannon Ball and the Door Fireball is likely, not verified).

### 4.3 Trap data and the trap tick

- **Thing.** A trap is a thing of type 3 (`CTrap::init` `004A7940` hands 3 to `004B28D0`). Its data record
  (`CTrap +0xF7`); its health is the physical thing's `+0x40`; flag `0x20` of `+0x10C` marks a blueprint and is cleared
  by the build `004A96D0`.
- **The loader `004AA440`** copies the `Traps.kwd` record into the trap data; the buffer offset is the record offset plus
  `0xA8`. Fields (record offset in brackets): reach `+0x70` (`0x1DC`, whole tiles); reload `+0x74` (`0x1C8`, seconds in
  20.12 fixed point); shot data `+0x7C` and `+0x80` (`0x1E0`, `0x1E4`); flags `+0x88` (`0x1EC`); mana per shot `+0x9A`
  (`0x1D4`); shot `+0xBB` (`0x20D`); trigger `+0xBD` (`0x20B`: 1 line of sight, 2 pressure, 3 trigger).
- **Targeting.** The trap's tick takes a target whose squared tile distance is below the squared reach (`004A9617`) and
  that it sees (`004512F0`). Sentry and Hero Sentry carry trap flag `0x80`, with which the trap update asks the finder
  with reach + 2 (`004A8AB4`–`004A8AC1`, `004A944F`): **sentries engage up to 7 tiles**, strictly. Lightning, Boulder,
  Fear and Alarm have no `+2`.
- **Mana.** The trap ticks test the mana only when the trap data flags `+0x88` hold `0x100` and the owner is not the
  hero player (`g_goodPlayerId`, `006F254C`); sites `004A7D3A`, `004A7DBB`, `004A7EA1`, `004A9145`, payment at
  `004A8363`. A hero trap pays no mana.
- **Ownership.** A trap whose tile no longer belongs to its owner is removed by its own tick.

Status: Verified statically (and data).

**Ranged devices of the 1.7 data** (trigger 1 and a shot named):

| Trap | Reach | Reload | Mana | Shot | Data word |
|---|---|---|---|---|---|
| Boulder (2) | 3 | 1.0 s | none | 26 "Boulder" | 1 |
| Sentry (3) | 5 (engages to 7) | 6.0 s | 250 | 44 "Cannon Ball" | 250 |
| Alarm (4) | 4 | 1.0 s | none | 13 "Alarm" | 0 |
| Fireburst (5) | 1 | 12.0 s | 250 | 14 "Fireburst" | 2,000 |
| Lightning (6) | 4 | 12.0 s | 375 | 59 | 400 |
| Fear (8) | 3 | 6.0 s | 125 | 25 "Fear" | 0 |
| Hero Sentry (14) | 5 (engages to 7) | 6.0 s | 100 | 44 "Cannon Ball" | 250 |
| Hero Alarm (15) | 4 | 1.0 s | 50 | 13 "Alarm" | 0 |

Gas (1), Freeze (7), Spike (10) and Jack In The Box (16) are pressure traps; Trigger (9) and Guard Post (11) have no
line-of-sight trigger. The Magic Door's trap (12) has trigger 2, reach 4, reload 8.0 s, 500 mana, shot 57 "Door
Fireball" and data word 150; its door fires through the arm of 4.2. Status: Verified statically (data).

**Example placement (map data).** On Furnace, hero Magic Doors stand in the four walls of the 3 × 3 hero Treasuries
around the gems at (8,8) and (54,54), and Hero Sentry Traps at the corners of the two lava lakes; every hero door and
trap stands on hero claimed floor. Status: Verified statically (the map's `Things.kld`).

### 4.4 Fear and Alarm traps

- **Fear trap (8).** Data: line-of-sight trigger, reach 3, reload 6.0 s, shot 25 "Fear" with damage type 0 (**no
  damage**), threat 600 for 60 s. Once fired it radiates fear while its `+0x10F` is set (`004A8CD3`–`004A8D09`, radius
  reach + 1); `004B32A0` divides 600 among the hostile creatures within 4 tiles in sight and gives each within 3 tiles
  its share (`004B33C1`). Immunity is the definition flag `+0x686` bit `0x40000` (IsFearless, tested at `0045ECBD`):
  Vampire, Skeleton, King Reginald, Horny, Stone Knight, the unique Skeleton, Maiden of the Nest, Jack. Other traps
  radiate fear too (Sentry 74, Fireburst 185). The Imp's Fear value is 5. Status: Verified statically for the counting
  and the immunity test (and data). How a creature whose current fear exceeds its Fear value backs off is a
  [third-party reading](https://github.com/franjom/netherhold/blob/b4a1049bc43d05e2d89db489e4c0b0a8c1bc478f/docs/research/combat-fear.md);
  on that reading a fired Fear trap drives working Imps off.
- **Alarm traps (4, 15).** Data: line-of-sight trigger, reach 4, shot 13 with no damage and no fear. Its process
  `004AE120` posts message 47 for its owner and nothing else: **a sensor, not a ranged device**. Status: Verified
  statically (and data).
- **Open.** Whether creatures dropped beside a hostile trap or door attack it unasked; whether the Call to Arms can be
  cast on a tile that holds a device; whether Imps claim a tile that holds a hostile trap.

---

## 5. Players and matches

### 5.1 Play mode

`gameCfg.useFe_playMode` (`0075AD4B`) is written before a map load: 1 campaign (the level table at `0053A010`;
command-line handlers `004015A0`, `00401660`), 2 Skirmish (`005306F0`), 3 network (`00528120`, `00542F40`), 4 My Pet
Dungeon (`0053A010` formats `mpd%u` or a custom My Pet Dungeon level; `004015D0`), 5 the front-end 3D level
(`00525CD2`, `0053421C`, `005A62ED`). `-fe3d` runs the front-end level as mode 1 with `useFe3d` set.
`CGameComponent::mainGuiLoop` (`00525370`) attaches `CNetworkCommunication` only for mode 3 and `CLocalCommunication`
otherwise. Status: Verified statically. **Open:** the play mode value at map load for every mode, verified at runtime.

### 5.2 Players and the computer player slots

- **Player init `004B8640`** allocates a computer player object (`00634E80(0x4F9)`, constructor `004F82E0`,
  `004F8330(world, player)`) into `CPlayer +0x1101` and writes `computerPlayerOn` (`+0x10FA`) = 0. The heroes (player 1)
  and the neutral player (2) are skipped, so the local keeper slot (player 3) has a computer player object.
- **Slot binder `0050C800`.** For each player above 3 it reads `gameCfg.aiType[number − 3]`: 9 calls `initAsNoPlayer`,
  `0xFF` (a human seat) is skipped, any other value calls `initAsAiPlayer` (`004BB800`) and then `setAiLevel(aiType)`
  (`004BB850`, then `004F8C60`, which applies the profile preset). **Player 3 is never turned on.**
- **An empty seat.** Personality 9 destroys the seat's Heart in the seat's own name (`0050CBC9`–`0050CBE0`, `004DA200`). The defeat then hands
  every room but the Heart and the special map rooms (types 18 to 23) to the neutral player (`004DAA10`), kills the seat's workers
  and sends its other creatures away. Status: Verified statically; the neutral rooms, Portals included, and the defeat of the seat
  Observed at runtime on three maps with four Hearts.
- **`initAsAiPlayer` `004BB800`** returns at once when `+0x1101` is null; otherwise it sets `computerPlayerOn` = 1 and
  jumps to `004F8360`, which clears the computer player's task and planning state (`flags &= 0xC3C00001`).
- **Per-player tick `004B9EC0`** tests `computerPlayerOn` at `004B9FA9` and calls the computer player's tick at `004B9FCF` for any player with
  `computerPlayerOn` set and a status (`+0x19A`) other than 1 and 3.
- **Save and load** (`004B91DF` / `004B96B2`): the computer player's state is written and read when `computerPlayerOn`
  is set (`004F8710` / `004F86B0`).
- **A load runs the level set-up again.** The save loader `0050E920` marks the world as loading (`+0x7239`, bits
  0x40 and 0x80), reads the map and the players (`0050B3C0`) and calls the level set-up `0050B5B0` (`0050B48D`), which
  calls the slot binder at its start (`0050B5D5`). Status: Verified statically.
  - **Known defect: the computer rows are started again.** The binder skips its first half while the loading bit is
    set, but not its loop over the computer rows (`0050CB80` to `0050CBF4`). For every player above 3 the loop reads
    the lobby's row `gameCfg.aiType[number - 3]` (`0075AF4B`; its only reader is `0050CBA7`): 9 destroys the keeper,
    0xFF leaves the seat alone, any other value starts the computer player again with that preset. `004F8360` then
    clears the task and planning state that `004F86B0` had just restored (and the profile bytes from `+0x4AF`), and
    `setAiLevel` loads the preset. Status: Verified statically; Observed at runtime (task phase 0 after every load).
  - **The rows are not part of a save.** They are written only when a lobby starts a match, and the configuration's
    constructor (`0055CCA0`) leaves them alone. A load inside a running game therefore uses the rows of the match
    started last: a four-keeper save loaded from a two-keeper match left the two other keepers destroyed. A load after
    a new start of the program finds seven zeros and starts every computer seat as preset 0. Status: Verified
    statically; both cases Observed at runtime.
  - **The mana.** `setAiLevel` (`004F8C60`) ends with `CPlayer::addMana(+100)` (`004F933C`), which limits the mana to
    the player's maximum (`+0x10EA`). After a load the restarted keepers had one tick's income (359 where a keeper had
    about 200,000). Status: the call Verified statically; that the maximum is not yet computed at that moment is an
    Inference.
  - **Game speed.** The binder sets the world's speed from `gameCfg.gameSpeed`, limited to 2..16 (`0050C873`), at
    every set-up. A save holds no speed. The in-game options keep a changed speed in the registry (`0055D590`); the
    front end keeps it only for a network game and merely sets it for a Skirmish (`0055D610`). A save loaded after a
    new start of the program therefore runs at the stored speed. Status: Verified statically; Observed at runtime.
  - **How AAO avoids the restart**: for the time of the loader's call the seven rows hold 0xFF, and the lobby's rows
    are put back afterwards; nothing of the executable is changed.
  - **Open:** the two other callers of `0050B5B0` (`0050E89B`, `00513C42`); a run of the unmodified game.
- **Action paths.** Computer actions call the action handler directly (`callActionHandler` `0050E5C0`). Queued local
  and network actions pass `005119C0`, which calls the table entry for the action kind and returns 0 when the kind is
  out of range or has no handler.
- **The local player's scene tag** is `CWorld +0x7243`, read by the world's virtual `+0x264` (`00508C60`).

Status: Verified statically. **Open:** how the caller of `005119C0` uses its result; whether native interface paths for
the local player assume a human controller; a shared match identifier for network games
(`MLDPLAY_SESSIONDESC.guidInstance` is a candidate, not verified).

### 5.3 Start directions and the local slot

- **The start step.** The level set-up `0050B5B0` calls the slot binder early (`0050B5D6`). Later, in its loop over the
  players other than heroes and neutral, it calls `CPlayer::sub_4BB880` (`0050BC4B`–`0050BC57`) for every player whose
  `computerPlayerOn` is set; that call (`004BB880`: with `+0x1101` set it calls `004F85F0(g_world, this)`) reaches
  `004F85F0`.
- **`004F85F0`** compares the Heart with the map centre. It stores the Heart's side, along the axis of the larger
  offset, in the computer player's flag bits 10–11 (0: dy ≤ 0, 2: dy > 0, 1: dx ≤ 0, 3: dx > 0) and the opposite
  direction, toward the centre, in bits 12–13 (`004F867A`–`004F869B`); it also clears bits 8–9 and rebinds `+0xA` and
  `+0xE`. `004F8360` (reached by `initAsAiPlayer`) clears bits 10–13.
- **Readers.** These bits are read for decisions only by the room planning `004FC690` (`004FCA6B`, `004FCA77`: rooms up
  to token 5 take bits 10–11, later rooms bits 12–13 plus a random turn) and by the site selection `004FCE70`
  (`004FCEE4`–`004FCFD1`, the restart direction).
- **Consequence.** A computer player turned on after the level load (for example on the local slot) never receives
  `004F85F0`; its start directions stay 0 (dy ≤ 0) whatever its position, unless `004BB880` is called for it. The room
  bounds are not affected: `setAiLevel` sets them for every keeper.
- **Tick order.** Observed at runtime: in every analysed match the keepers act in the order 6, 5, 4, 3 within one game
  tick, so keeper 3 always acts last.

Status: Verified statically unless marked. Cross-reference:
[Netherhold record 004F85F0](https://github.com/franjom/netherhold/blob/b4a1049bc43d05e2d89db489e4c0b0a8c1bc478f/docs/research/functions/004F85F0.md).

### 5.4 Player status: win and defeat

`CPlayer +0x19A` is set by `004BE630(status)` only while it is 0 (`004BE650`–`004BE667`). The Heart-destroyed handler
`004BB2A0` gives 3 when the destroyer (`+0x132`, a player tag) is the heroes or the neutral player, else 1
(`004BB307`–`004BB363`); it then gives 2 to the only keeper (number 3 or more) left with status 0 and without flag
`0x80000` at `+0x76` (`004BB3A7`–`004BB409`). Game action `0x54` (handler `005060E0`) sets 2 and the action handled by
`00506100` sets 3; the level script handler `004C8620` sets 2 (`004C8662`) or 3 (`004C8675`). The per-player tick
passes over 1 and 3. **Status 2 is a win; 1 and 3 are defeats.** Team victory is native in play modes 2 and 3:
`004BE630` reads the ally table pairwise. Status: Verified statically. See also
[Netherhold's win and defeat record](https://github.com/franjom/netherhold/blob/b4a1049bc43d05e2d89db489e4c0b0a8c1bc478f/docs/research/win-and-defeat.md).

### 5.5 Alliances

- **Storage.** A player's ally table is one byte per logical player number at `CPlayer +0x1AE` (1 = allied), indexed
  without a bound; pending offers are at `+0x1B6`. No team field exists. `CPlayer::init` `004B8640` sets both. The player
  save `004B8D40` writes `+0x76`..`+0x109E`, which holds both tables, so an alliance is saved with no format change. The
  network checksum `004BCB60` reads both tables.
- **Readers.** `CPlayer::isAlly` `004BF3D0` returns 1 for the player itself, else `ally[target->playerNumber]`;
  `004BF390` answers "hostile" (`ally[number] == 0`). The computer player's target choices use `004BF390`: the attack
  planner skips a player that is not hostile (`004FB03C`), and so do the enemy-land test `004FDB90`, the Call to Arms
  removal `004FEFC0`, the threat readers `004F9B90` and `004FA000` (which also count allied strength near a threat) and
  the prisoner step `005006D0`. The computer player never reads the offer table, so **it neither offers nor accepts an
  alliance**.
- **Writers** (the only ones):
  - `0051DC90`: the map's alliance record (VARIABLES kind 66, players at +0x14 and +0x18); it sets both sides and has
    no play-mode gate;
  - trigger action 18 (`00519376`, inside `00518AD0`): byte 2 = 0 allies, any other value breaks;
  - game actions 123 (make, `00513FF0`), 122 (break, `00513F60`) and 118 (offer, `00513EE0`);
  - the start rules `0050C800` in play modes 2 and 3: they ally every player with the neutral player (`0050CCC8`–
    `0050CCE0`), and ally two keepers when the lobby matrix `GameCfg +0x1A0` says so. **This step skips every player
    whose computer player is on** (`0050CC37`–`0050CC66`), and it runs after the slot binder has turned every computer
    slot on.
- **Interfaces.** The Skirmish lobby has no alliance control. The multiplayer lobby's relation clicks fill the matrix
  only through the network start packet (`0055DD20` from `00542F40`), and only for the local human's row. The in-game
  alliance panel opens only in play mode 3 (`00425070`). **No interface can ally two computer keepers in a local
  Skirmish.**
- **Maps.** Every Skirmish map's kind-66 records ally the neutral player only. Only the campaign `level18` allies
  computer keepers (4, 5 and 6). No original map is a 2v2 map. Pressure (3 keepers) allies keepers 4 and 5 by a trigger
  once keeper 3 first breaches an enemy wall (AAO's decoding of the map's triggers; the meaning of the triggering event
  is Netherhold's reading).

- **What an ally may do on a player's land** (static reading of the pinned executable):
  - **Drops.** The hand's drop test `00450BE0` (Flame `CMap::checkAllowObjectToDrop_450BE0`) and its sibling `00450910`
    accept a tile whose owner calls the dropping player an ally (`isAlly`, which answers 1 for the player itself) and is
    not the neutral player. An allied keeper's land is therefore drop ground.
  - **Doors.** The door's tick `004A55F0` (`004A5E9E`–`004A6064`) opens the door for a creature on its tile or on the two
    tiles beside it when the door's owner calls the creature's owner an ally, the creature is not the neutral player's
    and its flag `+0x3E6` bit `0x200000` is clear, subject to the door's mode byte `CDoor +0x111` (0: every such
    creature; 1: only creatures without the definition flag `+0x686` bit 1; 2: only creatures with it). An ally's
    creatures pass a keeper's doors as its own do.
  - **Room tiles.** `004539B0` answers for a tile whose owner is the asking player or, with its flag argument, an ally
    of it, and whose room is of the asked type.
- **The hostile test reads the object.** `004BF390` takes the player number from the object the tag names
  (`sceneObjects[tag]`, `+0x10FC`), so a tag of 0 must not be asked.

Status: Verified statically (code; maps decoded by AAO). **Open:** the same at runtime (hand drops on an ally's land,
allied creatures in an ally's rooms and at its doors; rules for play are described by
[Netherhold's alliance record](https://github.com/franjom/netherhold/blob/b4a1049bc43d05e2d89db489e4c0b0a8c1bc478f/docs/research/alliances.md)).

### 5.6 The neutral player and neutral creatures

- **Neutral creatures are never hostile in Skirmish and network games**, because the start rules ally every player with
  the neutral player both ways (5.5). A neutral creature standing on a Prison tile goes to that tile's owner (state
  function `00473920`).
- **A neutral creature converts itself.** `CState::tick` `00476FC0` (from the creature tick at `0048A030`) compares the
  owner with `g_neutralPlayerId` (`00477113`) and then runs `004790A0` every tick. That returns while the game tick is 4
  or less (`004790E2`) or the creature's `+0x3CB` is not 0 (`004790EE`). It walks the world's creature list
  (`CWorld +8`), skipping creatures of its own owner (`0047911A`) and of the hero player (`00479120`), with no test of
  creature type, level or state — an Imp counts. Distance (`00479147`–`0047916F`): `|dx|` and `|dy|` in tiles below the
  sight distance `+0x77B` (4.00 tiles for all types, a 7 × 7 square). The line of sight `004512F0` must answer 1
  (`00479187`). The first match in list order wins: virtual `+0x24` with that creature's owner (`004791BC`; for a
  creature `0048D050`, which moves it between the owner lists), then `004C04A0` on the new owner and state 1. Tile
  ownership is not asked.

Status: Verified statically. **Open:** whether the hand can lift a neutral creature, and whether a creature in the hand
triggers a conversion.

### 5.7 The random state of a match

- **One generator.** `randomInt` `005558D0` (cdecl: bound, state pointer, source file, line) computes
  `state = state × 0x19660D + 0x3C6EF35F` and returns `rotate_right(state, 13) mod bound` (`00555969`–`00555987`). A
  bound of 0 is reported and returns 0 without advancing the state. A draw log runs only while a debug flag and a tick
  window in the resources object are set; when the sync log of `0075B2F4` is on, it logs the draws on the world's state
  only (`00555908`).
- **The world's state** is `CWorld::gameSeed` (`+0x15A0`; `006F3FA8` in `CWorld_instance` `006F2A08`). Of the 479 calls
  of `randomInt` in the EXE, those of the game simulation pass it, directly or through the world pointers `006E5050`,
  `006E5054`, `006ED484` or the world member of an object or computer player. Others pass a stack value derived from a
  position (the same result for the same place in every run) or engine states (`0059E7A9`–`005A34CB`).
- **Set to 1 at every new level** by `CWorld::create_objects` `005099A0` (`00509AA9`) and by `00513800` (`005139A8`),
  which reloads a level in place. No other instruction stores to `+0x15A0` by that offset.
- **Fixed per map.** The level load and set-up draw a fixed number of values for each map before the first tick.
  Counting from 1 reproduces every starting state AAO recorded: Small 22 draws, Bottleneck and Spiral 26, Furnace and
  HeroCove 40, Clover 45, U-Turn 46, The Deep End 50, Swiss Cheese 98, Gonzalez 116, Alcatraz 144, Caverns 212.
  **Every new match of a map starts from the same state; with no human input it replays the same game** (Observed at
  runtime: three Alcatraz matches were the same game).
- **Not the simulation.** The visual effects (`CEffect`, `00434xxx`) draw from their own state `006D6450`, set to 1 by
  `CBridge::connectEngine` `0043AAD0` (`0043AB86`). The C runtime `rand` `006359F0` has 15 callers, all in engine code;
  none in the game logic range (`0044xxxx`–`0051xxxx`).
- **Record and replay.** The options `-PSAVE` / `-PLOAD` and the out-of-sync message exist in the EXE; Flame's
  reconstructed command line passes them to the original packet recorder. Their behaviour in a session was not
  observed.

Status: Verified statically unless marked. **Inference:** creature recruitment at a portal draws from the world's state
like the rest of the simulation (AAO observed different first recruits once the starting state was changed). **Open:**
whether a saved game carries the state. AAO's test launchers can replace the starting state
([source](../../src/match_seed.h)). Cross-reference:
[Netherhold record 005558D0](https://github.com/franjom/netherhold/blob/b4a1049bc43d05e2d89db489e4c0b0a8c1bc478f/docs/research/functions/005558D0.md),
[Netherhold's random record](https://github.com/franjom/netherhold/blob/b4a1049bc43d05e2d89db489e4c0b0a8c1bc478f/docs/research/dk2-random.md).

### 5.8 An inactive or minimised window: focus and simulation

- **The activity flag.** In windowed mode Flame's window procedure sets `g_isNeedBlt_fullscr` (`00756ED8`) from
  `WM_ACTIVATE` to `wParam != 0`; the high word of `wParam` is the minimised flag, so an inactive minimised window counts
  as active there. `MyWindow::isNeedBlt` (`00559670`) returns that flag in windowed mode (`005567F0`) and `g_isNeedBlt`
  (`0079D3DC`) in full screen.
- **The session tick.** `CGameComponent::mainGuiLoop` (`00525370`) passes the flag to `MyGameSession::tick`
  (`00526590`) and presents a frame (`005587F0`, `005588A0`) only when it is set. With it clear the player interface
  tick (vtable entry `004039A0`) returns at once, and the session asks the communication interface (vtable `+0x38`)
  whether to continue: `CLocalCommunication` (`00484940`) answers 0, so **a local game runs no world tick and draws no
  frame while unfocused or minimised**; `CNetworkCommunication` (`004B4C20`) answers 1, so a network game keeps ticking
  without player input.
- **Keyboard.** In windowed mode Flame's DirectInput keyboard uses `DISCL_BACKGROUND`, so keys typed in another
  application reach the game's keyboard queue while it is not in front.
- **Silence.** `cmd_flag_NOSOUND` (`00796294`) is set by the native `-nosound` flag; it leaves the saved sound settings
  untouched.
- **The engine release while inactive.** `CPCEngineInterface::tryReinit3d` (`0059D760`, vtable `00670574 +0x38`,
  called once per session tick before drawing): (1) a pending retry (`+0x201`) calls `init3d` (vtable `+0x88`) and
  clears on success; (2) with a scene already begun (`+0x9A`) it returns 0; (3) with `MyWindow::isNeedBlt` clear it
  calls `destroyDdScene` (`0059DAB0`, vtable `+0x8C`); (4) with `MyWindow::doCallInit3d` (`00757D65`) set it calls
  `init3d` and returns 0 (a failed init stores 0 in `+0x201`); (5) otherwise, with `+0xCD` set, it begins the scene
  (`00575700`), sets `+0x9A` and returns 1. `destroyDdScene` calls `mydd_scene_destroy` (`00573C20`), whose
  `mydd_devTexture_destroy` (`00592950`) frees the device texture cache and clears the texture scaler surfaces
  (`00792D49`, `00792D4D`); `init3d` (`0059D900` → `00573ED0` → `00592EA0`) recreates them. The engine's `WM_ACTIVATE`
  callback `0059D8D0` releases on code 2 and re-initialises on code 3. **The release is harmless natively because an
  inactive local game also stops its world tick; a network game keeps ticking with the engine released and shares a
  latent risk** (Inference; not observed). See the crash at `00591520` below.

Status: Verified statically (EXE and Flame sources). **Open:** that `-nosound` silences every sound path and leaves the
simulation unchanged; drawing and texture loading in a ticking inactive game. AAO's optional background execution mode
makes an inactive windowed local match take the network-game path and, in AAO's Flame patch, keeps the engine instead of
releasing it (a reconstruction of `0059D760` that keeps the native release in every other case).

### 5.9 Window and configuration file (Flame integration)

These are facts of the Flame integration platform, not of the EXE, found while investigating window problems:

- **toml11 implicit tables.** toml11 remembers that a table was only implied by a deeper header. A `flame\config.toml`
  that held only `[registry.configuration.video]` could not be written back once the game stored a value in
  `registry.configuration` ("an implicit table cannot have non-table value"), so the settings of that run were not
  saved. AAO's Flame patch gives every table that holds a value its own header ([source](../../src/toml_tables.h)).
- **Minimise and restore.** The window's place was stored while minimised (−32000, −32000), so a window created again
  from it opened off the screen; and the game loop could present a frame, and with it carry out a pending recreation of
  the window, while Windows was still restoring it. Both are corrected in AAO's Flame patch. That the second is the cause
  of the restore problem that was reported is a **hypothesis** derived from the sources, not reproduced.

### 5.10 Crash sites

| Address | Function | Status | Description |
|---|---|---|---|
| `005090E4` | `005090C0` (`CWorld` vtable `+0x20C`: is the tile under a position solid) | Verified statically; crash Observed at runtime | Reads the map's navigation byte at `y × stride + x` without testing the position. An effect spawns a child beyond the map edge (`CEffect::fun_434E80`, `004352A6`), here on row −1, and the read faults when the memory before the array is not mapped (`C0000005`). **A defect of the original game**, independent of the AI. AAO's Flame patch replaces the function: outside the map the tile is solid; inside, the answer is the original one, checked against the machine code by AAO's equivalence test ([source](../../src/engine_guards.h)). The siblings `00509100` and `00509160` read the same array without a test and are unchanged; no crash there has been seen. |
| `00507E4A` | `00507E40` (`MyTaskStack::getTaskByListHeadIdx`: a copy of the first task of a list) | Verified statically; crash Observed at runtime | The sibling of `00508200` below. A worker looking for something to dig (`00469AF0`) or to reach (`0046C720`) asks the task list of its player without testing it. The heroes and the neutral player have none (the player set-up leaves the numbers 1 and 2 out, `004B87B5`): `C0000005` on TrapTime. **A defect of the original game.** AAO replaces the function: no list, no task (0, which both callers take for "nothing to do"); with a list the answer is the original's, checked against the machine code by AAO's equivalence test ([source](../../src/engine_guards.h)). Status of the correction in play: Not yet observed. |
| in `00507BB0` | `00507BB0` (`MyTaskStack::fun_507BB0`: a new task of a list for a tile) | Verified statically; crash Observed at runtime | The third function by which a worker first touches the task list of its player, beside `00507E40` above and `00508200` below; the heroes and the neutral player have no list (`C0000005` on TrapTime). **A defect of the original game.** AAO replaces the function: no list, no task (0, on which the workers' searches give up); with a list the answer and the list are the original's, checked against the machine code ([source](../../src/engine_guards.h)). Status of the correction in play: Not yet observed. |
| `004B4A6D`, `004B4C5C` | first use of a thing made without a tag; cause in `00507A30` (`resetSceneObjectCount`) | Verified statically; crash Observed at runtime | Things have the tags 1 to 0xFFE; the search for a free tag (`00507850`) passes 0xFFF over, but the count of free tags (`006A4818`) starts at 0xFFF, one too high. Every maker of a thing asks the count and makes none at 0. With the last tag taken it still says 1: the next thing gets no tag and no place in the table, and its first use faults. Seen on a map with very many things. **A defect of the original game.** AAO starts the count at 0xFFE, so the makers' own refusal comes in time. What each caller does with a refused thing was not read. Status of the correction in play: Not yet observed. |
| `004CD858`, `004CCFC2` | `004CD000` and `004CD490` (the way over the navigation's triangles, best first) | Verified statically; crash Observed at runtime | The open list has 1,024 places (`006EB9A0`). When it is full the original writes two debug files and goes on beyond the end, over its own count of the list (`006EC9B4`). **A defect of the original game**, seen on a large custom map. AAO replaces both with a list that has a place for every triangle and enters none twice; while 1,024 places are enough, the answer, the way and every mark left behind are the original's, checked against the machine code ([source](../../src/engine_guards.h)). Status of the correction in play: Not yet observed. |
| `004D0084` | `004CFFD0` (where a line crosses a segment, in fixed point) | Verified statically; crash Observed at runtime | Divides 64 by 32 bits; the processor refuses a quotient beyond 32 bits (integer overflow) for nearly parallel lines. **A defect of the original game**, seen on a custom map. The original itself takes only a quotient within -0x4000 to 0x4000, so AAO's replacement answers "no crossing" for one that does not fit; every other answer is the original's, checked against the machine code. Status of the correction in play: Not yet observed. |
| `0045A059` | `0045A000` (`CState::leavingDungeon_195`) | Verified statically; crash Observed at runtime | A creature on a Portal of its own, or with the leaving flag, walks on to the middle of the room it stands in. With the flag on a tile without a room the original reads through a null pointer. **A defect of the original game**, seen on a custom map and reported by players. AAO replaces the function: without a room the answer is that of a walk that cannot begin, and the creature chooses again. Status of the correction in play: Not yet observed. |
| `0047B5FD` | torture state tick `0047B590` | Crash Observed at runtime; cause **Inference** | AAO now replaces the function: a creature that belongs to no room any more is treated as one in another player's room, and with a room the tick is the original's, checked against the machine code; not yet observed in play. The crash: `C0000005` reading a NULL room in the room-owner compare (3.4); the caller chain is the creature state tick inside `CWorld::tick`, not the computer player. The creature was the keeper's own Vampire standing in state 131 in its own Torture Chamber, losing about 2.6 health per tick, its health running out at about the crash tick. **Inference:** the room link was cleared inside the damage call when the Vampire's health ran out (death or resurrection). How an own creature entered torture is not mapped; the earlier AAO line in which it occurred dropped creatures by hand. |
| `00508210` | `00508200` (`MyTaskStack::fun_508200`: the task a list of a keeper's tasks names for a tile) | Verified statically; crash Observed at runtime | Reads the list's count at `this + list × 2 + 0x4678` without testing `this`. The Imps' search for work (`00468D10`) asks the task list of the worker's owner, and a worker of a player without one (the heroes' Dwarfs on Onslaught) passes a null pointer (`C0000005`). **A defect of the original game**, also reported as Flame issues 1 and 117. AAO replaces the function: without a task list the answer is 0, as for an empty list; with one the answer is the original's, checked against the machine code by AAO's equivalence test ([source](../../src/engine_guards.h)). |
| `004539B7` | `004539B0` (`MyMapElement::sub_4539B0`: is the tile a tile of a room of a given type on a given player's land, or on an ally's) | Verified statically; crash Observed at runtime | Reads the tile's owner word at `this + 8` without testing `this`. The furniture of a room (`004F00F0`) asks it for the tiles two beside a room tile and tests no bound, so a room in the map's second row or column passes a tile outside the map's tile table; the read faults when no memory is mapped there (`C0000005` while the level loads, on a custom map with rooms at its edge). **A defect of the original game.** AAO replaces the function: a tile outside the table is no room tile; inside the table the answer is the original's, checked against the machine code by AAO's equivalence test ([source](../../src/engine_guards.h)). Status of the correction in play: Not yet observed. |
| `00439BF1` | a dig order for a tile outside the map | Crash Observed at runtime; cause Verified in AAO's code | **A defect of AAO (0.9.7.1 to 0.9.8.1), not of the original.** The room expansion `004FBE00` takes the tiles of the least and the greatest x + y as a room's corners; for a room that is not a rectangle they can span nothing, and the planned rectangle is 0 wide or high ([entry](construction.md#004fbe00--room-expansion)). AAO's storage recovery cut such a plan and marked a tile far outside the map. Corrected: with AAO's plot rules or storage recovery such a room is measured by all its tiles. |
| `00591520` | `CEngineSurfaceScaler::convertCopyFrom` (`005914E0`) | Crash Observed at runtime | With the engine released (5.8) while an inactive match kept ticking, a Workshop effect created a dynamic mesh through `CPCEngineInterface::createCPhysicalThing` (`0059D380`); its texture was not cached, so Flame's `MyCESurfHandle::loadPrescaled` called `convertCopyFrom`, which read through the cleared scaler surface (`mov edx,[ecx]`, `ecx = [00792D49] = 0`). Occurred in AAO's background execution mode; the native network-game path shares the latent risk (not observed). |

### 5.11 Keeper statistics: Heart health, territory and colour

What a statistics display can read of each keeper, and how the game itself computes it. AAO's Observer HUD reads
exactly these values and writes none of them.

- **Dungeon Heart health.** The Heart's hit points belong to an object of type `0x0D` that the Heart room places. The
  native Heart routines find it by walking the room's list of placed objects (`CRoom +0x0E`, each object linked to the
  next through its word at `+0x12A`) and compute `health × 100 / maximum` with a signed division, where `health` is the
  object's `+0x40` and `maximum` is the global dword `006F294B` (`Obj6F2550 +0x3FB`): `CRoom::tickDungeonHeart`
  `004D9A60` (the warnings at 50% and 10%, from `004D9AB8`), the room's information text `004E9250` (`004E9422`) and
  `004DA328`. The maximum is written from global variable `0xAE` of the level at `0051CB92`, and the Heart's
  regeneration stops at it (`004D9F2D`). The room's own byte `CRoom +0x35`, which Flame's address map names `health`,
  is not the Heart's hit points. Status: Verified statically.
- **Territory.** `CPlayer +0xB3F` (Flame: `dungeonArea`) is changed only by `004BE070`, which adds its argument, and
  its only callers are inside the tile-owner setter `004559D0`: −1 for the former owner (`00455A07`) and +1 for the
  new one (`00455AA5`). The same setter adjusts the player's mana gain by the tile's terrain. The value is therefore the
  number of map tiles the player owns. Status: Verified statically.
- **Player colour.** `004C04C0` fills a table at `006E5058`: 8 player numbers × 3 variants × 4 bytes (red, green, blue,
  `0xFF`). `CWorld::fun_50F830` (`0050F830`, world virtual `+0x290`) takes a player tag and a variant, reads the
  player's number (`CPlayer +0x10FC`) and returns that entry; a number above 7 gets the entry of number 1. Variant 0:
  0 black, 1 (191, 213, 224), 2 white, 3 red (230, 50, 50), 4 blue (50, 78, 230), 5 green (50, 230, 51), 6 yellow
  (226, 230, 50), 7 purple (230, 50, 212); variants 1 and 2 are darker shades. Status: Verified statically by AAO;
  described earlier by Netherhold
  ([audit of OpenKeeper pull requests 1366–1400](https://github.com/franjom/netherhold/blob/b4a1049bc43d05e2d89db489e4c0b0a8c1bc478f/docs/research/openkeeper-pr-audit-1366-1400.md)).
- **Other values** used with these: gold `CPlayer +0x7E`, mana `+0x82`, status `+0x19A` (5.4), name `+0xEEA` (32 wide
  characters), the creature list from `+0x6`; a creature is a worker (an Imp, for a keeper) when bit 0 of its
  definition's `+0x686` is set, as the native readiness test reads it (`004FAB3B`).

### 5.12 Drawing over the frame

- **Where the frame is.** The 3D engine is initialised on the window's current off-screen surface (Flame's
  reconstruction of the `CPCEngineInterface` initialisation passes `MyWindow::getCurOffScreenSurf()`: the window test's
  surface in a window, `0079D364` in full screen), and the software engine locks that surface to write each frame.
  That reconstruction was not compared with the machine code by AAO.
- **The lock.** `005B5BE0` (Flame: `MyDdSurfaceEx_resolveDesc`) locks a surface wrapper with
  `IDirectDrawSurface::Lock` (vtable `+0x64`) and `DDLOCK_WAIT`, adding `DDLOCK_NOSYSLOCK` when byte `0079D3F4` is
  set; on `DDERR_SURFACELOST` it restores the surface (`005B5460`) and tries again. On success `005B80F0` writes the
  locked description into the wrapper (`+0x28`): the red, green and blue masks, the bit count, the pixel pointer, width,
  height and pitch. `005B5C90` unlocks. The native screenshot locks the off-screen surface the same way, after the
  frame is drawn and before it is presented. Status: Verified statically (the lock and unlock functions).
- **One count per drawn scene.** `0076520C` is incremented at the end of the scene drawing `00575780` (`005759D2`–
  `005759E2`), its only writer; a display drawn over the frame can use it to draw once per scene. Status: Verified
  statically.

### 5.13 The pacing of game ticks in a local game

- **Where ticks come from.** `MyGameSession::tick` (`00526590`) runs one world tick for every action context its
  communication interface delivers (its `collectActions` entry), in a loop, before it draws.
- **The local interface.** `CLocalCommunication::collectActions` (`00522760`) does three things:
  1. the pacing test `00521BA0`: a tick is due when the wall clock (`getTimeMs`, `005B5E90`) has passed the time of the
     last tick plus `1000 / gameTicksPerSecond`; at most two ticks are delivered per call of the session tick. A
     packet-replay branch (`[0075B178] == 2` with `[0075B288] != 0`) delivers ticks without this test;
  2. `collectGameActions` (`00522790`): fills the tick's action context (the game tick plus one, the checksum fields,
     the local player's queued actions);
  3. `00521CC0`: stores the time of the tick.
- **Two speeds.** The session's `gameTicksPerSecond` is the lobby's Game Speed (`gameCfg.gameSpeed`), limited to 2..16
  at `0050C873`. The simulation's own ticks-per-second constant (`[006F2590]`, 4) is separate: it converts game time and
  does not pace the loop.
- **A tick does not depend on the wall clock.** `collectGameActions` called directly delivers a further tick with the
  same inputs as a paced one. So a local match can be advanced faster than its pace without changing what happens in
  it.

Status: the three functions and the limit: Verified statically. The last statement: Verified at runtime by AAO for one
fixed-seed match of 5,943 ticks, whose diagnostic records were identical at the native pace with frames drawn (14.8
ticks a second) and with further ticks delivered through `collectGameActions` and no frames drawn (about 2,600 ticks a
second). **Open:** other maps and longer matches; network play, which has its own interface, was not examined.

### 5.14 Entering a Skirmish without the mouse

- No command-line argument starts a Skirmish (`-level` loads a campaign level).
- The main menu enters the Skirmish lobby through `00538AC0`: the lobby window, button action 21, the local player's
  row and the first computer keeper. The lobby's Start is button action 90 of the front end's button handler, which
  copies the rows into the game configuration and goes to the game component.
- The 3D front end is a level of its own (play mode 5, `FrontEnd3DLevel`). Its menus change at the end of a camera
  flight (`g_pathAnimationEndSwitch`); in a window that is neither active nor drawn the flight was not seen to end, and
  the lobby could be entered all the same.
  - The menu's tick executes the pending change only once the camera has left its path mode (`CCamera +0xDA8` not
    18), and an inactive window draws no frame (`0059D760`). **Inference:** the camera follows its path in the
    drawing step; the camera's own code was not read.
  - Entering the lobby in the middle of the flight, half a second after the front end began, gave matches identical
    record by record to those entered ten seconds later (eight fixed-seed matches).
- What the lobby itself needs of the front end is small: the window objects, `00542570` (the map list with every map's
  header, the lists of rooms, spells, doors, traps and creatures, the stored level settings) and `00538AC0`. The art,
  the title and the level serve the screen. Status: Verified statically; not run.
- Button action 21 opens the lobby with a map drawn at random (`0053EF60`: the map's Skirmish flag and two players or
  more) and reads its settings at once. `CFrontEndComponent::loadLevel_data` (`00541AA0`) reads a map's own rules,
  `<map>Globals.kld`, into the world's tables, which are allocated with a level (`0051E2C0`); without that file it
  leaves them alone. Status: Verified statically.
- At every start the choice of the front end measures the processor's speed (`MyWindow::getCpuSpeed`, `00559790`) in
  two busy loops of 500 ms. Status: Verified statically.
- The game makes its window anew after a return of the activation: a deactivation sets a flag, and the next
  activation requests the re-creation (`callActivateCallbacks`, `recreateRequest`; `CWindowTest::create` runs again).
  Code that sets the window's activation flag at creation therefore acts at every return of the focus.

Status: Verified statically (Flame's C++ of the front end and of the window code, and the EXE) and at runtime by AAO's
automated match runner (matches started through these two entries on maps of two and three keepers; the window's
re-creation seen in a watched match). The camera inference is labelled above.

---

## 6. Hero Gates, hero parties and gate collapse

Sources: the EXE (static reading), the map files of the original installation (`<Level>Map.kld`, `Things.kld`,
`Triggers.kld`, `Players.kld`), whose trigger and party data AAO decoded for every original level, and AAO's match logs.
Where AAO's decoding relies on field meanings it did not re-verify in the EXE, this section says so and links
Netherhold's research ([hero parties](https://github.com/franjom/netherhold/blob/b4a1049bc43d05e2d89db489e4c0b0a8c1bc478f/docs/research/hero-parties-and-effect-generators.md),
[trigger semantics](https://github.com/franjom/netherhold/blob/b4a1049bc43d05e2d89db489e4c0b0a8c1bc478f/docs/research/trigger-semantics.md),
[action points](https://github.com/franjom/netherhold/blob/b4a1049bc43d05e2d89db489e4c0b0a8c1bc478f/docs/research/action-points.md)).

### 6.1 How a gate and its invasions are defined

- **A gate is a room**, placed by a `ROOM` thing and by the gate terrain of the map: terrain 33 for
  `Hero Gate [ 2x2 ]` (room 20) and 37 for `[ 3x1 ]` (room 23), with the tile and final gates of the campaign (rooms 18
  and 19). It is never functional and **spawns nothing by itself**. Status: Verified statically (data).
- **Invasions are trigger actions** of the level's script: `CREATE_HERO_PARTY` (a party slot and an action point)
  creates one of the level's sixteen hero parties at the action point; `CREATE_CREATURE` creates single creatures, for
  any player (Siege's gate reinforces keeper 4). What starts them is a condition of a trigger tree rooted at the level, a
  player, a party, a placed creature or an action point; the original maps use level time, timers, flags, a creature's
  death, a party's losses, creatures gathering in an area and claims of an area. Status: AAO's decoding of the maps.
- **Third-party readings, not re-verified by AAO:** where on a 2x2 gate the party members appear; that a fixed party
  spawned twice is two parties; the repeat-count rules that make an action one-shot or repeating; the meaning of a party
  member's objective byte (kill a fixed player, patrol an action point, steal gold, kill creatures, wait), the leader and
  follower flags and the "destroy rooms" flag; the strongest-player choice of a "kill player 0" objective. See the
  Netherhold records linked above. AAO found that **no original map uses a "kill player 0" objective**: every target is a
  fixed player or an action point.
- **Party composition and levels** are fixed in the map for the parties of every original map (type 0). Random invaders
  (types 1 and 2) occur only in the My Pet Dungeon levels. Status: AAO's decoding of the maps.

### 6.2 How a gate collapses

- **Only by a trigger action**: `COLLAPSE_HERO_GATE` (action 32, `005196BB`). What it does to the gate room and when its
  tiles become convertible is described in Netherhold's research. AAO found no engine rule that ties a gate to the land
  around it outside such a trigger.
- **The usual condition.** In 62 of the 67 collapses of the original maps the condition is `AP_CLAIM_PART_OF` or
  `AP_SLAB_TYPES` on an action point that covers the gate and the ring of tiles around it (16 tiles for a 2x2 gate, 15
  for a 3x1), with `== 12` or `>= 12`: **the gate falls when a keeper owns 12 tiles of its ring**. Four are timed or
  flag-driven collapses of campaign levels and one is `AP_CLAIM_ALL_OF`. Status: AAO's decoding of the maps.
- **The condition in the EXE.** The action point evaluator `004B0D70` dispatches on the condition type (record byte
  `0x0E`): 40 `AP_CLAIM_PART_OF` and 42 `AP_SLAB_TYPES` call `004B07E0(player = byte 1, terrain = byte 2)` and compare its
  count with the value through `00519980`; 41 `AP_CLAIM_ALL_OF` compares the count with the area. `004B07E0` counts the
  tiles of the action point whose terrain is Ownable (`MyTerrainDataObj +0x17B` bit `0x4`) and whose owner (tile word
  +8, low 12 bits) is the given player; with a terrain as well, tiles of that terrain. **With player 0 and terrain 0 it
  counts nothing and returns the area** (width × height). The comparator `00519980` maps its operator byte through its
  jump table at `00519A04`: 1 `<`, 2 `<=`, 3 `==`, 4 `>`, 5 `>=`, 6 `!=`. Status: Verified statically. Netherhold's
  independent reading of `004B07E0` reports the same short-circuit
  ([record](https://github.com/franjom/netherhold/blob/b4a1049bc43d05e2d89db489e4c0b0a8c1bc478f/docs/research/functions/004B07E0.md)).
- **The tiles a claim counts** are Ownable tiles owned by the claimer: claimed path, and reinforced walls the keeper
  owns. The gate's own tiles are not convertible before the collapse, so the 12 must come from the ring. **Open:**
  whether every ring tile can be owned in practice (a hero Reinforced Wall must be dug and the floor claimed).

### 6.3 Onslaught (keepers 3, 4, 5)

- **Gates.** Three 2x2 gates at (43,73) south, (73,43) east and (6,43) west, each closed by a hero door (door 4) at
  (40,72), (72,40), (8,40) and watched by a level 1 Dwarf waiting beside it. The south gate's tiles carry owner byte 5 in
  the map (the others 1), which puts that gate into keeper 5's room list (section 7); its `ROOM` thing says player 1.
- **The centre.** Five level 5 hero Salamanders wait at (35..45, 35..45), in a lava lake around a single tile at
  (40,40) that holds a magic item; the area is revealed to every player at the start.
- **Parties.** Parties 0, 1 and 2 are each two level 2 Knights (the leader carries 10 % gold), a level 1 Guard and a
  level 3 Elven Archer, every member with a kill-player objective. Party 0 comes from the south gate against keeper 3,
  party 1 from the east gate against keeper 4, party 2 from the west gate against keeper 5: each gate attacks the keeper
  nearest to it.
- **Schedule.** A timer starts with the level. At 320 s each Dwarf is ordered to kill its gate's keeper; when it dies,
  its gate's timer starts. From then, every 300 s while the gate's flag is 0, the gate's party is created and the timer
  starts again. The flag is set only by the collapse. **Each gate sends a party of four heroes every 300 s from its
  Dwarf's death for the whole match**, and parties accumulate if they are not killed. A gate whose Dwarf lives sends
  nothing. Unused: flags set by a keeper with 14,000 gold and by creatures gathering in the centre; no trigger reads
  them.
- **The gates cannot collapse.** Onslaught's three collapse conditions are `AP_CLAIM_PART_OF` with **player 0** and
  value 12 on 4 × 4 action points, operator 3 (`==`). `004B07E0` takes player 0 and terrain 0 and returns the area,
  16, without reading a tile, so `16 == 12` never holds whatever a keeper digs or claims. Status: Verified statically.
  Consistent with a play test by the AAO project, in which claiming round a gate did not destroy it (play observation,
  not in a log).
- **Confirmed in play** (Observed at runtime, one of AAO's match logs, 7,951 ticks, three computer keepers): the three
  Dwarves start fighting all three keepers at tick 1,525 and are dead by tick 1,921; between ticks 2,401 and 2,881
  exactly three parties appear (three Guards, six Knights, three Archers); from then the heroes grow at every cycle of
  about 1,200 to 1,440 ticks — 17 at tick 2,881, 25 at 4,321, 33 at 5,281, 41 at 6,721, 49 at 7,681 — also after two
  keepers were defeated by heroes: the gates of a defeated keeper keep sending parties. No gate collapsed; no keeper
  claimed a ring, so the match agrees with the never-met condition but does not test it.

### 6.4 No Man's Land (keepers 3, 4)

- **Gates.** Two 2x2 gates at (5,38) and (43,38) owned by the heroes, each inside a ring of 12 tiles of the heroes'
  claimed path, behind hero doors (8 and magic doors 6) and four traps (6) at (9..15, 36..42) and (34..40, 36..42).
- **Parties.** Party 0: a level 3 Knight leading two level 3 Guards and three level 2 Thieves; party 1: a level 3
  Knight leading level 3 and 4 Wizards and three Elven Archers of levels 2 to 3. Both leaders patrol the central band
  (3,33)–(46,46), an action point whose next waypoint is itself. **They are patrols, not an attack on a keeper**: a
  keeper meets them when it enters the band or when they wander near its land.
- **Schedule.** Player 3's tree and player 4's tree both create both parties at level time 0, so a match of two keepers
  starts with **24 heroes**, two of each party (Observed at runtime: 24 living heroes at tick 1, levels 2:10, 3:12,
  4:2). When six members of a party are down, its timer starts; player 3's tree creates party 0 again at 360 s of that
  timer and party 1 at 720 s, each **once**, unless that gate has collapsed.
- **Collapse.** Keeper 3 or keeper 4 owning 12 tiles of a ring collapses that gate and sets its flag, which cancels its
  respawn.

### 6.5 The original multiplayer maps with gates

| Map | Gates | Invasions | Targets | Collapse |
|---|---|---|---|---|
| Onslaught | 3 2x2 | every 300 s after each gate's Dwarf dies, for ever | the nearest keeper, fixed | never (player-0 condition) |
| No Man's Land | 2 2x2 | 2 patrols per gate at the start (doubled), one respawn each | patrol of the centre | 12 of the ring, either keeper |
| Patrol | 4 | patrols at the start, then up to four waves of four parties on scripted deaths | patrols, then fixed keepers | none |
| HeroCove | 3x1 | once each, when creatures gather in an area | keeper 3, keeper 4 | none |
| Hopping | 2x2 | once each, on flags; parties of eight level 5 heroes | fixed keepers | none |
| The Pass | 2x2 | on gathering and claims; one respawn 60 s after a party of eight is wiped | fixed keepers | none |
| TrapTime | 3x1 | at 500, 800, 1,100, 1,300 s, then a timer cycle | keeper 3 | none |
| Siege | 2x2 of keeper 4 | `CREATE_CREATURE`: four creatures for keeper 4 at 240 s unless keeper 3 has claimed 12 of its ring | none | 12 of the ring, keeper 3 |

The campaign levels use the same means, more often with collapses (59 of the 67) and timed waves; the My Pet Dungeon
levels use random invaders. **A gate may be decorative (no spawn at its action point), one-shot, repeated a fixed number
of times, or permanent; its parties may patrol or attack a fixed keeper; the trigger may be time, deaths, gathering,
claims or flags; and its collapse may be possible, impossible or absent. None of this can be read from the gate itself;
it is all in the level's script.** Status: AAO's decoding of the maps.

### 6.6 The original Master Keeper and gates

**No logic.** The computer player's code (`004F8150`..`00504D60`) reads neither the Good player, the hero party table,
action points nor any trigger, and calls no action point routine. Heroes reach its decisions only as hostile creatures:
the threat readers `004F9B90` and `004FA000` (the hostile test `004BF390` includes heroes) and the defence. Its only
contact with a gate is the nearest-room helpers, which count a gate in its room list as one of its rooms (section 7).
Status: Verified statically.

### 6.7 What a keeper may know of a gate

AAO's rules of map knowledge for a computer keeper separate two kinds of information. **Available** to a keeper: the
gate as part of the map (its terrain, room, tiles and ring, its doors and traps); the heroes as creatures (where they
are, their type, level, health, owner), so the arrival of a party near a gate, its strength and where it walks; the
keeper's own losses. **Not available** under those rules: the level's triggers and parties (spawn times, repeat counts,
member objectives, collapse conditions), a creature's job and target, and the action points (scripted areas, not map
terrain) — information a human player learns only by playing the map.

### 6.8 Uncertain points

- The meaning of the action point flags `0x4` and `0x8`.
- Whether a player's trigger trees run when its seat is empty (No Man's Land's player 4 tree doubles the parties in a
  two-keeper match; with only keeper 3 present it might not).
- **Inference:** the rate of 4 game ticks per authored second, from the No Man's Land log (720 s ≈ 2,880 ticks after
  the wipe) and consistent with the Onslaught match (320 s ≈ 1,280 ticks plus the walk); not read in the EXE.
- Whether every ring tile can be owned in practice.

---

## 7. Special map rooms a keeper owns

On Onslaught the map places the south Hero Gate's four tiles at (43..44, 73..74) as terrain 33 owned by player 5, and
the engine makes them a room of type 20 (`Hero Gate [ 2x2 ]`) in keeper 5's room list; it is never functional. It is the
gate the heroes' invaders come through, inside the heroes' base, not land of the keeper. The room types of special map
rooms (Hero Gates 18–21 and 23, Hero Stone Bridge 22, Mercenary Gate 24, Crypt 26) lack the room definition's Buildable
flag (`+0x43D` bit `0x80`); of the rooms without it, only the Portal (3), the Dungeon Heart (5) and the Hero Portal
(`0x19`) belong to a keeper's dungeon. The native nearest-room helpers (`004FD660`, `004FCBD8`, `00501C10`) take every
room of the keeper, the gate included; the original Master Keeper is not affected on Onslaught because the Portal it
schedules is nearest to its Heart. Status: Verified statically (data and code); Observed at runtime in AAO's match logs.
Details: [engine-mechanics-world.md](engine-mechanics-world.md).

A special room's tiles and the Imps. On Hopping a keeper's creatures walk over the three tiles of a `Hero Gate [ 3x1 ]`
(terrain 37, room type 23) into the fort behind it, and for the rest of the match no Imp claims the gate's tiles or the
floor behind them, although Imps are idle; the fort's mirror image was claimed by the other keeper through its door.
Status: Observed at runtime (one match log, with the map's file). That no player can own a special room's tile is an
Inference: the engine's claim test was not read.

---

## 8. The original cheat codes

- **Entry.** Ctrl+Alt+C opens the code entry (`0040A600`), which refuses to open while the play mode is 3 (network).
  The typed text is matched in `CDefaultPlayerInterface::onWmChar` (`0040A680`) against the eight strings of the table at
  `0068F550`; a match plays sound `0x133` and calls `CDefaultPlayerInterface::applyCheatCode(index)` (`0040A760`;
  `BOOL applyCheatCode(BOOL)` in Flame).
- **`applyCheatCode`** submits ordinary synchronised game actions for the local player through
  `CDefaultPlayerInterface::pushAction` (`004346E0`), the path of every keeper command, so the world applies them on a
  later turn as it applies the player's own commands:

| Index | Code | Action (handler) | Effect |
|---|---|---|---|
| 0 | show me the money | `0x43`, 100,000 (`00505A10`) | gold into the player's Treasuries (and Heart), **limited by their free storage** |
| 1 | now the rain has gone | `0x4B` (`00505D70`) | every tile revealed, **for the local player only** |
| 2 | feel the power | `0x4E` (`00505E20`) | every creature of the player raised to level 10 |
| 3 | this is my church | `0x45` (`00505AD0`) | every room type made available (state 3) |
| 4 | fit the best | `0x46` and `0x47` (`00505B30`, `00505BB0`) | every trap type (except those with flag `0x8000`) **and every door type** made available |
| 5 | i believe its magic | `0x48` (`00505C30`) | every keeper spell made available |
| 6 | do not fear the reaper | `0x54` (`005060E0`) | `CPlayer::fun_4BE630(2)`: the player's status (`+0x19A`) set to won; **refused by the original in a network game** |
| 7 | ha ha thisaway ha ha thataway | `0x44`, 100,000 | mana (`CPlayer::addMana`, `004C19C0`), **capped at the keeper's maximum** (`+0x10EA`) |

- **No switch, no separate trap code.** `gameCfg.useCheats` is never read: the original has no switch for the codes.
  There is no separate trap or door code: "fit the best" is the only one for either. The original has no code for
  creatures other than the level, for research or for the hand.
- **Fields an outcome can be read from** (Flame headers): `CPlayer` money `+0x7E`, mana `+0x82`, status `+0x19A`, the
  room, door, trap and keeper spell information lists (`+0x56/+0x5A`, `+0x5E/+0x62`, `+0x66/+0x6A`, `+0x6E/+0x72`,
  state 3 available), `ownedCreature_first` and the creature level `CCreature +0x403`; the map tile's `0x2000` bit
  (revealed).

Status: Verified statically. AAO's Cheats & Sandbox has the game module call `applyCheatCode` itself, so every effect, limit and refusal is the
original's ([source](../../src/cheats.h), [implementation](../../src/cheats.cpp)). Names: Flame's map (DiaLight).
Cross-reference:
[Netherhold record 0040A760](https://github.com/franjom/netherhold/blob/b4a1049bc43d05e2d89db489e4c0b0a8c1bc478f/docs/research/functions/0040A760.md).

---

## 9. Temple sacrifices

A creature dropped by the Hand of Evil on a Temple's pool, or a keeper spell offered there, is an offering. The Temple
remembers its last three offerings, and when they end in one of the recipes of the game data, the recipe's reward
appears in the Temple. The original computer player has no logic of its own for it.

**Recipes: the game data.** `Data\editor\GlobalVariables.kwd` holds the recipes as variable id 43, 16 bytes each: the id
(4 bytes), three items of (type byte, id byte), the reward type (byte), a speech value (byte) and the reward value (4
bytes). Item types: 1 creature, 2 object, 3 keeper spell. Reward types: 1 creature, 2 object, 3 gold, 4 mana; the 1.7
data use 1 and 2 only. 1.7 ships 44 recipes; no map file of the 66 original maps adds one. At a level's start the world
copies them into `CWorld +0x2E70` (128 records of 34 bytes; count byte `+0x731B`; appended by `0050F7E0`, reset by
`00509C2E` and `00513AF2`). Status: Verified statically (data and code).

| # | Offerings, in order | Reward |
|---|---|---|
| 1 | Vampire, Vampire | Bile Demon |
| 2 | Troll, Troll | Warlock |
| 3 | Salamander, Salamander | Mistress |
| 4 | Dark Elf, Dark Elf | Troll |
| 5 | Warlock, Warlock | Goblin |
| 6 | Rogue, Rogue | Salamander |
| 7 | Skeleton, Skeleton, Firefly | Dark Elf |
| 8 | Black Knight, Black Knight | Vampire |
| 9 | Bile Demon, Bile Demon | Rogue |
| 10 | Mistress, Mistress | Skeleton |
| 11 | Guard, Mistress | Black Knight |
| 12 | Black Knight, Warlock, Firefly | Imp |
| 13 | Black Knight, spell Turncoat | Knight |
| 14 | Goblin, spell Create Imp | Dwarf |
| 15 | Bile Demon, Salamander, spell Tremor | Giant |
| 16 | Warlock, spell Inferno | Wizard |
| 17 | Dark Elf, spell Sight of Evil | Elven Archer |
| 18 | Mistress, spell Create Gold | Thief |
| 19 | Vampire, Guard, spell Heal | Monk |
| 20 | Mistress, Firefly, spell Thunderbolt | Fairy |
| 21 | Rogue, Dark Elf, spell Call to Arms | Guard |
| 22–37 | Imp, then one of Bile Demon, Giant, Warlock, Dark Elf, Salamander, Mistress, Fairy, Skeleton, Troll, Black Knight, Thief, Guard, Knight, Wizard, Rogue, Elven Archer | a crate, in that order: Gas, Boulder, Sentry, Alarm, Fireburst, Lightning, Freeze, Fear, Trigger and Spike traps; Wooden, Braced, Steel, Magic and Secret doors; Barricade |
| 38 | Monk, Monk, Monk | special Mana Boost |
| 39 | Thief, Thief, Thief | special Increase Gold |
| 40 | Dwarf, Dwarf, Mistress | special Make Safe |
| 41 | Mistress, Mistress, Fairy | special Make Happy |
| 42 | Black Knight, Black Knight, Dark Elf | special Make Unhappy |
| 43 | Bile Demon, Dark Elf, Mistress | special Receive Imps |
| 44 | Bile Demon, Giant, Guard | special Stun Imps |

No recipe rewards a keeper spell: spells are ingredients only.

**The pool.** A Temple (room type `0xD`) tile all eight of whose neighbours belong to the room (map element byte `+0xC`
`0xFF`) is a pool tile: a 3 × 3 Temple has one, a 5 × 5 Temple nine. `MyMapElement::sub_454110` (`00454110`) returns 1
for exactly these tiles of a Temple. The furnishing `004F1240` puts the rim objects on them and, on a pool tile whose
eight neighbours are pool tiles (a 5 × 5 Temple and larger), the hand idol. The navigation test `0040F6B0` leaves pool
tiles out, so a creature does not walk in by itself. Status: Verified statically; that only a drop makes an offering is
Inference.

**A creature offered.** A dropped creature lands in its keeper state `0046EAB0`; on a room tile `CCreature::fun_4E8DA0`
gives it the room definition's drop state (room definitions at `006A1E9F`, 41 bytes each: for the Temple `+0x19` =
`0x65` for the keeper's own creatures, `+0x1D` = `0x65` for another player's, such as a prisoner). State `0x65` runs
`00472930`:

1. it asks that the creature stands in a Temple (`00453A20`, `0xD`);
2. on ground with a height (`004545C0` non-zero) a creature whose owner owns the Temple goes to state `0x67`, prayer.
   `004545C0` answers 0 for a pool tile of a Temple, wherever in the tile the creature stands, and never 0 for a rim
   tile, so this is the rim;
3. otherwise the creature is offered: `CRoom::sub_4F1600(1, creature type +0x36F, level +0x403)` records it, a sound
   plays, its flags `+0x3E6` lose `0x20` and gain `0x40`, and its virtual slot `+0x20` is called. That slot is
   `setHealth0` (`004B2AD0`); the creature collection tick (`004B7830`) then removes it (`removeCreature` `004B7A20` →
   `CCreature::_reset` `00487C70`): it leaves its owner's list, its owner's counter `+0x173` is not raised (flag `0x40`),
   and a Portal arrival gives its place back (see [The Portal limit](#9-temple-sacrifices) below). **The creature is
   consumed before any recipe is tested;**
4. the recipes are tested (`004F1660` for each record); the first that matches is paid (`004F1780`); without a match the
   world posts message `0x47` to the Temple's owner.

No test of the creature's owner, mood, health or keeper kind exists in `00472930`, `004F1600`, `004F1660` or `004F1780`.
Status: Verified statically.

**When a dropped creature is not offered.** The landing gives the drop state inside one handler call (state 76 → 1 →
`0x65`), and the offering runs at the creature's **next** tick, at the first run of `00472930`, with no timer. A
creature dropped on a pool tile of its owner's Temple is therefore not offered when:

- **the Temple is full at the landing.** State `0x65` belongs to the Temple's state group, whose enter function
  `0047B8C0` asks for a place (`CRoom::sub_4E53B0`: used `+0x6B` + 1 not above the capacity `+0x67`). A Temple's
  capacity is the number of its **non-pool** tiles: 8 for a 3 × 3 Temple, 16 for a 5 × 5 one. Every creature praying
  or waiting there holds a place. A refused creature is left in state 1 and message `0x2A` goes to the owner;
- the creature has a running casino timer (`+0x3F2`), is dying, or is a worker (workers never get a room's drop state);
- it lands on a rim tile (no drop state at all);
- **something replaces state `0x65` before the next tick**: the Call to Arms recruit walk `004BDDA0`, for a creature
  that does not carry `0x100000` yet ([2.3](#23-how-it-recruits)); a fight; or the mood job of an unhappy or angry
  creature, which runs before the state's handler (only while no call of the owner stands).

Hunger, sleep, pay and low health cannot be the cause: the needs routine starts nothing for 5 seconds after a landing
on a room tile. The engine keeps no lock on a creature that was not offered; it can be picked up and dropped again at
once.

Status: Verified statically (the chain, the capacity, the conditions of each replacement). Inference: how often the
recruit walk falls into the one-tick window (the tick order of the banner and the creature was not read). Open: the
conditions under which a fight starts at the Temple.

**An object offered.** `CObject::state4_49F600` records an object lying on a pool tile as `(2, object type)`; an object
with data flag `+0xF4 & 0x40` (gold) is not recorded and message 7 follows. Status: Verified statically.

**A spell offered.** Game action `0x87` (registered at `006A5634`, handler `005133A0`) records `(3, spell id)` for the
room at the action's world position. Its only emitter is the player interface: `CDefaultPlayerInterface::handleLeftClick`
(`00408A9F`, `00408B60`) emits it **instead of the cast** when a spell is selected and the clicked tile is a Temple
interior tile. Before it, the interface requires the spell's cost (`004BE560`) to be within the keeper's mana
(`004C1740`); the Temple branch requires a pool tile of a Temple and tests neither the Temple's owner nor the spell's
research state. **Nothing is charged**: the interface only pushes the action, and the handler calls only `getRoom`,
`004F1600`, `004F1660`, `004F1780` and the message queue, with no mana, owner, room-type, research or availability test.
Status: Verified statically (a runtime confirmation is open).

**Matching.** Each Temple keeps a ring of three offerings (`CRoom +0x49`, 3 × 6 bytes; newest slot `+0x5B`, next slot
`+0x5C`, count `+0x5D`, at most 3). `004F1660` takes the recipes in data order and the first match wins: it needs at
least as many offerings as the recipe has items, and the i-th newest offering must equal the recipe's item N−1−i in type
and id. **The order is exact, only the newest N offerings count, and the level is never compared.** A miss keeps the
ring: the offering stays and can complete a later recipe. Status: Verified statically. AAO's own model of the record
(`004F1600`: the slot written, the next slot `(slot − 1) mod 3`, the count at most 3) and of the match (`004F1660`)
agrees with the machine code on random rings and recipes (equivalence test, 0 differences).

**The reward (`004F1780`).** The ring is cleared first. The reward's place is drawn: `CRoom::fun_4E4D90` (`004F1792`)
takes one value from the game's random generator (`randomInt` `005558D0`, at `004E4DC3`), takes that tile of the room's
tile list and steps on while the tile is a pool tile, so the reward appears at a **random non-pool tile** of the Temple,
not at the drop point. Jump table `004F1928`: (1) a creature, `createCreature2(type, the Temple's owner, that tile)`,
raised (`0048B120`) to max(1, the integer average of the offered creatures' levels), at most 10, state `0x6A`; (2) an
object, `createObject`, owned by the **neutral player**; (3) gold, `CPlayer::moneyRoom_4BA420`; (4) mana,
`CPlayer::addMana` and the player's statistic `+0x10EE`. Then the room's effect plays and message `0x47` carries the
recipe's speech value. There is **no punishment** (a wrong offering only loses the creature) and **no timer or
cooldown**: the counters `+0x5E` and `+0x5F` of the Temple's tick drive its effects only. Every reward draws one random
value, whatever its kind; the offerings themselves (`004F1600`, `004F1660`) draw none. Status: Verified statically.

**Known defect.** For a creature reward `004F1660` divides the level sum by the number of creature items
(`idiv` at `004F1749`); a recipe rewarding a creature without any creature item would divide by zero. No 1.7 recipe is
such. Status: Verified statically.

**The Portal limit.** The Portal limit counts only creatures with state flag `+0x3E6 & 2`, set by the Portal spawn alone
([Engine mechanics of the world, 4.4](engine-mechanics-world.md#44-the-portal-creature-limit)). A creature reward is made
by `createCreature2` (`004F1805`), so **it never counts against the limit**, and it takes nothing from the creature pool.
An offered Portal arrival gives its place back when it is removed, and its type's pool record gets one back; an offered
Imp, hero, Graveyard Vampire, Skeleton or earlier reward gives nothing back. So two Portal Trolls offered for a Warlock let
two more creatures come through the Portal, and the Warlock is outside the limit. Unlike a Portal expulsion (which sets
the type's entrance modifier, `004DC7E0`), an offering does not keep the type from coming again. Status: Verified
statically.

**The original computer player.** It never emits action `0x87` and has no recipe logic. It drops creatures in a Temple
only on its angry-creature disposal (`004F9520`, Temple slab method and fallback; see [creatures.md](creatures.md)) and on
its prisoner step (`005006D0`, value 3), whose Temple centre is a pool tile of a 3 × 3 or 5 × 5 Temple, so those drops
are offerings (Inference, strong). The Master Keeper preset enables neither. The drop decides nothing in the engine: the
landing state does, so a drop by the computer player's hand is treated as a human's (Inference, strong; no keeper-kind
test was found). The interface's own drop test `CDefaultPlayerInterface::checkAllowToDrop` (`0040D8F0`) is not on a
computer player's path; among others it refuses a creature with `+0x3EA & 0x100` on Prison, Temple and Combat Pit
interior tiles. Status as stated.

**Open.** A runtime confirmation of the whole chain (a computer player's drop, a miss, the count dropping in the same
tick, the reward's level and tile, a spell offered without mana); whether the spell panel lets a spell that is
researchable but not researched be selected and offered; how the Skirmish setting `max_creatures` relates to creatures
outside the Portal limit; what a drop on a 5 × 5 Temple's idol tile does; the meaning of value 4 in a map's room
availability; the speech values of message `0x47`.

Provenance: AAO's reading of the machine code and the 1.7 data. Netherhold describes the same mechanics
([record](https://github.com/franjom/netherhold/blob/b4a1049bc43d05e2d89db489e4c0b0a8c1bc478f/docs/research/sacrifice.md));
the statements above stand on AAO's own verification, and agree with it. Names: Flame's map (DiaLight).

---

## Appendix: game data tables

### Creature type ids (`Creatures.kwd`)

A 56-byte header and 46 records of 5,449 bytes; the name is at the record's start and the type id at byte 3,915; the id
equals the record's position. Status: Verified statically (data).

| Id | Creature | Id | Creature | Id | Creature |
|---|---|---|---|---|---|
| 1 | Imp | 17 | Elven Archer | 33 | Elite Goblin |
| 2 | Prince Tristran | 18 | Thief | 34 | Elite Warlock |
| 3 | Bile Demon | 19 | Monk | 35 | Elite Troll |
| 4 | Mistress | 20 | Fairy | 36 | Elite Dark Elf |
| 5 | Warlock | 21 | King Reginald | 37 | Elite Skeleton |
| 6 | Dark Elf | 22 | Black Knight | 38 | Elite Mistress |
| 7 | Goblin | 23 | Dark Angel | 39 | Elite Salamander |
| 8 | Vampire | 24 | Rogue | 40 | Elite Rogue |
| 9 | Skeleton | 25 | Guard | 41 | Elite Bile Demon |
| 10 | Troll | 26 | Prince Felix | 42 | Elite Vampire |
| 11 | Salamander | 27 | Horny | 43 | Elite Black Knight |
| 12 | Firefly | 28 | Stone Knight | 44 | Elite Dark Angel |
| 13 | Knight | 29 | Lord Of The Land | 45 | Maiden Of The Nest |
| 14 | Dwarf | 30 | Royal Guard | 46 | Jack |
| 15 | Giant | 31 | Prince Balder | | |
| 16 | Wizard | 32 | Elite Firefly | | |

"Elite" stands for the data's "Unique" forms. Flame's `CCreature_types` names the types 1 to 44 only. **Open:** what
record 46 "Jack" is.

### Keeper spells (`KeeperSpells.kwd`)

Records of 406 bytes after a 56-byte header: cost at +284, drain at +226, id at +238, research time at +216. Research
time 500 and bonus research 1,500 for each spell. Status: Verified statically (data).

| Id | Spell | Mana cost | Drain |
|---|---|---|---|
| 1 | Sight Of Evil | 5,000 | |
| 2 | Possession | 500 | 25 |
| 3 | Call To Arms | 10,000 | 90 |
| 4 | Create Imp | 1,500 | 7 |
| 5 | Summon Horny | 100,000 | |
| 6 | Thunderbolt | 6,000 | |
| 7 | Turncoat | 20,000 | |
| 8 | Tremor | 30,000 | |
| 9 | Inferno | 50,000 | |
| 10 | Heal | 5,000 | |
| 11 | Chicken | 10,000 | |
| 13 | Create Gold | 15,000 | |
| 14 | OneShotReaper | not recorded | |

No spell has id 12. Heal carries the friendly-target flag (spell data +0x54 bit `0x8`; flag byte `0x08` in the file).

### Thing types (`CThing +0x12`)

0 creature (`004872C0`), 1 shot (`004AACAC`), 2 object (`0049B1DC`), 3 trap (`CTrap::init`, `004A795A`), 4 door
(`004A508D`), 6 dead body (`004B0F3A`). Status: Verified statically.

### Special objects (`Objects.kwd`)

Data flag byte `+0xF4` (file offset 836 of a record), bit 4 marks specials: objects 7, 117 to 129 and 140. Names: 117
Increase Level, 118 Reveal Map, 119 Make Safe, 120 Destroy Walls, 121 Increase Gold, 122 Mana Boost, 123 Stun Imps, 124
Receive Imps, 125 Make Happy, 126 Make Unhappy, 127 Kill Creatures, 128 Heal All, 129 Locate Hidden Land, 140 Transfer
Creature. Other flags: 8 the Spell Book (carried to the Library, `00466CB0`), `0x10` crates (to the Workshop), `0x40`
gold. Status: Verified statically (data and code).

---

## Sources

- Flame by DiaLight: address map
  [`mapping/DKII_EXE_v170.sgmap`](https://github.com/DiaLight/Flame/blob/f6e2a3d385bf2e6e95dc70cab88aa387bb7659d9/mapping/DKII_EXE_v170.sgmap)
  (names and declarations) and the reconstructed tick in
  [`src/dk2/MyComputerPlayer.cpp`](https://github.com/DiaLight/Flame/blob/f6e2a3d385bf2e6e95dc70cab88aa387bb7659d9/src/dk2/MyComputerPlayer.cpp)
  (upstream version; AAO patches this file).
- Netherhold, an independent reading of the same executable:
  [keeper AI overview](https://github.com/franjom/netherhold/blob/b4a1049bc43d05e2d89db489e4c0b0a8c1bc478f/docs/KEEPER_AI.md)
  and the records linked in the sections above. AAO's statements stand on AAO's own verification; Netherhold's
  statements that AAO did not re-verify are given as links only.
- OpenKeeper: layouts of the KWD files (format reference, no code taken).
- AAO source: [`src/native_ai_reconstruction.cpp`](../../src/native_ai_reconstruction.cpp) (reconstructions of the
  battle step, the attack response and the Call to Arms removal), [`src/engine_guards.h`](../../src/engine_guards.h)
  (the guard of `005090C0`), [`src/cheats.h`](../../src/cheats.h) and [`src/cheats.cpp`](../../src/cheats.cpp) (the
  cheat table), [`src/match_seed.h`](../../src/match_seed.h) (the starting random state),
  [`tests/native_ai_equivalence.cpp`](../../tests/native_ai_equivalence.cpp) (AAO's equivalence test).

---

Part of the [Dungeon Keeper II — Native Engine Reference](README.md) by GeroyAnekdotov, Advanced AI Overhaul. Text
licensed under [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/); see [Licence](README.md#licence) for what it covers.

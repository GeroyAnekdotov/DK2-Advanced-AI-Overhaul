# Defence and combat

This chapter covers the original computer keeper's response to threats and its conduct of a fight: the two threat
readers that turn a message about an attack into a "respond to attack" event task, the local strength measure they
and the attack planner share, the attack response that serves those tasks, the battle step that runs while any of
the keeper's creatures fights, and the Sight of Evil step.

The functions fit together as follows. The keeper's message handler `004FA400` hands messages 1, 6, 12 and 47 (a
threatened tile) to the position threat reader `004F9B90` and message 34 (an attacked room) to the room threat reader
`004FA000`. Each reader weighs the hostile against the allied strength around the place with the local strength
`004FAC40`, writes an event task into one of three slots and sets the keeper's fight flag. The keeper tick `00500C20`
serves every event task of kind 1 with the attack response `004FE0B0`, which lifts fighters to the place or, for a
negative threat, recalls creatures to the Dungeon Heart. While the fight flag is set the tick calls the battle step
`00503060`, which clears the flag, sets it again for every creature in a fight state, may cast the Call to Arms at a
fighter and may cast one keeper spell per call. The Call to Arms then belongs to the attack management and its removal
test, described in [Attacks](offence.md). The Sight of Evil step `005003A0` is a separate, native tick step.

| Address | Function | Status |
|---|---|---|
| [`004F9B90`](#004f9b90--position-threat-reader) | Position threat reader | Reconstructed and equivalence-verified |
| [`004FA000`](#004fa000--room-threat-reader) | Room threat reader | Reconstructed and equivalence-verified |
| [`004FAC40`](#004fac40--local-strength) | Local strength | Reconstructed and equivalence-verified |
| [`004FE0B0`](#004fe0b0--attack-response) | Attack response | Reconstructed and equivalence-verified; Flame's C++ compared |
| [`00503060`](#00503060--battle-step) | Battle step (the tick's fight branch) | Reconstructed and equivalence-verified |
| [`005003A0`](#005003a0--sight-of-evil-step) | Sight of Evil step | Native, read by AAO |

Shared state, engine services and the fight flag are described first, because every entry refers to them. Offsets
named `+0x...` without a class are offsets of the computer player structure (`MyComputerPlayer` in Flame's map);
`CPlayer`, `CWorld` and `CThing` offsets say so. Positions are 20.12 fixed point (a tile is `0x1000`; the centre of
tile x is `(x << 12) + 0x800`).

## Shared state and engine services

### The "respond to attack" event tasks

| Item | Finding | Status |
|---|---|---|
| Count | Bits 18 to 21 of the keeper's flags dword (`+0`) hold the number of pending event tasks; a new task is written only while the count is below three (the flags masked with `0x3C0000` compared unsigned with `0xC0000`) | Verified statically; confirmed by the equivalence test of `004F9B90`, `004FA000`, `004FECE0` |
| Current slot | Bits 14 to 17 hold the current event task. A new task goes into slot (count + current) modulo 3, an unsigned division | As above |
| Record | Eight bytes per slot at `+0x5A + 8 × slot`: the signed threat word at +0, a word at +2 (written 0), the tile x at +4 and y at +6 | As above |
| Kind | A dword per slot at `+0x22 + 4 × slot`; kind 1 is "respond to attack", which the tick serves with `004FE0B0` | As above |
| Finishing | When a response ends, the next slot becomes the current one (modulo 3) and the count falls by one | Reconstructed in `004FE0B0` |
| Writers | `004F9B90`, `004FA000` and the attack management `004FECE0` (after a Call to Arms) | Verified statically |

A reader that finds a negative balance may write threat 0 and a tile into the slot without making it a task (the
count is taken back and the kind dword is not written). The slot's bytes then change although no task exists.

### Keeper flags used in combat

| Bit | Meaning | Status |
|---|---|---|
| `0x8` | The fight flag (Flame's name `MCPF_FightGoingOn`). Set at `004FA520` and `004FA3E3` (the message handler), at `004F9FE8` (`004F9B90`) and at `005030AA` (the battle step); cleared only at `00503070`, the start of the battle step | Verified statically |
| `0x40` | A player attacked the keeper; that player's tag is at `+8`. Set by the threat readers, read and cleared by the attack planner in its attacker mode | Verified statically |
| `0x80` | The keeper's Call to Arms stands (Flame's `MCPF_CallToArmsInUse`). Set only at `004FED6D` (attack management) and `0050327B` (battle step), cleared only at `004FF1F9` (removal test) | Verified statically |
| bit 30 | The position threat reader counts traps in the hostile strength | Verified statically |

### The fight flag and Combat Pit sparring

- **One reader.** The tick tests the fight flag at one place (`00500E8E`–`00500E95`): set, it calls the battle step;
  clear, it runs the Imp creation (`00500EB0`–`00500FA8`). No other function of the computer player reads the bit.
  **Verified statically.**
- **Sparring sets it.** The Combat Pit posts the keeper's fight message (message 6) for a sparring pair (`0045EBFA`),
  as a real fight does, and the message handler sets the flag for every message 6. The battle step sets it again for
  every creature in state group `0x16` (fight states 199 to 203), without testing the Combat Pit fighter flag
  `0x8000` of `CCreature +0x3E6`. With a Combat Pit in use the flag therefore stands almost without interruption, and
  the tick's Imp creation is not reached while it stands. **Verified statically; observed at runtime** in AAO's match
  logs (a keeper with sparring creatures had the flag set at nearly every sample).
- **What tells sparring from a battle.** Not the state (199 and 200 occur in both). The attack target of a sparring
  fighter is its partner, a creature of the same keeper; the Combat Pit prefers a hostile creature standing on its
  floor as the opponent (`004D81F0`). **Verified statically.**
- **Routines that skip fighters.** The battle list `00504F00` takes no fighter whose state flag `0x8000` is set. The
  routines that move creatures by hand pass over every creature of state group `0x16`, sparring included: the Call to
  Arms recruit walk (`004BDEB8`), the attack response (`004FE4CF`), the training moves (`004FF790`, `004FF946`) and the
  wounded retreat (`004FF371`, `004FF431`). **Verified statically.**
- **Attacking spells at own creatures.** The battle step takes the owner of the fighter's target (`CCreature +0x502`)
  for the enemy and does not ask whether that is the keeper itself. **Observed at runtime** in an AAO match log: three
  casts of Chicken by the step at the keeper's own creatures in and beside its Combat Pit.
- **Inference, not seen in play:** that the step's strength comparison can reach its threshold for a sparring pair and
  cast the Call to Arms at the keeper's own Combat Pit.

### Alliance and hostility tests

| Function | Contract | Status |
|---|---|---|
| `004BF3D0` `CPlayer::isAlly` | Answers 1 for the player's own tag; otherwise it returns the alliance byte `CPlayer +0x1AE + number` of the asked player's number as it is (any non-zero byte is "ally") | Contract-verified engine function (3 of 3 blocks) |
| `004BF390` (`CPlayer::fun_4BF390`) | Hostility: answers whether the alliance byte `+0x1AE + slot` is 0. In Skirmish and network games the start rules (`0050C800`) set the byte both ways between every player and the neutral player, so neutral creatures are never hostile there | Verified statically |

Both readers ask `004BF390` and `004BF3D0` of every player of the keeper's player list, so a player can be counted
on both sides only if its byte says so; the keeper itself is always an ally of itself.

### Keeper spell data and the spell wait

| Function | Contract | Status |
|---|---|---|
| `0050DD60` (`CWorld` virtual slot `0x110`) | The world's keeper spell data: entries of `0x7A` bytes at `CWorld +0x1604`, count at `+0x160C`. In an entry: flags at `+0x54` (`0x8` healing, `0x4` attacking, `0x10` never cast by the battle step), mana cost at `+0x58` | Contract-verified engine function (10 of 10 blocks) |
| `CWorld` virtual slot `0x114` | The number of keeper spells (`CWorld +0x160C`) | Verified statically |
| `004BE390` (`CPlayer::sub_4BE390`) | The time the player must still wait before it may cast a keeper spell again; 0 means no wait. The battle step treats every non-zero answer, a negative one included, as a wait | Contract-verified engine function (13 of 14 blocks; the fourteenth, `004BE3CE`, reads address 5 for a spell the player's table does not hold and is unreachable from the callers, which ask only for spells whose state they read from that table) |
| `004BAFA0` (`CPlayer::fun_4BAFA0`) | The state of a keeper spell for the player; 3 means it can be cast, 2 that it awaits research | Verified statically |
| `004BE560` | The mana cost of a keeper spell (Flame's name `GetNumberOfCreaturesOfType_SpellShot`, which does not describe it) | Verified statically |
| `CWorld` virtual slot `0x250` (`005177B0`) | Whether a keeper spell is cast on a thing rather than at a position (a byte of the table `006FCE40`) | Verified statically for the call; the table's contents are **Open** |

## Functions

### 004F9B90 — Position threat reader

| | |
|---|---|
| Flame name | `calcThreatLevel` (member of the computer player class) |
| Extent | `004F9B90`–`004F9FF5`, 1,126 bytes |
| Native signature | `int __thiscall calcThreatLevel(MyComputerPlayer *this, MyPlayerMessage *message)` — from Flame's map; AAO's machine check: consistent |
| AAO C++ | `aao::recon::positionThreat`, dispatcher `readPositionThreat` ([source](../../src/native_ai_reconstruction.cpp)) |
| Called by | `004FA400` message handler (`004FA513`, for messages 1, 6, 12 and 47, behind the handler's byte `+0x96` bit 3) |
| Calls | AI: `004FAC40` local strength; engine: `004C6460` `CPlayer::findRoomOfType`, `004BF390` hostility, `004BF3D0` `isAlly`, `005558D0` `randomInt`; world slots `0x1FC` (tile in bounds) and `0x208` (navigation bit 8 of a tile) |
| Profile fields read | `+0x4C3` imprisonment percentage, `+0x4DA` defensive threat superiority (word), `+0x4B2` bit 30 (answer without a tile of the keeper) |
| AAO configuration | `[reconstruction] position_threat` (acts only with `message_handling`); `[profile] imprison_percentage`, `[defence] threat_superiority`, `[defence] recall_when_outnumbered`; policy section `[defence.hero_combat]` |
| Status | Reconstructed and equivalence-verified (49 of 49 blocks; mutation check passed) |
| Provenance | Origin: AAO research. Names and declarations: Flame's address map (DiaLight). Cross-reference: Netherhold record [ComputerPlayer_ReadPositionAttack](https://github.com/franjom/netherhold/blob/b4a1049bc43d05e2d89db489e4c0b0a8c1bc478f/docs/research/functions/004F9B90.md) (its confidence: STRONGLY INFERRED) |

**Purpose.** Decides whether a threatened tile is worth answering and writes a "respond to attack" event task for
the keeper's ground nearest the place, or a recall task when the keeper is outnumbered there.

**Algorithm.**

1. When the keeper already has three event tasks, answer 0 and do nothing else.
2. When the keeper has a Prison (`004C6460`, room type `0xB`; only the answer is tested), redraw the imprisonment
   marks: for every creature of every player that `004BF390` calls hostile, one `randomInt(100)` (source line
   `0x542`) decides the keeper's bit (bit number − 1) in the creature's word `+0x3F7`: set when the draw is below the
   profile byte `+0x4C3`, else cleared. The keeper's player, its number and the byte are read again for each creature.
   For player number 0 the shift count is 31 and the word stays as it is.
3. The message's first datum (`+0x1F`) is the tile x and its second (`+0x23`) the tile y, both dwords. Walk the
   keeper's player list (`CPlayer +0x10FD`; first tag at its +0, next player at `CPlayer +0x3A`):
   - for a player hostile by `004BF390`, add its local strength within 10 tiles (`0xA000`) of the tile's centre,
     with traps when keeper flags bit 30 is set (read at each call); a hostile player with any strength there becomes
     the attacker (`+8` its tag, flag `0x40`), so the last such player of the list is recorded;
   - for every player that `004BF3D0` calls an ally (the keeper itself included), add its local strength within 4
     tiles (`0x4000`) to the allied sum.
4. Search the keeper's tile nearest the message's tile in a square of 5 tiles each way: the tile must be in bounds
   (slot `0x1FC`), slot `0x208` must answer 0 and the tile must belong to the keeper. The distance is the plain
   squared tile distance, with 32-bit cursors compared signed, a start limit of `0x19000` and the first of equals.
5. Raise the event task count. The balance is the hostile sum times the word `+0x4DA` (zero-extended; the 32-bit
   product wraps) divided by 100 as a signed number, minus the allied sum.
6. With a tile: a balance of 0 or more writes the task (threat = the balance's low word, the tile). A negative balance
   takes the count back and writes threat 0 and the tile into the slot without making it a task.
7. Without a tile: when the allied sum is not negative, `+0x4B2` bit 30 is set and the balance is above 0, the task
   is written with the negated allied sum as its threat, which is a recall (see `004FE0B0`); otherwise the count is
   taken back and threat 0 is written. In both cases the tile is the message's tile.
8. Set the fight flag (flag 8) and answer 1.

**Known defects of the original.**

- A found tile on row 0 or column 0 is taken for "no tile" (`004F9F09`, `004F9F11`); the reader then takes the path of
  a keeper without ground near the place. Latent on maps whose border rows are rock. Kept by AAO's reconstruction. Also
  recorded by Netherhold (as a site with zero x or y, not called a defect).
- A message datum of exactly `0x7FFFFFFA` makes the tile search's end the largest signed number; the signed end test
  never fails and the function never returns. The data are tile coordinates in play; this case was not run in AAO's
  equivalence test.

**AAO policy branches.** `[defence.hero_combat]`: when the hostile strength is the hero player's alone and the keeper
has nothing at stake near the place, no task and no attacker are written (the fight flag is still set). Under the
native policy the reconstruction is equivalent to the machine code.

**Open questions.** Who reads the imprisonment mark in `CCreature +0x3F7`, and so its effect in a fight, is not
identified.

### 004FA000 — Room threat reader

| | |
|---|---|
| Flame name | `fun_4FA000` (member of the computer player class) |
| Extent | `004FA000`–`004FA3F1`, 1,010 bytes |
| Native signature | `int __thiscall fun_4FA000(MyComputerPlayer *this, int)` — from Flame's map; AAO's machine check: the argument is the message pointer (same width as Flame's `int`) |
| AAO C++ | `aao::recon::roomThreat`, dispatcher `readRoomThreat` ([source](../../src/native_ai_reconstruction.cpp)) |
| Called by | `004FA400` message handler (`004FA500`, for message 34) |
| Calls | AI: `004FAC40` local strength; engine: `004BF390` hostility, `004BF3D0` `isAlly`, `005558D0` `randomInt`; world slots `0x1FC` and `0x208` |
| Profile fields read | `+0x4C3`, `+0x4DA`, `+0x4B2` bit 30 |
| AAO configuration | `[reconstruction] room_threat` (acts only with `message_handling`); `[profile] imprison_percentage`, `[defence] threat_superiority`, `[defence] recall_when_outnumbered` |
| Status | Reconstructed and equivalence-verified (43 of 43 blocks; mutation check passed) |
| Provenance | Origin: AAO research. Names and declarations: Flame's address map (DiaLight). Cross-reference: Netherhold record [ComputerPlayer_ReadRoomAttack](https://github.com/franjom/netherhold/blob/b4a1049bc43d05e2d89db489e4c0b0a8c1bc478f/docs/research/functions/004FA000.md) (its confidence: STRONGLY INFERRED) |

**Purpose.** The same decision as `004F9B90` for an attacked room of the keeper.

**Algorithm.**

1. When the keeper already has three event tasks, answer 0.
2. Redraw the imprisonment marks as in `004F9B90` (draw line `0x5E9`), always: there is no Prison test here.
3. The low word of the message's second datum (`+0x23`) is the tag of the attacked room. The room object is taken
   without a null test; its centre (the two words at `+0x27`) is the place.
4. Walk the keeper's player list: hostile players' local strength within 5 tiles (`0x5000`) of the centre's tile
   centre, traps never counted, with the attacker recorded as in `004F9B90`; allies' local strength within the same
   5 tiles.
5. Search the keeper's tile with the lowest score in a square of 5 tiles each way around the centre, with the same
   three tile tests as `004F9B90`, a start limit of `0x19000` and the first of equals. The score is defective (below).
6. Raise the event task count; it stays raised on every path, and the task is always written: with a tile, the
   balance's low word (0 for a negative balance) and the tile; without a tile, the negated allied sum under the three
   conditions of `004F9B90` (else 0) and the room's centre.
7. Set flag 8 and answer 1.

**Known defects of the original.**

- **The score** of a tile (x, y) around the centre (cx, cy) is y × cy × (cy − y) + (cx − x)² (`004FA272`–`004FA28B`),
  not (cy − y)² + (cx − x)². The 32-bit product wraps and is compared signed, so every row beyond the centre's row
  gives a negative term and wins over the rows before it, the farthest such row first; row cy and row 0 count by dx²
  alone. The position reader `004F9B90` uses the plain squared distance. Kept by AAO's reconstruction. Also recorded by
  Netherhold as DK2-027.
- A found tile on row 0 or column 0 is taken for "no tile" (`004FA36A`, `004FA372`). Kept. Also recorded by Netherhold.

**AAO policy branches.** None in the function itself; the configuration entries named in the table only supply the
profile values it reads.

**Open questions.** The consumer of the imprisonment mark, as for `004F9B90`.

### 004FAC40 — Local strength

| | |
|---|---|
| Flame name | `CPlayer_4FAC40` (free function) |
| Extent | `004FAC40`–`004FADE2`, 419 bytes |
| Native signature | `CPlayer * __stdcall CPlayer_4FAC40(CPlayer *player, int x, int y, int z, int radius, int traps)` — from Flame's map; AAO's machine check: contradicts the return type (the function returns the summed strength, not a player); `z` is never read |
| AAO C++ | `aao::recon::localStrength`, dispatcher `measureLocalStrength` ([source](../../src/native_ai_reconstruction.cpp)) |
| Called by | `004F9B90`, `004FA000`, `004FAEF0` attack planner, `00503060` battle step |
| Calls | none (the creature threat at a level is computed inline, the same arithmetic as `004FBDB0`); data `006E4154` (the level table), `006EE540` |
| Profile fields read | none |
| AAO configuration | `[reconstruction] local_strength` (acts inside a reconstructed caller) |
| Status | Reconstructed and equivalence-verified (19 of 19 blocks; mutation check passed) |
| Provenance | Origin: AAO research. Names and declarations: Flame's address map (DiaLight). Cross-reference: Netherhold record [ComputerPlayer_LocalStrength](https://github.com/franjom/netherhold/blob/b4a1049bc43d05e2d89db489e4c0b0a8c1bc478f/docs/research/functions/004FAC40.md) (its confidence: HYPOTHESIS) |

**Purpose.** The threat a player has around a point: the sum of its creatures' threats at their levels, and on
request its traps' threats, within a radius.

**Algorithm.**

1. Without a player, answer 0.
2. The reach is radius × radius in 32 bits, shifted right by 12 as a signed number (`004FAC57`, `004FAC62`).
3. For every creature of the player whose dword `CThing +0x16` is not 2: when (|dx|² + |dy|²) in 20.12 (each square
   shifted to 20.12) is below the reach, compared unsigned (`004FACCD`, `jae`), add the creature's threat at its level
   (the base threat `+0x698` at level 1, else the level table's signed word times the base divided by 100).
4. When `traps` is not 0, do the same over the player's traps whose `+0x16` is not 2 and whose byte `+0xF6` is not 2,
   adding the zero-extended word `+0x8C` of the trap's data (`CTrap +0xF7`).
5. Answer the 32-bit sum (it wraps).

The meaning of the dword `CThing +0x16` (value 2 passes a thing over) is not identified.

**Known defects of the original.**

- **The radius wrap.** For radii from `0xB505` up, the 32-bit square has its top bit set; the signed shift then gives
  a huge unsigned reach, so every creature of the player on the map counts. The battle step's radius `0xC000` gives the
  reach `0xFFF90000`. The other callers' radii (4, 5 and 10 tiles) do not wrap. Kept by AAO's reconstruction. Also
  recorded by Netherhold (the 12-tile square that overflows).

**AAO policy branches.** None.

**Open questions.** None recorded.

### 004FE0B0 — Attack response

| | |
|---|---|
| Flame name | `tickRespondToAttack` (member of the computer player class) |
| Extent | `004FE0B0`–`004FE9B4`, 2,309 bytes |
| Native signature | `char __thiscall tickRespondToAttack(MyComputerPlayer *this, char actionsLeft)` — from Flame's map; AAO's machine check: consistent (the answer is always 0) |
| AAO C++ | `aao::recon::attackResponse`, dispatcher `respondToAttack` ([source](../../src/native_ai_reconstruction.cpp)); Flame's own C++ in [`src/dk2/MyComputerPlayer.cpp`](https://github.com/DiaLight/Flame/blob/f6e2a3d385bf2e6e95dc70cab88aa387bb7659d9/src/dk2/MyComputerPlayer.cpp) (upstream version) |
| Called by | `00500C20` tick, for every event task of kind 1 while the budget lasts |
| Calls | engine: `00454110` (a tile test), `0045A6D0` (willing to fight, asked with 0), `00478050` state group, `004888C0` `checkState`, `0048E6A0` `_belongsTo`, `0048F350`, `004BC500` `takeThingInHand`, `004BC710` `dropThingFromHand`, `004BCAE0` `hasThingInHand`, `004BFBD0` (prepares the pick-up), `004C5F50` `getDungeonHeartPosition`, `00517490` `getGameTick`; world slots for the map size and bounds |
| Profile fields read | none directly; the sign of the threat it serves follows `+0x4B2` bit 30 in the readers |
| AAO configuration | `[reconstruction] attack_response`; `[defence] response_to_threat_fix`, `[defence] blocking_response_to_threat_fix`; `[defence] recall_when_outnumbered` acts through the readers |
| Status | Reconstructed and equivalence-verified (99 of 99 blocks, no difference; mutation check passed). Flame reconstruction, verified by AAO: Flame's C++ was compared with the machine code and differs in one point (below) |
| Provenance | Origin: AAO research (the reading and the reconstruction). First C++ of the function: Flame (DiaLight). Names and declarations: Flame's address map (DiaLight). Cross-reference: Netherhold record [ComputerPlayer_RespondToAttack](https://github.com/franjom/netherhold/blob/b4a1049bc43d05e2d89db489e4c0b0a8c1bc478f/docs/research/functions/004FE0B0.md) (its confidence: STRONGLY INFERRED) |

**Purpose.** Serves the current "respond to attack" event task: sends fighters by hand to a threatened place, or,
for a negative threat, recalls the creatures near the place to the Dungeon Heart.

**Algorithm.** The current task (flags bits 14 to 17) carries the signed threat word `+0x5A + 8 × slot` and the tile
at +4 and +6.

1. **Threat below 0: the recall.** For each unit of the budget:
   1. Without any creature of the keeper, finish the task and answer 0.
   2. Take the first creature of the keeper's list within 5 tiles of the task's tile (|dx|² + |dy|² in 20.12 below
      `0x19000`, `004FE166`) that may be recalled: its definition flag `+0x686` bit `0x4000` clear, `004888C0` answering
      0, not just dropped (its dropped counter or the game tick decides), not in the hand and not in the dropped state.
      Without one, finish the task and answer 0.
   3. When `0048E6A0` (Flame's `_belongsTo`, asked with the keeper's tag) answers non-zero, prepare the pick-up
      (`004BFBD0`), take the creature and, when the hand holds it, drop
      it `0x100` beside the centre of the Heart's tile (the Heart asked twice: y from the first answer, x from the
      second). Add the creature's threat at its level to the task's threat, moved or not.
   4. When the threat is now 0 or more, set it to 0, finish the task and answer 0.
2. **Threat 0 or more: the call.** For each unit of the budget:
   1. Without any creature of the keeper, finish the task and answer 0.
   2. Take the first creature of the keeper's list that is no worker, lacks definition flag `0x4000`, passes
      `004888C0`, is willing to fight (`0045A6D0(0)`), has more than half its full health (tested against a quarter,
      then a half), is not in a state of kind 7 or 3, is not in state group `0x16`, is not in the hand or the dropped
      state and fails `0048F350`. Without one, finish the task and answer 0.
   3. When `0048E6A0` answers non-zero for the keeper's tag: test which player owns the task's tile. The machine code goes on only when the
      tile is **not** the keeper's (`004FE5AA`, defect below). Then search the keeper's free tile nearest the task's
      tile along a spiral (the tile itself, the tile to its right, then legs of 1, 1, 2, 2, ... tiles, down, left, up
      and right), giving up once a leg reaches twice the larger side of the map. A tile counts when it is in bounds,
      its navigation byte lacks bit 8, `00454110` answers 0 and it belongs to the keeper. When found, it replaces the
      task's tile and the creature is lifted and dropped `0x100` beside its centre.
   4. Subtract the creature's threat at its level from the task's threat, moved or not.
   5. When the threat is 0 or below, set it to 0, finish the task and answer 0.
3. The answer is always 0, so the tick's loop over event tasks ends and the rest of the budget is gone.

**Known defects of the original.**

- **The test of the tile's player is inverted** (`004FE5AA`): the machine code moves a fighter only when the task's tile does not
  belong to the keeper. The threat readers write tiles of the keeper, so the original computer player never drops a
  fighter on its own ground in answer to a threat. Kept by AAO's reconstruction under the native policy. DiaLight's
  Flame C++ turns the test round, noting that the game's version 1.5.1 does not have it; AAO's
  `[defence] response_to_threat_fix` does the same.
- A tile in column 0 is found by the spiral and then taken for "none" (`004FE7FB`). Kept.
- A creature the keeper may not lift is chosen again at every call, so the response never gets past it. Kept; Flame's
  C++ and `[defence] blocking_response_to_threat_fix` pass it over for a while.
- The answer is always 0.

**Flame's version.** Flame replaces the function in the game with its own C++. Compared with the machine code, its
recall radius was 0 instead of the original's 5 tiles (`0x19000` at `004FE166`), so the recall never found a creature.
This is not a stated correction; AAO's reconstruction uses the original radius. Because the original machine code is
not in the process, AAO's `[reconstruction] attack_response = "native"` runs Flame's C++, which always has the two
corrections above.

**AAO policy branches.** `[defence] response_to_threat_fix` and `[defence] blocking_response_to_threat_fix`, both
Flame's corrections. With both off the reconstruction is equivalent to the machine code.

**Open questions.** None recorded.

### 00503060 — Battle step

| | |
|---|---|
| Flame name | `def_503060` (member of the computer player class) |
| Extent | `00503060`–`00503689`, 1,578 bytes |
| Native signature | `int __thiscall def_503060(MyComputerPlayer *this, int actionsLeft)` — from Flame's map; AAO's machine check: consistent (the budget is a dword; the answer is the budget, or one less after a cast) |
| AAO C++ | `aao::recon::battleStep`, dispatcher `stepBattle` ([source](../../src/native_ai_reconstruction.cpp)) |
| Called by | `00500C20` tick (`00500EA4`), while flag 8 is set (`00500E8E`) |
| Calls | AI: `004FAC40` local strength; engine: `00452970` navigation route query, `00478050` state group, `004BAFA0` spell state, `004BB8A0`, `004BBA40`, `004BBD30` cast at a position, `004BBF90` cast on a thing, `004BE390` spell wait, `004BE560` spell cost, `004C5F50` Heart position, `00517490` game tick, `005558D0` `randomInt`; world slots `0x68` (terrain of a position), `0x110` (spell data), `0x114` (spell count), `0x250` (cast on a thing); data `006ED540` (a byte per tag: whether the tag names a thing) |
| Profile fields read | `+0x4DC` Call to Arms threshold (word), `+0x4E9` Call to Arms counter start (word), `+0x4B6` bits 0–2 (no-spell bound) and bits 23–25 (spell acceptance), `+0x4B2` bits 26–28 (healing share); state read: flags, the attack wait `+0x4F3`; state written: flags, `+0x4E`, `+0x4EF` |
| AAO configuration | `[reconstruction] battle_step`; `[defence] call_to_arms_value`, `[defence] remove_call_to_arms_after`; `[defence.hero_combat]`; `[training] combat_pit_heal`; the tick's gate `[tick] sparring_is_no_fight` |
| Status | Reconstructed and equivalence-verified (64 of 64 blocks; mutation check passed) |
| Provenance | Origin: AAO research. Names and declarations: Flame's address map (DiaLight). Cross-reference: Netherhold record [ComputerPlayer_BattleSpells](https://github.com/franjom/netherhold/blob/b4a1049bc43d05e2d89db489e4c0b0a8c1bc478f/docs/research/functions/00503060.md) (its confidence: HYPOTHESIS) |

**Purpose.** While any of the keeper's creatures fights, confirms the fight flag, may cast the Call to Arms at a
fighter facing a strong enough enemy, and may cast one healing or attacking keeper spell near a fighter.

**Algorithm.**

1. Clear flag 8. Walk the keeper's creatures in list order (`CPlayer +6`, next `+0x10`); pass over every creature
   whose state group (`00478050`) is not `0x16`.
2. For a fighter, set flag 8 again. Then, when the word `+0x502` (the fighter's target, a 16-bit index of both tables)
   names a thing (`006ED540`), that thing has an owning player (`CThing +0x2A`), flag `0x80` is clear in the flags just written
   and the wait `+0x4F3` is 0, **try the Call to Arms** at the fighter. In order:
   1. The owning player's local strength around the fighter, radius `0xC000` (12 tiles), traps not counted, must be above the
      word `+0x4DC` (signed). There is no test that this player is not the keeper, and the target may be any owned thing:
      a creature, a door, a trap or a Heart.
   2. The terrain under the fighter (slot `0x68`) must lack flag `0x100` (lava).
   3. The fighter's position is written to the Call to Arms position `+0x4E` (three dwords).
   4. The keeper's mana (`CPlayer +0x82`, read before the call) must be above the cost of spell 3 (`004BE560`; signed).
   5. The game tick must be a multiple of 40 (unsigned).
   6. Spell 3 must be in state 3 (`004BAFA0`).
   7. A route (`00452970`, options 1, 0, 0, 0) must lead from two tiles beside the centre of the keeper's Heart tile in
      x (`(x << 12) + 0x2800`; the Heart asked twice, y from the first answer, x from the second) to `+0x4E`.
   8. Cast spell 3 at `+0x4E` (`004BBD30`). On success: the counter `+0x4EF` takes the word `+0x4E9` (zero-extended),
      flag `0x80` is set, and the step answers the budget minus 1.
3. Otherwise, and after a Call to Arms that was not cast, draw 4 (source line `0x1C98`). A draw below `+0x4B6` bits 0
   to 2 passes on to the next creature; a draw at or above them **tries one keeper spell** for this fighter and ends
   the step, cast or not:
   1. A second draw of 4 (line `0x1C9F`) below `+0x4B2` bits 26 to 28 chooses healing; any other value chooses an
      attacking spell.
   2. Ask the keeper spells in number order from 1 to the world's count (slot `0x114`, read once). A spell is usable in
      state 3, with no wait (`004BE390` answering 0), with data (slot `0x110`) holding the kind's flag (8 healing,
      4 attacking) and not `0x10`. Each usable spell draws a value below its cost / 2499 plus 1 (healing) or plus 2
      (attacking) (lines `0x1CB2`, `0x1CE8`); the draw is accepted when it reaches 4 minus `+0x4B6` bits 23 to 25,
      compared unsigned, so for bits above 4 no draw is accepted. A healing spell becomes the choice before its draw and
      an accepted draw ends the search; an attacking spell becomes the choice only by an accepted draw.
   3. Targets. Healing: a creature of the keeper within 5 tiles of the fighter (squared 20.12 distance below `0x19000`,
      signed), below half its full health, without state flag `0x200000`. Attacking: a creature of the player owning the
      fighter's target (`+0x502` read again) within 5 tiles. In both walks each fitting creature becomes the target and
      draws 100 (lines `0x1CCB`, `0x1D05`); a draw above 75 ends the walk, so the last fitting creature of the list is
      the likeliest target.
   4. With a spell and a target: when slot `0x250` says the spell is cast on a thing, `004BBA40` tests and `004BBF90`
      casts, and one action is spent whatever the cast answers; otherwise the target's position is copied and
      `004BB8A0` tests and `004BBD30` casts at the copy, one action when both accept. The spell number is passed as a
      dword of which the function wrote only the low byte; every callee reads the low byte.
4. After the walk, answer the budget unchanged.

A keeper none of whose creatures fights only has its flag cleared. The creatures after the one that tried a spell are
not looked at in that call.

**Known defects of the original.**

- The Call to Arms position `+0x4E` is overwritten (`00503142`–`00503156`) after the strength and terrain tests and
  before the mana, tick, spell and route tests, so it changes whenever the first two pass, cast or not. The same three
  dwords are the attack planner's staging point and the position the attack front moves. Kept. Also recorded by
  Netherhold.
- The tag argument of the route query is the keeper's tag in the low word of the register that held the start's y
  (`005031C7`–`005031E3`), so its high word is the high word of (Heart y << 12) + `0x800`, not 0 for a Heart on row 16
  or beyond. Whether `00452970` reads the high word is **Open**; the reconstruction pushes the same dword. Not found in
  Netherhold's record.
- A healing spell is chosen before its draw (`00503332`), so the last usable healing spell is cast even when no draw
  accepted one; an attacking spell is chosen only by an accepted draw (`00503516`). Kept. Also recorded by Netherhold.
- The 12-tile strength radius wraps inside `004FAC40`, so every creature of the player owning the target on the map counts.
  Kept. Also recorded by Netherhold.

**Engine contract note.** AAO's contract of `00452970` contradicts Flame's declaration: it is a thiscall of the map
(`CWorld +0x9DA`) that removes `0x1C` bytes of arguments.

**AAO policy branches.** `[defence.hero_combat]` stops the Call to Arms at a fight with heroes alone where the keeper
has nothing at stake. `[training] combat_pit_heal = false` passes over Combat Pit fighters (state flag `0x8000`) as
healing targets. The tick's gate `[tick] sparring_is_no_fight` (not part of the function) runs the Imp creation in
place of the step while the flag stands for sparring alone; inside the step the same setting lets a sparring fighter,
or one whose target is the keeper's own, bring no Call to Arms and no attacking spell. Under the native policy the reconstruction is equivalent
to the machine code.

**Open questions.**

- What else than the partner `+0x502` can hold for a sparring creature.
- The contents of the table behind slot `0x250`.
- Not run in AAO's equivalence test: a world spell count above 24, or one that falls during the call; a fight target
  at or above `0x1000` other than a thing's tag plus `0x2000` (the original then reads bytes behind the byte table); a
  spell the player's table does not hold in `004BE390`.

### 005003A0 — Sight of Evil step

| | |
|---|---|
| Flame name | `fun_5003A0` (member of the computer player class) |
| Extent | `005003A0`–`00500510`, 369 bytes |
| Native signature | `char __thiscall fun_5003A0(MyComputerPlayer *this, char actionsLeft)` — from Flame's map; AAO's machine check: not checked |
| AAO C++ | none (native) |
| Called by | `00500C20` tick |
| Calls | engine: `004BAFA0` spell state, `004BBD30` cast at a position, `004BF390` hostility, `005558D0` `randomInt` (four draw sites); world slots `0x1D4` (map element) and `0x200` (not identified) |
| Profile fields read | `+0x4B6` bits 20–21 (the mode) |
| AAO configuration | `[functions] sight_of_evil` (the tick's switch for the step) |
| Status | Native, read by AAO |
| Provenance | Origin: AAO research. Names and declarations: Flame's address map (DiaLight). Cross-reference: Netherhold record [ComputerKeeper_TrySightOfEvil](https://github.com/franjom/netherhold/blob/b4a1049bc43d05e2d89db489e4c0b0a8c1bc478f/docs/research/functions/005003A0.md) (its confidence: HYPOTHESIS) |

**Purpose.** Casts the Sight of Evil (keeper spell 1) at a random place of the map.

**Algorithm (AAO's reading).**

1. The mode is `+0x4B6` bits 20 to 21.
2. Mode 1: the spell is cast at a random map position with a chance of 2 % per call.
3. Mode 2: the spell is cast with a chance of 20 % at a random position whose tile belongs to a player that `004BF390`
   calls hostile.
   The Master Keeper profile uses mode 2.
4. No AI function reads the result: the step reveals land to the keeper's player and nothing in the computer player's
   decisions depends on it.

The exact order of the four draws and the spell state test is not recorded in this reference.

**Known defects of the original.** None recorded.

**AAO policy branches.** None in the function; `[functions] sight_of_evil` decides whether the tick calls it.

**Open questions.** The meaning of world slot `0x200`. For more detail, see Netherhold's record (not verified by AAO).

## Sources

- Flame's address map (names and declarations, DiaLight):
  [`mapping/DKII_EXE_v170.sgmap`](https://github.com/DiaLight/Flame/blob/f6e2a3d385bf2e6e95dc70cab88aa387bb7659d9/mapping/DKII_EXE_v170.sgmap).
- Flame's C++ of the tick and the attack response (upstream version):
  [`src/dk2/MyComputerPlayer.cpp`](https://github.com/DiaLight/Flame/blob/f6e2a3d385bf2e6e95dc70cab88aa387bb7659d9/src/dk2/MyComputerPlayer.cpp).
- Netherhold's keeper AI overview, an independent reading of the same executable:
  [`docs/KEEPER_AI.md`](https://github.com/franjom/netherhold/blob/b4a1049bc43d05e2d89db489e4c0b0a8c1bc478f/docs/KEEPER_AI.md),
  and the function records linked in each entry. AAO's statements stand on AAO's own verification.
- AAO's reconstruction: [`src/native_ai_reconstruction.cpp`](../../src/native_ai_reconstruction.cpp),
  [`src/native_ai_reconstruction.h`](../../src/native_ai_reconstruction.h),
  [`src/native_ai_model.h`](../../src/native_ai_model.h); configuration entries:
  [`config/AAO_Behavior_Normal.toml`](../../config/AAO_Behavior_Normal.toml), [`src/behavior_config.h`](../../src/behavior_config.h).
- AAO's equivalence test: [`tests/native_ai_equivalence.cpp`](../../tests/native_ai_equivalence.cpp),
  [`tests/native_ai_equivalence_model.inc`](../../tests/native_ai_equivalence_model.inc); method:
  [Verification method](verification-method.md).
- Related chapters: [Attacks](offence.md) (the Call to Arms and its removal), [Creature management](creatures.md)
  (the retreat of the wounded), [Engine interfaces](engine-interfaces.md),
  [Engine mechanics: combat, spells, players, matches, heroes and cheats](engine-mechanics-play.md).

---

Part of the [Dungeon Keeper II — Native Engine Reference](README.md) by GeroyAnekdotov, Advanced AI Overhaul. Text
licensed under [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/); see [Licence](README.md#licence) for what it covers.

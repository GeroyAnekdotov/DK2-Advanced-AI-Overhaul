# The computer keeper: architecture, tick and lifecycle

The computer keeper of Dungeon Keeper II is one object per player, `MyComputerPlayer` in Flame's names, driven once per
game turn by its tick `00500C20`. This chapter describes how the keeper AI is built: the block of machine code it
occupies, the entry points through which the engine reaches it, the tick and its task phases, the action budget, the
messages, the personality presets and the per-map preset exceptions, creation, save, load and checksum. The decisions
themselves are described in the following chapters ([construction](construction.md),
[economy and routes](economy-and-routes.md), [creatures](creatures.md), [defence](defence.md), [attacks](offence.md),
[traps and doors](traps-and-doors.md)).

Status labels and provenance follow the [verification method](verification-method.md#status-labels). Where this chapter
says "AAO's reconstruction", it means the C++ in [`src/native_ai_reconstruction.cpp`](../../src/native_ai_reconstruction.cpp).

| Address | Name | Status |
|---|---|---|
| [`00500C20`](#00500c20--the-keeper-tick) | The keeper tick | Flame reconstruction (not equivalence-tested by AAO) |
| [`004FA400`](#004fa400--message-handler) | Message handler | Reconstructed and equivalence-verified, 77/77 |
| [`004FA7C0`](#004fa7c0--untag-the-keepers-gold-digs) | Untag the keeper's gold digs | Reconstructed and equivalence-verified, 8/8 |
| [`004F8150`](#004f8150--text-lookup) | Text lookup | Native; behaviour Open |
| [`004F8180`](#004f8180--initialiser-of-the-job-table) | Initialiser of the job table `006ED490` | Native, read by AAO |
| [`004F82E0`](#004f82e0--constructor) | Constructor | Native; behaviour Open |
| [`004F8330`](#004f8330--attach-to-the-world-and-the-player) | Attach to the world and the player | Native; behaviour by Inference |
| [`004F8350`](#004f8350--detach) | Detach | Native; behaviour Open |
| [`004F8360`](#004f8360--reset-of-the-task-and-planning-state) | Reset of the task and planning state | Native, read by AAO (in part) |
| [`004F85F0`](#004f85f0--keeper-initialisation-and-start-directions) | Keeper initialisation and start directions | Native, read by AAO |
| [`004F86B0`](#004f86b0--load-the-keeper-block) | Load the keeper block | Native, read by AAO |
| [`004F8710`](#004f8710--save-the-keeper-block) | Save the keeper block | Native, read by AAO |
| [`004F8750`](#004f8750--unpack-a-levels-player-record) | Unpack a level's player record | Native, read by AAO (in part) |
| [`004F8C60`](#004f8c60--apply-a-personality-preset) | Apply a personality preset | Native, read by AAO |
| [`006A30A0`](#006a30a0--per-map-preset-exception-table) | Per-map preset exception table (data) | Verified statically |
| [`006ED490`](#006ed490--the-job-table) | The job table (data) | Verified statically |
| [`005039F0`](#005039f0--checksum-of-the-keeper-block) | Checksum of the keeper block | Native, read by AAO (in part) |
| [`00503F50`](#00503f50--debug-dump) | Debug dump | Native; behaviour Open |

## The keeper AI block

- **One contiguous block.** The keeper AI is the code of the original `ComputerPlayer.cpp` unit: `004F8150`–`00504D5F`,
  61 functions, 51,344 bytes of machine code. Verified statically.
  - AAO's first count of the block gave 60 functions and 50,701 bytes. The difference is `004F8360` (643 bytes), which
    Flame's address map does not list as a function and which AAO added when it found the jump into it (below).
  - The last function, the debug dump `00503F50`, ends at `00504D57`; the bytes up to `00504D5F` are padding.
- **Outside the block.** The keeper AI calls 62 engine functions directly; only four of them (550 bytes in all) serve the
  AI alone. Creature behaviour, Imp work, task execution, room building and payment, combat and spells belong to the
  engine: the keeper decides and hands the decision to the engine through an action, a spell cast, a hand pick-up or
  drop, or a room placement. The engine functions are described in [engine interfaces](engine-interfaces.md).
- **How the engine enters the block.** Only through these paths (verified statically):

  | Entry | Engine caller | AI function |
  |---|---|---|
  | The keeper tick | the player tick `004B9EC0`, call at `004B9FCF` | `00500C20` |
  | Creation | `CPlayer` init `004B8640` | `004F82E0`, then `004F8330(world, player)` |
  | Turn the computer player on | `initAsAiPlayer` `004BB800` (jumps) | `004F8360` |
  | Start directions | `CPlayer::sub_4BB880` `004BB880` | `004F85F0` |
  | Personality preset | `004BB850` (from the slot binder) | `004F8C60` |
  | Level-authored parameters | `004BB820` (from `0051F0B0`) | `004F8750` |
  | Save and load | the player save and load (`004B91DF`, `004B96B2`) | `004F8710`, `004F86B0` |
  | Checksum | `CPlayer::calcChecksum` | `005039F0` |

  The text lookup `004F8150`, the detach `004F8350` and the dump `00503F50` each have one caller outside the block, not
  recorded here. The initialiser `004F8180` has none: it is a static initialiser of the executable.
- **Flame's part.** Flame replaces two functions of the block with its own C++, the tick `00500C20` and the attack
  response `004FE0B0`, and a function outside the block, `004BC710`. AAO reconstructs the rest
  function by function; see the [function index](README.md#function-index).

## The keeper object

`MyComputerPlayer` is 1,273 bytes (`0x4F9`), the size the save writes. `CPlayer` holds a pointer to it at `+0x1101` and
the "computer player on" byte at `+0x10FA`. Names and declarations: Flame's address map (DiaLight).

For the names Electronic Arts gave the fields, see Netherhold's
[overview of the keeper AI](https://github.com/franjom/netherhold/blob/b4a1049bc43d05e2d89db489e4c0b0a8c1bc478f/docs/KEEPER_AI.md).
The table below lists only the fields whose readers AAO verified in the machine code, with what reads them. Flame's
field names are given where the reader is identified by them.

| Offset | Flame name | Verified use |
|---|---|---|
| `+0` | `flags` | Bit 1 hug mode of the route walker (`00502230`); bit 3 a fight is going on (set by the message handler, read by the tick); bit 4 next room set; bit 5 all rooms built; bit 6 attacked; bit 7 the keeper's Call to Arms stands; bits 8–9 current search direction; bits 10–11 and 12–13 the two start directions (see `004F85F0`); bits 14–17 current event task; bits 18–21 number of event tasks; bits 22–25 task phase; bits 26–29 next task phase; bit 31 the task times out |
| `+4` | `taskTimeCounter` | Counter of the running task; reset by every phase change |
| `+8` | `attackingPlayerId` | The attacker's tag |
| `+0xA`, `+0xE` | `world`, `cplayer` | Set by `004F8330`, again by `004F85F0`, and on load by `004F86B0` |
| `+0x12` | `maxBuildArea` | The build bounds; set by `004F8C60` from the map width and height |
| `+0x22` | `eventTasks` | Three event task records |
| `+0x2E` | `goldDeposits` | Four deposit slots of 8 bytes ([economy](economy-and-routes.md)) |
| `+0x4E` | `callToArmsPos` | Call to Arms and staging point ([attacks](offence.md)) |
| `+0x5A` | `respondToAttack` | Three records of 8 bytes |
| `+0x72`, `+0x74` | `digRoomAtX`, `digRoomAtY` | Target or plot start of the running task |
| `+0x76`, `+0x78` | `digRoomAtCurrentX`, `…Y` | Cursor, or start of a walk |
| `+0x7A` | `wallHugStartX` | Start of a hug of the route walker |
| `+0x82`, `+0x86` | `joinPathStartX`, `joinPathEndX` | Joining passage of a plot ([construction](construction.md#004fd030--plot-dig-task-phase-2)) |
| `+0x8F`–`+0x93` | `digDX`, `digDY`, `innerLoopXOrY`, `maxX`, `maxY` | Steps and signed extents of a plot walk |
| `+0x94`, `+0x95` | `squaresTarget`, `squaresCurrent` | Signed byte tile counters of the site plan ([room area limits](construction.md#room-area-limits)) |
| `+0x96` | `flagsFFFF` | Enables: read by the tick, 1 room planning, 2 gold search, 4 research and job moves, `0x10` fight branch and Imp creation, `0x20` slap; read by the message handler, 8 threat reactions. Its writer is not recorded here |
| `+0x98`, `+0x99` | `currentRoomToBuild`, `nextRoomToBuild` | Room tokens: the room type, bit `0x80` an expansion, `0xE5` a special token |
| `+0x9A` | `currentGoldArea` | Index of the deposit slot |
| `+0x9B`, `+0x9D` | `playersAttackedFlags`, `firstAttackFlag` | One bit per attacked player |
| `+0x9F` | `enemyBreaches` | Sixteen breach and tunnel records of `0x41` bytes |
| `+0x4B2` | `buildFlags` | Bit 1 bigger Lair when a Portal is taken; bits 2–5 tiles left between rooms; bit 6 place rooms next to their ideal neighbour; bits 7–8 what a "more space required" message does; bits 19–22 creature skill level |
| `+0x4B6` | `flags2` | Bits 0–2 spell use; bits 15–17 the reactions to messages 17 and 18; bit 17 disposal of an angry creature; bit 18 the disposal method; bits 26–27 Call to Arms use; bits 28–29 prisoner handling; bit 30 never attack |
| `+0x4BA` | `blibBlubBlob` | Bits 0–3 the attack nibble ([attacks](offence.md)) |
| `+0x4BE` | `minimumRandomTimeBeforePlacingReseachedRoom` | No reader but the checksum and the dump |
| `+0x4BF` | `defaultRoomSize` | Room area: read at `004FC98A`, `004FCE82`, `004FCE99`, `005039F5`, `00504839` |
| `+0x4C0` | `trapAndDoorUsage` | Chance of the traps and doors step ([traps and doors](traps-and-doors.md)) |
| `+0x4C1`, `+0x4C2` | `maximumImps`, `tilesPerImpRatio` | The tick's Imp creation |
| `+0x4C3`, `+0x4C4` | `imprisonPercentage`, `bARetreatHealth` | [Creatures](creatures.md) |
| `+0x4C6` | `roomList` | The 15-byte room order ([construction](construction.md#the-room-order)) |
| `+0x4D6` | `flexibility` | 0 in every preset; read only by the checksum and the dump |
| `+0x4D7` | `iAMinimumCreatures` | Minimum army of the attack planner |
| `+0x4D8`, `+0x4DA`, `+0x4DC` | threat superiority (attack, defence), Call to Arms value | Words; [attacks](offence.md), [defence](defence.md) |
| `+0x4DE` | `buildLostRoomAfterMinimumTime` | 0 in every preset; no reader |
| `+0x4E0`, `+0x4E1` | neutral room range from the Heart, from the claimed area | Neutral room and Portal claims ([construction](construction.md#004fc690--room-planning)) |
| `+0x4E3` | `tendancySpeed` | The action budget of one tick |
| `+0x4E9`–`+0x4EE` | Call to Arms removal and attack wait bytes | Read by `004FEFC0` ([attacks](offence.md)) |
| `+0x4EF`, `+0x4F3` | `callToArmsCounter`, `cannotAttackCounter` | Decremented by the tick |
| `+0x4F7` | `untagGoldCounter` | Set to `0xF0` by every dig of a plot; the tick's untag timer |

### 00500C20 — The keeper tick

| | |
|---|---|
| Flame name | `tick` |
| Extent | `00500C20`–`00501279`, 1,625 bytes, 486 instructions; jump table `0050127C`; exception handler `0064D148`; five random draws |
| Native signature | `int __thiscall MyComputerPlayer::tick()` (Flame's declaration) |
| AAO C++ | none: Flame's C++ in [`src/dk2/MyComputerPlayer.cpp`](https://github.com/DiaLight/Flame/blob/f6e2a3d385bf2e6e95dc70cab88aa387bb7659d9/src/dk2/MyComputerPlayer.cpp) (upstream version), with AAO's call gates added in AAO's copy of Flame |
| Called by | the player tick `004B9EC0` at `004B9FCF`, for a player with "computer player on" and a status other than 1 or 3 |
| Calls (AI) | `004FA400`, `004FA8D0`, `004FAB10`, `004FAEF0`, `004FC690`, `004FCE70`, `004FD030`, `004FD2B0`, `004FD590`, `004FD660`, `004FD750`, `004FDC50`, `004FE0B0`, `004FECE0`, `004FEFC0`, `004FF260`, `004FF5C0`, `005000A0`, `005003A0`, `00500520`, `005006D0`, `00502F00`, `00503060`, `00503690` |
| Calls (engine) | `004BA7D0` creature count of a type, `004BAFA0` spell state (contract-verified), `004BBD30` cast a spell, `004C5F50` Heart position (contract-verified), `004C6460` find a room of a type (contract-verified), `00507E40` and `00507E90` task list walk, `0050E5C0` action handler, `005558D0` random number; world slot `0x114` |
| Data read | `006A3348` (the source file name passed to the random number function) |
| Profile fields read | `+0x4E3`, `+0x4C1`, `+0x4C2`, `+0x4AF` (gold threshold), `+0x4B2` bits 17–18 (research move probability), `+0x4B6` bits 20–21 (Sight of Evil use), `+0x96` |
| AAO configuration | `[tick]`, `[functions]`, `[profile] actions_per_tick`, and every `[reconstruction]` entry of a function the tick calls |
| Status | Flame reconstruction (not equivalence-tested by AAO) |
| Provenance | The C++ is DiaLight's (Flame). The order and the conditions below are those of Flame's C++ as AAO uses it, checked against the machine code only where this entry says so. Cross-reference: Netherhold record [ComputerPlayer_Tick](https://github.com/franjom/netherhold/blob/b4a1049bc43d05e2d89db489e4c0b0a8c1bc478f/docs/research/functions/00500C20.md) (its confidence: HYPOTHESIS) |

#### Purpose

Runs the keeper for one game turn: housekeeping, the reactions to messages and attacks, a fixed sequence of periodic
steps, and then the task phases while the action budget lasts.

#### The action budget

At the start of a tick the budget is set to `tendancySpeed` (`+0x4E3`). Most decisions spend one unit; a function that
receives the budget returns what is left, and a function that ends the tick's work returns 0. All nine personality
presets set one unit, so the stock keeper takes one decision per game turn. AAO's `[profile] actions_per_tick` writes
this field.

#### Algorithm

The steps in the order of Flame's C++, without AAO's additions:

1. A player whose status is 1 or 3 (defeated) returns 0 at once.
2. The budget is set (above) and `taskTimeCounter` incremented.
3. With bit 31 of the flags set and the counter past the task timeout, the counter, the task phase and the next task
   phase are reset to 0. AAO's records give the timeout as the literal 1,680 ticks.
4. **Untag timer.** `untagGoldCounter` is decremented. At 0, every task of task list 2 (gold digs) is given action `0x29`
   (untag) through the action handler `0050E5C0`; a refusal sets the counter to 1, so the untag is tried again on the
   next tick (`00500CC3`).
5. `cannotAttackCounter` and `callToArmsCounter` are decremented.
6. The message handler `004FA400` runs.
7. **Event tasks.** While budget remains and an event task is pending, the current one is taken: if it is a "respond to
   attack" task (kind 1) the attack response `004FE0B0` runs; any other kind ends the budget.
8. While budget remains: with an attacked player recorded (`+0x9B`), the attack management `004FECE0`; with the
   keeper's Call to Arms standing (flag bit 7), the Call to Arms removal test `004FEFC0`; then the retreat of the
   wounded `004FF260`.
9. The activation of specials `00500520`.
10. A random draw of 100, made in every tick. While budget remains and the draw is below the training review chance (50
    in the stock tick), the readiness test `004FAB10` runs, and the training moves `004FF5C0` follow when the army is
    not ready.
11. Still inside the "budget remains" branch: a random draw of 100. Below the defensive review chance (10 in the stock
    tick), the traps and doors step `005000A0`.
12. Still inside that branch, with budget left and flag `0x10` of `+0x96`: when a fight is going on (flag bit 3), the
    battle step `00503060`; otherwise the **Imp creation**. When the keeper has fewer Imps than `maximumImps` and its
    dungeon area divided by `tilesPerImpRatio` exceeds its Imp count, two random draws of 2 choose a tile two tiles
    from the Heart on each axis (x ± 2, y ± 2), and keeper spell 4 (Create Imp) is cast there when its state is 3; one
    unit is spent when the cast succeeds.
13. A random draw of 3, made in every tick. While budget remains, the draw is at least the research move probability and
    flag 4 of `+0x96` is set: the keeper spells are walked from 1 to the world's spell count (world slot `0x114`); at the
    first one whose state is 2, the researcher room step `004FA8D0` runs when a Library (room 6) exists, and the walk
    ends. In the same branch, the job moves `00503690` run unless the current event task is a "respond to attack".
14. Without budget, return 1. With flag `0x20` of `+0x96`, the slap step `00502F00`; without budget, return 1. The
    prisoner step `005006D0`; without budget, return 1. With the Sight of Evil bits of `+0x4B6` (20–21), the Sight of
    Evil step `005003A0`.
15. **Task phases.** While budget remains, the task phase (flag bits 22–25) is dispatched:

    | Phase | Work |
    |---|---|
    | 0 | One unit is spent. The attack planner `004FAEF0`; when it plans no attack and flag 1 of `+0x96` is set, room planning `004FC690`; when the phase is still 0, flag 2 of `+0x96` is set, the keeper's gold is below its threshold `+0x4AF` and task list 2 is empty, the gold search `004FD590` |
    | 1 | Site selection `004FCE70` |
    | 2 | Plot dig `004FD030` |
    | 3 | Tile build `004FD2B0` |
    | 4 | One unit is spent; the same gold gate as phase 0; when the phase is still 4, the task ends |
    | 5 | Gold route start `004FD660` |
    | 6 | Gold seam dig `004FD750` |
    | 7 | Route dig `004FDC50` |
    | 8 | The budget ends |
    | other | The task timer is reset, the phase becomes 4 and the budget ends |

16. Return 1.

The five random draws pass the source file name `006A3348` and the line numbers 5751, 5759, 5779, 5780 and 5795 to
`005558D0`. The draws of lines 5751 and 5795 are made in every tick that reaches them; the draw of line 5759 only while
budget is left after step 10; the two Imp draws only when an Imp is wanted. Verified statically in the machine code:
the gold gate calls at `00501167` and `005011DC` lead to `004FD590` after a money test and a test of
`numberInTaskList[2]`; the untag at `00500CC3`; the counters at `00500D4A`–`00500D66`; two draws at `00500E0A` and
`00500E5A`; the test of the fight flag at `00500E8E` and the Imp creation at `00500EB0`–`00500FA8`.

#### AAO policy branches

AAO's copy of the tick adds call gates (`[functions]`), reads the three literals of steps 3, 10 and 11 from
`[tick] task_timeout_ticks`, `training_review_chance_percent` and `defensive_review_chance_percent`, sends each
reconstructed call through a dispatcher that runs either the original or the reconstruction (`[reconstruction]`), and
adds steps of its own for its configured keeper. For every other keeper the call sequence is that of Flame's tick.
`[tick] sparring_is_no_fight` adds a question to the test of the fight flag in step 12. AAO's test compares the order of
the 40 native calls of its copy with the upstream file; it does not compare the tick with the machine code.

#### Open questions

- The tick has not been compared with the machine code by AAO's equivalence test. Where Flame's reading and the machine
  code might differ is not known.
- The writer of `+0x96` and the meaning of a task kind other than 1 are not recorded.

## Task records and actions

### MyTask

A task of the player's task stack is 36 bytes (`0x24`): position x and y (words), type (byte), twelve worker words, a data
word, the next-task link `+0x1F`, an id `+0x21` and an allocated flag `+0x23`. The stack holds 500 tasks; the number in
each list is a word array at `+0x467C`. Names and declarations: Flame's address map (DiaLight).

- `00507E40` copies the head task of a list, `00507E90` the task with a given index, into a 36-byte buffer. Both read
  only the low word of their index argument. The keeper walks a list by passing the copied task's word at `+0x21`;
  the reconstructions push the dword there, one byte past the end of the task, as the original does. Verified
  statically.
- `00508290` answers which task list a tile is in; the keeper treats 1 and 2 as a dig or a claim task.
- List 1 holds the digs of ordinary ground, list 2 those of terrain that holds gold, list 3 the claims (Verified
  statically at the dig action `00512D20` and the claim evaluator `0046AB50`).

### The action handler 0050E5C0

The keeper acts on the world through `CWorld::callActionHandler` `0050E5C0`, with an 18-byte `GameAction`: `data1`,
`data2`, `data3`, `actionKind` and `playerTagId`. The keeper fills these five fields and nothing else; the handler's
answer 0 is a refusal, and the keeper tests the whole 32-bit answer. Queued player and network actions take another
path (`handle138` `005119C0`). Verified statically.

| Action | Issued by | Fields |
|---|---|---|
| `0x28` dig (tag a tile) | plot dig `004FD030`, tile build `004FD2B0`, route dig `004FDC50` | the tile twice, 0 |
| `0x29` untag | the tick's untag timer, `004FA7C0` | the tile twice, 0 |
| `0x3E` slap | `00502F00` (at `00503008`) | — |
| `0x3F` Call to Arms removal | `004FEFC0` (at `004FF207`) | — |
| `0x58` activate a special | `00500520` | — |

**The dispatcher's body** (96 bytes, `0050E5C0` to `0050E61E`). Verified statically:

1. The object at `[[world + 4] + 0x10]`, when there is one, is asked through its virtual slot `0x20` whether it has a
   handler for the action's kind, and on a yes it is given the action through slot `0x24`. These are the slots
   `v_isActionHasHandler` and `v_f24(GameAction *)` of the bridge to the presentation side; its answer is not used.
2. A kind of `0x8A` or more answers 0.
3. Otherwise the entry `world + 0x1684 + kind × 16` is read: a function at `+0` and an offset at `+4`. Without a function
   the answer is 0; with one it is called with `world + offset` as its object and the action as its argument, and its
   answer is the dispatcher's.

So an answer of 0 is either a kind nobody handles or the handler's own refusal; the dispatcher adds nothing of its
own.

**When an order takes effect.** Observed at runtime (AAO's order count, which reads the keeper's task list before and
after each call): a dig order that makes a task has made it when the call returns; in the matches looked at, each of
the 25 dig orders of a 25-tile plot changed the task list within its own call. The dig action answers 1 also for a
tile it does not mark (Verified statically at its callers, which ignore the answer), so only the task list tells.
The handlers themselves are not contract-verified.

## Messages

The engine posts messages for a player; the keeper reads those of its own player each tick through world slots `0x280`
(first message) and `0x284` (next message). A message carries a type at `+3`, two data words, and a word at `+0x28` whose
bit 0 marks it handled. An unhandled message is looked at again on the next tick.

### 004FA400 — Message handler

| | |
|---|---|
| Flame name | `handlePlayerMessages_4FA400` |
| Extent | `004FA400`–`004FA741`, 833 bytes, 254 instructions; jump table `004FA744`, byte index table `004FA78C` |
| Native signature | `MyPlayerMessage *__thiscall MyComputerPlayer::handlePlayerMessages_4FA400()` |
| AAO C++ | `recon::messageHandling`; dispatcher `aao::handleMessages` ([source](../../src/native_ai_reconstruction.cpp)) |
| Called by | the tick `00500C20` |
| Calls | room selection `004F93B0`, angry creature disposal `004F9520`, make-happy `004F9710`, threat readers `004F9B90` and `004FA000`, untag `004FA7C0`; engine `004BAB20` (room availability, stub in the test, contract not verified); world slots `0x280`, `0x284` |
| Profile fields read | flag 8 of `+0x96`, `+0x4B2` bits 1 and 7–8, `+0x4B6` bits 15–17 |
| AAO configuration | `[reconstruction] message_handling`; policy: `[rooms.priority] allowed_creature_requests`, `allowed_expansion_requests`, `basic_rooms`, `[economy] capacity_request_gold_untag`, `[functions] make_happy`, `[rooms.construction] guard_room` |
| Status | Reconstructed and equivalence-verified: 77 of 77 original blocks executed; mutation check passed |
| Provenance | Origin: AAO research. Names and declarations: Flame's address map (DiaLight). Cross-reference: Netherhold record [ComputerPlayer_HandleMessages](https://github.com/franjom/netherhold/blob/b4a1049bc43d05e2d89db489e4c0b0a8c1bc478f/docs/research/functions/004FA400.md) (its confidence: STRONGLY INFERRED) |

#### Purpose

Reacts to the messages the engine posted for the keeper's player: threats, creature mood, Portals taken, and creatures'
requests for a missing room or more room space.

#### Algorithm

For each message of the keeper's player whose bit 0 of `+0x28` is clear, by type:

1. **1, 6, 12, 47** (a threat at a position): with flag 8 of `+0x96` set, the position threat reader `004F9B90`; its answer
   marks the message. The keeper's fight flag (flag bit 3) is set in either case.
2. **34** (a room of the keeper attacked): the same with the room threat reader `004FA000`.
3. **35**: a pending Portal token is given up, then the room selection `004F93B0` runs; its answer marks the message.
4. **17**: with `+0x4B6` bit 15, the make-happy remedy `004F9710`; without it the message is marked at once.
5. **18**: with `+0x4B6` bit 17, the angry creature disposal `004F9520` with the message's second datum; otherwise as
   type 17, gated by bit 16.
6. **32** (a Portal taken): with `+0x4B2` bit 1 and the first datum 3 or 25 (`0x19`), a Lair is scheduled: as the
   expansion token `0x82` when bits 7–8 of `+0x4B2` are 0, as a new Lair when they are 1 or 3; with 2 the message is
   marked without scheduling.
7. **41** (a room is missing): a pending Portal token is given up and the room of the first datum's low byte is
   scheduled.
8. **42** (a room is too small): a pending Portal token is given up and the gold digs are untagged (`004FA7C0`). When the
   untag failed and the datum is 1 (Treasury), the message is marked and nothing is scheduled. Otherwise the room is
   scheduled as an expansion (bit `0x80`) when `+0x4B2` bits 7–8 are 0, as a new room when they are 1 or 3; with 2 the
   message is marked without scheduling.
9. **0, 13, 22, 26**: nothing; never marked.
10. Every other type up to 47, and every type above 47: marked at once. Types above 47 do not reach the jump table.

The handler returns the world's last answer, which is always null.

#### Known defects of the original

- The first-message query receives the player pointer's high word above the player's tag word; the callee compares
  only the tag word. Kept.
- Every message 42 removes all gold dig marks of the keeper, whatever room it asks for. Kept; AAO's
  `[economy] capacity_request_gold_untag` limits it to the rooms listed.
- A request (types 32, 41, 42) for the room the build slot `+0x98` names is marked handled and schedules nothing. The slot
  keeps its room after the last tile, until the next room is planned, so a creature's request for the room built last is
  lost, not only one for the room being built. Kept.

#### AAO policy branches

`[rooms.priority] allowed_creature_requests` and `allowed_expansion_requests` pass a message 41 or 42 on only for a
listed room (an unlisted one is marked handled and changes nothing); `basic_rooms` keeps a request for a non-basic room
waiting while a basic room the map allows is missing. `[functions] make_happy` set to false marks messages 17 and 18 as
if the profile's care flags were off. `[rooms.construction] guard_room` set to false marks a Guard Room request handled
without scheduling it.

### 004FA7C0 — Untag the keeper's gold digs

| | |
|---|---|
| Flame name | `fun_4FA7C0` |
| Extent | `004FA7C0`–`004FA8C8`, 264 bytes, 80 instructions; exception frame (handler `0064D058`) |
| Native signature | `BOOL __thiscall MyComputerPlayer::fun_4FA7C0()` |
| AAO C++ | `recon::goldUntag`; dispatcher `recon::untagGold` |
| Called by | the message handler `004FA400`, for message 42 only |
| Calls | `00507E40`, `00507E90` (task list walk), `0050E5C0` (action handler); world slot `0x6C` (terrain of a tile) |
| AAO configuration | `[reconstruction] gold_untag` (acts only with `message_handling` reconstructed) |
| Status | Reconstructed and equivalence-verified: 8 of 8 original blocks executed; mutation check passed |
| Provenance | Origin: AAO research. Names and declarations: Flame's address map (DiaLight). Cross-reference: Netherhold record [ComputerPlayer_UntagGoldDigs](https://github.com/franjom/netherhold/blob/b4a1049bc43d05e2d89db489e4c0b0a8c1bc478f/docs/research/functions/004FA7C0.md) (its confidence: STRONGLY INFERRED) |

#### Purpose

Removes the keeper's dig marks from every gold dig task, so that a creature's request for room space is served with the
gold the keeper has rather than with more mining.

#### Algorithm

1. Every task of task list 2 is visited, the head first, the next by the copied task's index.
2. For each, action `0x29` is handed to `0050E5C0` with the task's tile twice, 0 and the keeper's player tag.
3. When the handler refuses (answers 0) and the tile's terrain has flag 2 (impenetrable), the untag counts as failed.
4. Returns 1 when no refused tile had that flag, also for an empty list; otherwise 0.

The original's exception frame is the compiler's bookkeeping of the stack action object and is not reproduced.

#### Open questions

Whether the engine's untag frees the task before the handler returns is not verified.

## Lifecycle

### Creation and binding

1. `CPlayer` init `004B8640` allocates the 1,273-byte object, runs the constructor `004F82E0` and `004F8330(world,
   player)`, stores the pointer at `+0x1101` and writes `+0x10FA` (computer player on) as 0. The heroes (player 1) and
   the neutral player (2) get no computer player; the local keeper slot (player 3) does. Verified statically.
2. **Skirmish lobby.** The slot binder `0050C800` reads, for each player above 3, `gameCfg.aiType[number − 3]` (array at
   `0075AF4B`): 9 makes the slot empty, `0xFF` (a human seat) is skipped, any other value calls `initAsAiPlayer`
   `004BB800` and then `setAiLevel` `004BB850`. `004BB800` returns when `+0x1101` is null; otherwise it sets `+0x10FA`
   to 1 and jumps to `004F8360`. `004BB850` calls `004F8C60` with the preset number. Player 3 is never turned on by the
   binder. Verified statically.
3. **Level-authored keepers.** `0051F0B0` reaches `004BB820`, which calls `004F8750` with the level's player record.
4. **Start directions.** The level set-up `0050B5B0` calls the slot binder early (`0050B5D6`); later its loop over the
   players other than the heroes and the neutral player calls `CPlayer::sub_4BB880` (`0050BC4B`–`0050BC57`) for each
   player with `+0x10FA` set. `004BB880`, with `+0x1101` set, calls `004F85F0(g_world, player)`. Verified statically.

### Taking over the local slot

A keeper turned on after the level set-up, such as a computer player put on the local slot 3 for an AI-against-AI
match, misses step 4: its start directions stay 0 whatever its position, and its room planning starts every search on
the same side. The bounds are not affected, because `004F8C60` sets them. AAO ends such a takeover by calling
`CPlayer::sub_4BB880` `004BB880` for the player. Verified statically.

### Multi-keeper order and the random state

- **Tick order.** In every match AAO analysed, the keepers act in the order 6, 5, 4, 3 within one game turn: the local
  slot 3 always acts last. Observed at runtime.
- **One random state.** All keepers draw from the world's state `CWorld+0x15A0` (`006F3FA8`) through `005558D0`, which
  is set to 1 at every new level and advanced a fixed number of times for each map before the first tick, so every new
  match of a map starts from the same state. Details in
  [engine mechanics: play](engine-mechanics-play.md).
- **Player status.** `CPlayer+0x19A`: 2 is a win, 1 and 3 defeats; the player tick does not run the keeper of a defeated
  player. Details in [engine mechanics: play](engine-mechanics-play.md).

### Save, load, checksum, replay

- The player save and load write and read the keeper block only when `+0x10FA` is set (`004F8710`, `004F86B0`). A save
  made while the local slot is played by a computer player therefore comes back with the computer player on that slot.
  Verified statically.
- The keeper's checksum `005039F0` is part of the engine's state checksum `0050F3D0`, which the native packet recorder
  (`-PSAVE`, `-PLOAD`) compares on replay. AAO has not used the recorder.

## Personality presets

| Preset | Name |
|---|---|
| 0 | Master Keeper |
| 1 | Conqueror |
| 2 | Psychotic |
| 3 | Stalwart |
| 4 | Greyman |
| 5 | Idiot |
| 6 | Guardian |
| 7 | Thick Skinned |
| 8 | Paranoid |

The Skirmish lobby's table of these names is at `0066F168` (string ids `0x644`–`0x64C`). Verified statically. The
values of each preset are tables of the executable read by `004F8C60`.

### How AAO applies its configuration

AAO does not change the presets or the preset setter. At its configured keeper's first tick in a match, AAO records the
profile the engine filled and writes each configured field of `AAO_Behavior_Normal.toml` over it. An entry `"native"` leaves
the field as the preset left it. On the maps of the [exception table](#006a30a0--per-map-preset-exception-table) the
filled profile is the replacement preset's, so `"native"` there means that preset's value.

### 004F8C60 — Apply a personality preset

| | |
|---|---|
| Flame name | `setAiLevel` |
| Extent | `004F8C60`–`004F93AF`, 1,871 bytes, 478 instructions |
| Native signature | `int __thiscall MyComputerPlayer::setAiLevel(int)` |
| AAO C++ | none (native) |
| Called by | `004BB850` (the slot binder's `setAiLevel`) |
| Calls | `004C19C0` (`CPlayer::addMana`); world slots `0x90`, `0x98` (room data) |
| Data read | the preset tables `0066DF18` (stride 22), `0066DFE0` (12), `0066E050` (31), `0066E168` (17), `0066E208` (19), `0066E2B8` (8), `0066E300` (18); the exception table `006A30A0`; `006A32B8`; the byte `006F2976` |
| Status | Native, read by AAO |
| Provenance | Origin: AAO research. Names and declarations: Flame's address map (DiaLight). Cross-reference: Netherhold record [ComputerPlayer_SetPersonality](https://github.com/franjom/netherhold/blob/b4a1049bc43d05e2d89db489e4c0b0a8c1bc478f/docs/research/functions/004F8C60.md) (its confidence: STRONGLY INFERRED) |

#### Purpose

Fills the keeper's parameters from one of the nine presets, after replacing the preset where the map asks for another.

#### Algorithm

1. The world's map name is compared with each entry of the exception table `006A30A0` (loop at `004F8D19`); when the
   map is listed and the preset is among the entry's numbers, the entry's replacement preset is used
   (`004F9371`–`004F93AA`).
2. The fields are copied from the preset tables, indexed by the effective preset (`004F8D5C`–`004F933C`).
3. The offensive skill level is clamped against the byte `006F2976` (8 in the stock game).
4. Every preset clears the attack prerequisites "all rooms placed" and "all spells researched" (`004F8FCD`–`004F8FFF`).
5. The mood and disposal flags and the Imp limit are set (`004F9189`–`004F91F1`).
6. The build area `+0x12` is set from the map's width and height.
7. The room order `+0x4C6` is filled by the loop `004F8E75`–`004F8EDE` ([room order](construction.md#the-room-order)).

Facts about the presets that AAO's records hold: Master Keeper has a room area of 25 and a gap of 2 tiles between
rooms; only Master Keeper sets the "bigger Lair when a Portal is taken" bit (`+0x4B2` bit 1). The full contents of the
preset tables are not reproduced here. AAO's diagnostics record the filled profile of every keeper at its first tick
(`KEEPER_PROFILE`), which is how the values on a given map are best read.

#### Open questions

What the world slot `0x90` call does here is not recorded; AAO's equivalence test has no model of it.

### 006A30A0 — Per-map preset exception table

| | |
|---|---|
| Kind | Data of the executable, read by `004F8C60` (`006A30A0`, `006A30A4`, `006A30A8`) |
| Layout | Entries of `0x28` bytes: a pointer to a map name, the replacement preset, and up to eight preset numbers ended by 10; the list ends at the name "End Of List" |
| Status | Verified statically; the effect Observed at runtime |
| Provenance | Origin: AAO research (decoding); an external observation is noted below |

#### Entries

| Map name | Presets replaced | Replacement |
|---|---|---|
| Spiral, Pass | 0, 3, 4 | 1 Conqueror |
| Caverns | 0, 1, 3, 4, 6, 7 | 2 Psychotic |
| Clover | 0, 1, 3, 6, 7 | 2 Psychotic |
| Olympia | 2 | 0 Master Keeper |
| OnSlaught | 2–8 | 0 Master Keeper |
| Siege | 5, 7, 8 | 0 Master Keeper |
| Frosty's Castle | 4, 6, 8 | 0 Master Keeper |
| Frosty's Lair | 4, 5 | 0 Master Keeper |
| Frosty's Realm, Furnace | 6 | 0 Master Keeper |
| No Mans Land | 4, 6 | 0 Master Keeper |

Alcatraz is not listed.

#### Effect

A keeper given Master Keeper in the lobby plays the Conqueror on Spiral and Pass and the Psychotic on Caverns and
Clover. AAO's match logs show the Conqueror's values on Spiral and the Psychotic's on Caverns and Clover, for original
and AAO keepers alike, because AAO applies its configuration over the filled profile. Observed at runtime.

#### External observation and AAO's verification

- **External observation** (Smart AI fork, as described in an external report): the report pointed to data at
  `006A30A0` read by the preset setter and described it as nine dwords, without decoding them.
- **AAO's independent verification in the pinned EXE:** AAO had located the comparison of the map name in its own
  earlier reading of the preset setter. The decoding of the entries, the replacement rule and the table above are AAO's,
  from the machine code and the strings it points to; the effect was confirmed in AAO's match logs.

#### Open questions

Whether the compared name is the map's file name or its title is not recorded.

### 004F8750 — Unpack a level's player record

| | |
|---|---|
| Flame name | `init_4F8750` |
| Extent | `004F8750`–`004F8C57`, 1,287 bytes, 322 instructions |
| Native signature | `int __thiscall MyComputerPlayer::init_4F8750(int)` |
| Called by | `004BB820`, from the level loader `0051F0B0` |
| Calls | `004C19C0` (`CPlayer::addMana`); data `006F2976` |
| Status | Native, read by AAO (in part) |
| Provenance | Origin: AAO research. Names and declarations: Flame's address map (DiaLight). Cross-reference: Netherhold record [ComputerPlayer_UnpackParameters](https://github.com/franjom/netherhold/blob/b4a1049bc43d05e2d89db489e4c0b0a8c1bc478f/docs/research/functions/004F8750.md) (its confidence: HYPOTHESIS) |

#### Purpose

Fills the keeper's parameters from a computer player record the level defines (the field block at the record's offset
`0x28`), for maps that author their own keepers.

#### Algorithm (what AAO verified)

- It writes the creature skill level, `+0x4B2` bits 19–22, as min(the record's byte `+0x52`, byte `006F2976`) & 0xF
  (`004F88C5`–`004F88E8`). AAO's records name this as the writer of these bits; the preset setter `004F8C60` also clamps
  an offensive skill level against `006F2976`. Whether the preset setter writes the same bits is Open here.
- It can copy a level-authored room order in place of the default one.

The rest of the mapping from the record to the fields is not recorded by AAO; see Netherhold's record.

## Lifecycle, save and utility functions

### 004F8180 — Initialiser of the job table

| | |
|---|---|
| Flame name | `sub_4F8180` |
| Extent | `004F8180`–`004F82D2`, 338 bytes, 69 instructions |
| Called by | none in the code: a static initialiser of the executable |
| Data written | `006ED490`–`006ED539` |
| Status | Native, read by AAO. AAO's equivalence test runs this original initialiser and compares the table it writes with the table its model expects |
| Provenance | Origin: AAO research. Cross-reference: Netherhold record [ComputerPlayer_InitJobRooms](https://github.com/franjom/netherhold/blob/b4a1049bc43d05e2d89db489e4c0b0a8c1bc478f/docs/research/functions/004F8180.md) (its confidence: STRONGLY INFERRED) |

#### Purpose and algorithm

Writes the job table `006ED490` (below): ten entries, of which four are filled.

### 006ED490 — The job table

| | |
|---|---|
| Flame name | `g_jobRooms` |
| Layout | 10 entries of 17 bytes: `+0` a room type, `+1` a 16-byte member-function pointer (a creature test) |
| Written by | `004F8180` |
| Read by | the job moves `00503690` (through the pointer), the checksum `005039F0`, the dump `00503F50` |
| Status | Verified statically; checked by AAO's equivalence test |

| Job | Room | Test |
|---|---|---|
| 3 | 6 (Library) | `00502E90` research job test |
| 4 | 7 (Training Room) | `00502EF0` training job test |
| 5 | `0xA` (Workshop) | `004B4C20` (always answers 1) |
| 7 | `0xC` (Torture Chamber) | `00484940` (always answers 0) |
| others | empty | — |

The job moves and both job tests are described in [creatures](creatures.md).

### 004F85F0 — Keeper initialisation and start directions

| | |
|---|---|
| Flame name | `sub_4F85F0` |
| Extent | `004F85F0`–`004F86A2`, 178 bytes, 68 instructions |
| Native signature | `int __thiscall MyComputerPlayer::sub_4F85F0(CWorld *, CPlayer *)` |
| Called by | `CPlayer::sub_4BB880` `004BB880` |
| Calls | `004C5F50` Heart position (contract-verified) |
| Status | Native, read by AAO |
| Provenance | Origin: AAO research. Names and declarations: Flame's address map (DiaLight). Cross-reference: Netherhold record [ComputerPlayer_Init](https://github.com/franjom/netherhold/blob/b4a1049bc43d05e2d89db489e4c0b0a8c1bc478f/docs/research/functions/004F85F0.md) (its confidence: STRONGLY INFERRED) |

#### Algorithm

1. Rebinds `+0xA` (world) and `+0xE` (player).
2. Compares the Heart with the map centre. Along the axis of the larger offset it stores the Heart's side in flag bits
   10–11 (0: dy ≤ 0, 2: dy > 0, 1: dx ≤ 0, 3: dx > 0) and the opposite direction, toward the centre, in bits 12–13
   (`004F867A`–`004F869B`).
3. Clears bits 8–9 (the current search direction).

The bits are read for decisions only by room planning `004FC690` (`004FCA6B`, `004FCA77`) and site selection
`004FCE70` (`004FCEE4`–`004FCFD1`): see [construction](construction.md#004fc690--room-planning). A keeper that misses
this call keeps both directions 0 ([taking over the local slot](#taking-over-the-local-slot)).

### 004F8360 — Reset of the task and planning state

| | |
|---|---|
| Flame name | none: the function is not in Flame's address map; AAO labels it `stateReset_4F8360` |
| Extent | starts at `004F8360`, 643 bytes; its end address is not recorded |
| Called by | reached by a jump from `initAsAiPlayer` `004BB800` |
| Status | Native, read by AAO (in part) |
| Provenance | Origin: AAO research. Cross-reference: Netherhold record [FieldInitializer_004F8360](https://github.com/franjom/netherhold/blob/b4a1049bc43d05e2d89db489e4c0b0a8c1bc478f/docs/research/functions/004F8360.md) (its confidence: HYPOTHESIS) |

Clears the keeper's task and planning state when a computer player is turned on. AAO verified one of its writes:
`flags &= 0xC3C00001`, which among other bits clears the start directions (bits 10–13). The other fields it writes are
not recorded here.

### 004F82E0 — Constructor

| | |
|---|---|
| Flame name | `constructor` |
| Extent | `004F82E0`–`004F8328`, 72 bytes |
| Native signature | `MyComputerPlayer *__thiscall MyComputerPlayer::constructor()` |
| Called by | `CPlayer` init `004B8640` |
| Calls | `00401000` (`objarr_init`), with `0040D640` as the element constructor |
| Status | Native; behaviour Open |
| Provenance | Names and declarations: Flame's address map (DiaLight). Cross-reference: Netherhold record [ComputerPlayer_Construct](https://github.com/franjom/netherhold/blob/b4a1049bc43d05e2d89db489e4c0b0a8c1bc478f/docs/research/functions/004F82E0.md) (its confidence: STRONGLY INFERRED) |

Inference: the array initialiser call constructs the object's sixteen breach records (`+0x9F`, `0x41` bytes each);
Flame's address map names the type of those records after an address inside this constructor (`004F82EC`). AAO
recorded only the callee and its argument; the element constructor `0040D640` returns at once.

### 004F8330 — Attach to the world and the player

| | |
|---|---|
| Flame name | `init` |
| Extent | `004F8330`–`004F834C`, 28 bytes, 9 instructions |
| Native signature | `int __thiscall MyComputerPlayer::init(CWorld *, CPlayer *)` |
| Called by | `CPlayer` init `004B8640` |
| Status | Native; behaviour by Inference |
| Provenance | Names and declarations: Flame's address map (DiaLight). Cross-reference: Netherhold record [ComputerPlayer_Attach](https://github.com/franjom/netherhold/blob/b4a1049bc43d05e2d89db489e4c0b0a8c1bc478f/docs/research/functions/004F8330.md) (its confidence: STRONGLY INFERRED) |

Called right after the constructor with the world and the player. Inference from its size, declaration and caller: it
stores the two pointers at `+0xA` and `+0xE`, which `004F85F0` later rebinds.

### 004F8350 — Detach

| | |
|---|---|
| Flame name | `close` |
| Extent | `004F8350`–`004F835F`, 15 bytes, 7 instructions |
| Native signature | `char __thiscall MyComputerPlayer::close()` |
| Called by | one caller outside the block, not recorded here |
| Status | Native; behaviour Open |
| Provenance | Names and declarations: Flame's address map (DiaLight). Cross-reference: Netherhold record [ComputerPlayer_Detach](https://github.com/franjom/netherhold/blob/b4a1049bc43d05e2d89db489e4c0b0a8c1bc478f/docs/research/functions/004F8350.md) (its confidence: STRONGLY INFERRED) |

AAO has not read this function beyond its extent and declaration.

### 004F8710 — Save the keeper block

| | |
|---|---|
| Flame name | `fun_4F8710` |
| Extent | `004F8710`–`004F8747`, 55 bytes, 23 instructions |
| Native signature | `BOOL __thiscall MyComputerPlayer::fun_4F8710(MyFile_Disc **)` |
| Called by | the player save (`004B91DF`), when `+0x10FA` is set |
| Calls | `005B3EE0` (`MyFile_Disc_writeBytes`) |
| Status | Native, read by AAO |
| Provenance | Origin: AAO research. Names and declarations: Flame's address map (DiaLight). Cross-reference: Netherhold record [ComputerPlayer_Save](https://github.com/franjom/netherhold/blob/b4a1049bc43d05e2d89db489e4c0b0a8c1bc478f/docs/research/functions/004F8710.md) (its confidence: STRONGLY INFERRED) |

Writes the whole keeper object, `0x4F9` bytes, to the save file. Pointers are written as they are; the load restores
them. No AI state outside the object is saved, so anything AAO keeps beside the keeper is rebuilt after a load.

### 004F86B0 — Load the keeper block

| | |
|---|---|
| Flame name | `sub_4F86B0` (no declaration in Flame's map) |
| Extent | `004F86B0`–`004F8704`, 84 bytes, 38 instructions |
| Called by | the player load (`004B96B2`), when `+0x10FA` is set |
| Calls | `005B3EB0` (`MyFile_Disc_readBytes`) |
| Status | Native, read by AAO |
| Provenance | Origin: AAO research. Names: Flame's address map (DiaLight). Cross-reference: Netherhold record [ComputerPlayer_Load](https://github.com/franjom/netherhold/blob/b4a1049bc43d05e2d89db489e4c0b0a8c1bc478f/docs/research/functions/004F86B0.md) (its confidence: STRONGLY INFERRED) |

Reads `0x4F9` bytes into the object and, on success, restores the world and player pointers.

### 005039F0 — Checksum of the keeper block

| | |
|---|---|
| Flame name | `calcChecksum` |
| Extent | `005039F0`–`00503F4F`, 1,375 bytes, 477 instructions |
| Native signature | `uint32_t __thiscall MyComputerPlayer::calcChecksum()` |
| Called by | `CPlayer::calcChecksum`, part of the engine's state checksum `0050F3D0` |
| Data read | the job table `006ED490`, `006ED53A`; the keeper's fields, profile fields included |
| Status | Native, read by AAO (in part) |
| Provenance | Origin: AAO research. Names and declarations: Flame's address map (DiaLight). Cross-reference: Netherhold record [ComputerPlayer_Checksum](https://github.com/franjom/netherhold/blob/b4a1049bc43d05e2d89db489e4c0b0a8c1bc478f/docs/research/functions/005039F0.md) (its confidence: STRONGLY INFERRED) |

Folds the keeper's fields into the checksum the engine compares in network play and on replay. AAO found it as a
reader of several profile fields that have no other reader (`+0x4BE`, `+0x4D6`, `+0x4BF` at `005039F5`). A change AAO
makes to a profile field therefore changes this checksum; AAO's configuration applies in Skirmish only. The full list of
fields it reads is not recorded here.

### 00503F50 — Debug dump

| | |
|---|---|
| Flame name | `dump` |
| Extent | `00503F50`–`00504D57`, 3,591 bytes, 990 instructions |
| Native signature | `void __thiscall MyComputerPlayer::dump()` |
| Called by | one caller outside the block, not recorded here |
| Calls | `005595C0` (`MyWindow_log_printf`); format strings `006A337C`–`006A41C8`; `00756EE8` (`MyWindow_instance`) |
| Status | Native; behaviour Open |
| Provenance | Names and declarations: Flame's address map (DiaLight). Netherhold has no record of this function |

Prints the keeper's fields through the game's log window. It is one of the few readers of several profile fields
(`+0x4BE`, `+0x4BF` at `00504839`, `+0x4C0`, `+0x4D6`). Whether the shipped game ever calls it is not recorded.

### 004F8150 — Text lookup

| | |
|---|---|
| Flame name | `sub_4F8150` |
| Extent | `004F8150`–`004F8179`, 41 bytes, 15 instructions |
| Called by | one caller outside the block, not recorded here |
| Calls | `00553A60` (`MyMbStringList_idx1091_getMbString`), `00553B90` (`MBToUni_convert`) |
| Status | Native; behaviour Open |
| Provenance | Names: Flame's address map (DiaLight). Netherhold has no record of this function |

Looks up a string of the game's text list and converts it to a wide string. Which text and for what is not recorded.

## Sources

- Flame by DiaLight: [address map `mapping/DKII_EXE_v170.sgmap`](https://github.com/DiaLight/Flame/blob/f6e2a3d385bf2e6e95dc70cab88aa387bb7659d9/mapping/DKII_EXE_v170.sgmap)
  and the [upstream keeper tick `src/dk2/MyComputerPlayer.cpp`](https://github.com/DiaLight/Flame/blob/f6e2a3d385bf2e6e95dc70cab88aa387bb7659d9/src/dk2/MyComputerPlayer.cpp).
- Netherhold: [overview of the keeper AI](https://github.com/franjom/netherhold/blob/b4a1049bc43d05e2d89db489e4c0b0a8c1bc478f/docs/KEEPER_AI.md)
  and the function records linked in the entries.
- AAO: [`src/native_ai_reconstruction.cpp`](../../src/native_ai_reconstruction.cpp),
  [`src/native_ai_reconstruction.h`](../../src/native_ai_reconstruction.h),
  [`src/behavior_config.h`](../../src/behavior_config.h), the equivalence test
  [`tests/native_ai_equivalence.cpp`](../../tests/native_ai_equivalence.cpp) and the configuration
  [`config/AAO_Behavior_Normal.toml`](../../config/AAO_Behavior_Normal.toml).

---

Part of the [Dungeon Keeper II — Native Engine Reference](README.md) by GeroyAnekdotov, Advanced AI Overhaul. Text
licensed under [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/); see [Licence](README.md#licence) for what it covers.

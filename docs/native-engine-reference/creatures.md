# Creature management by the computer keeper

This chapter describes how the original computer keeper of Dungeon Keeper II 1.7 manages its own creatures. It covers
army readiness and the free level grant, training in the Training Room and the Combat Pit, the job moves and the job
table, research and the dismissal of a creature to make room for a researcher, the disposal and care of angry creatures,
prisoners, the activation of specials, the rescue of the wounded, and the slap step. All twelve functions belong to the
keeper AI block of `DKII-DX.exe` (see the [README](README.md#the-target-executable) for the executable and its hash).

Ten of the twelve are reconstructed by AAO and equivalence-verified against the original machine code. Two stay native:
the make-happy remedy `004F9710` and the slap step `00502F00`. AAO read their machine code but did not translate them.
The status labels are defined in the [verification method](verification-method.md#status-labels). The engine functions
these routines call are summarised [at the end](#engine-functions-and-data-used-by-these-routines); their full calling
contracts are in [Engine interfaces](engine-interfaces.md).

## Contents

| Address | Name | Status |
|---|---|---|
| [`004FAB10`](#004fab10--army-readiness-test) | Army readiness test and level grant | Reconstructed and equivalence-verified, 22/22 blocks |
| [`004FF5C0`](#004ff5c0--training-moves) | Training moves | Reconstructed and equivalence-verified, 53/53 blocks |
| [`00503690`](#00503690--job-moves) | Job moves | Reconstructed and equivalence-verified, 45/45 blocks |
| [`00502E90`](#00502e90--research-job-test) | Research job test | Reconstructed and equivalence-verified, 7/7 blocks |
| [`00502EF0`](#00502ef0--training-job-test) | Training job test | Reconstructed and equivalence-verified, 1/1 block |
| [`004FA8D0`](#004fa8d0--making-room-for-a-researcher) | Making room for a researcher | Reconstructed and equivalence-verified, 29/29 blocks |
| [`004F9520`](#004f9520--disposal-of-an-angry-creature) | Disposal of an angry creature | Reconstructed and equivalence-verified, 13/13 blocks |
| [`004F9710`](#004f9710--make-happy-remedy) | Make-happy remedy | Native, read by AAO |
| [`005006D0`](#005006d0--prisoner-step) | Prisoner step | Reconstructed and equivalence-verified, 60/60 blocks |
| [`00500520`](#00500520--activation-of-specials) | Activation of specials | Reconstructed and equivalence-verified, 12/12 blocks |
| [`004FF260`](#004ff260--retreat-of-the-wounded) | Retreat of the wounded | Reconstructed and equivalence-verified, 37/37 blocks |
| [`00502F00`](#00502f00--slap-step) | Slap step | Native, read by AAO |

Further sections:

- [Where these routines run in the keeper tick](#where-these-routines-run-in-the-keeper-tick)
- [Shared rules of the pick-up routines](#shared-rules-of-the-pick-up-routines)
- [Engine functions and data used by these routines](#engine-functions-and-data-used-by-these-routines)
- [Related engine mechanics](#related-engine-mechanics)
- [Sources](#sources)

## Where these routines run in the keeper tick

The keeper tick `00500C20` exists as C++ in Flame (DiaLight's reconstruction; it is not equivalence-tested by AAO). See
[the architecture chapter](keeper-ai-architecture.md) for the tick, its task phases and its action budget. The creature
routines run in this order in the tick, each only while the action budget has something left:

1. The message handler `004FA400` handles messages 17 and 18 (angry or unhappy creatures). It calls the make-happy
   remedy `004F9710` or the disposal `004F9520`, depending on the profile flags (see those entries).
2. The retreat of the wounded `004FF260` runs after the event tasks, the attack management and the Call to Arms removal
   test.
3. The activation of specials `00500520` spends no action.
4. A draw of 100 is made every tick. When it is below the training review chance (natively 50), the tick asks the readiness test `004FAB10`. When that answers "not ready", the training moves
   `004FF5C0` follow.
5. A draw of 3 is made every tick. When it is at least the keeper's "probability of moving a creature for research" and
   flag 4 of the keeper's feature flags is set:
   - if a keeper spell awaits research and the keeper has a Library, the tick calls `004FA8D0` (making room for a
     researcher);
   - the job moves `00503690` follow when the keeper has no event task, or its current event task is not 1.
6. The slap step `00502F00` runs with flag `0x20` of the keeper's feature flags.
7. The prisoner step `005006D0`.

Each pick-up costs the keeper one unit of the action budget the tick hands from step to step (the routines that take a
budget return what is left). How the budget is set per tick is described in [the architecture chapter](keeper-ai-architecture.md).

## Shared rules of the pick-up routines

Every routine of this chapter that moves a creature by hand uses the same engine sequence and most of the same tests.
These are **Verified statically** and covered by the equivalence test of each reconstruction.

- **Permission**: `CCreature::_belongsTo` `0048E6A0`, asked with the keeper's player tag.
- **Pick-up**: `CPlayer::fun_4BFBD0` `004BFBD0` prepares the pick-up, then `CPlayer::takeThingInHand` `004BC500` takes the
  creature. Neither answer is used.
- **Drop**: the routine asks `CPlayer::hasThingInHand` `004BCAE0` whether the hand holds the creature. Only then does it
  drop with `CPlayer::dropThingFromHand` `004BC710`. The drop point is 0x100 to the right and down of a tile centre
  (positions are 20.12 fixed point), z 0, angle word 0. The Torture Chamber drop of `005006D0` is the one exception:
  it uses the slab centre itself.
- **The anti-thrash rule**: a creature is left alone while its dropped counter (`+0x46D`) is at most `0x12C` and the
  game tick is above `0x12C`. AAO's sources cite it at `004FF731`, `004FA9F5`, `00503889`, `004FF37F`, `005007C2` and
  their copies.
- **Common exclusions** (the set differs slightly per routine; each entry gives its own):
  - a creature already in the hand;
  - a creature in state `0x4C` (just dropped);
  - a creature in one of the states `CCreature::fun_48F350` `0048F350` answers for;
  - a creature in a state of kind 7 (byte `+0x16` of its entry in the state table `006DA8B0`);
  - a creature with a non-zero "dropped for a job" word (`+0x2BC`).
- **A random room of a type**: `CPlayer::findRoomOfType` `004C6460` draws a random room of the requested type. The draw
  is part of the random sequence every reconstruction must reproduce.
- **A free slab**: the room slot search `004E8210` picks a random slab of a room that an engine predicate accepts.
- **Re-reading**: every routine reads the player pointer again before each engine call, and reads the next creature of
  a list after the calls on the current one, as the original does. The reconstructions keep both orders.

---

### 004FAB10 — Army readiness test

| | |
|---|---|
| Flame name | `fun_4FAB10` |
| Extent | `004FAB10`–`004FAC3B`, 300 bytes, 108 instructions, no random draw |
| Native signature | `int __thiscall MyComputerPlayer::fun_4FAB10()`; returns 1 (ready) or 0 |
| AAO C++ | `aao::recon::armyReadiness` (dispatcher `aao::checkArmyReadiness`) in [`src/native_ai_reconstruction.cpp`](../../src/native_ai_reconstruction.cpp) |
| Called by | the keeper tick `00500C20` (after its training review draw); the attack planner `004FAEF0` ([Attacks](offence.md)); the training job test `00502EF0` |
| Calls | `CCreature::fun_48B120` `0048B120` (the level grant) |
| Profile fields read | `+0x4D7` minimum creature count (compared signed, `jg`); `+0x4B2` bits 19 to 22, the creature skill level |
| AAO configuration | `[reconstruction] army_readiness`; `[attack] minimum_creatures` (`+0x4D7`); `[attack] minimum_creature_level` (`+0x4B2` bits 19–22); `[functions] readiness_and_training` (the tick's call) |
| Status | Reconstructed and equivalence-verified, 22 of 22 blocks |
| Provenance | Origin: AAO research. Names and declarations: Flame's address map (DiaLight). Cross-reference: Netherhold record [`ComputerPlayer_ArmyReady`](https://github.com/franjom/netherhold/blob/b4a1049bc43d05e2d89db489e4c0b0a8c1bc478f/docs/research/functions/004FAB10.md) (its confidence: hypothesis) |

**Purpose.** Decides whether the keeper's army is ready. It is ready when the keeper has more non-workers than the
preset's minimum and every non-worker is at least at the preset's skill level. Before the final test it gives one free
level to creatures below the skill level, under a condition that compares a count with a level. This free level is a
native advantage of the computer player.

**Algorithm.**

1. **Counting walk.** Walks the keeper's creatures (`CPlayer +0x06`, then `+0x10` of each thing). Workers (definition
   flag `0x1` at `+0x686`) are skipped. It counts the non-workers and, among them, those whose level (`+0x403`) is below
   the skill level (`jae` at `004FAB58`).
2. If the number of non-workers is not above the minimum creature count (`004FAB7B`, signed), it answers 0.
3. **Grant condition.** The grant is made when both hold:
   - the number of non-workers below the skill level is at most the skill level itself (`004FAB92`, `cmp ebp, edx`,
     signed `jg`);
   - and that number is below the number of non-workers (`004FAB96`, `jge`).
4. **Grant walk.** For each non-worker still below the skill level, from the creature the function looked up first,
   `0048B120` raises its level by one. Its answer is not used: `xor eax, eax` follows the call at `004FABC6`. The skill
   level is read again for every creature after a grant.
5. **Final walk.** Reads the player and its first creature again (`004FABDC`). Any non-worker below the skill level
   answers 0 (`004FAC14`, `jb`). Otherwise it answers 1. A grant can therefore make the army ready in the same call.
6. The final walk also answers 1 when it finds no creature at all (`004FAC35`). This needs the player's list to have
   become empty during the grants; only a test device of AAO's equivalence test reaches that block.

**Known defects of the original.**

- **A count compared with a level** (`004FAB92`, `cmp ebp, edx`). The grant condition compares the number of creatures
  below the skill level with the skill level. For example, with the Master Keeper's skill level 8, nine or more
  creatures below level 8 get no grant at all, while eight or fewer each get one level. The reconstruction keeps the
  defect. Verified statically; Netherhold's record was not checked by AAO for this defect.

**AAO policy branches** (off in the native configuration):

- `[advantages] level_grant` skips the grant call and nothing else.
- `[advantages] level_grant_to_level` is the ceiling of the counting walk, the grant condition and the grant walk.
- `[training] train_to_level` is the level of the final walk.

The training level acts only on the calls of the tick and the training job test. The original attack planner calls
the original function; AAO's reconstructed planner calls this reconstruction with the profile's level for the final
walk, and with the same two level grant settings as the tick.

**Every way to the level grant from the computer player's code.** `0048B120` is the engine's general level-up: the
executable calls it from 20 places (experience, training, a level-raising special, the level of a Temple reward,
creatures loaded with a map, a cheat). Inside the keeper AI block (`004F8150`–`00504D5F`) the only call is `004FABC6`
in this function. This function has three callers and is never used as a value in a table: the keeper tick
(`00500E21`), the attack planner `004FAEF0` (`004FAF32`) and the training job test `00502EF0`, which the job moves
`00503690` reach through the job table. A keeper is therefore given no level by its AI code when all three callers
run AAO's reconstruction with `[advantages] level_grant` off; with the original attack planner, job moves or training
job test the original function runs and grants whatever the setting says. Verified statically (every direct call and
every use of the two addresses as a value in the pinned executable).

**Open questions.**

- What else the level grant `0048B120` changes. Its listing shows a call of `processTakeDamage` `004B2CE0`, which AAO's
  model of the grant does not run.
- Whether the grant can remove a creature from its player's creature list. The listing does not show it either way.

---

### 004FF5C0 — Training moves

| | |
|---|---|
| Flame name | `fun_4FF5C0_drop1_1` |
| Extent | `004FF5C0`–`004FFA45`, 1,158 bytes, 319 instructions, 43 branches |
| Native signature | `char __thiscall MyComputerPlayer::fun_4FF5C0_drop1_1(char actionsLeft)`; returns the budget left |
| AAO C++ | `aao::recon::trainingMoves` (dispatcher `aao::moveToTraining`) |
| Called by | the keeper tick, when `004FAB10` answered "not ready" |
| Calls | `004C6460`, `00478050`, `0048E6A0`, `0048F350`, `004BC500`, `004BC710`, `004BCAE0`, `004BFBD0`, `00517490` (game tick), and the room slot search `004E8210`. `004E8210` has no Flame declaration and is called at its image address |
| Data read | the level limit byte `006F28FC` (`Obj6F2550 +0x3AC`), read in place, not through the pointer `006E4154`; the level tables through `006E4154`; the state table entries `006DA8C6` (`+0x16` of `006DA8B0`) |
| Profile fields read | `+0x98` the room being built (low seven bits); `+0x4B2` bits 19 to 22, the skill level (`004FF6FB`, `004FF707`) |
| AAO configuration | `[reconstruction] training_moves`; `[attack] minimum_creature_level`; `[functions] readiness_and_training` |
| Status | Reconstructed and equivalence-verified, 53 of 53 blocks |
| Provenance | Origin: AAO research. Names and declarations: Flame's address map (DiaLight). Cross-reference: Netherhold record [`ComputerPlayer_TrainingMoves`](https://github.com/franjom/netherhold/blob/b4a1049bc43d05e2d89db489e4c0b0a8c1bc478f/docs/research/functions/004FF5C0.md) (its confidence: hypothesis) |

**Purpose.** Lifts the keeper's fighters that are not yet developed into the Training Room (room type 7) or onto the
Combat Pit (room type `0x10`). It spends one action of the budget per pick-up attempt.

**Algorithm.**

1. **Room lookup.** Looks up one random Training Room and one random Combat Pit (`004C6460` for each; the output stays
   null without one). Nothing is done unless either:
   - a Combat Pit exists and the room being built (`+0x98 & 0x7F`) is not a Combat Pit; or
   - a Training Room exists and the room being built is not a Training Room.
2. **Walk.** Walks the keeper's creatures while the budget lasts. Workers are skipped.
3. **The experience a fighter needs** for its next level. At level 1 it is the definition's base experience (`+0x6B5`).
   At other levels it is that value scaled by the experience table of `Obj6F2550` (`+0x1B9`, a signed word per level),
   clamped to 0..`0xFFFE` (`004FF6B7`). Three quarters of it are taken (`004FF6CF`, a signed division by 4).
4. **Choice of path.**
   - Experience (`+0x3FF`, compared unsigned, `ja` at `004FF6E0`) above the three quarters: the **Combat Pit path**.
   - Otherwise, a level at or above the level limit `006F28FC` (`jb` at `004FF6E8`) and below the skill level
     (`004FF707`): also the Combat Pit path.
   - Every other fighter takes the **Training Room path**: one below the level limit, or one at the limit and at least
     at the skill level.
5. **Training Room path** (`004FF70F`).
   - Needs a Training Room that is not the room being built, the anti-thrash rule not holding the creature, and these
     tests in this order:
     - its state group (`00478050`) is not `0xD`;
     - it was not dropped for a job (`+0x2BC`);
     - its state kind is not 7;
     - its state group is not `0x16` (asked a second time);
     - it is not in the hand;
     - it is not in state `0x4C`;
     - it is not in a state of `0048F350`.
   - Then the pick-up permission. Then a slab from `004E8210` with the predicate arguments 1 and 0 (`004FF803`). Then the
     pick-up, and a drop 0x100 right and down of the slab's centre.
   - One action is spent (`004FFA1F`) whatever the permission and the slab search answered.
6. **Combat Pit path** (`004FF86B`).
   - Needs a Combat Pit that is not the room being built.
   - Needs health (`+0x40`, signed) above three quarters of the creature's full health (`004FF8D9`). The full health is
     the definition's `+0x692` at level 1, else that value scaled by the health table at `+0xE1`.
   - Then the anti-thrash rule and the same tests as above, with stay group `0x10` in place of `0xD`.
   - Then, in the opposite order to the Training Room path: the slab search (`004FF9A8`) before the permission.
   - Then the pick-up and the drop. One action is spent.

The state groups: `0xD` keeps a creature in the Training Room path, `0x10` in the Combat Pit path. `0x16` (the fight
states 199 to 203, per AAO's model) keeps it on both paths.

**Known defects of the original.**

- No defect is listed by AAO for this function.
- **Observed at runtime** in AAO's earlier research: creatures already at the skill level were dropped into the Training
  Room repeatedly. The algorithm explains it. A fighter at or above the skill level whose experience is still at most
  three quarters of its next level takes the Training Room path. The Training Room path has no level test of its own
  beyond the level limit. The training moves run whenever the readiness test says "not ready", which one creature below
  the skill level is enough to cause.
- The level limit `006F28FC` was 4 in the stock data AAO read. The Training Room cannot train beyond it.

**AAO policy branches** (off in the native configuration):

- `[training] combat_pit_first`: the Combat Pit first, with the native pick-up tests.
- `[training] train_to_level`: the level of the Combat Pit path choice; it also passes over a fighter of a running
  combat operation.
- `[training.research]`: researchers are held for research.
- `[creatures.expel]`: creatures to be expelled are held.
- `[creatures.welfare] hold_needy`: needy creatures are held.

**Open questions.**

- Which slabs the room slot predicates accept (see [`004E8210`](#engine-functions-and-data-used-by-these-routines)).

---

### 00503690 — Job moves

| | |
|---|---|
| Flame name | `fun_503690` |
| Extent | `00503690`–`005039EF`, 864 bytes, 241 instructions, 33 branches, 1 random draw |
| Native signature | `int __thiscall MyComputerPlayer::fun_503690(int actionsLeft)`. The tick passes the budget zero-extended from a byte and keeps the low byte of the answer |
| AAO C++ | `aao::recon::jobMoves` (dispatcher `aao::moveToJobs`) |
| Called by | the keeper tick (research block, see [above](#where-these-routines-run-in-the-keeper-tick)) |
| Calls | `CPlayer::fun_4BCAB0` `004BCAB0` (the hand's entry by index), the job slot `004944D0`, `004C6460`, `004BC710`, `00478A20` (the job class of a state), `00517490`, `004BFBD0`, `004BC500`, `0048E6A0`, `randomInt` `005558D0`, and the job tests of the job table (`00502E90`, `00502EF0` and two engine functions) |
| Data read | the job table `006ED490` (in place, never patched); the state table `006DA8B0`; the object table `006EE540`; `006A3348`, the source-file name the draw passes |
| AAO configuration | `[reconstruction] job_moves`; `[functions] research` (the tick's call) |
| Status | Reconstructed and equivalence-verified, 45 of 45 blocks |
| Provenance | Origin: AAO research. Names and declarations: Flame's address map (DiaLight). Cross-reference: Netherhold record [`Keeper_JobPlacement`](https://github.com/franjom/netherhold/blob/b4a1049bc43d05e2d89db489e4c0b0a8c1bc478f/docs/research/functions/00503690.md) (its confidence: strongly inferred) |

**Purpose.**

- **First part:** empties the keeper's hand by dropping each held creature at a room of its job.
- **Second part:** on a draw of 10 in 100, lifts creatures of state job class 5 for a job whose room exists and whose job
  test agrees.

**The job table `006ED490`.**

- Ten entries of 17 bytes, written once by the static initialiser `004F8180`. Each entry holds:
  - `+0`: the room type of the job (0 means no room);
  - `+1`: a 16-byte pointer to a member function of the computer player that says whether a creature may be placed for
    the job. The function is at `+0` of the pointer and its this-adjustment at `+4`; the two words behind them are
    copied and not used.
- Job classes 10 and above have no entry: `00503736` and `00503908` test `jae 10`.

The entries AAO records (**Verified statically**):

| Job class | Room type | Job test | Test's answer |
|---|---|---|---|
| 3 (research) | 6 (Library) | `00502E90` | see that entry |
| 4 (training) | 7 (Training Room) | `00502EF0` | see that entry |
| 5 | `0xA` | `004B4C20` | always 1 |
| 7 | `0xC` (Torture Chamber) | `00484940` | always 0 |

**Algorithm.**

1. **First part: the hand.** While the hand holds something (`CPlayer` hand count) and the budget lasts:
   1. The last thing taken (index count − 1) is read with `004BCAB0`, and its tag is looked up in the object table
      without a test.
   2. If it is a creature (thing type `+0x12`, the whole dword, is 0), its job slots are walked in order (`004944D0`;
      definition `+0x628`, 6 bytes each with the job class at `+5`; count `+0x78B`).
   3. The first slot whose job class has a room type in the table, and for which the keeper has such a room (a random
      one, `004C6460`), gets the drop: at that room's centre tile plus 0x100. No job test is asked here. After a drop the
      hand count is read again.
   4. Every pass costs one action (`005037F0`), whether something was dropped or not. The loop ends when the hand is
      empty.
2. **The draw.** A draw of 100 is made (`ComputerPlayer.cpp` line `0x1D77`, `00503816`). It is made whatever the budget
   left.
3. **The gates.** The second part runs only when:
   - the draw is below 10;
   - the budget is not 0 (`00503827`);
   - the hand is not full (count `+0x1BF` against capacity `+0x1C0`, `00503840`).
4. **Second part: the walk.** For each creature of the keeper, the creature is passed over unless all of these hold:
   - the job class of its current state (`00478A20`) is 5;
   - it is not in state `0x4B` or `0x4C`;
   - the anti-thrash rule does not hold it;
   - it was not dropped for a job (`+0x2BC`);
   - after a re-read of the state id (`005038B3`): the state kind is not 7 and the state is not `0xD1`.
5. **Choice of job.** For such a creature, its job slots are walked in order. The first slot whose room type exists
   (`004C6460`), whose job test answers non-zero (`00503966`) and for which the keeper may pick the creature up
   (`0048E6A0`) is taken:
   - the pick-up is prepared and made, with neither answer used;
   - one action is spent (`005039EA`).
   The creature is not dropped here: the first part of a later call drops it at the room of its first job slot that
   has a room.
6. After each creature, the walk ends when the budget is spent or the hand is full.

**Known defects of the original.**

- **A pass that drops nothing still costs an action and looks at the same thing again.** The jumps at `005036DC`,
  `005036F6`, `00503714` and the end of the slot walk all lead to `005037E8`.
  - A non-creature in the hand, or a creature none of whose jobs has a room, therefore uses up the whole budget.
  - The second part then does not run.
  - Nothing else takes such a creature out of the hand, so the same happens at every later call: the keeper's
    remaining actions of every game turn are spent here, and the steps of the tick that come after the job moves get
    none. It needs a room that is lost between the lift of the second part and the next call.
  - Verified statically. Observed in two matches by AAO: after a keeper's last Training Room tiles were turned into a
    Combat Pit, its job moves took every remaining action for the rest of the match and sent no order.
    Netherhold's record was not checked by AAO for this defect.
- **A lift for one job can end at another room.** The first part drops a held creature at the room of its first job
  slot that has a room, whatever job it was lifted for. Verified statically; it follows from the two parts.

**AAO policy branches** (off in the native configuration):

- `[training] train_to_level`: participants of combat operations are passed over.
- `[training.research]`: researchers are carried to the Library.
- `[creatures.expel]` and `[creatures.welfare] hold_needy`: creatures they name are held.

**Open questions.**

- Whether other engine code reads the job table `006ED490`.
- What job class 5 of `00478A20` stands for. AAO's source calls it the idle class, but the meaning is not established
  in AAO's records; see the slap step.

---

### 00502E90 — Research job test

| | |
|---|---|
| Flame name | `sub_502E90` |
| Extent | `00502E90`–`00502EE9`, 90 bytes, 41 instructions |
| Native signature | `int __thiscall MyComputerPlayer::sub_502E90()`; returns 1 or 0 |
| AAO C++ | `aao::recon::researchJobTest` (dispatcher `aao::recon::testResearchJob`) |
| Called by | the job moves `00503690`, through entry 3 of the job table `006ED490` |
| Calls | world virtual slot `0x114` (number of keeper spells); `CPlayer::fun_4BAFA0` `004BAFA0` (spell state); `004C6460`; `004FA8D0` |
| AAO configuration | `[reconstruction] research_job_test` (acts only with `job_moves = true`) |
| Status | Reconstructed and equivalence-verified, 7 of 7 blocks |
| Provenance | Origin: AAO research. Names and declarations: Flame's address map (DiaLight). Cross-reference: Netherhold record [`JobRooms_ResearchMayPlace`](https://github.com/franjom/netherhold/blob/b4a1049bc43d05e2d89db489e4c0b0a8c1bc478f/docs/research/functions/00502E90.md) (its confidence: strongly inferred) |

**Purpose.** Says whether a creature may be lifted for research. The answer is yes while a keeper spell awaits
research.

**Algorithm.**

1. Asks the world for its number of keeper spells (virtual slot `0x114`, signed) once.
2. Asks the spell state (`004BAFA0`) of every number from 1 up to it, in order, until one is 2 ("awaits research").
3. None: answers 0.
4. One found: if the keeper has a Library (room type 6, `004C6460`), it first calls `004FA8D0` (making room for a
   researcher) through its dispatcher. It answers 1 whether or not there is a Library.

**Known defects of the original.** None recorded by AAO. Note that the test answers 1 without a Library. The job moves
then find no Library room and do not lift the creature for this job.

**AAO policy branches.** None of its own. The dispatcher of `004FA8D0` carries that function's policy.

**Open questions.** None recorded.

---

### 00502EF0 — Training job test

| | |
|---|---|
| Flame name | `sub_502EF0` |
| Extent | `00502EF0`–`00502EFA`, 11 bytes, 5 instructions |
| Native signature | `BOOL __thiscall MyComputerPlayer::sub_502EF0()` |
| AAO C++ | `aao::recon::trainingJobTest` (dispatcher `aao::recon::testTrainingJob`) |
| Called by | the job moves `00503690`, through entry 4 of the job table |
| Calls | `004FAB10` |
| AAO configuration | `[reconstruction] training_job_test` (acts only with `job_moves = true`) |
| Status | Reconstructed and equivalence-verified, 1 of 1 block |
| Provenance | Origin: AAO research. Names and declarations: Flame's address map (DiaLight). Cross-reference: Netherhold record [`JobRooms_TrainMayPlace`](https://github.com/franjom/netherhold/blob/b4a1049bc43d05e2d89db489e4c0b0a8c1bc478f/docs/research/functions/00502EF0.md) (its confidence: strongly inferred) |

**Purpose.** Says whether a creature may be lifted for training: yes while the army is not ready.

**Algorithm.**

1. Calls the readiness test `004FAB10`.
2. Answers 1 when it answered 0, else 0 (`neg; sbb; inc`).

The readiness test grants levels as it tests, so the job moves can make the free level grant too. The reconstruction
reaches `004FAB10` through its dispatcher, so the level grant controls act here as they do at the tick.

**Known defects of the original.** None recorded.

**AAO policy branches.** None of its own; those of `004FAB10` apply.

**Open questions.** None recorded.

---

### 004FA8D0 — Making room for a researcher

| | |
|---|---|
| Flame name | `fun_4FA8D0` |
| Extent | `004FA8D0`–`004FAB0A`, 571 bytes, 160 instructions, 22 branches |
| Native signature | `CPlayer *__thiscall MyComputerPlayer::fun_4FA8D0()`, as declared by Flame. The value left in `eax` is not a result; AAO's reconstruction returns nothing |
| AAO C++ | `aao::recon::researcherRoom` (dispatcher `aao::makeRoomForResearcher`) |
| Called by | the keeper tick (research block); the research job test `00502E90`; the attack planner `004FAEF0` |
| Calls | `004944D0`, `004C6460`, `CPlayer::fun_4DC760` `004DC760` (portal capacity), `CPlayer::fun_4DCCE0` `004DCCE0` (creatures counted against the portal limit), `00517490`, `004BCAE0`, `0048F350`, `0048E6A0`, `004BFBD0`, `004BC500`, `004BC710` |
| AAO configuration | `[reconstruction] researcher_room`; `[functions] research` (the tick's call) |
| Status | Reconstructed and equivalence-verified, 29 of 29 blocks |
| Provenance | Origin: AAO research. Names and declarations: Flame's address map (DiaLight). Cross-reference: Netherhold record [`Keeper_MakeRoomForResearcher`](https://github.com/franjom/netherhold/blob/b4a1049bc43d05e2d89db489e4c0b0a8c1bc478f/docs/research/functions/004FA8D0.md) (its confidence: strongly inferred) |

**Purpose.** Frees a place in the dungeon for a research creature. When the keeper has fewer than two researchers and
its creature count has reached the portal capacity, it dismisses one non-researcher by dropping it on a Portal.
**Verified statically:** the function does not read creature levels.

**Algorithm.**

1. **Walk.** Walks the keeper's creatures once. Workers are skipped.
2. **Researchers.** A creature with job class 3 (research) in one of its job slots (`004944D0`, in order) counts as a
   researcher.
3. **The candidate.** Among the other non-workers, it chooses the one with the lowest byte `+0x787` of its definition.
   The comparison is signed `jg`, so the last of equal values wins.
4. **Gates.** Nothing happens unless all of these hold:
   - fewer than two researchers (`004FA996`, `jge`);
   - a creature was chosen;
   - the keeper has a Portal (room type 3, `004C6460`), or else a Hero Portal (room type `0x19`). For the Hero Portal
     the output is tested, not the answer;
   - the number of the keeper's creatures with state flag `0x2` (`004DCCE0`) is at least the portal capacity
     (`004DC760`, compared unsigned, `jb` at `004FA9EF`).
5. **Exclusions.** The chosen creature is left alone when:
   - the anti-thrash rule holds it;
   - it is in the hand;
   - it is in state `0x4C`;
   - it is in a state of `0048F350`;
   - after a re-read of the state id, it is in state `0xC5` or `0xC4`;
   - or the keeper may not pick it up (`0048E6A0`).
6. **Dismissal.** Otherwise the pick-up is prepared and made. When the hand then holds the creature, it is dropped at
   the portal's centre tile plus 0x100. AAO's records describe the creature as leaving the dungeon there; that is the
   engine's handling of a creature dropped on a Portal, not part of this function.

**Known defects of the original.** None recorded. Nothing else is chosen when the chosen creature is refused by a test.

**AAO policy branches** (off in the native configuration): with `[training] train_to_level` set, a chosen creature that
takes part in a combat operation is not dismissed. `[creatures.expel]` uses this function's hand and drop mechanism for
its own step.

**Open questions.**

- The meaning of the definition byte `+0x787`, by which the dismissed creature is chosen.
- The meaning of states `0xC4` and `0xC5`.
- How often the tick reaches this function: its research gate reads the keeper's "probability of moving a creature for
  research", which no reconstructed function reads.

---

### 004F9520 — Disposal of an angry creature

| | |
|---|---|
| Flame name | `fun_4F9520` |
| Extent | `004F9520`–`004F9707`, 488 bytes, 156 instructions, 10 branches |
| Native signature | `int __thiscall MyComputerPlayer::fun_4F9520(uint16_t creatureTag)`; returns 1 when the creature was dropped, else 0 |
| AAO C++ | `aao::recon::angryCreatureDisposal` (dispatcher `recon::disposeOfAngryCreature`) |
| Called by | only the message handler `004FA400`, for message 18 when flag `0x20000` of `+0x4B6` is set. The argument is the low word of the message's second datum |
| Calls | `004C6460`, `004E8210`, `0048E6A0`, `004BFBD0`, `004BC500`, `004BCAE0`, `004BC710` |
| Data read | the object table `006EE540` |
| Profile fields read | `+0x4B6` flag `0x20000` (by the caller) and flag `0x40000` (the disposal method) |
| AAO configuration | `[reconstruction] angry_creature_disposal`, reached only with `[reconstruction] message_handling` |
| Status | Reconstructed and equivalence-verified, 13 of 13 blocks |
| Provenance | Origin: AAO research. Names and declarations: Flame's address map (DiaLight). Cross-reference: Netherhold record [`ComputerPlayer_DisposeCreature`](https://github.com/franjom/netherhold/blob/b4a1049bc43d05e2d89db489e4c0b0a8c1bc478f/docs/research/functions/004F9520.md) (its confidence: hypothesis) |

**Purpose.** The keeper's reaction to an angry creature, when the preset chooses disposal rather than care: it drops
the creature in a Temple or on a Portal.

**Algorithm.**

1. Takes the creature's object from the object table by its tag, without a test (`004F9533`).
2. **Temple slab method.** With flag `0x40000` of `+0x4B6` (Flame: `MCPF2_AngryDisposalMethod`, `004F954C`), the Temple
   slab is tried first:
   1. the keeper must have a Temple (room type `0xD`, `004C6460`);
   2. the room slot search must find a slab of it (`004E8210` with the predicate arguments 1 and 0);
   3. the keeper must be allowed to pick the creature up (`0048E6A0`).
   Then the pick-up is prepared and made. When the hand holds the creature, it is dropped 0x100 right and down of the
   slab's centre, and the function answers 1.
3. **Fallback.** Otherwise, and after any refusal on that path, it asks for a Temple, else a Portal (3), else a Hero
   Portal (`0x19`). Each is asked only when the one before is missing. None: it answers 0.
4. The drop point is that room's centre tile, read before the calls. Then come the permission and the pick-up as above.
   When the hand holds the creature, it is dropped 0x100 right and down of that point and the function answers 1. A
   refusal answers 0.

**Which presets dispose.**

- **Verified statically.** The Master Keeper preset has flag `0x20000` clear (its `+0x4B6` word is `0x056D955A`), so
  the Master Keeper cares for angry creatures (see `004F9710`) instead of disposing of them.
- **Observed at runtime.** AAO's logs show the profile word `0x19220872` on the maps Caverns and Clover. That word has
  `0x20000` set and `0x40000` clear. On those maps the engine gives the Master Keeper the Psychotic preset (see the
  per-map preset exceptions in [the architecture chapter](keeper-ai-architecture.md)). There the disposal runs, with the
  fallback rooms only.

**Known defects of the original.** None recorded. The object is used without a test of its existence.

**AAO policy branches.** `[creatures.welfare] keep_angry_with_remedy` acts in the message handler, before this
function. When it is on and the engine reports the creature as angry for want of food or pay, the creature is carried
to that room instead. Any other grievance keeps the native disposal.

**Open questions.**

- Whether the slab method's tile lies on a Temple's pool. What the engine does with a creature dropped on the pool is
  traced in [Temple sacrifices](engine-mechanics-play.md#9-temple-sacrifices): a creature dropped at the centre of a
  3 × 3 or 5 × 5 Temple is offered (Inference, strong).

---

### 004F9710 — Make-happy remedy

| | |
|---|---|
| Flame name | `handle_0x12_4F9710` |
| Extent | `004F9710`–`004F9B72`, 1,123 bytes, 336 instructions, 25 branches; jump table `004F9B74` |
| Native signature | `BOOL __thiscall MyComputerPlayer::handle_0x12_4F9710(MyPlayerMessage *message)` |
| AAO C++ | none: the original machine code runs |
| Called by | the message handler `004FA400`: for message 17 when flag `0x8000` of `+0x4B6` is set; for message 18 when flag `0x20000` is clear and flag `0x10000` is set. Without its flag, the handler marks the message handled at once |
| Calls (13 engine functions) | see the list below |
| Data read | `006E4154` (`g_pObj6F2550`), the job table `006ED490`, the object table `006EE540`, `006F2548` (`g_neutralPlayerId`) |
| AAO configuration | `[functions] make_happy`: `false` makes the handler mark messages 17 and 18 handled without calling it. Needs `[reconstruction] message_handling` |
| Status | Native, read by AAO |
| Provenance | Origin: AAO research (the catalogue reading of its calls and data). Names and declarations: Flame's address map (DiaLight). Cross-reference: Netherhold record [`ComputerPlayer_MakeHappy`](https://github.com/franjom/netherhold/blob/b4a1049bc43d05e2d89db489e4c0b0a8c1bc478f/docs/research/functions/004F9710.md) (its confidence: hypothesis) |

The 13 engine functions it calls:

| Address | Flame name | Contract-verified |
|---|---|---|
| `004871B0` | `MyAnger::sub_4871B0` | no |
| `0048E6A0` | `CCreature::_belongsTo` | yes |
| `004944D0` | job slot | yes |
| `0049C760` | `CObject::fun_49C760` | no |
| `004B7A90` | `MyCreatureCollection::createObject` | no |
| `004BA420` | `CPlayer::moneyRoom_4BA420` | no |
| `004BC500` | `takeThingInHand` | no (model) |
| `004BC710` | `dropThingFromHand` | no (model) |
| `004BCAE0` | `hasThingInHand` | yes |
| `004BFBD0` | prepare pick-up | no (model) |
| `004C6460` | `findRoomOfType` | yes |
| `004E6130` | `CRoom::fun_4E6130` | no |
| `00517490` | `getGameTick` | yes |

**Purpose.**

- **AAO's reading:** the answer to an unhappy or angry creature's message. Depending on the creature's job and rooms, it
  pays the creature, feeds it or moves it.
- AAO's function catalogue records that the payment is made in gold the function creates (it calls the object creation
  `004B7A90`). That would be a native advantage of the computer player: gold that comes from nowhere. Whether the gold
  is really free is **Open**: Netherhold's record reads that the wage is first taken from the keeper's Treasuries, and
  AAO has not verified either reading.

**Algorithm.** Not reconstructed. AAO recorded only:

- the call list and data references above;
- the 25 branches;
- a jump table on the creature's job;
- that the Master Keeper preset (`+0x4B6` = `0x056D955A`) has both care flags (`0x8000`, `0x10000`) set and the
  disposal flag `0x20000` clear, so for the Master Keeper messages 17 and 18 come here.

The exact choice between payment, food and moving is not described in AAO's records.

**Known defects of the original.** None recorded.

**AAO policy branches.** None: `[functions] make_happy` only gates the call.

**Open questions.**

- Whether the gold it pays is created or taken from the Treasuries.
- The meaning of message 17. Message 18 is the engine's report of an angry creature.
- The branch rules and their order.
- None of the uncontracted callees is verified.

---

### 005006D0 — Prisoner step

| | |
|---|---|
| Flame name | `fun_5006D0` |
| Extent | `005006D0`–`00500C11`, 1,346 bytes, 371 instructions, 49 branches, 1 random draw; world virtual slot `0x1D4` |
| Native signature | `char __thiscall MyComputerPlayer::fun_5006D0(char actionsLeft)`; returns the budget left |
| AAO C++ | `aao::recon::prisonerMoves` (dispatcher `aao::movePrisoners`) |
| Called by | only the keeper tick |
| Calls | `004C6460`, `CPlayer::fun_4BF390` `004BF390` (hostility), `randomInt` `005558D0`, `004E8210`, `CCreature::fun_485210` `00485210`, `0048E6A0`, `0048F350`, `004BC500`, `004BC710`, `004BCAE0`, `004BFBD0`, `00517490` |
| Data read | `006A3348` (the draw's source-file name) |
| Profile fields read | `+0x4B6` bits 28 and 29, the prisoner handling (`00500787`) |
| AAO configuration | `[reconstruction] prisoner_moves`; `[profile] prisoner_action` (bits 28–29, range 0..3, Master Keeper 0); `[functions] prisoners` |
| Status | Reconstructed and equivalence-verified, 60 of 60 blocks |
| Provenance | Origin: AAO research. Names and declarations: Flame's address map (DiaLight). Cross-reference: Netherhold record [`Keeper_PrisonerStep`](https://github.com/franjom/netherhold/blob/b4a1049bc43d05e2d89db489e4c0b0a8c1bc478f/docs/research/functions/005006D0.md) (its confidence: strongly inferred) |

**Purpose.** Moves one occupant of one of the keeper's Prisons each tick. A creature that is not hostile goes to the
Lair. A hostile prisoner goes where the preset's prisoner handling says: the Torture Chamber, the Combat Pit, the
Temple, or nowhere.

**Algorithm.**

1. Looks up a random Prison (room type `0xB`, `004C6460`). None, or no occupant (the head word `CRoom +0xA` is 0): the
   budget is returned unchanged.
2. **Choosing the occupant.** Walks the occupants (`CRoom +0xA`, then `+0x238` of each creature):
   - the first occupant whose player is not hostile to the keeper (`004BF390`) is chosen at once;
   - a hostile occupant is chosen when a draw of 100 (`ComputerPlayer.cpp` line `0x1531`) is below 5.
   With none chosen, the budget is returned unchanged.
3. **One action is spent** as soon as an occupant was chosen (`00500773`; the budget byte is decremented in place),
   whatever follows.
4. **The destination.** Hostility is asked again.
   - Not hostile: the creature goes to the Lair (room type 2).
   - Hostile: the prisoner handling decides (`+0x4B6` bits 28 and 29):

     | Value | Destination |
     |---|---|
     | 0 | the Torture Chamber (`0xC`) |
     | 2 | the Combat Pit (`0x10`) |
     | 3 | the Temple (`0xD`) |
     | 1 | nothing is done (`005007A5`) |
5. **Lair, Combat Pit and Temple paths.**
   1. A random room of the type is looked up.
   2. The tests, in this order: the anti-thrash rule, the hand, state `0x4C`, the states of `0048F350`, and the pick-up
      permission.
   3. The pick-up; when the hand holds the prisoner, a drop at the room's centre tile plus 0x100. The centre is read
      after the calls.
6. **Torture Chamber path** (`005009BF`).
   1. A random Torture Chamber, then the same tests.
   2. A slab from `004E8210` with the predicate arguments 1 and 1 (`00500A5A`).
   3. The things on the slab's tile are looked at (world virtual slot `0x1D4` for the slab's centre, then the tile's
      thing list). If any creature there is one `00485210` answers non-zero for, the prisoner stays where it is (by
      the contract of `00485210`: a creature in state `0x88` or state group `0xF`).
   4. Otherwise the pick-up. When the hand holds the prisoner, it is dropped at the slab's centre itself, without the
      0x100 offset (`00500AE6`).

**Known defects of the original.** None recorded.

- **Observed at runtime** in AAO's research of Torture Chamber drops: interior slabs 21 of 22, edge slabs 0 of 35.
  The slab is drawn without a question about torture devices, and only a drop on the tile of a free device starts
  torture ([torture devices](engine-mechanics-play.md)); on any other slab the prisoner walks free while a device is
  free. **Verified statically.**
- The action is spent even with handling 1, where nothing is done.

**AAO policy branches** (off in the native configuration):

- `[prisoners] conversion_priorities`: on the Torture Chamber path, the hostile occupant of the same Prison with the
  best conversion rank is moved instead of the drawn one. The original's draws are kept. The prisoner is dropped on
  the tile of a free torture device, in the chamber the original draws or else in another of the keeper's; without a
  free device nobody is moved and no action is spent.
- `[prisoners] heal_tortured` is a separate AAO step before this function. It has no native counterpart.

**Open questions.**

- The meaning of the byte `004E8210` writes through its fourth argument on the second predicate's path.
- The meaning of the map element byte `+0x0C` the slab predicates read.

---

### 00500520 — Activation of specials

| | |
|---|---|
| Flame name | `fun_500520` |
| Extent | `00500520`–`00500634`, 277 bytes, 80 instructions, 7 branches; index table `00500648`, jump table `00500638`; a C++ exception frame |
| Native signature | `CPlayer *__thiscall MyComputerPlayer::fun_500520()`, as declared by Flame. The value left in `eax` is not a result (on the path without objects it is the player); the tick discards it. AAO's reconstruction returns nothing |
| AAO C++ | `aao::recon::specials` (dispatcher `aao::activateSpecials`) |
| Called by | only the keeper tick; it spends no action |
| Calls | world virtual slot `0x1D8` (map element of a tile); the object's own virtual slot `0x74`; `CWorld::callActionHandler` `0050E5C0` |
| AAO configuration | `[reconstruction] special_activation`; `[functions] specials` |
| Status | Reconstructed and equivalence-verified, 12 of 12 blocks |
| Provenance | Origin: AAO research. Names and declarations: Flame's address map (DiaLight). Cross-reference: Netherhold record [`Keeper_UseSpecials`](https://github.com/franjom/netherhold/blob/b4a1049bc43d05e2d89db489e4c0b0a8c1bc478f/docs/research/functions/00500520.md) (its confidence: strongly inferred) |

**Purpose.** Activates one special object (a magic item lying in the dungeon) that lies on the keeper's own land, by
handing action 88 (`0x58`) for it to the engine's action handler.

**Algorithm.**

1. **Walk.** Walks the keeper's objects (`CPlayer +0xA`, then `+0x10` of each thing; the head read as an unsigned
   word).
2. **Remembered object.** An object is remembered with its type byte (`+0x12C`) when all three hold:
   - its data record (an unaligned dword at `+0x12D`) has bit 4 of its byte `+0xF4`;
   - it lies on a tile the keeper owns: world slot `0x1D8` for the object's tile (its position shifted right by 12),
     and the low 12 bits of the element's word `+8` equal to the player's tag;
   - its virtual slot `0x74` answers 0 (for `CObject`, `004B7250`: bit 1 of `+0x146`).
   The last such object wins.
3. Nothing happens when none was found (tag 0, `005005BC`). Nothing happens either when the remembered object's type is
   not one of 8, `0x75` to `0x7E`, `0x80` or `0x81` (the original's switch at `005005C8`).
4. **The action.** Otherwise action `0x58` is handed to `CWorld::callActionHandler` `0050E5C0`:
   - the object's tag zero-extended;
   - two zero data words;
   - the action id;
   - the player's tag.
   The handler's answer is not used.

**What the action does.** **Verified statically** in AAO's research of the action table:

- action `0x58` is the record at `006A56E8`, whose handler `00513760` goes to `004A3FC0`;
- for object type 117 (`0x75`, Increase Level) the action calls `004A42C0`, which raises every creature of the keeper by
  one level.

The other types in the list are not named in AAO's records.

**Known defects of the original.** None recorded. Because only the last flagged object on the keeper's land is
remembered, an earlier qualifying special is not used in a tick where a later flagged object of another type is found.
This is a property of the verified algorithm, not a listed defect.

**AAO policy branches.** None. `[functions] specials` gates the call.

**Open questions.**

- The meaning of bit 1 of `CObject +0x146` (the virtual slot `0x74`). An earlier reading took it as "being carried";
  that reading is not confirmed.
- The names of object types 8, `0x76` to `0x7E`, `0x80` and `0x81`.

---

### 004FF260 — Retreat of the wounded

| | |
|---|---|
| Flame name | `fun_4FF260` |
| Extent | `004FF260`–`004FF5B4`, 853 bytes, 234 instructions, 26 branches |
| Native signature | `char __thiscall MyComputerPlayer::fun_4FF260(char actionsLeft)`; returns the budget left (the low byte of the dword the tick pushes) |
| AAO C++ | `aao::recon::woundedRetreat` (dispatcher `aao::retreatWounded`) |
| Called by | only the keeper tick |
| Calls | `CState::fun_478050` `00478050`, `0048E6A0`, `0048F350`, `004BC500`, `004BC710`, `004BCAE0`, `004BFBD0`, `CPlayer::getDungeonHeartPosition` `004C5F50`, `004C6460`, `00517490` |
| Data read | the level tables through `006E4154` |
| Profile fields read | `+0x4C4` the retreat percentage (an unsigned byte; read at `004FF359` and `004FF40B`); `+0x4B2` bits 19 to 22, the skill level (`004FF478`) |
| AAO configuration | `[reconstruction] wounded_retreat`; `[defence] retreat_health` (`+0x4C4`); `[attack] minimum_creature_level` |
| Status | Reconstructed and equivalence-verified, 37 of 37 blocks |
| Provenance | Origin: AAO research. Names and declarations: Flame's address map (DiaLight). Cross-reference: Netherhold record [`ComputerPlayer_RetreatWounded`](https://github.com/franjom/netherhold/blob/b4a1049bc43d05e2d89db489e4c0b0a8c1bc478f/docs/research/functions/004FF260.md) (its confidence: strongly inferred) |

**Purpose.**

- Lifts the keeper's wounded creatures, workers included, to a Lair or, without one, to the Dungeon Heart.
- Lifts a Combat Pit fighter out of the Pit when it is badly hurt or has reached the skill level.

**The threshold.** The retreat percentage `+0x4C4` times the creature's full health at its level, as a 32-bit product,
divided by 100 unsigned (`004FF352`..`004FF364`, again at `004FF404`..`004FF416`). The health (`+0x40`) is compared
with it signed. The full health is the definition's `+0x692` at level 1, else that value scaled by the health table
`+0xE1`.

**Algorithm.**

1. Walks the keeper's creatures while the budget lasts.
2. **Whether to lift a creature.** The tests run in this order, and the first that applies decides:
   1. With state flag `0x8000` (a Combat Pit fighter, `+0x3E6`): health below half its full health ("shr 1",
      unsigned; compared signed) → lift.
   2. Health below the threshold and state group (`00478050`) `0x16` → lift.
   3. Unless the anti-thrash rule holds the creature:
      - with flag `0x8000`: lift when its level is at least the skill level (signed, `004FF478`..`004FF48E`), else
        stay;
      - without the flag: lift when all of these hold, else go to step 4:
        - health is below the threshold (read again);
        - its state group is neither 6 nor `0x16` (asked twice);
        - it is not in the hand;
        - it is not in state `0x4C`;
        - it is not in a state of `0048F350`;
        - it is in no room (`+0x3B9` is 0).
   4. Otherwise (the creature is held by the anti-thrash rule, or failed the tests): a creature with flag `0x8000` is
      lifted when its level is at least the skill level. Any other creature stays.
3. **The Heart test.** For a creature to lift, the keeper needs a Dungeon Heart room (room type 5, `004C6460`; the
   random room drawn is not used further). Without one, the creature is passed over and no action is spent.
4. **The lift.** The pick-up permission, the preparation and the pick-up, with no answer used. When the hand then holds
   the creature, it is dropped:
   - at a random Lair's centre tile plus 0x100 (room type 2; its centre `+0x27`, `+0x29` read after the call);
   - else at the Heart tile plus 0x100. The Heart getter `004C5F50` is called twice: x comes from the second answer,
     y from the first.
5. **The cost.** One action is spent whenever a Heart room was found, whether the creature was lifted or not
   (`004FF58E`).

**Known defects of the original.** None listed by AAO.

- **Observed at runtime** in AAO's match logs: because an action is spent for a creature the hand does not take (an
  unconscious one, for example), a group of wounded creatures the hand cannot lift used every action of the tick, while
  other work waited.

**AAO policy branches** (off in the native configuration):

- `[defence] evacuate_wounded_in_combat`, when set: passes over a creature the hand cannot take without spending the
  action; with `false` it also leaves creatures in combat where they are.
- `[training] combat_pit_evacuate_below_percent`: a Combat Pit fighter is judged by that share of its full health.
- `[training] train_to_level`: the level at which a Combat Pit fighter is released.

**Open questions.** None recorded beyond those of the engine functions.

---

### 00502F00 — Slap step

| | |
|---|---|
| Flame name | `fun_502F00` |
| Extent | `00502F00`–`00503051`, 338 bytes, 93 instructions, 8 branches, 1 random draw; a C++ exception frame |
| Native signature | `int __thiscall MyComputerPlayer::fun_502F00(int actionsLeft)` |
| AAO C++ | none: the original machine code runs |
| Called by | the keeper tick, with flag `0x20` of the keeper's feature flags |
| Calls | `CState::sub_478A20` `00478A20` (contract-verified), `CWorld::callActionHandler` `0050E5C0`, `randomInt` `005558D0` |
| Data read | `006A3348` (the draw's source-file name), `006E4154`, the object table `006EE540` |
| AAO configuration | `[functions] slap`: `false` makes the tick skip the call |
| Status | Native, read by AAO |
| Provenance | Origin: AAO research. Names and declarations: Flame's address map (DiaLight). Cross-reference: Netherhold record [`ComputerPlayer_SlapStep`](https://github.com/franjom/netherhold/blob/b4a1049bc43d05e2d89db489e4c0b0a8c1bc478f/docs/research/functions/00502F00.md) (its confidence: hypothesis) |

**Purpose.** The keeper occasionally slaps its creatures to make them work faster.

**Algorithm.** Not reconstructed. AAO's static reading:

1. It walks the keeper's creatures and asks, in this order: job class 5 of the current state (`00478A20`, at `00502F43`),
   health above half of the full health at the creature's level (`00502FA6`), no slap still at work (the word `+0x459`,
   `00502FAA`).
2. When a draw of 100 then gives 0 (`00502FD1`), the creature receives action `0x3E` (62) through the action handler, at
   `00503008`. Neither the creature's type nor its elite form is asked.
3. Each slap costs one action of the budget.
4. The tick's feature flag `0x20` is set in the Master Keeper preset, so the Master Keeper slaps.

**Known defects of the original.** None recorded.

**AAO policy branches.** None; `[functions] slap` gates the call.

**Open questions.**

- What job class 5 means. AAO's function catalogue calls the slapped creatures "working", while AAO's source names the
  same class value "idle" in the job moves. Neither name is established.

---

## Engine functions and data used by these routines

Each reconstruction above calls the real engine functions in the game. AAO's equivalence test runs the original and
the reconstruction against the same model of the engine. The engine functions fall into two groups:

- **Contract-verified engine functions**: the engine's own machine code was run against AAO's model of it, with no
  difference.
- **Models**: the engine function calls further code the test does not run, so the model keeps only what the listing
  shows.

Full contracts, calling conventions and argument details are in [Engine interfaces](engine-interfaces.md).

### Contract-verified engine functions

| Address | Flame name | Role in these routines |
|---|---|---|
| `0048E6A0` | `CCreature::_belongsTo` | The pick-up permission, asked with the keeper's tag; reads only the tag's low word. Among its refusals: no definition flag `0x2`, state flag `0x200000`, state `0x33` or `0x34`, a tile that is not the keeper's |
| `004BCAE0` | `CPlayer::hasThingInHand` | Whether the hand holds a thing |
| `004BCAB0` | `CPlayer::fun_4BCAB0` | The hand's entry by index (job moves) |
| `0048F350` | `CCreature::fun_48F350` | The states every pick-up routine leaves alone: `0xD1`, `0xFF`, `0x100`, `0x101` |
| `00478050` | `CState::fun_478050` | The state group of a creature's state (byte `+0x17` of its state table entry) |
| `00478A20` | `CState::sub_478A20` | The job class of a creature's state (job moves, slap step) |
| `00485210` | `CCreature::fun_485210` | Whether a creature on a Torture Chamber slab blocks a drop: state `0x88` or state group `0xF` |
| `004DC760` | `CPlayer::fun_4DC760` | The keeper's portal capacity; its formula counts destroyed rooms too |
| `004DCCE0` | `CPlayer::fun_4DCCE0` | The number of the keeper's creatures with state flag `0x2` |
| `004BF390` | `CPlayer::fun_4BF390` | Whether another player is hostile (0 for the keeper's own tag) |
| `004BAFA0` | `CPlayer::fun_4BAFA0` | The state of a keeper spell (2: awaits research; 3: can be cast) |
| `004C5F50` | `CPlayer::getDungeonHeartPosition` | The Heart tile |
| `004C6460` | `CPlayer::findRoomOfType` | A random room of a type. Draws from the random sequence (`PlayerRooms.cpp` line `0x284`); block `004C64F2` is unreachable |
| `004944D0` | job slot (no Flame declaration; called at its image address) | A creature definition's job slot by index, or a static empty slot beyond the count |
| `004B7250` | virtual slot `0x74` of `CObject` | Bit 1 of `+0x146` (specials) |
| `00517490` | `getGameTick` | The game tick (anti-thrash rule) |

### Engine functions represented by models

These are models built from the functions' listings. AAO has not verified them against running engine code.

| Address | Flame name | What the listing shows | What the model does not cover |
|---|---|---|---|
| `004BC500` | `CPlayer::takeThingInHand` | **Refuses (0):** a thing already in the hand; a tag without an object; a full hand; a thing without health; a creature held captive by another player (`+0x4A3` not 0, the creature not belonging to this player); a creature with flag `0x200000`; a creature in state `0x33` or `0x34`; a creature whose change to state `0x4E` fails. **On success:** flag `0x1` set, flag `0x8000` cleared, `+0x4BF` set to the game tick, `+0x64`/`+0x66`/`+0x68` cleared, the tag appended to the hand; answers 1 | Whether the state change fails; its other effects; the handling of objects by type |
| `004BC710` | `CPlayer::dropThingFromHand` | Answers 0 only for an empty hand; the last tag leaves the hand. For a creature: flag `0x1` cleared, `+0x4BF` set to the game tick, state `0x4C`, position written to `+0xF6`, angle word to `+0xF4` and `+0x102`; answers 1 | Where the creature lands and what the engine links it to |
| `004BFBD0` | `CPlayer::fun_4BFBD0` | Prepares a pick-up: state `0x4B`; `+0x66` and `+0x68` cleared; `+0x2CC` set to the game tick. Answers 1, or 0 when the state change fails twice | Other effects of the state change |
| `004E8210` | `Room_cpp_4E8210` (no C++ declaration) | A thiscall of the room with four stack arguments. Picks a random slab of the room that an engine predicate accepts: `00454110` when the first argument is not 0, else `00454230` when the second is not 0. The draw is `Room.cpp` line `0xF42`. Writes the tile centre to the third argument and, on the second predicate's path, a byte to the fourth | Which slabs the predicates accept; the byte's meaning |
| `0048B120` | `CCreature::fun_48B120` | The level grant: nothing at level 10 or without health, else the level rises by one; answers the level in `al` | The recalculation of health (it calls `004B2CE0`) and the creature's other values |

The slab predicates, from AAO's research (**Verified statically**):

- `00454110` accepts room types 9, 10 and 15 in a checkerboard pattern. For type 14 it needs no creature in state
  `0x4B`. It answers false for types 3, 5, 8, 17 and 22, and true for the others.
- `00454230` accepts tiles next to a wall.

The engine functions the make-happy remedy and the slap step call (`004871B0`, `0049C760`, `004B7A90`, `004BA420`,
`004E6130`, `0050E5C0`) are not contract-verified.

### Data tables

| Address | What it is | Used by |
|---|---|---|
| `006ED490` | The job table `g_jobRooms`: 10 entries of 17 bytes (room type, member function pointer), written by `004F8180` | `00503690`, `004F9710` |
| `006DA8B0` | The creature state table `g_stateEntries`: 281 entries of 25 bytes; `+0x16` the state kind (kind 7 is never moved by the keeper), `+0x17` the state group; initialised by `0047BBE0` | every pick-up routine |
| `00699688` | The state groups: 64 bytes per group, with a dword at `+0x3C` that the engine reads | through `00478050` |
| `006E4154` | `g_pObj6F2550`, the pointer to the game's level tables `Obj6F2550` at `006F2550` (`0x440` bytes) | `004FF5C0`, `004FF260`, `004F9710`, `00502F00` |
| `006F2550 +0xE1`, `+0x105`, `+0x1B9` | Signed word tables per level: health, threat, experience (scaling the definition's `+0x692`, `+0x698`, `+0x6B5`) | `004FF5C0`, `004FF260`, `0048B120` |
| `006F28B4`, `006F28B5` | `Obj6F2550 +0x364`, `+0x365`: the two portal capacity bytes the capacity formula `004DC760` reads; written by `0051CD90` from the game's global variables (AAO's logs show 15 and 5 in the stock data) | through `004DC760` |
| `006F28FC` | `Obj6F2550 +0x3AC`: the Training Room's level limit; written by `0051CD90` from global variable 126 (stock value 4) | `004FF5C0`, read in place |
| `006EE540` | The object table, indexed by tag | every routine |
| `006A3348` | The source-file name the keeper's random draws pass | `00503690`, `005006D0`, `00502F00` |

### Identifiers named in this chapter

The room type numbers are verified in the machine code. The room names come from the game's data and AAO's source.

**Room types**

| Type | Room | Used by |
|---|---|---|
| 2 | Lair | wounded retreat, prisoner step |
| 3 | Portal | researcher room, disposal |
| 5 | Dungeon Heart | wounded retreat |
| 6 | Library | job table, research job test |
| 7 | Training Room | job table, training moves |
| `0xA` | the room of job 5 (name not established in these sources) | job table |
| `0xB` | Prison | prisoner step |
| `0xC` | Torture Chamber | job table, prisoner step |
| `0xD` | Temple | disposal, prisoner step |
| `0x10` | Combat Pit | training moves, prisoner step |
| `0x19` | Hero Portal | researcher room, disposal |

**Creature states**

| State | Meaning | Source |
|---|---|---|
| `0x33`, `0x34` | refused by the pick-up and the permission | |
| `0x4B` | set before a pick-up | `004BFBD0` |
| `0x4C` | just dropped | `004BC710` |
| `0x4E` | held in the hand | `004BC500` |
| `0x88` | blocks a torture drop | `00485210` |
| `0xC4`, `0xC5` | skipped by `004FA8D0` (meaning not recorded) | |
| `0xD1` | skipped by the job moves; also one of the `0048F350` states | |
| `0xFF`, `0x100`, `0x101` | the other `0048F350` states | |
| 190 to 192 | answering the Call to Arms | |
| 199 to 203 | fight states | |

**State groups**

| Group | Meaning |
|---|---|
| 6 | keeps a wounded creature where it is |
| 8 | eating |
| `0xD` | stays in the Training Room |
| `0xF` | blocks a torture drop |
| `0x10` | stays in the Combat Pit |
| `0x16` | the fight states |
| `0x19` | answering the Call to Arms |
| 20 | taking pay |

**Creature state flags** (`+0x3E6`): `0x1` in the hand; `0x2` counted against the portal limit; `0x8000` a Combat Pit
fighter; `0x100000` answering the Call to Arms; `0x200000` never picked up.

**Actions**: `0x58` (88) for specials; `0x3E` (62) for a slap.

**Messages**: 17 and 18 (unhappy and angry creatures).

**Creature fields**

| Field | Meaning |
|---|---|
| `+0x40` | health, signed |
| `+0x2BC` | dropped for a job |
| `+0x370` | the definition |
| `+0x3B9` | room tag |
| `+0x3FF` | experience, unsigned |
| `+0x403` | level |
| `+0x46D` | dropped counter |
| `+0x238` | next occupant of a room |

**Definition fields**

| Field | Meaning |
|---|---|
| `+0x628` | job slots, 6 bytes each, job class at `+5` |
| `+0x78B` | number of job slots |
| `+0x686` | flags: `0x1` worker, `0x2` may be picked up |
| `+0x692` | base health |
| `+0x698` | base threat |
| `+0x6B5` | base experience |
| `+0x787` | the byte `004FA8D0` chooses by (meaning Open) |

## Related engine mechanics

These findings come from AAO's research of the engine around the routines above. They are summarised here; the world
mechanics chapter ([Engine mechanics: map, rooms, economy and creatures](engine-mechanics-world.md)) collects AAO's
creature findings.

- **The Training Room's level limit** (**Verified statically**).
  - The byte `006F28FC` is decoded by `0051CD90` from global variable 126 of the game's data; the stock value is 4.
  - AAO's match logs showed the same limit on Furnace (**Observed at runtime**).
  - A fighter below it takes the Training Room path of `004FF5C0`.
- **Research productivity by level** (**Verified statically**). The research step `0047B000` scales a researcher's
  output by its level, from level 1 to level 10: 100, 125, 175, 250, 300, 350, 400, 450, 550 and 700 per cent.
  - `004FA8D0` does not take this into account: it does not read levels.
- **Research-capable creatures** (**Verified statically**, job class 3 in the game's `Creatures.kwd`):
  - keeper creatures, with type numbers: Warlock 5, Vampire 8, Dark Angel 23, Maiden of the Nest 45;
  - elite forms: Warlock 34, Vampire 42, Dark Angel 44;
  - heroes: Wizard 16 and Fairy 20.
- **The portal limit** (**Verified statically**).
  - The portal step `004DBF90` compares the keeper's creatures that carry state flag `0x2` with the capacity from
    `004DC760`.
  - The capacity's two bytes `006F28B4` and `006F28B5` come from the game's global variables.
  - `004FA8D0` uses the same pair of functions to decide whether the dungeon is full.
- **Free level for every creature.** Special type 117 (Increase Level), activated through action `0x58`, raises every
  creature of the keeper by one level (`004A42C0`, **Verified statically**). `00500520` activates it when it lies on the
  keeper's land.
- **Needs and anger** (**Verified statically**, AAO's research of the creature needs):
  - **Hunger:** `+0x29A` compared with the definition's `+0x66D`.
  - **Pay:** `+0x470` and `+0x474`; payday is `004BE1A0`.
  - **Anger:** a record at `+0x26E` with its threshold `+0x286` and mood `+0x28A`; a grievance is recorded by
    `004871B0`.
  - **Leaving:** a leaving creature carries flag `0x4000`, set by state 194.
  - **Drops:** a creature dropped in a Hatchery enters state 92; one dropped on a Treasury or the Heart enters state
    188, then 189.
  - **The keeper:** the original keeper reads none of these needs. It reacts only to the engine's messages 17 and 18
    (`004F9710`, `004F9520`).

## Sources

All AAO sources are in this repository:

- AAO's reconstructions: [`src/native_ai_reconstruction.cpp`](../../src/native_ai_reconstruction.cpp) and
  [`src/native_ai_reconstruction.h`](../../src/native_ai_reconstruction.h).
- The creature and object model: [`src/native_ai_model.h`](../../src/native_ai_model.h).
- The configuration table: [`src/behavior_config.h`](../../src/behavior_config.h).
- The configuration files: [`config/AAO_Behavior_Normal.toml`](../../config/AAO_Behavior_Normal.toml) and
  [`config/AAO_Behavior.native-equivalent.toml`](../../config/AAO_Behavior.native-equivalent.toml).
- AAO's equivalence test: [`tests/native_ai_equivalence.cpp`](../../tests/native_ai_equivalence.cpp), with its engine
  model [`tests/native_ai_equivalence_model.inc`](../../tests/native_ai_equivalence_model.inc).

Third-party sources:

- **Flame (DiaLight)**:
  - the names and declarations, from the address map [`mapping/DKII_EXE_v170.sgmap`](https://github.com/DiaLight/Flame/blob/f6e2a3d385bf2e6e95dc70cab88aa387bb7659d9/mapping/DKII_EXE_v170.sgmap);
  - the keeper tick `00500C20`, from Flame's reconstruction in [`src/dk2/MyComputerPlayer.cpp`](https://github.com/DiaLight/Flame/blob/f6e2a3d385bf2e6e95dc70cab88aa387bb7659d9/src/dk2/MyComputerPlayer.cpp)
    (upstream version; AAO's copy routes the calls described here to its reconstructions).
- **Netherhold**: an independent reading of the same executable.
  - [Overview of the keeper AI](https://github.com/franjom/netherhold/blob/b4a1049bc43d05e2d89db489e4c0b0a8c1bc478f/docs/KEEPER_AI.md).
  - The function records are linked in each entry. AAO's statements above rest on AAO's own verification. Netherhold
    also has records of `0048B120`, `004BC500`, `004BC710` and `004E8210`; see its
    [function records](https://github.com/franjom/netherhold/tree/b4a1049bc43d05e2d89db489e4c0b0a8c1bc478f/docs/research/functions).

---

Part of the [Dungeon Keeper II — Native Engine Reference](README.md) by GeroyAnekdotov, Advanced AI Overhaul. Text
licensed under [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/); see [Licence](README.md#licence) for what it covers.

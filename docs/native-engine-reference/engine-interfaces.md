# Engine interfaces used by the keeper AI

The computer keeper of Dungeon Keeper II (the "AI block": the computer player class, its tick `00500C20` and the
sub-handlers it calls) does not touch the game world freely. It talks to the rest of the engine through a narrow set of
services: about sixty engine functions it calls directly, some twenty virtual slots of the world object, two virtual
slots of things, a handful of tables it reads in place, and the game action dispatcher through which every change it
makes to the world passes. This chapter lists those interfaces and states, for each, what AAO verified about it and how.

It is written for two readers: a modder who wants to call the same engine services from new code, and a modder who
reads AAO's reconstructions and needs to know which engine behaviour they rest on. The functions of the AI block itself
are described in the other chapters ([construction](construction.md), [economy and routes](economy-and-routes.md),
[creatures](creatures.md), [defence](defence.md), [offence](offence.md)); here they appear only as callers.

**Names.** Every function, global and class name in this chapter (`CPlayer::takeThingInHand`, `fun_4BF390`,
`g_jobRooms`, `sceneObjects` ...) is DiaLight's, from Flame's address map
[`mapping/DKII_EXE_v170.sgmap`](https://github.com/DiaLight/Flame/blob/f6e2a3d385bf2e6e95dc70cab88aa387bb7659d9/mapping/DKII_EXE_v170.sgmap),
which also supplies the declarations (calling convention, arguments) that AAO compares with the machine code. Where
Flame's map has no entry for an address, the chapter says so. The descriptions of behaviour are AAO's own readings of the
pinned executable (origin: AAO research) unless stated otherwise.

All addresses are virtual addresses in `DKII-DX.exe` of Dungeon Keeper II 1.7, English GOG edition (image base
`0x00400000`; see the [README](README.md) for the hash).

## Contents

1. [The calling-contract check](#the-calling-contract-check)
2. [Evidence levels used in this chapter](#evidence-levels-used-in-this-chapter)
3. [Engine callees](#engine-callees)
   - [Contract-verified engine functions](#contract-verified-engine-functions)
   - [Engine functions modelled from their own listings](#engine-functions-modelled-from-their-own-listings)
   - [Game actions and the task lists](#game-actions-and-the-task-lists)
   - [Map, building and navigation](#map-building-and-navigation)
   - [Random numbers, memory and arithmetic](#random-numbers-memory-and-arithmetic)
   - [Other player getters](#other-player-getters)
   - [Engine callees with no recorded contract](#engine-callees-with-no-recorded-contract)
4. [World virtual slots](#world-virtual-slots)
5. [Virtual slots of things](#virtual-slots-of-things)
6. [Data read in place](#data-read-in-place)
7. [Object layouts the keeper AI reads](#object-layouts-the-keeper-ai-reads)
8. [Game action ids issued by the keeper AI](#game-action-ids-issued-by-the-keeper-ai)
9. [Integration points between the keeper AI and the game](#integration-points-between-the-keeper-ai-and-the-game)
10. [Conventions that held](#conventions-that-held)
11. [Open questions carried forward](#open-questions-carried-forward)
12. [Sources](#sources)

## The calling-contract check

AAO's research tools include a calling-contract check that reads the machine code of every engine function the AI block
calls directly. For each callee it records:

- the number of stack bytes its return instructions remove (`ret N`), and
- whether it reads `ecx` or `edx` before writing them (a sign that a register carries `this` or an argument),

and compares both with the convention and the argument count of the callee's declaration in Flame's map. The result is
one of three verdicts.

The AI block, as recorded in AAO's sources, has **62 direct engine callees** (the list AAO's research tools derive
from the AI block's code):

| Verdict | Count | Functions |
|---|---|---|
| consistent | 60 | Flame's declaration explains the code. Among them every creature, hand and room callee: `CCreature::_belongsTo`, `CCreature::fun_48F350`, `CCreature::fun_485210`, `CCreature::fun_48B120`, `CPlayer::takeThingInHand`, `CPlayer::dropThingFromHand`, `CPlayer::hasThingInHand`, `CPlayer::fun_4BCAB0`, `CPlayer::fun_4BFBD0`, `CPlayer::fun_4DC760`, `CPlayer::fun_4DCCE0`, `Room_cpp_4E8210`, `CState::fun_478050`, `CState::sub_478A20`, `sub_4944D0`, `CWorld::getGameTick` |
| **CONTRADICTS** | 1 | `00452970` `MyGlobNav_route4_452970`, the navigation query. Flame declares a free `stdcall` function with seven arguments; the code takes the map object in `ecx` and removes 28 stack bytes: it is a `thiscall` of the world's map object (`CWorld +0x9DA`) with seven stack arguments. AAO found this by hand while reconstructing the route dig `004FDC50`; the check finds it mechanically. |
| unclear | 1 | `005595C0` `MyWindow_log_printf`: a variable-argument (`cdecl` varargs) function, which the check does not model. |

What a verdict means and does not mean:

- "consistent" covers only the convention and the size of the arguments. It says nothing about what the callee reads
  from each argument, what it returns or what it changes. Those facts, where AAO has them, are in the tables below.
- A callee marked CONTRADICTS is called by AAO's C++ at its image address through a function pointer with the signature
  the machine code shows (`address + imageDelta`, where `imageDelta` is 0 in the game), and AAO's equivalence test stubs
  it with that signature. AAO's static checks fail if the test stubs such a callee through Flame's declaration.
- Virtual calls (world and thing slots) are not covered: the check cannot know which object a virtual call reaches.
  They are listed in [World virtual slots](#world-virtual-slots).
- The two allocator wrappers of the executable, `00634E80` (operator new) and `006341B0` (operator delete), which the
  gold deposit scan `00501C10` calls, are not among the 62. Flame's map has no entry for either address. (Inference:
  the list is built from the callees Flame's map names, so code without an entry is not in it.) They are described in
  [Random numbers, memory and arithmetic](#random-numbers-memory-and-arithmetic).

## Evidence levels used in this chapter

AAO's records use five levels of evidence for engine code. This chapter maps them onto the status labels used throughout
the reference:

| Level in AAO's records | Meaning | Status label in this chapter |
|---|---|---|
| callee listing | Read in the callee's own machine code | **Verified statically** |
| caller listing | Read only at the call site of an AI function: what is pushed and what is done with the answer. The callee's own behaviour is not shown | **Verified statically (call site only)**; what the callee does is **Open** unless another row settles it |
| machine check | Produced by the calling-contract check above from the machine code | **Verified statically (calling-contract check)** |
| contract phase | The callee's original machine code is run by AAO's equivalence test against AAO's model of it on generated state: no difference, every block executed. The test's stub of the callee answers with that same model, so the stub is the engine's behaviour and not a scripted answer | **Contract-verified engine function** |
| not verified | Assumed by a stub of the equivalence test or by a record; listed so that nobody takes it for a fact | **Open** (not verified) |

A stub of the equivalence test is AAO's model of a callee. Unless a contract phase compares it with the callee's machine
code, it proves nothing about the callee: a reconstruction that makes the same calls with the same arguments in the same
state is equivalent under any model, but a *replacement* of an AI function would need the engine's real rule.

AAO's model of the creature, hand and room data, and the accessor for every field it uses, are in
[`src/native_ai_model.h`](../../src/native_ai_model.h); the test model, the stubs and the contract phases are in
[`tests/native_ai_equivalence_model.inc`](../../tests/native_ai_equivalence_model.inc), and the phase list is in
[`tests/native_ai_equivalence.cpp`](../../tests/native_ai_equivalence.cpp).

## Engine callees

"AI callers" lists the functions of the AI block that call each engine function directly, as AAO's function catalogue
records them.

### Contract-verified engine functions

Each function below has a contract phase (`contract_*`) in AAO's equivalence test: its original machine code was run
against AAO's model on generated state with 0 differences, every block executed except where a note says otherwise.
AAO's records give the seeds 20261210 and 7 for the first group of these phases (the hand, state, job, portal,
hostility, spell state, Heart, tick, slot and room-of-type contracts); for the nearest room, random room, alliance,
spell data and spell wait contracts the seeds are not recorded separately. Status of every row: **Contract-verified engine function**.

| Address | Flame name | Contract | Phase | AI callers |
|---|---|---|---|---|
| `004BCAE0` | `CPlayer::hasThingInHand` | 1 when a tag of the hand (`CPlayer +0xB2`, count `+0x1BF`) equals the low word of the argument | `contract_hand_holds` | `004F9520`, `004F9710`, `004FA8D0`, `004FE0B0`, `004FF260`, `004FF5C0`, `005006D0` |
| `004BCAB0` | `CPlayer::fun_4BCAB0` | Hand item by index: writes the tag to the output word and returns 1; returns 0 and writes nothing for an index at or above the count (unsigned comparison) | `contract_hand_item` | `00503690` |
| `0048F350` | `CCreature::fun_48F350` | 1 when the creature's state id is `0xD1`, `0xFF`, `0x100` or `0x101` | `contract_state_in_fight_set` | `004FA8D0`, `004FE0B0`, `004FF260`, `004FF5C0`, `005006D0` |
| `00478050` | `CState::fun_478050` | State group of the current state; for a state of group 2, the group of the state at `CState +0xDF` | `contract_state_group` | `004FE0B0`, `004FF260`, `004FF5C0`, `00503060` |
| `00485210` | `CCreature::fun_485210` | 1 for state `0x88`, or for state group `0xF` (through `00478050`) | `contract_state_is_idle` | `005006D0` |
| `00478A20` | `CState::sub_478A20` | Job class: `CState +0x3C` equal to 1 gives `0x1A`, 2 gives `0x19`. A worker: 5 when the creature's `+0x3D1` is not 0 or the state's byte `+0x98` is 6, else 4 for state group `0x16` and 6 otherwise. Any other creature: the dword at `+0x3C` of its state group's entry in `g_stateGroups` (`00699688`) | `contract_job_class` | `00502F00`, `00503690` |
| `004DC760` | `CPlayer::fun_4DC760` | Portal capacity: (rooms of type 3 + rooms of type `0x19` − 1) × byte `006F28B5` + byte `006F28B4`; 0 without such a room. Destroyed rooms are counted too | `contract_portal_capacity` | `004FA8D0` |
| `004DCCE0` | `CPlayer::fun_4DCCE0` | Number of the player's creatures with state flag `0x2` | `contract_counted_creatures` | `004FA8D0` |
| `004BF390` | `CPlayer::fun_4BF390` | Hostility by player tag: 0 for the player's own tag; otherwise 1 exactly when the byte of this player's table at `+0x1AE`, indexed by the other player's number (`+0x10FC` of the object the tag names), is 0. Reads the low word of its argument | `contract_hostile` | `004F9B90`, `004FA000`, `004FAEF0`, `004FDB90`, `004FEFC0`, `005003A0`, `005006D0` |
| `004BF3D0` | `CPlayer::isAlly` | Alliance by tag: a `thiscall` with one stack argument (`ret 4`). 1 when the low word of the argument is the player's own tag (`+4`); otherwise the byte of this player's table at `+0x1AE` indexed by the other player's number (`+0x10FC` of the object the tag names, taken without a null test), zero-extended. It is **not** the negation of `004BF390`: for the player's own tag the hostility test answers 0 and the alliance test 1, and the alliance test returns the table byte itself, not 0 or 1 | `contract_is_ally` | `004F9B90`, `004FA000` |
| `004BAFA0` | `CPlayer::fun_4BAFA0` | Keeper spell state: the player's spell table (`+0x6E` count, `+0x72` entries of 17 bytes: spell id, state dword) is searched downwards from entry min(spell, count) − 1; found, the dword at `+1` of the entry, otherwise 1. Reads the low byte of its argument. The AI treats state 2 as "awaits research" and state 3 as "usable" | `contract_spell_state` | `004FAEF0`, `004FD590`, `004FECE0`, `005003A0`, `00500C20`, `00502E90`, `00503060` |
| `004C5F50` | `CPlayer::getDungeonHeartPosition` | The dword at `CPlayer +0x40` (x in the low word, y in the high word) | `contract_heart_position` | `004F85F0`, `004FADF0`, `004FAEF0`, `004FC690`, `004FD590`, `004FD660`, `004FE0B0`, `004FF260`, `00500C20`, `00503060` |
| `00517490` | `CWorld::getGameTick` | The dword at `+4` of the object at `CWorld +4` | `contract_game_tick` | `004F9710`, `004FA8D0`, `004FE0B0`, `004FF260`, `004FF5C0`, `005006D0`, `00503060`, `00503690` |
| `00508F10` | world slot `0x114` (`getAvailableSpellCount`) | See [World virtual slots](#world-virtual-slots) | `contract_world_slot_114` | through the slot |
| `00508FE0` | world slot `0x1D4` (`getMapElem_2`) | See [World virtual slots](#world-virtual-slots) | `contract_element_at` | through the slot |
| `004B7250` | object slot `0x74` (`fun_4B7250`) | Bit 1 of the dword at object `+0x146` | `contract_object_slot_74` | through the slot (`00500520`) |
| `004B5C30` | thing slot `0x28` (no name in Flame's map) | "Has no health": thing health `+0x40` ≤ 0, signed | `contract_has_no_health` | through the slot (inside `takeThingInHand`) |
| `0048E6A0` | `CCreature::_belongsTo` | May the player of a tag pick the creature up? Refused: state flag `0x200000` or `0x1`; `+0x4B3` not 0; a definition without flag `0x2`; state `0x4C` or `0xC1`. For the creature's own player: with flag `0x8000` only on a tile that player owns; otherwise refused in state `0x33` or `0x34`, with `+0x453` not 0, for a worker with no bit of 9 in `+0x46F`, and in a room (`+0x3B9`) whose owning-player word `+0x1D` is another player's. For another player: allowed with bit `0x100` of `+0x3EA`, or when `+0x4A3` (captor) or `+0x3CB` (converting player) is that player's tag. Reads the low word of its argument | `contract_can_be_picked` | `004F9520`, `004F9710`, `004FA8D0`, `004FE0B0`, `004FF260`, `004FF5C0`, `005006D0`, `00503690` |
| `004944D0` | `sub_4944D0` | Job slot of a creature definition by index (6-byte slots at definition `+0x628`, count `+0x78B`), or, for an index at or above the count, a static empty slot (`006E4134`, cleared at the first call with an `_atexit` registration; guard bit 0 of `006E415C`). No C++ declaration in Flame: AAO calls it at its image address. All five blocks covered | `contract_job_slot` | `004F9710`, `004FA8D0`, `00503690` |
| `004FBDB0` | `sub_4FBDB0` | Threat of a creature type at a level: the level scaling (below) of definition `+0x698` with the level table `+0x105`; reads the low byte of the level. No C++ declaration in Flame. Part of the AI block; AAO later reconstructed it as well ([offence](offence.md)) | `contract_threat_at_level` | `004FAEF0` |
| `004FBD80` | `sub_4FBD80` | Tile centre: `(x << 12) + 0x800`, `(y << 12) + 0x800`, z 0. No C++ declaration in Flame. Part of the AI block; AAO later reconstructed it as well | `contract_tile_centre` | `004FAEF0` |
| `004C6460` | `CPlayer::findRoomOfType` | A random room of the type among the player's rooms without the destroyed bit (room `+0x9A` bit 0): counts them, draws one with `randomInt` (source line `0x284` of the engine's room file, seed of the world at `006E5054`), writes it to the output; returns 0 without one. Reads only the low byte of its type argument. It writes the output only when it finds a room and never clears it. Block `004C64F2` (the drawn room is not found) cannot be reached and is listed as such | `contract_find_room_of_type` | 16 functions, among them `004F93B0`, `004FA8D0`, `004FAEF0`, `004FC690`, `004FF260`, `00500C20`, `00503690` |
| `004C6010` | `sub_4C6010` | The player's room nearest a point: a `thiscall` with two stack arguments (point `Vec3i*`, output `CRoom**`), `ret 8`. Over the player's rooms (`+0x36`, next `+8`), passing over types 8, `0x11` and `0x16`, the squared 20.12 distance of the first slab's tile centre (`+0x2D`, `+0x2E`) from the point's x and y; each axis made absolute; compared unsigned starting from `0xFFFFFFFF` with a strict "below", so the first of equal rooms wins; each improvement writes the output. Answers 1 when it wrote, else 0. z is not read. No C++ declaration in Flame: called at its image address | `contract_nearest_room` | `004FAEF0` |
| `004C63D0` | `CPlayer::fun_4C63D0` | A random room of the player, `ret 4`: 0 when the room count byte `+0x10F9` is 0 (nothing drawn); otherwise `randomInt(count, world seed (006E5054 +0x15A0), file name at 006A10D0, line 0x25B)` and a walk of the rooms counting the drawn number down at every room; rooms of types 8, `0x11` and `0x16` are counted but never chosen; the room where the count reaches 0 is written to the output (answer 1); 0 when the list ends first (a count byte above the real number of rooms) | `contract_random_room` | `004FAEF0`, `004FC690`, `004FCE70` |
| `0050DD60` | `CWorld::fun_50DD60` (world slot `0x110`) | Data of a keeper spell, one stack argument read as its low byte, `ret 4`: the world's spell data (`CWorld +0x1604`, entries of `0x7A` bytes, spell id at `+0x75`, sorted by it; count at `+0x160C`) is searched downwards from entry min(spell, count) − 1: the entry with the id, or null at an entry with a smaller id, below entry 0, and for a count or a spell of 0 or less. 10 of 10 blocks | `contract_spell_data` | through the slot (`00503060`; inside `004BE390`, `004BE560`) |
| `004BE390` | `CPlayer::sub_4BE390` | Ticks a keeper spell still has to wait, a `thiscall` with one stack argument, `ret 4`. The spell's entry in the player's table (searched as `004BAFA0` does) holds the tick of its last cast at `+5`: 0 answers 0; otherwise the game tick (`00517490` of the world at `006E5054`) minus that tick, read again after the call, is compared signed with the recharge time (`+0x3E` of the spell's data from slot `0x110` of the same world, asked with the whole argument): at or above it, 0; otherwise the difference. For a spell that is not in the table the code reads address 5 (block `004BE3CE`, listed as unreachable in the test: the callers ask only for spells whose state `004BAFA0` answered 3). 13 of 14 blocks | `contract_spell_wait` | `00503060` |

**Level scaling** (used by `004FBDB0`, the full health and the experience reads; checked by the same model). Level 1
gives the definition's base value. Any other level: the signed table word of the level (`movsx`), times the
zero-extended base value, divided by 100 as a signed number truncated toward zero. The table index is the level byte
itself, without a bound. The level tables are in `Obj6F2550` (see [Data read in place](#data-read-in-place)).

### Engine functions modelled from their own listings

These functions call engine code that AAO's test does not run (state changes, navigation, the spell rules). Their stubs
are **models**: the documented results, arguments and state changes come from the callee's own machine code (status
**Verified statically** for what the "Shows" column says); the part the stub cannot run is answered from the test case's
script (status **Open**, "Not modelled" column).

| Address | Flame name | Shows (verified statically in the callee) | Not modelled (Open) | AI callers |
|---|---|---|---|---|
| `004BC500` | `CPlayer::takeThingInHand` | `thiscall`, one stack argument (the tag). Refuses (0): a thing already in the hand, a tag without an object, a full hand, a thing without health (thing slot `0x28`); a creature held captive by another player (`+0x4A3` not 0 and the creature's player not this player), with flag `0x200000`, in state `0x33` or `0x34`, or whose change to state `0x4E` fails. Success: state flag `0x1` set, `0x8000` cleared, `+0x4BF` = game tick, `+0x64`, `+0x66`, `+0x68` cleared, the tag appended to the hand; 1. An object whose data record has `0x30` at `+0xF4` loses its word `+0xF4` | Whether the state change fails (scripted); its other effects; the handling of an object by its type (`004BC597` to `004BC5E0`) | `004F9520`, `004F9710`, `004FA8D0`, `004FE0B0`, `004FF260`, `004FF5C0`, `005006D0`, `00503690` |
| `004BC710` | `CPlayer::dropThingFromHand` | `thiscall`, two stack arguments (a `Vec3i` position and an angle word, both built in the caller's frame). 0 only for an empty hand; the last tag leaves the hand; a creature: flag `0x1` cleared, `+0x4BF` = game tick, state `0x4C`, position at `+0xF6`, angle word at `+0xF4` and `+0x102`; answers 1. `004BC732` reads the top of the hand and `004BC73A` decrements the count before the remaining placement branches complete | Where the creature lands and what the engine links it to | same as `004BC500` |
| `004BFBD0` | `CPlayer::fun_4BFBD0` | Prepares a pick-up: state `0x4B`, `+0x66` and `+0x68` cleared, `+0x2CC` = game tick; answers 1, or 0 when the state change fails twice | The failure (scripted); other effects of the state change | same as `004BC500` |
| `004E8210` | `Room_cpp_4E8210` | `thiscall` of the room, four stack arguments: a random slab of the room that an engine predicate accepts (`00454110` when the first argument is not 0, else `00454230` when the second is not 0), drawn with `randomInt` (source line `0xF42` of the engine's room file); writes the tile centre (`(x << 12) + 0x800`) to the third argument and, on the second predicate's path, a byte to the fourth. No C++ declaration in Flame: called at its image address | Which slabs the predicates accept (the stub accepts by a hash of the tile against a scripted density); the meaning of the byte | `004F9520` (predicate arguments `1, 0`), `004FF5C0`, `005006D0` (`1, 1`) |
| `0048B120` | `CCreature::fun_48B120` | The level grant: nothing at level 10 or without health; otherwise the level rises by one; returns the level in `al`. Its only caller in the AI block, `004FAB10`, ignores the answer and reads the level again | The engine's recalculation of health (it calls `processTakeDamage` `004B2CE0`) and the creature's other values; whether it can remove a creature from its player's list (not shown either way) | `004FAB10` |
| `004D0E60` | `CCreature_route2_4D0E60` | `stdcall` (creature, target `Vec3i*`, flags byte), `ret 0xC`. Writes bits 17 to 19 of the creature's `+0x3E6` from the flags (`(flags & 6) << 16 | (flags & 0x80) << 12`, other bits kept); sets the navigation globals `006EC9D0`..`006EC9E4` from the creature, its player and its definition; asks `004D0E10` for a route from the creature to the target (both shifted right by 4, mode −2); answers 1 when that record's `+0x10` is not 0, else 0. Its callers test the whole answer | The navigation itself: the answer, a refusal included, is scripted; the navigation globals are image data the test requires unchanged | `004FAEF0`, `004FE9C0` |
| `004D0E10` | `MyGlobNav_route2_4D0E10` | `cdecl`, six arguments (record, from x, from y, to x, to y, mode); the record is a `0x814`-byte stack object of the caller. Hands its arguments and the byte `006A11F0` minus 1 to `004D0320`, which writes the four coordinates to `+0`..`+0xC` and 0 to `+0x10`; the navigation's answer goes to `+0x10` and is returned, the route's next point to `+0x14` and `+0x18` (in 1/16 tile units of the caller's shift). `004FE9C0` tests the whole dword `+0x10` and then reads `+0x14` and `+0x18` only | The navigation: the answer (including values whose low byte is 0) and the point are scripted | `004FE9C0` |
| `004BE560` | `CPlayer::GetNumberOfCreaturesOfType_SpellShot` | Mana cost of a keeper spell, `thiscall` with one stack argument, `ret 4`: the cost `+0x58` of the spell's data (slot `0x110` of the world at `006E5054`, no null test). Only for spell 4 (`cmp bl, 4`), under two further tests (the data byte `+0x42` and world slot `0x1B0`), is the cost scaled by a count of the player's creatures | The scaling for spell 4 (the battle step `00503060` asks for spell 3); without data for the spell the answer is the script's (the real function would read address `0x58`) | `00503060` |
| `004BB8A0`, `004BBA40` | `CPlayer::sub_4BB8A0`, `CPlayer::sub_4BBA40` | May the player cast a keeper spell at a position (`Vec3i*`, `004BB8A0`) or on a thing (tag, `004BBA40`): `thiscall`s with three stack arguments (spell, position or tag, a flag that `00503060` passes as 0), `ret 0xC`. Each reads only the low byte of the spell (`cmp bl, 4`; the world slots `0x10C` and `0x110` it asks mask the argument) and answers 0 for a spell the world does not hold | The tests themselves (mana, the spell's rules for the place or the thing): the answer is scripted, including non-zero values with a zero low byte | `00503060` |
| `004BBD30`, `004BBF90` | `CPlayer::fun_4BBD30`, `CPlayer::sub_4BBF90` | The cast of a keeper spell at a position (`004BBD30`: Create Gold, the Call to Arms, a spell at a creature's position) or on a thing (`004BBF90`): `thiscall`s with three stack arguments, `ret 0xC`. Each asks its own test first (`004BB8A0`, `004BBA40`), takes the mana (`004C19C0`) and stamps the game tick into the spell's table entry (`+5` and `+9`); each reads the low byte of the spell. `00503060` does not read the answer of `004BBF90` | The cast itself and its refusals: the answer is scripted | `004BBD30`: `004FD590`, `004FECE0`, `005003A0`, `00500C20`, `00503060`; `004BBF90`: `00503060` |

`004BBD30` is a keeper spell cast at a position, as the calls in AAO's reconstructions show
([source](../../src/native_ai_reconstruction.cpp)):
- the gold search `004FD590` casts spell 13 (Create Gold) beside the Dungeon Heart, once the spell state `004BAFA0` of
  13 is 3;
- the attack management `004FECE0` and the battle step `00503060` cast spell 3 (the Call to Arms) at the
  Call to Arms position;
- the battle step also casts a spell at a creature's position after the test `004BB8A0`.

Flame's map names the function `fun_4BBD30`, a member of the player class (594 bytes, a `thiscall`), and gives it no
descriptive name. One of AAO's register tables groups `004BBD30` with the player's room-count getters `004BAB20` and
`004C61C0`. That grouping is imprecise; this chapter follows the calls.

### Game actions and the task lists

| Address | Flame name | What the keeper AI relies on | Status | AI callers / notes |
|---|---|---|---|---|
| `0050E5C0` | `CWorld::callActionHandler` | The single path by which the AI changes the world (digging, untagging, removing a Call to Arms, activating a special). The AI builds a `GameAction` in its own frame, writes five fields (the tile twice, 0, the action id, the player tag) and hands it over; only these fields are compared by AAO's test. The answer 0 is a refusal, and the whole 32-bit answer is tested. The dispatcher checks the command index against its range and calls the handler from the world's handler table. Flame declares a `thiscall` with one further argument; calling-contract check: consistent | Call site: **Verified statically (call site only)**; dispatch: **Verified statically**; what each handler does (whether it frees a task at once, whether it moves the AI's cursor): **Open** | `004FA7C0`, `004FD030`, `004FD2B0`, `004FD750`, `004FDC50`, `004FEFC0`, `00500520`, `00500C20`, `00502F00`. Action ids: [table below](#game-action-ids-issued-by-the-keeper-ai) |
| `00508290` | `MyTaskStack::sub_508290` | Answers the task list a tile is in, or 0. The route dig treats an answer of 1 or 2 as "already a dig or claim task" | Call site only; the callee itself: **Open** | `004FBE00`, `004FD2B0`, `004FDC50`, `004FFA50`, `005012A0` |
| `00507E40` | `MyTaskStack::getTaskByListHeadIdx` | Copies a task of `0x24` bytes out of the list head named by the index; reads only the low word of its index argument. It does not test `this`; AAO replaces it by a guard ([crash sites](engine-mechanics-play.md#510-crash-sites)) | **Verified statically** | `004FA7C0`, `00500C20` |
| `00507BB0` | `MyTaskStack::fun_507BB0` | Adds a task for a tile to the list named by the index and writes its number; answers 0 when it makes none. It does not test `this`; AAO replaces it by a guard ([crash sites](engine-mechanics-play.md#510-crash-sites)) | **Verified statically** | workers' search functions |
| `00507E90` | `MyTaskStack::getTaskByIdx` | Copies a task of `0x24` bytes out; the next task is named by the copy's index word `+0x21`. Reads only the low word of its index argument | **Verified statically** | `004FA7C0`, `00500C20` |

### Map, building and navigation

| Address | Flame name | What the keeper AI relies on | Status | AI callers / notes |
|---|---|---|---|---|
| `004C5B40` | `CPlayer::fun_4C5B40` | Builds one room tile: `thiscall` with five stack arguments (x, y, type, two more). On the only path that reaches the call, the upper three bytes of the pushed type are provably zero. The route dig calls it with `(x, y, bridge type, 0, 0)` to lay a bridge tile | Call site: **Verified statically (call site only)**, with a proof that the type's high bytes are zero; the build itself: **Open** | `004FD2B0` (tile build), `004FDC50` (route dig) |
| `00452970` | `MyGlobNav_route4_452970` (navigation query) | `thiscall` of the world's map object (`ecx` = `CWorld +0x9DA`, read at `+0x18`), seven stack arguments, `ret 0x1C`. Flame's declaration (free `stdcall`) is wrong, so AAO calls it at its image address with the signature of the machine code. The route dig asks it for a route between the tile centres of the target and the cursor (20.12 fixed point, z 0; options 1, 0, 0, 0). **The tag argument carries a high word above the tag**, as the original pushes it: in the route dig the high word of the cursor centre; in the battle step `00503060` the high word of (Heart y << 12) + `0x800`, which is not 0 for a Heart on row 16 or beyond. AAO's reconstructions push the same value | Signature: **Verified statically** (callee listing and calling-contract check). Whether the query uses the high word: **Open**. The answer: **Open** (scripted in the test) | `004FDC50`, `00503060` |
| `004D0E60`, `004D0E10` | creature route test and its navigation call | See [modelled from their own listings](#engine-functions-modelled-from-their-own-listings) | — | `004FAEF0`, `004FE9C0` |
| `00454110`, `00454230` | `MyMapElement::sub_454110`, (`00454230` not separately named here) | Slab predicates of the room slot search `004E8210`; `00454110` is also called directly by the attack response `004FE0B0`. AAO's static reading of `00454110`: the tile belongs to a room and its element byte `+0x0C` is `0xFF`; then by room type: types 9, 10 and 15 use a checkerboard parity, type 14 needs no creature in state `0x4B` on the tile, types 3, 5, 8, 17 and 22 are false, every other type (Prison 11 and Torture Chamber 12 included) is true. `00454230` returns the direction of a tile's wall place ([rule](engine-mechanics-world.md#38-room-slots-and-room-positions)) | **Verified statically** for the reading above; the meaning of element byte `+0x0C`: **Open** | In AAO's equivalence test the predicates are not run: the room slot stub accepts slabs by a hash |
| `00453D10` | `MyMapElement::sub_453D10` | Called by the native line walker and side chooser of the route dig | Calling-contract check: consistent; contract: not recorded | `00502230`, `005027D0` (both native) |

### Random numbers, memory and arithmetic

| Address | Flame name | What the keeper AI relies on | Status | AI callers / notes |
|---|---|---|---|---|
| `005558D0` | `randomInt` | `cdecl`, four arguments: the bound, the world's random seed (at `CWorld +0x15A0` of the world at `006E5054`), a source file name and a source line. The AI functions pass the file name string read in place at `006A3348`; the engine's room functions pass their own (`006A10D0` for `004C63D0`). Every draw is recorded by AAO's test with its bound, so a missing or extra draw is a difference. Draws recorded in AAO's sources include: bound 100, line `0x1D77` (job moves `00503690`); bound 100, line `0x1531` (prisoner step `005006D0`, one draw per hostile occupant examined); bound 100, lines `0x542` and `0x5E9` (threat readers `004F9B90`, `004FA000`); bound 4, lines `0x1C98` and `0x1C9F`, and spell draws at lines `0x1CB2`, `0x1CE8`, `0x1CCB`, `0x1D05` (battle step `00503060`) | **Verified statically (calling-contract check)** and at the call sites. The exact range of the answer for a bound is not stated in these sources | 13 AI functions, among them `00500C20`, `004FC690`, `004FCE70`, `00503060` |
| `00634E80` | operator new of the executable (no entry in Flame's map) | A thin wrapper of the C runtime's `__nh_malloc(size, 1)`. Called by the gold deposit scan `00501C10` for its tile stack and tile marks; also used by the player initialiser `004B8640` to allocate the computer player (size `0x4F9`). AAO's C++ calls it at its image address so that the same heap and the same code are used | **Verified statically** | `00501C10` |
| `006341B0` | operator delete of the executable (no entry in Flame's map) | A thin wrapper of the C runtime's `_free`. Frees both blocks of the deposit scan | **Verified statically** | `00501C10` |
| `0065FAE0` | `asm_fast_sqrt` | Integer square root, a hand-written assembly helper of the engine (`cdecl`, one argument). The room site selection uses it to turn a room area into the side of its square plan (⌊√area⌋). AAO's C++ calls the original | Calling-contract check: consistent; called as the original, not reconstructed | `004FCE70` (and the room site search `005012A0`, as AAO's research records it) |

### Other player getters

| Address | Flame name | What the keeper AI relies on | Status | AI callers / notes |
|---|---|---|---|---|
| `004BAB20` | `CPlayer::fun_4BAB20` | A per-type room getter of the player. AAO's records call it a room-count getter, and the route dig builds a bridge of a type when its answer for that type is 3 (Wooden Bridge first, then Stone Bridge over water; Stone Bridge over lava) | Call site only; the getter's edge cases: **Open** (its stub answers from the generated rooms) | `004F93B0`, `004FA400`, `004FDC50` |
| `004C61C0` | `CPlayer::fun_4C61C0` | A room getter called by room planning; AAO's records call it a room-count getter | Call site only; **Open** | `004FC690` |
| `004C19C0` | `CPlayer::addMana` | Takes the mana of a cast inside `004BBD30` and `004BBF90`; called directly by the profile loader and the personality setter | Calling-contract check: consistent; contract: not recorded | `004F8750`, `004F8C60` |
| `004BA7D0` | `CPlayer::GetNumberOfCreaturesOfType` | Called by the tick | Calling-contract check: consistent; contract: not recorded | `00500C20` |

### Engine callees with no recorded contract

AAO's records give the calling-contract verdict for these callees but no description of what the AI relies on. Most are
called by AI functions that AAO keeps native (the make-happy remedy `004F9710`, the trap and door placement `004FFD80`,
the save and load of the keeper block, the debug dump). Status of every row: calling-contract check as given;
behaviour **Open** (not recorded).

| Address | Flame name | Calling-contract verdict | AI callers |
|---|---|---|---|
| `00401000` | `objarr_init` | consistent | `004F82E0` (constructor) |
| `0045A6D0` | `CCreature::fun_45A6D0` | consistent | `004FE0B0` (attack response: one of its pick gates, asked with argument 0, as AAO reads the routine) |
| `004888C0` | `CCreature::fun_4888C0_checkState` | consistent | `004FE0B0` (attack response: the "not in a blocking state" gate, as AAO reads the routine) |
| `004871B0` | `MyAnger::sub_4871B0` | consistent | `004F9710` |
| `0049C760` | `CObject::fun_49C760` | consistent | `004F9710` |
| `004B7A90` | `MyCreatureCollection::createObject` | consistent | `004F9710` |
| `004BA420` | `CPlayer::moneyRoom_4BA420` | consistent | `004F9710` |
| `004E6130` | `CRoom::fun_4E6130` | consistent | `004F9710` |
| `004BACD0`, `004BAE30` | `CPlayer::fun_4BACD0`, `CPlayer::fun_4BAE30` | consistent | `004FFD80` |
| `004C33B0`, `004C3860` | `CPlayer::sub_4C33B0`, `CPlayer::sub_4C3860` | consistent | `004FFD80` |
| `00553A60`, `00553B90` | `MyMbStringList_idx1091_getMbString`, `MBToUni_convert` | consistent | `004F8150` (text lookup) |
| `005B3EB0`, `005B3EE0` | `MyFile_Disc_readBytes`, `MyFile_Disc_writeBytes` | consistent | `004F86B0` (load), `004F8710` (save) |
| `005595C0` | `MyWindow_log_printf` | unclear (varargs) | `00503F50` (debug dump) |

The attack response `004FE0B0` (verified by AAO against the machine code, 99 of 99 blocks; see [defence](defence.md))
runs in AAO's equivalence test with stubs of `004888C0`, `0045A6D0` and `00454110`. The rules those stubs answer by are
not recorded in AAO's sources (**Open**).

## World virtual slots

The AI calls the world object (`CWorld`) through its virtual table. AAO's equivalence test models each slot below as a
function of its fake world's virtual table; a slot the test does not model is treated as unexpected and fails any test
case that reaches it.

| Slot | Meaning as used by the AI | Real callee (Flame name) | Status |
|---|---|---|---|
| `0x6C` | Terrain data of a tile. Flags dword `+0x17B`: `0x2` impenetrable, `0x8` diggable (taggable), `0x80` water, `0x100` lava; gold value word `+0x185` | `00509450` (`fun_509450`) | Verified statically (call site only) |
| `0x68` | Terrain data of the tile of a 20.12 position (a `Vec3i*`): the map element of the position (slot `0x1D4`) and the terrain record of its type byte `+0xA` (slot `0x70`). The battle step hands it the address of the fighter's position `+0x1A` and tests bit 8 of the record's flags `+0x17B`, the lava flag `0x100` (`00503139`, `test ch, 1`) | `00509480` (`fun_509480`) | Verified statically (callee listing) |
| `0x98` | Room data of a room type | `0050D0B0` (`fun_50D0B0`) | Verified statically (call site only) |
| `0x1CC`, `0x1D0` | Map width, map height. The enemy-land test `004FDB90` asks them afresh for every tile and compares coordinates unsigned (a step to −1 is out of the map) | — (not recorded) | Verified statically (call site only) |
| `0x1D8` | Map element of a tile. The specials step `00500520` asks it with the object's position shifted right by 12 (`00500577`) | `00508FC0` (`getMapElem`) | Verified statically (call site only) |
| `0x1D4` | Map element of a 20.12 fixed-point position (a `Vec3i*`): `map + 16 * (width * (y >> 12) + (x >> 12))`, **no bounds test**. Called by `005006D0` (with the slab centre the room slot search wrote) and inside `0048E6A0` (on the world at `006E5050`) | `00508FE0` (`getMapElem_2`) | **Contract-verified engine function** (`contract_element_at`) |
| `0x1FC` | Bounds test of a tile | `00509090` (`testCoordsInBounds`) | Verified statically (call site only) |
| `0x208` | Tile test of the construction phases; an answer of 0 is treated as "open" | `00509200` (`fun_509200`) | Verified statically (call site only) |
| `0x22C` | Can the room be placed here. **Argument quirk**: the original pushes the tag with the player pointer's high word above it, and the type with upper bytes of the world pointer; the callee reads only a word and a byte | `00509280` (`fun_509280`) → `0044F630` → `00453B30`, `0044F800`, `0050D0B0` | Verified statically (callee listing) |
| `0x280`, `0x284` | First and next message of a player. **Argument quirk**: the first-message argument carries the player pointer's high word; only the low word is read | `005095B0` (`getFirstMessage_5095B0`) → `004C4B70`; `005095D0` (`CWorld_5095D0`) → `004C4B90` | Verified statically (callee listing) |
| `0x114` | Number of keeper spells: the dword at `CWorld +0x160C`. The research job test `00502E90` asks the spell state of every number from 1 up to it | `00508F10` (`getAvailableSpellCount`) | **Contract-verified engine function** (`contract_world_slot_114`) |
| `0x110` | Data of a keeper spell (entries of `0x7A` bytes at `CWorld +0x1604`, count `+0x160C`), or null; reads the low byte of its argument. The battle step asks it for every usable spell and reads the flags `+0x54` and the cost `+0x58` **without a null test**; `004BE390` and `004BE560` ask it on the world at `006E5054` | `0050DD60` (`fun_50DD60`) | **Contract-verified engine function** (`contract_spell_data`) |
| `0x250` | Is a keeper spell cast on a thing: the byte `+0x11` of the entry of the table `006FCE40` (18 bytes each) for the cast type `+0x77` of the spell's data; 0 for a type above 6. The battle step tests the whole answer (`00503612`) | `005177B0` (`fun_5177B0`) | Verified statically (callee listing); the table is filled at run time (all zero in the image), so its contents are **Open** |
| `0x70` | Terrain record of a terrain type (asked inside slot `0x68`) | — | Verified statically (inside the callee of `0x68`) |
| `0x10C` | Asked by `004BB8A0` and `004BBA40` (it masks the spell argument) | — | Meaning not recorded |
| `0x1B0` | Asked by `004BE560` for spell 4 only | — | Meaning not recorded |

Slots called by AI functions that AAO keeps native and does not run in its equivalence test (meaning **Open**, not
recorded): `0x90` (and `0x98`) by the personality setter `004F8C60`; `0x138`, `0x13C`, `0x160`, `0x164`, `0x244`,
`0x24C` by the trap and door blueprint step `004FFD80`; `0x200` (and `0x1D4`) by the Sight of Evil step `005003A0`.

## Virtual slots of things

| Object | Slot | Meaning | Real callee | Status |
|---|---|---|---|---|
| Any thing | `0x28` | "Has no health" (`+0x40` ≤ 0, signed); asked by `takeThingInHand` | `004B5C30` | **Contract-verified engine function** (`contract_has_no_health`) |
| Object | `0x74` | Bit 1 of the dword at `+0x146`; asked by the specials step `00500520` of each owned object, through the object's own virtual table (`0050058F`..`00500593`), as a `thiscall` without stack arguments. Flame declares no member for this slot | `004B7250` (`fun_4B7250`, for `CObject`) | **Contract-verified engine function** (`contract_object_slot_74`) |

Slot `0x74` here is a slot of an **object**, not of the world. A creature's other virtual slots are not reached by the
reconstructed creature functions (AAO's test treats any such call as unexpected and found none).

## Data read in place

Tables and globals the AI reads directly from the executable's data, and the reason AAO's reconstructions read them in
place (at their image address) rather than copying them.

| Address | What it is | Status and notes |
|---|---|---|
| `006BC3B0` | Nine steps of two dwords each: the eight neighbours from north clockwise, then the tile itself. No entry in Flame's map. Read by the enemy-land test `004FDB90` | **Verified statically** (data dump); pinned by AAO's test |
| `006BC350` | `g_deltaLocs`: direction deltas north, east, south, west | **Verified statically** (data dump); AAO's test compares it with Flame's copy at start-up. `006BC354` (`g_deltaLocs+4`) and `006BC374` (`g_aroundDeltaLocs+4`) are read by `004FFD80` and `00501C10` |
| `006ED490` | `g_jobRooms`, the job table: 10 entries of 17 bytes (`+0` the room type of the job, `+1` a 16-byte pointer to a member function of the computer player: function at `+0`, this-adjustment at `+4`, two further words never read), written by the static initialiser `004F8180`. Contents: job 3 → room 6, test `00502E90`; job 4 → room 7, test `00502EF0`; job 5 → room `0xA`, test `004B4C20` (always answers 1); job 7 → room `0xC`, test `00484940` (always answers 0); every other entry empty. No entry is read for a job of 10 or above | **Verified statically**; AAO's test runs the original initialiser and compares the table. AAO's reconstruction reads the table in place and never patches it, so the engine's own users of the table keep the original job tests |
| `006DA8B0` | `g_stateEntries`, the creature state table: 281 entries of 25 bytes, written by the static initialiser `0047BBE0`. `+0x16` the state kind (kind 7 is skipped by every pick-up routine of the AI), `+0x17` the state group. `006DA8C6` is `+0x16` of entry 0. Indexed by the state id **without a bound** | **Verified statically**; read by the contract phases `contract_state_group`, `contract_job_class`, `contract_state_is_idle` |
| `00699688` | `g_stateGroups`: 64 bytes per state group; `00478A20` answers the dword at `+0x3C` of a group's entry for a creature that is not a worker. Constant data of the image | **Contract-verified** through `contract_job_class` |
| `006E4154` → `006F2550` | `g_pObj6F2550` and its `Obj6F2550` instance (`0x440` bytes in AAO's records; Flame's map gives the instance 1,202 bytes): the level tables (signed words indexed by the level: health `+0xE1`, threat `+0x105`, experience `+0x1B9`) and the portal capacity bytes `+0x364`, `+0x365` (`006F28B4`, `006F28B5`, read directly by `004DC760`) | **Verified statically** (callee and caller listings); **contract-verified** through `contract_threat_at_level`, `contract_portal_capacity` |
| `006F28FC` | The level limit of the training moves (`Obj6F2550 +0x3AC`). The training moves `004FF5C0` compare the creature's level byte with this byte (`jb`) at its absolute address, not through `006E4154`. A creature at or above it with experience at most three quarters takes the Combat Pit path when it is below the skill level. The same byte is the cap of standard training (see [integration points](#integration-points-between-the-keeper-ai-and-the-game)) | **Verified statically**; AAO's reconstruction reads it at `0x006F28FC + imageDelta` |
| `006F2976` | `Obj6F2550 +0x426`: the profile loader `004F8750` limits the creature skill level with this byte (min(preset byte `+0x52`, this byte) & `0xF`) | **Verified statically** |
| `006EE540` | `sceneObjects`: the object of a tag (4096 entries); tag 0 has no object. Every list the AI walks is a chain of tags through it | **Verified statically**; used by every contract phase |
| `006ED540` | `sceneObjectsPresent`: one byte for each of the 4096 object tags, directly in front of `sceneObjects`; not 0 while the tag names a thing. **Defect**: the battle step `00503060` indexes it and the object table with the whole 16-bit fight target `+0x502` of a creature without a bound (`005030BE`, `0050352D`): a word of `0x1000` or more reads a byte of the object table itself and, beyond it, whatever follows | **Verified statically** (caller listing); AAO's test keeps these 4096 bytes in the image while a case runs and compares them |
| `006E5050`, `006E5054`, `006ED484` | `g_pWorld`, `g_pCWorld`, `g_CWorld_ptr`: three pointers to the world, read directly by engine code (`0048E6A0`, `004C6460`, `004E8210`, `004BE390`, `004BE560`) | **Verified statically** (callee listings) |
| `006A3348` | A constant string of the image: the source file name the AI functions pass to `randomInt` | **Verified statically**; read in place |
| `006A3088` | The ideal-neighbour table of room planning, 24 entries. **Defect**: `004FCA9A` indexes it with the keeper's whole byte `+0x98` (the build token), so an expansion token (`0x80` and above) or the placeholder `0xE5` reads past the table; behind it lie pointers | **Verified statically**; read in place because the original reads past its end (see [construction](construction.md)) |
| `006A32A8` | Direction steps of the room site search `005012A0` | **Verified statically**; read in place |
| `006FCE40` | The table behind world slot `0x250` (18-byte entries) | Location **verified statically**; contents filled at run time, **Open** |
| `004FA78C`, `004FA744` | The message handler's switch: byte index table `004FA78C`, then the jump table `004FA744` | **Verified statically**; AAO's block generator checks every entry against the reference map |
| `00500648`, `00500638` | The specials step's switch: byte index table of 122 entries (`00500648`), jump table of 4 entries (`00500638`) | **Verified statically**; checked as above |
| `004FBD54`, `004FBD64`, `0050127C`, `004F9B74` | Jump tables of the attack planner `004FAEF0` (two), the tick `00500C20` and the make-happy remedy `004F9710` | Listed by AAO's function catalogue |
| `CPlayer +0x10FD` → player list | The keeper's player list (a pointer at `CPlayer +0x10FD`): `+0` the tag word of the first player (a chain through `CPlayer +0x3A`, read by `004FEFC0`); `+0xA` a pointer to the array of players, `0x1125` bytes each, of which the attack front `004FE9C0` takes element `bit − 1` for bit `bit` of the attacked players (`+0x9B` of the computer player); a null element clears the bit (`004FECC3`). `CPlayer +0x138` is the tag word of the keeper's Call to Arms object | **Verified statically** (caller listings) |
| `CThing +0x16` | A dword of every thing (`f12_mapWhoType` in Flame's map). The Call to Arms removal test `004FEFC0` passes over a creature whose value is 2, both among the hostile players' creatures (`004FF083`) and among the keeper's own (`004FF1C4`). Its meaning beyond the name is not identified | **Verified statically** (caller listing); meaning **Open** |

Other data the AI block reads, listed by AAO's function catalogue without a description in these sources: the
personality tables `MyAiConfig_instance_arr` (`0066DF18` onward) and further profile data up to `0066E310`, and
`006A30A0`..`006A30A8`, `006A32B8` (all read by the personality setter `004F8C60`); `g_MyTerrainDataObj_arr`
(`006DA4A8`, read by the room expansion, tile build, site search, deposit scan and the line walker);
`g_neutralPlayerId` (`006F2548`, read by `004F9710` and room planning `004FC690`); `0069A070`, `0069A074` (read by the
line walker and side chooser).

## Object layouts the keeper AI reads

AAO's accessor layer [`src/native_ai_model.h`](../../src/native_ai_model.h) holds one accessor per field, each with the
instruction it was read from; AAO's test checks every accessor at start-up against the listing's offset, width and
signedness. Status of the table: **Verified statically**; fields used by the contract phases are also covered by them.
Names of fields in brackets are Flame's.

| Object | Fields (offset: meaning) |
|---|---|
| Thing (`CThing`) | `+0x04` tag; `+0x0C` next thing on the same map tile; `+0x10` next thing of the same player; `+0x12` type (0 creature, 2 object); `+0x16` see above; `+0x1A` position (`Vec3i`, 20.12 fixed point); `+0x28` owning player's tag; `+0x2A` the owning player as a `CPlayer *` (the battle step reads this pointer and tests it for null); `+0x40` health (signed; ≤ 0 is "no health", thing slot `0x28`) |
| Creature (`CCreature`) | `+0x238` next creature of the same room; `+0x24E` the state object (`CState`: `+0x08` its creature, `+0x10` state id, the same value as creature `+0x25E`, `+0x3C` 1 or 2 overrides the job class, `+0x6E` the job it was dropped for, the same value as creature `+0x2BC`, `+0x98`, `+0xDF` the state behind a group 2 state); `+0x370` definition; `+0x3B9` room tag; `+0x3CB` tag of the player converting it; `+0x3D1`; `+0x3E6` state flags (`0x1` in a hand, `0x2` counted by `004DCCE0`, `0x8000`, `0x200000` never picked up); `+0x3EA` (bit `0x100`: any player may pick it up); `+0x3F7` imprisonment marks [`highPriorityBody`]: a word, one bit per player number (bit number − 1); `+0x3FF` experience (compared unsigned); `+0x403` level (byte); `+0x453`; `+0x46D` dropped counter (word, limit `0x12C`); `+0x46F`; `+0x4A3` tag of the player holding it captive; `+0x4B3`; `+0x4BF` tick of the last pick-up or drop; `+0x502` fight target (word) |
| Creature definition (`MyCreatureDataObj`) | `+0x628` job slots of 6 bytes (job class at `+5`), count `+0x78B`; `+0x686` flags (low byte tested: `0x1` worker, `0x2` may be picked up); `+0x692` base health, `+0x698` base threat, `+0x6B5` base experience (all read zero-extended; Flame declares `+0x6B5` signed); `+0x787` (the creature with the lowest value is given up to make room for a researcher) |
| Player (`CPlayer`) | `+0x04` tag; `+0x06` first creature; `+0x0A` first object; `+0x36` first room; `+0x40` Heart position (x low word, y high word); `+0x6E`, `+0x72` keeper spell table (count; entries of 17 bytes: spell id, state dword, tick of the last cast at `+5`); `+0xB2` hand (64 tags), `+0x1BF` count, `+0x1C0` capacity; `+0x138` tag of the keeper's Call to Arms object; `+0x19A` status (dword; the tick is not run for status 1 or 3); `+0x1AE` alliance bytes by player number; `+0x10F9` room count byte; `+0x10FA` `computerPlayerOn`; `+0x10FC` player number; `+0x10FD` player list; `+0x1101` the computer player object |
| Room (`CRoom`) | `+0x04` tag; `+0x08` next room of the player; `+0x0A` first creature of the room; `+0x18` type; `+0x1D` owning player's tag; `+0x27`, `+0x29` centre; `+0x2D`, `+0x2E` first slab; `+0x9A` bit 0: destroyed |
| Map element | `+0x00` first thing on the tile; `+0x02` low 12 bits: room tag; `+0x04`, `+0x05` next slab of the room; `+0x08` low 12 bits: owning player's tag; `+0x0A` terrain type byte; `+0x0C` a byte `00454110` tests for `0xFF` (meaning **Open**). The AI reads the map in place through `CWorld +0x9E6`, `+0x9EE` |

Room types the AI functions name: 2 (Lair), 3 (Portal), 5 (Dungeon Heart), 6 (Library), 7 (Training Room), `0xA`,
`0xB` (Prison: the list the prisoner step walks), `0xC`, `0xD`, `0x10`, `0x19` (Hero Portal). The numbers are verified;
the names other than those given in the contract table and the callers' records are Flame's and the catalogue's.

## Game action ids issued by the keeper AI

All through `0050E5C0` `CWorld::callActionHandler`. Status: the ids are **verified statically** at the call sites; the
handlers' full effects are **Open** unless stated.

| Id | Issued by | Meaning as AAO's records describe it |
|---|---|---|
| `0x28` (40) | the construction phases (AAO's records call it "the dig action of the construction phases"), seam dig `004FD750`, route dig `004FDC50` | Dig (tag a tile for digging): a task in list 1, or in list 2 when the terrain holds gold ([mechanics](engine-mechanics-world.md#57-how-an-imp-rescues-an-unconscious-creature)) |
| `0x29` (41) | gold untag `004FA7C0`; Flame's tick on the expiry of the untag counter, over task list 2 | Untag a dig, of list 1 or 2. AAO's analysis of the economy found that this action frees the task at once, so a walk that then looks up the next task by the freed task's index (`00507E90`) fails; see [economy and routes](economy-and-routes.md). Whether `004FA7C0` removes more than one task per call in the game: **Open** |
| `0x3F` (63) | Call to Arms removal `004FEFC0` (`004FF207`) | Remove the keeper's standing Call to Arms |
| `0x58` (88) | specials step `00500520` | Activate an owned special object; a stack object handed to the handler, whose answer is not used |

The action handler is also called by the tile build `004FD2B0`, the tick `00500C20` and the slap step `00502F00`; the
ids these calls use are not recorded in the sources of this chapter.

## Integration points between the keeper AI and the game

These are the places where the engine hands control to the keeper AI, or where the AI's effects meet other engine
systems. They were checked against Flame's map and the disassembly of the pinned executable. This evidence covers call
paths and memory reads; it does not by itself show what a new controller would achieve in play.

| Integration point | What AAO verified | Status |
|---|---|---|
| **Computer player creation** | The player initialiser `004B8640` allocates a `MyComputerPlayer` (`00634E80(0x4F9)`, constructor `004F82E0`, then `004F8330(world, player)`) into `CPlayer +0x1101` and writes `computerPlayerOn` (`+0x10FA`) = 0. The heroes (player 1) and the neutral player (2) are skipped, so the local keeper slot (player 3) also has a computer player object | Verified statically |
| **Slot initialisation** | Flame's lobby code ([`src/dk2/button/button_functions.cpp`](https://github.com/DiaLight/Flame/blob/f6e2a3d385bf2e6e95dc70cab88aa387bb7659d9/src/dk2/button/button_functions.cpp)) sets `gameCfg.aiType` by lobby index and `useFe_playMode = 2`. The slot binder `0050C800` reads `gameCfg.aiType[number − 3]` for each player above 3: 9 calls `initAsNoPlayer`, `0xFF` (a human seat) is skipped, any other value calls `initAsAiPlayer` (`004BB800`) and then `setAiLevel(aiType)` (`004BB850`, then the personality setter `004F8C60`). Player 3 is never turned on by it. `initAsAiPlayer` returns at once when `+0x1101` is null; otherwise it sets `computerPlayerOn` = 1 and jumps to `004F8360`, which clears the computer player's task and planning state | Verified statically. The path through `0051F0B0` `CWorld_loadEnemyAiPlayer` (loading) was listed for further tracing and is **Open** |
| **AI tick entry** | The engine's per-player tick `004B9EC0` calls the computer player's tick for any player with `computerPlayerOn` set and a status (`+0x19A`) other than 1 and 3. The tick `00500C20` is replaced by Flame's C++ (`MyComputerPlayer::tick`, listed in Flame's [`src/replace_globals.txt`](https://github.com/DiaLight/Flame/blob/f6e2a3d385bf2e6e95dc70cab88aa387bb7659d9/src/replace_globals.txt); [upstream version](https://github.com/DiaLight/Flame/blob/f6e2a3d385bf2e6e95dc70cab88aa387bb7659d9/src/dk2/MyComputerPlayer.cpp)), which has access to the messages, the action budget `tendancySpeedLeft` and the task phase changes. `0050A527` → `005119C0` (`handle138`) is a separate entry for world-queued game actions, which AAO uses to observe human commands | Verified statically: the tick is called at `004B9FCF` (a direct `call 00500C20`); `004B9FA9` is the earlier test of the `computerPlayerOn` byte (`CPlayer +0x10FA`) |
| **Save and load** | The computer player's block is written and read (`004F8710` / `004F86B0`, at `004B91DF` / `004B96B2`) when `computerPlayerOn` is set. A save made with a computer player on the local slot comes back with the original AI on that slot | Verified statically (call trace) |
| **Keeper hand** | `CPlayer::takeThingInHand` (`004BC500`) and `dropThingFromHand` (`004BC710`) use Win32 `__thiscall`. Flame uses them to move creatures; the original `004FA8D0` calls them at `004FAA94` and `004FAAFE`, after finding the Library through `004C6460` and checking the hand through `004BCAE0`. `004BC732` reads the top of the hand and `004BC73A` decrements the count before the remaining placement branches complete, so **the return code alone does not establish that it is safe to continue** | Verified statically. Recovery and the hand state after a rejection: **Open** (need dedicated testing) |
| **Standard training `00485310`** (`TrainState_cpp_485310`) | Reads the level cap `006F28FC` at `00485338`, compares it with the creature's level and leaves training at the cap. `0051D193` loads the cap value. `0048534C` reads the signed word at `006F291D`, negates it and compares it with the player's money at `00485358`. `0048536D` → `004539B0` checks room type 7 and its owning player; `004853A0` → `004F2FF0` looks for a work object or position. The Combat Pit has its own states and a tick at `004D7A60` | Verified statically. The amount and interval of the training charge: **Open** |
| **Construction queue requests** | `00512882` → `004C6EF0` places request `0x2F` in the construction queue | Verified statically |
| **Sale actions** | The `0x30` and `0x31` sale actions are observed separately (in AAO's observation of human commands) | Observed at runtime; their handlers: **Open** |
| **Portal ticks** | Two paths in `004DBBE0` `tickEntranceOrHeroPortal` call `004DBF90` (`Entrance_cpp_4DBF90`), which calls native pool and creation functions: the native creature generation path | Verified statically. Reinforcement provenance and the exact portal recruitment formula: **Open** |
| **Gold search entry** | Both calls `00501167` and `005011DC` → `004FD590` follow a money check and a zero check of a 16-bit count at offset `0x467C` from the task stack (`numberInTaskList[2]` in Flame's map). `004FD590` reads the selected deposit, copies its coordinates into the AI state, calls the deposit scan `00501C10` and advances the phase flags; another path after `00501C10` checks the availability of keeper spell 13 (Create Gold) and casts it near the Heart. Returning from it does not establish that the gold is tagged or reachable | Verified statically (see [economy and routes](economy-and-routes.md) for the reconstruction) |
| **Match result** | `00509850` returns the dword at `this + 0x723B` (`this` the world). No match-result meaning of that field is confirmed | **Open** |

**Mapped structure sizes.** The structures in Flame's map are packed for the x86 ABI. In Flame's map `GameAction` is 18
bytes, `GameActionHandler` 16 bytes, `MyComputerPlayer` 1,273 bytes and `MyTask` 36 bytes. Two machine-code facts
agree: the player initialiser allocates `0x4F9` (1,273) bytes for the computer player, and the task list functions copy
`0x24` (36) bytes per task. Code that uses these structures should verify the sizes and offsets of the fields it uses at
build time, and the exact operation signatures in the executable.

## Conventions that held

These rules held for every AI function AAO reconstructed, and are the practical lessons for anyone calling the same
engine code from new C++:

- **Argument width.** The original often pushes a whole register for a byte or word parameter, with whatever the upper
  bits hold. Decide what to pass only after reading in the callee which bits it uses. Two outcomes have occurred: the
  upper bits are provably zero (`004C5B40`), or the callee reads only the low part (world slots `0x22C` and `0x280`,
  `00507E90`, the spell functions). The widest case is in the battle step `00503060`: a byte argument pushed as a dword
  whose upper three bytes the caller never wrote (`00503606`); every callee reads only the low byte, so it is the second
  outcome. A third outcome, garbage that the callee does read, has not occurred.
- **Engine code without a usable Flame declaration** is called at `address + imageDelta` through a pointer with the
  signature of the machine code. AAO's static tests pin the list of such addresses: `00452970`, `00634E80`, `006341B0`,
  the room slot search `004E8210`, the job slot `004944D0`, the nearest room `004C6010`, and the originals of
  `004FADF0`, `004FBD80` and `004FBDB0`.
- **A callee reached through a table** (the job tests of `006ED490`) is reached by AAO's C++ through the same table,
  read in place. A pointer to a function AAO has reconstructed goes to AAO's dispatcher; any other pointer is called
  through the pointer. The table is never patched, so callers outside the AI keep the original.
- **A virtual slot of a thing that Flame does not declare** (an object's slot `0x74`) is called through the thing's own
  virtual table at the slot's offset, as the original does, never at the address of one implementation.
- **A reconstructed caller calls its reconstructed callees through their dispatchers**; an original caller always calls
  the original callee. So a reconstructed callee acts only while its caller is the reconstructed one.
- **Getter order matters to the test, not to the game.** AAO's test compares engine calls in order, so two getters
  called in the other order are a difference even when the values agree. Example kept by every reconstruction: the
  Heart getter `004C5F50` is called twice by room planning, the gold route start, the attack planner and the wounded
  retreat; x is taken from the second answer and y from the first.
- **Signedness.** Distances are compared signed; map coordinates against width and height unsigned; the first of equal
  candidates wins. Each such comparison needs a test case at the boundary.

## Open questions carried forward

| Question | Why it matters | Where it would be answered |
|---|---|---|
| Does the untag action `0x29` free the task at once in every case, and does the gold untag `004FA7C0` therefore remove more than one task per call in the game? | AAO's analysis of the economy found that the untag frees the task at once, so the original walk that looks up the next task by the freed task's index stops. Whether that happens for the message-driven untag of `004FA7C0` in a running game is not shown. AAO's reconstruction makes the same calls in the same order either way | The listing of the action handler's case `0x29`; AAO's stall-release diagnostics record the dig task counts before and after |
| What do the room getters `004BAB20` and `004C61C0` return in edge cases? | Their stubs answer from the generated rooms, not from the engine's rule | Their listings; a contract phase each |
| Which slabs do the room slot predicates `00454110` and `00454230` accept (in full), and what is the byte `004E8210` writes? | The room slot stub accepts slabs by a hash. A faithful reconstruction makes the same calls either way; a replacement of an AI function would need the rule | Their listings |
| What else does the engine's state change do in a pick-up, a drop and the level grant (`004BC500`, `004BC710`, `004BFBD0`, `0048B120`)? | The stubs keep only the effects the AI's own code reads back | Their listings (not needed for a faithful reconstruction) |
| Does the navigation query `00452970` use the high word of its tag argument? | The original pushes a non-zero high word in some cases (see the table); AAO keeps the value as pushed | The query's listing |
| Do any engine functions besides the computer player's job moves read the job table `006ED490`? | AAO never patches the table, so any other user keeps the original job tests whatever AAO's configuration says; whether such a user exists is not shown | A search of the executable for references to `006ED490`..`006ED539` |
| Where is the profile's probability of moving a creature for research read? | None of the four job functions reads it; Flame's tick reads it (`getProbabilityOfMovingCreatureForResearch`) before the research review. A control of it would be a control of the tick, not of a reconstructed function | The tick's listing `00500C20` around the research review |
| Out-of-range reads of `006A3088` in AAO's test | Room planning indexes the 24-entry table `006A3088` with the whole build token; behind the table lie pointers whose bytes depend on where AAO's test loads the image. The count of recorded call words of the three room planning phases therefore varies by a few words between runs of one seed; results, differences and coverage do not. In the game the image is at `00400000`, so the bytes are fixed | Loading the image at a fixed address in AAO's test |

## Sources

- Flame's address map (names and declarations, DiaLight):
  <https://github.com/DiaLight/Flame/blob/f6e2a3d385bf2e6e95dc70cab88aa387bb7659d9/mapping/DKII_EXE_v170.sgmap>
- Flame's tick (upstream version):
  <https://github.com/DiaLight/Flame/blob/f6e2a3d385bf2e6e95dc70cab88aa387bb7659d9/src/dk2/MyComputerPlayer.cpp>
  and its replacement list
  <https://github.com/DiaLight/Flame/blob/f6e2a3d385bf2e6e95dc70cab88aa387bb7659d9/src/replace_globals.txt>
- AAO's accessor layer: [`src/native_ai_model.h`](../../src/native_ai_model.h)
- AAO's reconstructions: [`src/native_ai_reconstruction.cpp`](../../src/native_ai_reconstruction.cpp),
  [`src/native_ai_reconstruction.h`](../../src/native_ai_reconstruction.h)
- AAO's equivalence test, its model and contract phases:
  [`tests/native_ai_equivalence.cpp`](../../tests/native_ai_equivalence.cpp),
  [`tests/native_ai_equivalence_model.inc`](../../tests/native_ai_equivalence_model.inc)
- How AAO verifies: [verification-method.md](verification-method.md)

---

Part of the [Dungeon Keeper II — Native Engine Reference](README.md) by GeroyAnekdotov, Advanced AI Overhaul. Text
licensed under [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/); see [Licence](README.md#licence) for what it covers.

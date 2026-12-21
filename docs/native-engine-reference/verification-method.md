# Verification method

How AAO reads, reconstructs and verifies the native code described in this reference, what each status label means,
and what the verification does not show. The test itself is public: [`tests/native_ai_equivalence.cpp`](../../tests/native_ai_equivalence.cpp),
its generated block table [`tests/native_ai_equivalence_data.inc`](../../tests/native_ai_equivalence_data.inc) and its
creature, hand and room model [`tests/native_ai_equivalence_model.inc`](../../tests/native_ai_equivalence_model.inc).

- [Reading the machine code](#reading-the-machine-code)
- [Reconstruction rules](#reconstruction-rules)
- [The equivalence test](#the-equivalence-test)
- [Contract phases: verifying engine functions](#contract-phases-verifying-engine-functions)
- [How strong the test is: mutations](#how-strong-the-test-is-mutations)
- [Blocks not executed](#blocks-not-executed)
- [AAO's policy branches](#aaos-policy-branches)
- [Runtime evidence](#runtime-evidence)
- [What the verification does not show](#what-the-verification-does-not-show)
- [Status labels](#status-labels)

## Reading the machine code

- **Function extents and names** come from Flame's address map
  ([`mapping/DKII_EXE_v170.sgmap`](https://github.com/DiaLight/Flame/blob/f6e2a3d385bf2e6e95dc70cab88aa387bb7659d9/mapping/DKII_EXE_v170.sgmap),
  DiaLight). AAO's scripts disassemble each function linearly over that extent with Capstone; an indirect jump without a
  declared table stops the generation, so no part of a function is silently skipped. Switch tables are read from the
  image and checked against Flame's reference map.
- **Headless Ghidra** gave the first readings (control flow, cross-references, pseudocode as a reading aid). A statement
  in this reference rests on the listing, never on decompiler output alone.
- **Calling contracts.** A script reads every engine function the keeper AI calls: the stack bytes its returns remove
  and whether it reads `ecx` or `edx` before writing them, and compares that with Flame's declaration. Of the 62 engine
  callees it found when it was introduced, 60 are consistent, one contradicts its declaration (`00452970`, the navigation query: a `thiscall` of the
  map object with seven stack arguments, declared as a free function) and one is unclear (a variadic logger). See
  [engine interfaces](engine-interfaces.md). "Consistent" covers the convention and argument size only, not the
  meaning of the arguments.
- **Argument width.** Where the original pushes a register whose upper bytes are left over from earlier code (for
  example a tag in the low word of a register that held a coordinate), the reference says which width the callee reads,
  and whether that was proved from the callee's own listing or only seen at the call site.

## Reconstruction rules

A reconstruction is C++ written from the machine code, instruction by instruction, that behaves identically:

1. It preserves the original algorithm, **known defects included**. A defect is documented in the function's entry; a
   correction is a separate, switchable setting.
2. It makes the same engine calls, in the same order, with the same arguments (at the width the original passes), and
   the same random draws with the same ranges (`005558D0`, `randomInt`, receives the source file name `006A3348` as the
   original passes it).
3. It reads the same data in place (tables of the image are read at their image address, not copied).
4. It adds no decision, diagnostic or configuration read of its own on the native path.
5. It runs **in place of** the original, never beside it, and the original stays selectable per function
   (`[reconstruction]` in a profile). Every keeper other than the AAO keeper runs the original machine code.

A function is accepted as reconstructed only when the equivalence test shows no difference, every original block is
executed (or the unexecuted block is proved unreachable, [below](#blocks-not-executed)) and the mutation check passes.

## The equivalence test

`aao_recon_test` is built with every test build of the game module. It:

1. loads the pinned `DKII-DX.exe` into the test process after checking its SHA-256, and applies Flame's relocation map
   to it;
2. overwrites all code of the image with breakpoints, except the functions under test and a few leaf helpers they need
   (for example the integer square root `0065FAE0`), so original code that leaves the tested functions is caught;
3. redirects the engine callees and world virtual slots to recording stubs that **both** sides call: each call is
   recorded with its arguments and a digest of the state it sees. The random generator stub is a model first checked
   against the original `005558D0`;
4. builds a synthetic keeper, players, task stack, rooms, room and terrain data, creatures, the keeper's hand and a map
   from a seed;
5. for each case: snapshot the state, run the original, record; restore the snapshot, run the reconstruction; compare the
   return value, the ordered call trace and every byte of the state, including the image's data;
6. counts the basic blocks of the original that executed (one-shot breakpoints), and fails when an expected block never
   ran;
7. links the **same object file** of the reconstruction that the game module links.

The generators deliberately produce boundary values: the upper half of every byte the original sign- or zero-extends
(`0x7F`, `0x80`, `0xFF`; words `0x7FFF`, `0x8000`, `0xFFFF`), negative health, game ticks around anti-thrash limits and
at `0x7FFFFFFF`/`0x80000000`, maps whose size changes between calls, allocation failures.

Result of AAO 0.9.3 (seed 20261210): **2,093,000 cases in 111 phases, 0 differences, 0 bytes of the image's data
changed**. Per-function block coverage is given in the [function index](README.md#function-index).

## Contract phases: verifying engine functions

A stub of an engine function is the author's model of it, and both sides of the test call the same stub, so a stub
alone proves nothing about the engine. For the leaf engine functions the keeper AI depends on, the test therefore runs
the engine's **original machine code** against AAO's model of it, under the same rules as a reconstruction: no
difference, every block executed. Such a function is labelled **contract-verified** in this reference. The models are
written on one accessor layer ([`src/native_ai_model.h`](../../src/native_ai_model.h)), so a wrong offset or
signedness in an accessor shows as a difference.

Two of the game's own static initialisers (`004F8180`, the job table; `0047BBE0`, the creature state table) run inside
the test, so those tables are the original ones, not copies.

Contract-verified in AAO 0.9.3 (blocks executed): the hand (`004BCAE0` 7/7, `004BCAB0` 3/3), creature states (`0048F350`
6/6, `00478050` 3/3, `00485210` 3/3, `00478A20` 14/14), portal capacity (`004DC760` 13/13, `004DCCE0` 7/7), hostility
(`004BF390` 3/3) and alliance (`004BF3D0` 3/3), keeper spell state (`004BAFA0` 12/12), Heart position (`004C5F50`), game
tick (`00517490`), world slots `0x114` (`00508F10`) and `0x1D4` (`00508FE0`), object slot `0x74` (`004B7250`), a
health test (`004B5C30`), the pick-up test (`0048E6A0` 27/27), the job slot (`004944D0` 5/5), room searches
(`004C6460` 14/15, `004C6010` 10/10, `004C63D0` 10/10), spell data (`0050DD60` 10/10) and the spell wait (`004BE390`
13/14). Engine functions that reach engine code the test cannot run (picking up, dropping, the room slot search, the
level grant) keep stubs written from their listings; the [engine interfaces](engine-interfaces.md) chapter says, per
function, what is verified and what is only modelled.

## How strong the test is: mutations

Block coverage says that a block ran, not that its boundary values were tested. Two checks measure whether a wrong
translation could pass:

- **Hand-written mutations.** Single deliberate changes to the reconstruction (a flipped comparison, a wrong constant, a
  missing write, a swapped argument, a skipped call, a policy rule broken). Each must make the test fail. The complete
  suite of AAO's 0.9.0 release: 1,370 of 1,370 detected; every later change adds and runs its own.
- **Mechanical survey.** A script makes one small change at a time at every position of the source (a comparison
  boundary, a logical, arithmetic or bit operator, a constant ± 1, a removed negation, a removed statement), builds it
  and runs the test; a survivor is run again with 20,000 cases and a second seed. Its first full survey (the first
  eighteen reconstructed functions): 1,611 mutants, 1,606 valid, 1,514 noticed; the 92 that were not are recorded with
  their reasons (a dead store also present in the original, a value the code itself excludes, bits cut off by every
  caller). Two real blind spots it found were closed by new test cases.

Known weakness of the method: an error in the **signedness of a narrow value** (`movsx` read as `movzx`) is noticed only
when the generator produces the upper half of that value. The generators of the creature, defence and offence functions
do so by rule; the earliest functions' generators were not all rewritten, so that class of error is the one this
framework is weakest against there.

## Blocks not executed

Seven basic blocks are never executed by the test, each proved unreachable from its listing:

| Block | Function | Why it cannot run |
|---|---|---|
| `004FB075`, `004FB10A`, `004FB838`, `004FB8CC` | `004FAEF0` attack planner | Four null tests that cannot fail, so the blocks they guard are unreachable (see the planner's entry) |
| `005021B2` | `00501C10` gold deposit scan | The exit of the insertion loop below slot 0: the loop head already leaves at slot 0, so the decremented slot is never negative |
| `004C64F2` | `004C6460` room of a type (engine) | The room drawn is always found |
| `004BE3CE` | `004BE390` spell wait (engine) | The read for a spell the player's table does not hold; the callers ask only for spells whose state they read from that table |

The test lists them as expected; any other block that does not run fails it.

## AAO's policy branches

A verified reconstruction may receive a policy branch that changes its decision when a profile asks for it. Under the
native setting the function stays equivalent to the machine code (the equivalence test runs it so); the changed
behaviour is tested separately by **policy properties**: rules checked on their own generated scenes, for example "a
creature the hand cannot take costs no action". AAO 0.9.3: 110 policy properties, 0 violations. Entries in this
reference mention a function's branches in one short paragraph; they are AAO's features, not the native engine.

## Runtime evidence

- **AAO's match logs** record the decisions of every keeper, the implementation that ran for each reconstructed
  function and periodic state summaries. "Observed at runtime" in this reference means a finding seen in such logs.
- **A match without player input is reproducible** for a given random state: two runs of the same code agree record for
  record. AAO compares a run with the reconstruction and a run with the original (`"native"`) this way.
- **The native packet recorder** (`-PSAVE` / `-PLOAD`, with a per-turn checksum of the game state that includes the
  keeper's checksum `005039F0`) was evaluated statically and not adopted: it needs `-LEVEL`, a different start path from
  Skirmish, and its stability under Flame is unknown.
- No original function and its reconstruction run side by side in a live game: both change the world and draw random
  numbers.

## What the verification does not show

- **Synthetic states.** The inputs are generated, not recorded from matches. A combination of real values outside the
  generator's ranges (for example a map larger than the test's maps, a room side larger than it generates) is not
  covered for that path.
- **Engine callees that keep stubs** are the author's model of the engine. The test proves both sides call them alike
  and react alike to the same answers, not what the engine would answer in an edge case.
- **Structure layout.** Both sides run on the same bytes, so a wrong field offset is a difference only if the synthetic
  state gives the field a distinguishing value.
- **Gameplay quality.** Equivalence says the reconstruction is the original. Whether the original's decision is good is
  a separate question, answered by play.
- **Native functions not reconstructed** rest on reading only; their entries say so.

## Status labels

| Label | Exact meaning in this reference |
|---|---|
| **Reconstructed and equivalence-verified** | AAO's C++ translation; the equivalence test above shows no difference, every block executed or proved unreachable, mutation check passed |
| **Flame reconstruction, verified by AAO** | C++ written by DiaLight in Flame and checked by AAO: the attack response `004FE0B0`, where AAO's equivalence-verified reconstruction found one discrepancy in Flame's version (its entry gives it) |
| **Flame reconstruction (not equivalence-tested by AAO)** | C++ written by DiaLight in Flame that AAO uses as it is, without a comparison with the machine code: the keeper tick `00500C20`. AAO changes it only by calls, one gate and counters |
| **Contract-verified engine function** | The engine function's original machine code was run against AAO's model of it, no difference, every block executed |
| **Native, read by AAO** | Not reconstructed; AAO read its machine code. Statements about it are static readings |
| **Verified statically** | Read by AAO in the machine code (with its address) or in the game's data files |
| **Observed at runtime** | Seen in AAO's match logs or test runs |
| **Inference** | AAO's reasoned conclusion from the above, not directly verified |
| **Open** | Unknown or unresolved |
| **Third-party reading** | Another project's reading, not re-verified by AAO: given as a link, never stated as content |

---

Part of the [Dungeon Keeper II — Native Engine Reference](README.md) by GeroyAnekdotov, Advanced AI Overhaul. Text
licensed under [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/); see [Licence](README.md#licence) for what it covers.

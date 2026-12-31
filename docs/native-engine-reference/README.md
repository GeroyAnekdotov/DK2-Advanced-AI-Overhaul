# Dungeon Keeper II — Native Engine Reference

A technical knowledge base created during the development of **Advanced AI Overhaul (AAO)**, documenting reconstructed
and verified Dungeon Keeper II native functions and engine mechanics. It is intended to support both AAO development
and the wider Dungeon Keeper II modding community.

This reference is a product of the AAO development project. Everything in it was found, reconstructed or checked while
AAO was being built: the computer keeper of AAO is the game's own computer player, rebuilt function by function in C++
from the original machine code and verified against it. The reference collects what that work established about the
game, independently of AAO's own features, so that other mod developers can use it.

- **State of the reference:** AAO 0.9.3. It is part of AAO's public documentation and is updated with every release
  (see [Maintenance](#maintenance)).
- **Scope:** the computer keeper AI of the original game (the whole `ComputerPlayer.cpp` unit of the executable), the
  engine services that AI uses, and the engine mechanics AAO had to understand: map, liquids, rooms, economy,
  creatures, combat, spells, players, heroes and cheats.
- **Not in scope:** AAO's own improvements, except where a short note says which AAO setting changes a native
  decision. AAO's features are described in the repository's [README](../../README.md) and [BUILDING](../../BUILDING.md).

## Contents

| Chapter | What it covers |
|---|---|
| [Verification method](verification-method.md) | How AAO reads, reconstructs and verifies native code; what each status label means and what it does not prove |
| [The computer keeper: architecture, tick and lifecycle](keeper-ai-architecture.md) | The `ComputerPlayer.cpp` unit, the keeper tick `00500C20`, task phases, the action budget, messages, presets and per-map preset exceptions, lifecycle, save and checksum |
| [Room construction](construction.md) | Room selection, planning, site selection and search, plot digging, tile building, room expansion |
| [Gold economy and dig routes](economy-and-routes.md) | Gold search, the deposit scan, gold routes, the seam dig, the route dig with bridges, the line walker |
| [Creature management](creatures.md) | Army readiness and the level grant, training, jobs, research, angry creatures, prisoners, specials, the retreat of the wounded |
| [Defence and combat](defence.md) | Threat readers, local strength, the battle step and its spells, the attack response, Sight of Evil |
| [Attacks](offence.md) | The attack planner and its helpers, the attack front, attack management and the Call to Arms removal |
| [Traps and doors placement](traps-and-doors.md) | The native traps and doors step (not reconstructed) |
| [Engine interfaces](engine-interfaces.md) | The engine functions, virtual slots and data tables the keeper AI uses, with their verified calling contracts |
| [Engine mechanics: map, rooms, economy and creatures](engine-mechanics-world.md) | Terrain and liquids, map knowledge, rooms and their limits, gold, creatures, elite attraction, per-map presets |
| [Engine mechanics: combat, spells, players, matches, heroes and cheats](engine-mechanics-play.md) | Fight flag and sparring, Call to Arms, spells, doors and traps, players and alliances, the random state, keeper statistics (Heart health, territory, colour) and drawing over the frame, Hero Gates, the original cheat codes |

## The target executable

Every address in this reference is a virtual address in one executable:

| | |
|---|---|
| Game | Dungeon Keeper II 1.7, English GOG edition |
| File | `DKII-DX.exe`, PE32 x86, image base `0x00400000` |
| SHA-256 | `a5957e8c52b6dee80ddf6cc1d3ea5079aaaad4d11b40e0f067d34ff4157ce9bb` |
| Flame revision used for names and integration | [`f6e2a3d`](https://github.com/DiaLight/Flame/tree/f6e2a3d385bf2e6e95dc70cab88aa387bb7659d9) |

Addresses do not carry over to other editions or to `DKII.EXE` without a check. The keeper AI is one contiguous block
of this executable, `004F8150`–`00504D5F`: 61 functions, 51,344 bytes of machine code.

## How to read an entry

### Status labels

Each function and each finding carries one status. The labels are defined precisely in the
[verification method](verification-method.md#status-labels); in short:

| Label | Meaning |
|---|---|
| **Reconstructed and equivalence-verified** | AAO's C++ translation of the function. AAO's equivalence test runs it and the original machine code on generated game states and finds no difference in return value, memory writes, engine calls and random draws; the original's basic blocks are executed (coverage is given); a mutation check of the test passed |
| **Flame reconstruction, verified by AAO** | C++ written by DiaLight in Flame, compared by AAO with the machine code (the attack response `004FE0B0`) |
| **Flame reconstruction (not equivalence-tested by AAO)** | C++ written by DiaLight in Flame that AAO uses without such a comparison (the keeper tick `00500C20`) |
| **Contract-verified engine function** | An engine function whose original machine code AAO's test ran against AAO's model of it, with no difference |
| **Native, read by AAO** | Not reconstructed; AAO read its machine code |
| **Verified statically** | Read by AAO in the machine code or the game's data files |
| **Observed at runtime** | Seen in AAO's game logs or test runs |
| **Inference** | AAO's reasoned conclusion, not directly verified |
| **Open** | Unknown or unresolved |
| **Third-party reading** | Described by another project and not re-verified by AAO: given as a link only |

"Equivalence-verified" is a statement about a function's behaviour against its own machine code on the states the
test generates. It is not a statement that the game behaves well, and not a proof for values the generator never
produces. The [verification method](verification-method.md#what-the-verification-does-not-show) lists the limits.

### Provenance

Each entry says where its knowledge comes from:

- **AAO research**: found by AAO in the machine code, the game's data or AAO's match logs.
- **Flame (DiaLight)**: the names (`fun_4FAB10`, `CPlayer::takeThingInHand`, ...) and declarations come from Flame's
  address map [`mapping/DKII_EXE_v170.sgmap`](https://github.com/DiaLight/Flame/blob/f6e2a3d385bf2e6e95dc70cab88aa387bb7659d9/mapping/DKII_EXE_v170.sgmap)
  unless an entry says otherwise. Flame's own C++ reconstructions (the keeper tick, the attack response) are credited
  where they are described.
- **Netherhold**: an independent reading of the same executable. Entries give the matching Netherhold record as a
  cross-reference, and say where Netherhold also records a defect. AAO's statements rest on AAO's own verification.
- Other projects are credited in the specific entries their findings concern, with what they observed kept apart from
  what AAO verified.

### Conventions

- Addresses are eight hexadecimal digits (`004FAB10`); an address inside a function names the instruction AAO cites.
- Offsets into a structure are written `+0x4B6`. "The keeper" is the computer player object (`MyComputerPlayer` in
  Flame); `CPlayer` is the player it belongs to.
- Tiles are written (x,y). A position is a 20.12 fixed-point value: tile × 4096 + 2048 is the centre of a tile.
- A game turn is a tick of the world; the keeper's tick runs once per game turn.
- Room types, creature types, state ids and action ids are the numbers the executable uses; where the reference gives a
  name, the name comes from the game's data or from Flame's map.
- **AAO C++** names AAO's reconstruction in [`src/native_ai_reconstruction.cpp`](../../src/native_ai_reconstruction.cpp)
  (declarations and the per-function notes in [`src/native_ai_reconstruction.h`](../../src/native_ai_reconstruction.h)).
  Each reconstruction is selected per function by the `[reconstruction]` section of a profile in
  [`config`](../../config/AAO_Behavior.native-equivalent.toml); the original stays selectable.
- **Known defects** of the original are kept by every reconstruction, because a reconstruction must behave exactly as the
  machine code does. Where AAO offers a correction, it is a separate setting, off in the native configuration.

## Function index

All 61 functions of the keeper AI block. "Reconstructed" means reconstructed and equivalence-verified, with the share of
the original's basic blocks the test executes (AAO 0.9.3 run: 2,093,000 cases, 0 differences); the blocks not executed
are explained in the [verification method](verification-method.md#blocks-not-executed).

| Address | Flame name | Bytes | Purpose | Status | Chapter |
|---|---|---|---|---|---|
| `004F8150` | `sub_4F8150` | 41 | Text lookup | Native | [Architecture](keeper-ai-architecture.md) |
| `004F8180` | `sub_4F8180` | 338 | Static initialiser of the job table `006ED490` | Native | [Architecture](keeper-ai-architecture.md) |
| `004F82E0` | `constructor` | 72 | Constructor | Native | [Architecture](keeper-ai-architecture.md) |
| `004F8330` | `init` | 28 | Attach to the world and the player | Native | [Architecture](keeper-ai-architecture.md) |
| `004F8350` | `close` | 15 | Detach | Native | [Architecture](keeper-ai-architecture.md) |
| `004F8360` | none (AAO's label `stateReset_4F8360`) | 643 | Reset of the keeper's task and planning state | Native | [Architecture](keeper-ai-architecture.md) |
| `004F85F0` | `sub_4F85F0` | 178 | Keeper initialisation | Native | [Architecture](keeper-ai-architecture.md) |
| `004F86B0` | `sub_4F86B0` | 84 | Load the keeper block from a save | Native | [Architecture](keeper-ai-architecture.md) |
| `004F8710` | `fun_4F8710` | 55 | Save the keeper block | Native | [Architecture](keeper-ai-architecture.md) |
| `004F8750` | `init_4F8750` | 1,287 | Unpack a level's player record into the keeper's parameters | Native | [Architecture](keeper-ai-architecture.md) |
| `004F8C60` | `setAiLevel` | 1,871 | Fill the keeper's parameters from a personality preset | Native | [Architecture](keeper-ai-architecture.md) |
| `004F93B0` | `fun_4F93B0` | 364 | Room selection | Reconstructed, 42/42 | [Construction](construction.md) |
| `004F9520` | `fun_4F9520` | 488 | Disposal of an angry creature | Reconstructed, 13/13 | [Creatures](creatures.md) |
| `004F9710` | `handle_0x12_4F9710` | 1,123 | Make-happy remedy for an angry creature | Native | [Creatures](creatures.md) |
| `004F9B90` | `calcThreatLevel` | 1,126 | Threat reader for a position message | Reconstructed, 49/49 | [Defence](defence.md) |
| `004FA000` | `fun_4FA000` | 1,010 | Threat reader for an attacked room | Reconstructed, 43/43 | [Defence](defence.md) |
| `004FA400` | `handlePlayerMessages_4FA400` | 833 | Message handler | Reconstructed, 77/77 | [Architecture](keeper-ai-architecture.md) |
| `004FA7C0` | `fun_4FA7C0` | 264 | Untag the keeper's gold digs | Reconstructed, 8/8 | [Architecture](keeper-ai-architecture.md) |
| `004FA8D0` | `fun_4FA8D0` | 571 | Make room for a researcher | Reconstructed, 29/29 | [Creatures](creatures.md) |
| `004FAB10` | `fun_4FAB10` | 300 | Army readiness test and level grant | Reconstructed, 22/22 | [Creatures](creatures.md) |
| `004FAC40` | `CPlayer_4FAC40` | 419 | Local strength of a player around a point | Reconstructed, 19/19 | [Defence](defence.md) |
| `004FADF0` | `sub_4FADF0` | 241 | Own room furthest from the Heart | Reconstructed, 7/7 | [Attacks](offence.md) |
| `004FAEF0` | `fun_4FAEF0` | 3,681 | Attack planner | Reconstructed, 145/149 | [Attacks](offence.md) |
| `004FBD80` | `sub_4FBD80` | 40 | Tile to fixed-point position | Reconstructed, 1/1 | [Attacks](offence.md) |
| `004FBDB0` | `sub_4FBDB0` | 73 | Threat of a creature type at a level | Reconstructed, 3/3 | [Attacks](offence.md) |
| `004FBE00` | `fun_4FBE00` | 1,441 | Room expansion | Reconstructed, 81/81 | [Construction](construction.md) |
| `004FC3B0` | `fun_4FC3B0` | 724 | Nearest owned tile on a ring (claim-route test) | Reconstructed, 39/39 | [Construction](construction.md) |
| `004FC690` | `fun_4FC690` | 2,004 | Room planning | Reconstructed, 73/73 | [Construction](construction.md) |
| `004FCE70` | `fun_4FCE70` | 437 | Room site selection (task phase 1) | Reconstructed, 29/29 | [Construction](construction.md) |
| `004FD030` | `fun_4FD030` | 627 | Plot dig (task phase 2) | Reconstructed, 22/22 | [Construction](construction.md) |
| `004FD2B0` | `fun_4FD2B0` | 732 | Tile build (task phase 3) | Reconstructed, 28/28 | [Construction](construction.md) |
| `004FD590` | `fun_4FD590` | 202 | Gold search | Reconstructed, 5/5 | [Economy](economy-and-routes.md) |
| `004FD660` | `fun_4FD660` | 237 | Gold route start (task phase 5) | Reconstructed, 9/9 | [Economy](economy-and-routes.md) |
| `004FD750` | `fun_4FD750` | 1,076 | Gold seam dig (task phase 6) | Reconstructed, 42/42 | [Economy](economy-and-routes.md) |
| `004FDB90` | `fun_4FDB90` | 182 | Enemy land around the route cursor | Reconstructed, 8/8 | [Economy](economy-and-routes.md) |
| `004FDC50` | `fun_4FDC50` | 1,116 | Route dig with bridges (task phase 7) | Reconstructed, 50/50 | [Economy](economy-and-routes.md) |
| `004FE0B0` | `tickRespondToAttack` | 2,309 | Attack response | Flame reconstruction, verified by AAO; AAO reconstruction 99/99 | [Defence](defence.md) |
| `004FE9C0` | `fun_4FE9C0` | 796 | Attack front | Reconstructed, 35/35 | [Attacks](offence.md) |
| `004FECE0` | `fun_4FECE0` | 722 | Attack management | Reconstructed, 33/33 | [Attacks](offence.md) |
| `004FEFC0` | `fun_4FEFC0` | 659 | Call to Arms removal test | Reconstructed, 28/28 | [Attacks](offence.md) |
| `004FF260` | `fun_4FF260` | 853 | Retreat of the wounded | Reconstructed, 37/37 | [Creatures](creatures.md) |
| `004FF5C0` | `fun_4FF5C0_drop1_1` | 1,158 | Training moves | Reconstructed, 53/53 | [Creatures](creatures.md) |
| `004FFA50` | `sub_4FFA50` | 493 | Corridor site test for traps and doors | Native | [Traps and doors](traps-and-doors.md) |
| `004FFC40` | `sub_4FFC40` | 314 | Spacing test of traps and doors | Native | [Traps and doors](traps-and-doors.md) |
| `004FFD80` | `ComputerPlayer_cpp_4FFD80` | 788 | Lay one door or trap blueprint | Native | [Traps and doors](traps-and-doors.md) |
| `005000A0` | `def_5000A0` | 759 | Traps and doors step | Native | [Traps and doors](traps-and-doors.md) |
| `005003A0` | `fun_5003A0` | 369 | Sight of Evil step | Native | [Defence](defence.md) |
| `00500520` | `fun_500520` | 277 | Activation of specials | Reconstructed, 12/12 | [Creatures](creatures.md) |
| `005006D0` | `fun_5006D0` | 1,346 | Prisoner step | Reconstructed, 60/60 | [Creatures](creatures.md) |
| `00500C20` | `tick` | 1,625 | The keeper tick | Flame reconstruction (not equivalence-tested by AAO) | [Architecture](keeper-ai-architecture.md) |
| `005012A0` | `fun_5012A0` | 2,402 | Room site search | Reconstructed, 125/125 | [Construction](construction.md) |
| `00501C10` | `fun_501C10` | 1,562 | Gold deposit scan | Reconstructed, 63/64 | [Economy](economy-and-routes.md) |
| `00502230` | `fun_502230` | 1,429 | Line and wall walker of the route dig | Native | [Economy](economy-and-routes.md) |
| `005027D0` | `fun_5027D0` | 1,713 | Wall-following side chooser | Native | [Economy](economy-and-routes.md) |
| `00502E90` | `sub_502E90` | 90 | Research job test | Reconstructed, 7/7 | [Creatures](creatures.md) |
| `00502EF0` | `sub_502EF0` | 11 | Training job test | Reconstructed, 1/1 | [Creatures](creatures.md) |
| `00502F00` | `fun_502F00` | 338 | Slap step | Native | [Creatures](creatures.md) |
| `00503060` | `def_503060` | 1,578 | Battle step | Reconstructed, 64/64 | [Defence](defence.md) |
| `00503690` | `fun_503690` | 864 | Job moves | Reconstructed, 45/45 | [Creatures](creatures.md) |
| `005039F0` | `calcChecksum` | 1,375 | Checksum of the keeper block | Native | [Architecture](keeper-ai-architecture.md) |
| `00503F50` | `dump` | 3,591 | Debug dump | Native | [Architecture](keeper-ai-architecture.md) |

Reconstructed by AAO: 38 functions, the attack response included; with Flame's tick `00500C20`, 39 functions of the
block exist as C++. Native: 22 functions, 16,904 bytes. A
native function is not out of reach: its caller is C++ in every case, so it can be gated or its result corrected
afterwards.

## Credits and acknowledgements

This reference stands on the work of others. Thank you to:

- **DiaLight, author of [Flame](https://github.com/DiaLight/Flame).** Flame is the platform AAO runs on. Its address
  map gives the names, types and declarations used throughout this reference, its relocation map lets AAO's test load
  the original executable, and its C++ reconstructions of the keeper tick `00500C20` and the attack response
  `004FE0B0` are where AAO's reconstruction of the keeper began. AAO publishes its Flame changes with DiaLight's permission.
- **[Netherhold](https://github.com/franjom/netherhold)**, an independent Dungeon Keeper II project whose research
  documents the computer player of the same executable function by function
  ([overview](https://github.com/franjom/netherhold/blob/b4a1049bc43d05e2d89db489e4c0b0a8c1bc478f/docs/KEEPER_AI.md)).
  AAO used it as a second, independent reading when it began reconstructing the keeper AI, and cross-references its
  records in the entries here. Netherhold's research is its own (GPL-3.0-or-later): this reference states only what AAO
  verified, in AAO's words, and links to Netherhold for the rest.
- **[OpenKeeper](https://github.com/tonihele/OpenKeeper)**, whose readers of the game's KWD data files served AAO as a
  format reference where an entry says so. No code was taken.
- **Tools**: [Ghidra](https://github.com/NationalSecurityAgency/ghidra) (headless analysis) and
  [Capstone](https://github.com/capstone-engine/capstone) (disassembly in AAO's scripts and Flame's build).
- **Bullfrog Productions and Electronic Arts**, who made and published Dungeon Keeper II. This reference contains no
  code, data or assets of the game; it describes its behaviour.

Corrections and findings from other modders are welcome and will be credited in the entries they concern.

## What this reference does not contain

- No disassembly listings or decompiler output of the game. Addresses, instruction names and descriptions are given so
  that a reader can check a statement in their own copy of the game.
- No game data, no files of other projects, no text of other projects' research.
- No AAO development records: the reference states results, not the history of how they were found.

## Maintenance

- The reference is updated with every AAO release in which a native finding is added or corrected. A reconstruction
  that is added or changed updates its entry, its status and its coverage.
- A correction keeps the entry's earlier claim visible only where readers may have relied on it; otherwise the entry is
  simply corrected.
- Found an error, or a finding of your own that belongs here? Please open an issue in the
  [AAO repository](https://github.com/GeroyAnekdotov/DK2-Advanced-AI-Overhaul/issues/new/choose).

## Licence

Copyright © 2026 GeroyAnekdotov, Advanced AI Overhaul project.

The original text of the Dungeon Keeper II — Native Engine Reference, every file of `docs/native-engine-reference/`, is
licensed under the [Creative Commons Attribution 4.0 International licence (CC BY 4.0)](https://creativecommons.org/licenses/by/4.0/).
You may share and adapt it for any purpose, commercial included, provided you give appropriate credit, link to the
licence and indicate if changes were made. A suggested credit:

> "Dungeon Keeper II — Native Engine Reference" by GeroyAnekdotov, Advanced AI Overhaul
> (https://github.com/GeroyAnekdotov/DK2-Advanced-AI-Overhaul), licensed under
> [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/).

What the licence does not cover:

- **The rest of the project.** AAO's source code (including the C++ the entries link to), its binaries, its launcher,
  its configuration files and every other material of the repository keep their existing terms, stated in the
  [repository README](../../README.md#licence).
- **Third-party material.** Flame's names and C++ (DiaLight), Netherhold's research records, OpenKeeper and the tools
  named in [Credits](#credits-and-acknowledgements) remain their authors' and keep their own licences; the reference links to them and does
  not relicense them. Their attributions above stay as they are.
- **The game.** Dungeon Keeper II, its executable, data and names are the property of their rights holders. The
  reference describes the game's behaviour and contains none of its code, data or assets.

Created and maintained by GeroyAnekdotov as part of Advanced AI Overhaul.

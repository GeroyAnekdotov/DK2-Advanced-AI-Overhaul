# Traps and doors placement (native)

This chapter covers the original computer keeper's placement of traps and doors: the defensive placement step
`005000A0` and its three helpers. None of the four functions is reconstructed by AAO; they run as the original machine
code. The entries give only what AAO read or recorded about them: their purpose, callers, callees, data, the number
of random draws and their overall shape. Netherhold has published detailed readings of all four (linked in each
entry); AAO has not verified those detailed readings, and nothing of them is restated here.

The step is reached from the keeper tick `00500C20`, which calls it on a random share of its ticks. The step needs a
Workshop, decides with a draw against the profile's trap and door usage whether to place anything, looks for corridor
sites near the keeper's rooms with `004FFA50`, rejects sites too close to an existing trap or door with `004FFC40`, and
lays one door or trap blueprint on a site with `004FFD80`, which is the only caller in the computer player of the
engine's door and trap builders.

The chapter ends with a summary of the engine research on doors and traps as things, magic doors and ranged traps.

| Address | Function | Status |
|---|---|---|
| [`005000A0`](#005000a0--defensive-placement-step) | Defensive placement step | Native, read by AAO |
| [`004FFD80`](#004ffd80--lay-one-door-or-trap) | Lay one door or trap blueprint | Native, read by AAO |
| [`004FFA50`](#004ffa50--corridor-site-test) | Corridor site test | Native, read by AAO |
| [`004FFC40`](#004ffc40--spacing-test) | Spacing test against existing traps and doors | Native, read by AAO |

Offsets named `+0x...` without a class are offsets of the computer player structure (`MyComputerPlayer` in Flame's
map). Every random draw of these functions passes `006A3348`, the game's source file name string of the computer
player unit, as its file argument.

## What AAO established about the step

- **The decision.** The step needs a Workshop (`004C6460`, room type 10). It draws `randomInt(100)` and leaves unless
  the draw is below the profile byte `+0x4C0` (trap and door usage; Master Keeper 99): a `jae` to the exit.
  **Verified statically.**
- **The only decision reader.** `+0x4C0` has no other reader that decides anything: its other readers are the profile
  loaders (`004F8750`, `004F8C60`), the profile checksum `005039F0` and the dump `00503F50`. **Verified statically.**
- **The only builder caller.** The engine's door and trap builders `004C33B0` and `004C3860` are called by `004FFD80`
  (four call sites), which only `005000A0` calls, and otherwise only by the game's action handlers for the player's
  door and trap actions (`0x32`, `0x34`). The computer player's own action-handler calls (`0050E5C0`) carry other
  kinds. So a usage of 0 stops all automatic placement by the keeper, while the draw is still made and the random
  sequence is unchanged. **Verified statically.**
- **What the builders do.** Both can charge money, create a device and add a manufacture-build task through `005066E0`;
  a Workshop can also go on with existing work independently. **AAO's reading; not verified in detail or at runtime.**
- **Not seen in play.** AAO's match logs hold no placement made by this step with a sample of its chosen sites.

## Functions

### 005000A0 — Defensive placement step

| | |
|---|---|
| Flame name | `def_5000A0` (member of the computer player class) |
| Extent | `005000A0`–`00500396`, 759 bytes |
| Native signature | `char __thiscall def_5000A0(MyComputerPlayer *this, char actionsLeft)` — from Flame's map; AAO's machine check: not checked |
| AAO C++ | none (native) |
| Called by | `00500C20` tick |
| Calls | AI: `004FFA50` corridor site test, `004FFC40` spacing test, `004FFD80` lay one door or trap; engine: `004C6460` `CPlayer::findRoomOfType`, `005558D0` `randomInt` (two draw sites); data `006A3348`, `006EE540` |
| Profile fields read | `+0x4C0` trap and door usage |
| AAO configuration | `[profile] trap_and_door_usage` (AAO's AAO - Normal and AAO - Easy profiles ship 0; `"native"` restores 99); `[tick] defensive_review_chance_percent` (the tick's share of calls, 10 natively); `[functions] defensive_placement` (the tick's switch) |
| Status | Native, read by AAO |
| Provenance | Origin: AAO research. Names and declarations: Flame's address map (DiaLight). Cross-reference: Netherhold record [ComputerPlayer_TrapsAndDoorsStep](https://github.com/franjom/netherhold/blob/b4a1049bc43d05e2d89db489e4c0b0a8c1bc478f/docs/research/functions/005000A0.md) (its confidence: STRONGLY INFERRED) |

**Purpose.** The keeper's automatic placement of doors and traps.

**Shape (AAO's reading).**

1. Without a Workshop, nothing is placed.
2. A `randomInt(100)` below `+0x4C0` lets the step go on; otherwise it leaves.
3. It looks for sites around the edges of the bounding box of the keeper's rooms, at random along it, tests each
   candidate with `004FFA50` (a corridor site) and `004FFC40` (no trap or door of the keeper too close), and has
   `004FFD80` lay a door or a trap on an accepted site.

The order of the candidates, the number of sites per call and the use of the budget are not recorded by AAO; see
Netherhold's record (not verified by AAO).

**Known defects of the original.** None recorded by AAO.

**AAO policy branches.** None: the function runs as the original. The configuration only sets the profile byte it
reads, and the tick's gates.

**Open questions.** The detailed algorithm (Netherhold's reading is not verified by AAO).

### 004FFD80 — Lay one door or trap

| | |
|---|---|
| Flame name | `ComputerPlayer_cpp_4FFD80` |
| Extent | `004FFD80`–`00500093`, 788 bytes |
| Native signature | `char __thiscall ComputerPlayer_cpp_4FFD80(MyComputerPlayer *this, char, uint32_t, uint32_t)` — from Flame's map (Flame has no C++ declaration); AAO's machine check: not checked |
| AAO C++ | none (native) |
| Called by | `005000A0` only |
| Calls | AI: `004FFA50`; engine: `004BACD0` (`CPlayer::fun_4BACD0`) and `004BAE30` (`CPlayer::fun_4BAE30`), the availability of door and trap types; `004C33B0` (`CPlayer::sub_4C33B0`, door) and `004C3860` (`CPlayer::sub_4C3860`, trap), the blueprint builders; `005558D0` `randomInt` (five draw sites); world slots `0x138`, `0x13C`, `0x160` (trap data), `0x164`, `0x244` (door place test), `0x24C` (trap place test); data `006A3348`, `006BC354` (`g_deltaLocs` + 4), `006BC374` (`g_aroundDeltaLocs` + 4) |
| Profile fields read | The profile's door and trap preferences (fields not recorded by AAO) |
| AAO configuration | none (reached only through `005000A0`) |
| Status | Native, read by AAO |
| Provenance | Origin: AAO research. Names and declarations: Flame's address map (DiaLight). Cross-reference: Netherhold record [ComputerPlayer_PlaceTrapOrDoor](https://github.com/franjom/netherhold/blob/b4a1049bc43d05e2d89db489e4c0b0a8c1bc478f/docs/research/functions/004FFD80.md) (its confidence: STRONGLY INFERRED) |

**Purpose.** Chooses whether to lay a door or a trap, and which kind, from the profile's preferences, what is
available and random draws, and lays its blueprint through the engine's own placement.

**Shape (AAO's reading).** It reads which door and trap types are available to the keeper (`004BACD0`, `004BAE30`),
the profile's preferences and five random draws, tests the site with the world's place tests (slot `0x244` for a door,
`0x24C` for a trap) and calls the door builder `004C33B0` or the trap builder `004C3860`. Which profile fields encode
the preferences, and the meaning of world slots `0x138`, `0x13C` and `0x164`, are not recorded by AAO.

**Known defects of the original.** None recorded by AAO.

**AAO policy branches.** None.

**Open questions.** The builders' and the six world slots' contracts are not verified. AAO's notes disagree on whether
the function lays a blueprint when the keeper cannot pay for it; this is **Open**.

### 004FFA50 — Corridor site test

| | |
|---|---|
| Flame name | `sub_4FFA50` (member of the computer player class) |
| Extent | `004FFA50`–`004FFC3C`, 493 bytes |
| Native signature | `int __thiscall sub_4FFA50(MyComputerPlayer *this, uint32_t, uint32_t)` — from Flame's map; AAO's machine check: not checked |
| AAO C++ | none (native) |
| Called by | `004FFD80`, `005000A0` |
| Calls | engine: `00508290` (`MyTaskStack::sub_508290`); world slots `0x1FC` (bounds) and `0x208` (navigation bit of a tile) |
| Profile fields read | none recorded |
| AAO configuration | none |
| Status | Native, read by AAO |
| Provenance | Origin: AAO research. Names and declarations: Flame's address map (DiaLight). Cross-reference: Netherhold record [ComputerPlayer_IsCorridorSite](https://github.com/franjom/netherhold/blob/b4a1049bc43d05e2d89db489e4c0b0a8c1bc478f/docs/research/functions/004FFA50.md) (its confidence: STRONGLY INFERRED) |

**Purpose.** Tests whether a tile is a corridor site suitable for a door or a trap. It has no backward branch;
**Inference**: it tests a fixed neighbourhood of the tile rather than walking a region.

**Shape.** 165 instructions, 21 conditional branches, no loop, no random draw. Its exact test is not recorded by AAO;
see Netherhold's record (not verified by AAO).

**Known defects of the original.** None recorded by AAO.

**AAO policy branches.** None.

**Open questions.** The exact test, and what the task stack query `00508290` contributes to it.

### 004FFC40 — Spacing test

| | |
|---|---|
| Flame name | `sub_4FFC40` (member of the computer player class) |
| Extent | `004FFC40`–`004FFD79`, 314 bytes |
| Native signature | `int __thiscall sub_4FFC40(MyComputerPlayer *this, int, int, int)` — from Flame's map; AAO's machine check: not checked |
| AAO C++ | none (native) |
| Called by | `005000A0` |
| Calls | none; data `006EE540` |
| Profile fields read | none recorded |
| AAO configuration | none |
| Status | Native, read by AAO |
| Provenance | Origin: AAO research. Names and declarations: Flame's address map (DiaLight). Cross-reference: Netherhold record [ComputerPlayer_TrapDoorSpaced](https://github.com/franjom/netherhold/blob/b4a1049bc43d05e2d89db489e4c0b0a8c1bc478f/docs/research/functions/004FFC40.md) (its confidence: STRONGLY INFERRED) |

**Purpose.** Rejects a candidate site that lies within a given radius of a trap or a door the keeper already owns.

**Shape.** 119 instructions, 6 conditional branches, 2 loops (taken to be the walks over the keeper's traps and
doors: **Inference**), no random draw. The calls AAO read pass a radius of 3. Which argument is the radius, and how the
distance is measured, are not recorded by AAO; see Netherhold's record (not verified by AAO).

**Known defects of the original.** None recorded by AAO.

**AAO policy branches.** None.

**Open questions.** The distance measure.

## Doors, traps and devices in the engine

A summary of what AAO verified about doors and traps outside the placement step. The full findings, with their
addresses, are in [Engine mechanics: combat, spells, players, matches, heroes and cheats](engine-mechanics-play.md).

- **Things.** A trap is a thing of type 3 (`CTrap::init` `004A7940`), a door a thing of type 4 (`CDoor::init`
  `004A5070`); the type is stored at `CThing +0x12`. A creature is 0, a shot 1, an object 2, a dead body 6.
  **Verified statically.**
- **Health.** A door's health is the dword `+0x40` of the physical thing, initialised from the word `+0x91` of its
  door data. From the game's `Doors.kwd`: Wooden 2,000, Braced 6,000, Steel 8,000, Magic 12,000. **Verified
  statically** (data); the Magic Door's 12,000 is also **observed at runtime**.
- **The trap data.** The loader `004AA440` copies the `Traps.kwd` record into the trap data (buffer offset = record
  offset + `0xA8`): reach in whole tiles `+0x70`, reload `+0x74` (seconds in 20.12), shot data `+0x7C` and `+0x80`,
  flags `+0x88`, mana per shot `+0x9A`, shot `+0xBB`, trigger `+0xBD` (1 line of sight, 2 pressure, 3 trigger). A
  trap's data is reached through `CTrap +0xF7`; flag `0x20` of `+0x10C` marks a blueprint and is cleared by the build
  `004A96D0`. A trap whose tile no longer belongs to the trap's player is removed by its own tick. **Verified statically.**
- **Ranged traps.** A trap with the line-of-sight trigger and a shot is a ranged device: Boulder (2), Sentry (3), Alarm
  (4), Fireburst (5), Lightning (6), Fear (8), Hero Sentry (14), Hero Alarm (15). Gas (1), Freeze (7), Spike (10) and
  Jack In The Box (16) are pressure traps; Trigger (9) and Guard Post (11) have no line-of-sight trigger. The Sentry and
  Hero Sentry carry trap flag `0x80`, with which the trap update searches with reach + 2: they engage up to 7 tiles.
  **Verified statically** (code and data).
- **Line of sight.** A trap fires only at a target within its reach that it sees (`004512F0`, the tile walk
  `004511A0`). Solid terrain blocks a line; water and lava never do; a closed, completed door blocks other sights
  (not its own arm) unless it is a barricade. **Verified statically.**
- **Alarm and Fear traps.** The Alarm traps (4, 15) have no damage and no fear; their process posts message 47 for
  the player who owns them, which reaches the keeper's position threat reader (see [Defence and combat](defence.md)). The Fear trap
  (8) deals no damage and radiates fear once fired; the Imp's Fear value is 5, so a fired Fear trap drives working Imps
  off. **Verified statically** for the counting and the immunity flag; the fear thresholds are Netherhold's reading.
- **Magic doors.** In the 1.7 data only the Magic Door (door type 4) names a trap type (trap 12, through door data
  `+0xB0`). Its shot arm (`004A6186`–`004A6469`) scans the 5 × 5 square around the door, fires only while the door is
  shut, needs 500 mana per shot from the player owning it (with no exemption for the hero player in the door's own test), fires
  the Door Fireball (150) and reloads after 8.0 s; trap 12's own reach is not read. **Verified statically.**
- **Trap mana.** The trap ticks test the owning player's mana only when the trap data's flags hold `0x100` and the owning player is
  not the hero player. **Verified statically.** The hero player's mana is 2,147,483,647 in AAO's match logs, so a hero
  Magic Door always has its mana. **Observed at runtime.**
- **Melee against a Magic Door.** A level-1 Goblin took a hero Magic Door from 12,000 to 11,840 health within 24
  ticks: melee damage reaches a Magic Door. **Observed at runtime.**
- **Open.** What the shot data word means for each shot process (that it is the damage of the Cannon Ball and the Door
  Fireball is likely); how long a hero door stays open; whether creatures dropped beside a trap attack it unasked.

## Sources

- Flame's address map (names and declarations, DiaLight):
  [`mapping/DKII_EXE_v170.sgmap`](https://github.com/DiaLight/Flame/blob/f6e2a3d385bf2e6e95dc70cab88aa387bb7659d9/mapping/DKII_EXE_v170.sgmap).
- Flame's C++ of the keeper tick, which calls the step (upstream version):
  [`src/dk2/MyComputerPlayer.cpp`](https://github.com/DiaLight/Flame/blob/f6e2a3d385bf2e6e95dc70cab88aa387bb7659d9/src/dk2/MyComputerPlayer.cpp).
- Netherhold's keeper AI overview and its records of the four functions, an independent reading of the same
  executable that AAO has not verified in detail:
  [`docs/KEEPER_AI.md`](https://github.com/franjom/netherhold/blob/b4a1049bc43d05e2d89db489e4c0b0a8c1bc478f/docs/KEEPER_AI.md).
- AAO's configuration entries: [`config/AAO_Behavior_Normal.toml`](../../config/AAO_Behavior_Normal.toml),
  [`src/behavior_config.h`](../../src/behavior_config.h).
- Related chapters: [Defence and combat](defence.md), [Engine interfaces](engine-interfaces.md),
  [Engine mechanics: combat, spells, players, matches, heroes and cheats](engine-mechanics-play.md).

---

Part of the [Dungeon Keeper II — Native Engine Reference](README.md) by GeroyAnekdotov, Advanced AI Overhaul. Text
licensed under [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/); see [Licence](README.md#licence) for what it covers.

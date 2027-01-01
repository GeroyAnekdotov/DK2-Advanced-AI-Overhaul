# Building Advanced AI Overhaul from source

This snapshot holds the source of Advanced AI Overhaul 0.9.9.1: the AI code that is compiled into Flame's
`Flame.dll`, the Configuration & Launcher (`Advanced_AI_Overhaul.exe`) with its pictures and language file, the four
keeper profiles and the scripts that build them. Flame itself is not included: it is fetched from its author's repository and patched.

The build is Windows-only and produces 32-bit (x86) modules, as Dungeon Keeper II 1.7 requires.

## How AAO works

- **Where it runs.** Flame is loaded into `DKII-DX.exe` through `patch.dll` and replaces functions of the 1.7
  executable with its own C++. AAO's patch makes Flame run the computer player's tick (`00500C20`) through AAO's code in
  `src`. A computer Keeper given an AAO profile in the Skirmish lobby reads that profile's file at the start of every
  match. Every other Keeper, the campaign and multiplayer run the original code.
- **The original AI is the base.** The AAO Keeper is the original computer player: its room planning, digging, worker
  tasks, attacks and creature management are the game's own. The functions AAO changes are rebuilt in C++ from the
  original machine code (`src\native_ai_reconstruction.cpp`). The `[reconstruction]` section of a profile selects, for
  each function, whether the rebuilt one or the original machine code runs.
- **Improvements are settings.** A rebuilt function keeps the original algorithm, including its known quirks, and
  makes the same decisions as the original while its settings are `"native"`. AAO's improvements are branches of these
  functions that a setting switches on. `src\behavior_config.h` is the schema of every setting; the shipped profiles
  in `config` describe each one in its comment. `config\AAO_Behavior.native-equivalent.toml` sets all of them to their
  original values, which makes the Keeper the original computer player.
- **Checked against the original.** `tests\native_ai_equivalence.cpp` (`aao_recon_test`, built with
  `-TestDiagnostics`) runs each rebuilt function and the original machine code on generated game states and compares
  their results and every memory write. It also checks the rules of AAO's branches on their own scenes.
- **Configuration checker.** `aao_config_check.exe` uses the game module's own parser. The launcher runs it before every
  save and keeps the file unchanged when it refuses.
- **Launcher.** `config-manager` holds the Configuration & Launcher (C++20, Win32, Direct3D 9, Dear ImGui). Its English
  texts are in `config-manager\lang\en.json`; `TRANSLATING.txt` beside it explains how to translate them without
  rebuilding the program. `config-manager\src\device_startup.h` holds the rules by which the launcher starts and
  recovers its Direct3D 9 device (bounded retries, waits while the game holds the display, re-creation after repeated
  failed resets); each attempt is written to `AAO_Launcher.log`.
- **Cheats & Sandbox.** `src\cheats.cpp` admits a cheat only in a running single-player match with a human local
  Keeper (no network game, AI vs AI match or replay) and then calls the game's own cheat routine
  (`CDefaultPlayerInterface::applyCheatCode`, `0040A760`), the one behind the Ctrl+Alt+C code entry. Requests come from
  the launcher (`DK2_AAO_CHEATS` and related variables, which it sets only when the player switches cheats on), from
  Ctrl+Alt hotkeys and from the start of a new match. Nothing of the computer players' code reads them.

- **Two packages, one source.** The same files of `src` are compiled into Flame's `Flame.dll` (the standalone package)
  and into `aao.dll`, a module of the [Flame Mod Loader](https://github.com/GeroyAnekdotov/Flame-Mod-Loader) (`mod-loader`). The module makes AAO's calls from
  the loader's events instead of from patched files of Flame; `tests\test_mod_loader_module.py` fails when a call of the
  patch has no place in it. The launcher is the same program in both: installed by the Mod Manager it is the
  configurator of the mod and starts nothing.

## What you need

- Windows 10 or 11, PowerShell 7 (`pwsh`) and Git.
- The x86 build tools of Visual Studio 2022: MSVC 14.44 and the Windows SDK 10.0.26100.0 (other recent versions are
  likely to work but have not been tried).
- Python 3.12 with Capstone 5 (`pip install capstone`), CMake 3.31 and Ninja. Flame's build uses Python and Capstone
  to prepare its references to the game executable.
- For the original icons of the launcher (optional): the Graphics folder of the Dungeon Keeper II World Editor, and a
  picture of the neutral creatures' level marker. Without them the launcher shows the items' names; see
  [Pictures](#pictures).

## Folder layout

The build scripts expect this layout. Paths are relative to the snapshot folder.

```
<snapshot>\
  src\                 the AI code compiled into Flame.dll
  config\              the shipped profiles: AAO_Behavior_Normal.toml (AAO - Normal), AAO_Behavior_Easy.toml (AAO - Easy),
                       AAO_Behavior_Hard.toml (AAO - Hard), AAO_Behavior_MyKeeper.toml (My Keeper),
                       AAO_Behavior.native-equivalent.toml (every setting at its original value)
  config-manager\      the Configuration & Launcher: src (the program), art (AAO's icons, drawn by make_icons.py),
                       lang (en.json, the English texts, and TRANSLATING.txt), texts (the generator of the English texts
                       built into the program, src\ui_texts.inc, from lang\en.json)
  tests\               the C++ test drivers; Flame's CMake file names them (they are built only on request)
  mod-loader\          AAO as a module of the Flame Mod Loader: the module's own code, what it takes of Flame, the texts of
                       its package, and loader.json, the version of the loader it is built for
  flame-patch\         flame-integration.patch and FLAME_REVISION.txt
  tools\               Build-Flame.ps1, Build-ConfigManager.ps1, Build-ModLoaderPackage.ps1, ProjectGuard.ps1
  tools\local\         your toolchain (you create it, see below)
  Flame\               Flame's source (you fetch it, see below)
  VERSION
```

Do not name the snapshot folder `Advanced_AI_Overhaul`: the scripts refuse to write into a folder of that name beside
the project, and into any path that passes through a junction or symbolic link.

## 1. Fetch and patch Flame

```powershell
git clone https://github.com/DiaLight/Flame.git Flame
git -C Flame checkout <the revision in flame-patch\FLAME_REVISION.txt>
git -C Flame apply ..\flame-patch\flame-integration.patch
```

The patch adds the hooks through which AAO runs the computer player's tick and its other changes. It also adds AAO's
sources to Flame's CMake build, so `Flame.dll` is built with them. Keep the Flame checkout a Git working tree: the build
records its revision and its modified files.

## 2. Put the toolchain in `tools\local`

`tools\Build-Flame.ps1` and `tools\Build-ConfigManager.ps1` use a self-contained toolchain, so that no installed
compiler or Python changes the result:

- `tools\local\msvc\setup_x86.bat`: a batch file that sets `PATH`, `INCLUDE`, `LIB`, `VCToolsVersion` and
  `WindowsSDKVersion` for an x64-hosted x86 MSVC build. With Visual Studio installed it can simply call
  `"<Visual Studio>\VC\Auxiliary\Build\vcvarsamd64_x86.bat"`.
- `tools\local\python\Scripts\python.exe`, `cmake.exe` and `ninja.exe`, and Capstone in
  `tools\local\python\Lib\site-packages`. A Python installation copied or installed into `tools\local\python`, with
  `pip install capstone cmake ninja`, gives exactly this layout.

## 3. Build

```powershell
pwsh -NoProfile -File tools\Build-Flame.ps1 -Variant aao
```

The script builds Flame with the AAO code (Release, x86, Ninja), then the Configuration & Launcher of the same version,
and installs everything into `builds\work-aao\install`:

| File | What it is |
|---|---|
| `PATCH.dll` | Flame's loader; it replaces the game's `patch.dll` |
| `flame\Flame.dll`, `flame\DKII.dll` | Flame with the AAO computer player |
| `Advanced_AI_Overhaul.exe` | the Configuration & Launcher |
| `aao_config_check.exe` | the configuration checker; the launcher runs it before every save |
| `Launcher\` | its resource folder: `art`, `icons` (the original icons, when built with them) and `lang` |
| `BUILD_INFO.txt`, `BUILD_PROVENANCE.json` | the version, the Flame revision, the toolchain and the hashes of every source and module |

A transcript of the build goes to `logs`. `-TestDiagnostics` also builds the two test drivers of `tests`.

## 4. Install for a test

Copy into the Dungeon Keeper II folder (back it up first, or use a copy of it):

- `PATCH.dll` as `patch.dll`, the `flame` folder and `Advanced_AI_Overhaul.exe`;
- an `AAO` folder holding `config\AAO_Behavior_Normal.toml` as `AAO_Behavior_Normal.default.toml`,
  `config\AAO_Behavior_Easy.toml` as `AAO_Behavior_Easy.default.toml`, `config\AAO_Behavior_Hard.toml` as
  `AAO_Behavior_Hard.default.toml`, `config\AAO_Behavior_MyKeeper.toml` as `AAO_Behavior_MyKeeper.default.toml`, `config\AAO_Behavior.native-equivalent.toml`, `aao_config_check.exe` and the
  `Launcher` folder.

Then start `Advanced_AI_Overhaul.exe`. It creates the editable profile files from the defaults when it first needs
them. The released archive has the same layout; its `README.txt` describes it.

## 5. Build the module for the Flame Mod Loader (optional)

A module fits exactly one version of the loader. Download the developer kit `mod-loader\loader.json` names from the
loader's release page into `tools\local\flame-mod-loader\download`; the script checks its SHA-256. Then:

```powershell
pwsh -NoProfile -File tools\Build-ModLoaderPackage.ps1 -BuildOnly -SkipSourceCheck
```

It builds `builds\work-mod-loader\build\aao.dll`. With the Mod Loader installed in a copy of the game, the DLL belongs in
`flame\modules`, and the supplied profiles in the game's `AAO` folder as in step 4. Without the two switches the script
makes the finished package of a release and checks it; it then needs the prepared standalone build of the same version.

## Pictures

The released launcher ships sixteen icons of the Dungeon Keeper II World Editor (gem seams, Mana Vaults, magic items,
the Maiden of the Nest and the keeper spells) and a level-marker picture. These are original game artwork, credited to
Bullfrog Productions and Electronic Arts; they are not part of this snapshot.

`tools\Build-ConfigManager.ps1` cuts them at build time from local files, if you have them, into `Launcher\icons`:

- `-EditorGraphics <folder>`: the World Editor's `Graphics` folder (`TerrainIcons.bmp`, `ObjectIcons.bmp`,
  `CreatureIcons.bmp`, `KeeperSpellIcons.bmp`);
- `-MarkerFolder <folder>`: a folder with `AAO_Neutral_Creature.png`.

`Build-Flame.ps1` calls it with its defaults: `DK2_Original\DK2 Editor\Graphics` beside the snapshot folder and
`tools\local\art`. Without these files the launcher is built without the originals and shows the items' names in
their place; everything else works the same. `config-manager\art` holds only AAO's own icons (the application, Launch
game and profile chips). The pictures of rooms, creatures and heroes are always read from the installed game's own
files at run time.

## The profiles

The four profile files of `config` are the shipped defaults. Each setting is described in the file itself. A setting
set to `"native"` keeps the original Master Keeper's value; `config\AAO_Behavior.native-equivalent.toml` sets every
setting so, which makes the keeper the original computer player. My Keeper's file has the same values, so it starts as
the original Master Keeper. AAO - Hard's file switches on `[hard_strategy]`, a strategy of its own that no other shipped
profile uses.

## Licences and attribution

Advanced AI Overhaul was created and is maintained by GeroyAnekdotov. Copyright © 2026 GeroyAnekdotov. Its source is
publicly available but not released under an open-source licence; all rights are reserved by its author.

See `THIRD_PARTY_NOTICES.txt`. Flame is the work of DiaLight (<https://github.com/DiaLight/Flame>), used and
distributed with the author's permission; Flame has no licence file. Dungeon Keeper II is the property of Electronic
Arts; no file of the game is part of this snapshot.

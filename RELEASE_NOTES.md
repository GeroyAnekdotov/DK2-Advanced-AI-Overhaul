# Advanced AI Overhaul 0.9.3

[![Downloads of 0.9.3](https://img.shields.io/github/downloads/GeroyAnekdotov/DK2-Advanced-AI-Overhaul/v0.9.3/DK2_Advanced_AI_Overhaul_0.9.3.zip?label=downloads)](https://github.com/GeroyAnekdotov/DK2-Advanced-AI-Overhaul/releases/tag/v0.9.3)

A launcher update: the original cheats for your own games, a more reliable start of the launcher window, and clearer texts. This release includes everything since 0.9.1 (0.9.2 was not published on its own).

Nothing changed in the computer Keepers' behaviour or in the three profiles (AAO - Normal, AAO - Easy and My Keeper keep their supplied settings).

## New: Cheats & Sandbox

A new page at the bottom of the launcher's menu gives you the original Dungeon Keeper II cheats:

- Add gold, Add mana, Reveal map, Upgrade creatures to level 10, Unlock all rooms, Unlock all traps and doors, Unlock all spells and Win current level.
- Use a cheat right away with **Use now**, give it a **Ctrl+Alt hotkey** (F1–F12 or 1–0), or have it applied **at the start of every match** (all but Win).
- AAO runs the game's own cheat routine, the one behind the Ctrl+Alt+C code entry, so every effect is exactly the original one. Add gold is limited by your free Treasury space and Add mana by your maximum mana, as in the original. The original has one code for traps and doors together.
- Cheats work only in your own single-player games: a match of the campaign, Skirmish or My Pet Dungeon with you as a Keeper. Network games, AI vs AI matches and replays refuse them.
- **Everything is off until you switch it on.** Cheats do not change the computer Keepers or their profiles.

The launcher now opens on **Launch game**.

## Fixed: "Direct3D 9 could not be started"

The launcher sometimes refused to open with this message, most often while the game was running in full screen and holding the display.

- The launcher now waits out a short loss of the display, retries a failed start and rebuilds its window's graphics device when needed, instead of giving up.
- If the game is holding the display in full screen, the message now says so. If it still cannot start, you can **Retry** or **Cancel**, and the message names any unsaved changes.
- A short log, `AAO\AAO_Launcher.log`, records what happened. Please attach it if you report a problem with the launcher's window.

## Other changes

- Clearer wording of many setting names, descriptions and tooltips in the launcher. No setting was added, removed or changed in value.

## Recommended resolution: 1920x1440 at most

As in 0.9.1: 1920x1440 (4:3) is the highest full screen resolution we tested that shows the whole interface. 4K starts, but the game can crash during play in Flame's software renderer (this happens with Flame alone as well). The launcher still lets you pick any resolution.

## Updating

Extract the archive over your existing installation and open `Advanced_AI_Overhaul.exe` once; your settings are kept. A new installation works as described in the [README](https://github.com/GeroyAnekdotov/DK2-Advanced-AI-Overhaul#readme).

## Feedback

Please report bugs and ideas on the [Issues](https://github.com/GeroyAnekdotov/DK2-Advanced-AI-Overhaul/issues/new/choose) page.

## Download

- `DK2_Advanced_AI_Overhaul_0.9.3.zip`
- SHA-256: `1D761F01424CF035DAB3523E56614F9DF1AD99B2664C79A202C9578812B813CE`

Created and maintained by GeroyAnekdotov. Built on Flame by DiaLight.

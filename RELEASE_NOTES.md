# Advanced AI Overhaul 0.9.8

[![Downloads of 0.9.8](https://img.shields.io/github/downloads/GeroyAnekdotov/DK2-Advanced-AI-Overhaul/v0.9.8/DK2_Advanced_AI_Overhaul_0.9.8.zip?label=downloads)](https://github.com/GeroyAnekdotov/DK2-Advanced-AI-Overhaul/releases/tag/v0.9.8)

Choose your colour and your team in Skirmish, watch what a computer Keeper is thinking, and load a saved game without the computer Keepers forgetting what they were doing. This release also brings everything that was prepared as the 0.9.7 hotfix: no more building dead ends, and far fewer creatures walking out. The list below is everything new since [0.9.7](https://github.com/GeroyAnekdotov/DK2-Advanced-AI-Overhaul/releases/tag/v0.9.7).

## Compatibility update — 25 December 2026

The published AAO 0.9.8 package has now been tested on an isolated copy of the Steam edition of Dungeon Keeper II 1.7 on Windows. Installation, the AAO launcher, an AI vs AI Skirmish match, saving and loading, and removal with restoration of the original game files worked. The existing GOG-compatible ZIP works for Steam too; no new download or version update is needed. Starting from the Steam client, the overlay and Steam's file integrity verification with the mod installed were not tested.

## Skirmish lobby

- **Pick your colour.** The Colour button gives the selected player the next colour of the map, with its starting position. You can play as blue or green, and a computer Keeper can sit on red. It also works in AI vs AI.
- **Teams.** The player table has a Team column: click a cell to put a player into team 1, 2 or 3, or leave it without a team. Team mates are allied from the first moment, whether they are you, an original computer Keeper or an AAO Keeper, and a team wins together. Any split with at least two sides can be set up: 2 against 2, 1 against 3, 2 against 1, up to three teams, and players without a team.
- **What has been played so far.** 2 against 2 on a four-Keeper map: a match between computer Keepers up to the team's victory, and a shorter one with a human player, saved and loaded on the way. 2 against 1 was only started and watched for a short time. 1 against 3 and three teams are supported, but have not been tried in an actual match yet; reports are welcome.
- **AAO Keepers respect their allies.** They never dig into, claim, attack or sell anything of an ally, and they walk through an ally's dungeon and doors. Allies do not plan attacks together yet: each Keeper still fights its own war.
- **The lobby remembers your set-up.** After a match the map, the computer Keepers with their personalities and AAO profiles, the colours and the teams are as you left them. The Game Speed you chose is remembered as well.
- **Smaller things.** Player names are shown in their Keeper's colour, the map list opens on the selected map with the right preview, and changing to a smaller map no longer leaves a Keeper too many.

## Saved games

- **AAO Keepers stay AAO Keepers after a load.** Until now a computer opponent with an AAO profile played on as the original Master Keeper once you loaded a saved game. Now every Keeper keeps its profile, whatever its colour.
- **Computer Keepers keep their plans and their mana.** The original game starts every computer Keeper again when a save is loaded: it forgets what it was building and attacking, and its mana drops to almost nothing. With AAO installed the Keepers go on where they were. Loading a save over a running match with fewer Keepers no longer destroys the others.
- **AAO's own memory is saved too.** Beside each save AAO writes a small file, `<save file>.aao` (for example `MyGame.SAV.aao`), with what its Keepers had decided: the objective they were digging to, their main opponent, the pause after a lost battle, the rooms they lost, the captured rooms they had judged. Your save file itself is not changed and still works without AAO. If the `.aao` file is missing, damaged or belongs to another save, the game loads all the same and the Keepers work their plans out again from what they see.
- **A planned room stays planned.** When a Keeper lost a room while it was saving up for the next one, it used to skip to the room after it (the Casino before the Temple, for example). It now builds the room it had planned.

## Computer Keepers

- **Temple: keep, remove or exchange.** After the Temple every creature type has one of three modes. Keep (with an optional maximum), Remove, or the new Exchange only: such creatures stay in the army and are offered only when an enabled recipe can be completed right now, with every other creature and spell at hand and enough mana. "Keep at least" protects a minimum number. This lets a Keeper turn Black Knights into Knights or Warlocks into Wizards without throwing good creatures away.
- **No more building dead ends.** Gold is kept only in the Dungeon Heart and the Treasury. In 0.9.7 a room that cost more gold than the Keeper could store stopped its building order; with AAO - Normal this could happen at the Temple. Now the Keeper builds or enlarges its Treasury first, by as little as it needs, and then goes on with your building order. On in AAO - Easy and AAO - Normal, off in My Keeper (setting "Recover from gold storage deadlocks").
- **Fewer creatures walk out.** In long wars creatures left the dungeon hungry, unpaid or without a bed: while a Keeper's Call to Arms stands, the game lets none of its creatures eat, sleep or collect wages by themselves. The Keeper now helps sooner. It carries unhappy creatures to food, gold or a free bed before they turn angry, looks after more of them when many wait, and no longer leaves its fighters out.
- **The army comes home between battles.** When a battle ends, the Hand carries the fighters back into the dungeon, each to where it can meet its need. For the next attack the Keeper sends healthy and content fighters first. There is no forced rest.
- **Smaller fixes.** An offering the Temple took is no longer reported as lost, and a captured room the Keeper sold is no longer built again as if it had been destroyed.

## Observing

- **Strategy Inspector.** In Observer Mode, F8 shows what one Keeper is doing and why: its current task, its army, what it checked last and what is holding it back. Press F8 again for the next Keeper. The overview of all Keepers now shows their teams.
- **F11 and F9 in full screen.** With Background execution on, F11 (show or hide the overview) and F9 (Observer Mode) did nothing in full screen. Both work again.

## Launcher

- **Warnings for settings that contradict each other.** The launcher tells you, beside the settings concerned, when a combination would stop the Keeper for good: a room it can never pay for, an attack that waits for something that never comes, and similar cases. Nothing is changed for you, and every valid combination can still be saved.
- **Clearer texts.** The descriptions and tooltips were reviewed and shortened, and every time setting counted in game ticks also shows seconds, for example "480 ticks (120 s)".
- **Temple settings.** "After the Temple" shows the mode of each creature type and only the number that mode uses, and warns when a recipe cannot work with your choices.

## Settings

**AAO - Normal and AAO - Easy have new default settings**, tuned in play since 0.9.7. My Keeper is unchanged.

- **AAO - Normal**: a 25-tile Treasury, and a room is started with 80% of its price in hand. Tunnels are marked three tiles ahead. Unwanted creatures are removed twice as often. In the Temple, Rogues, Trolls, Salamanders, Dark Elves, Warlocks and Black Knights are now Exchange only: they stay in the army and are offered only for a recipe that works, and at least 4 Warlocks, 4 Black Knights and 2 Dark Elves are always kept. A Wizard in the dungeon researches with the Warlocks, and researchers study up to level 4 before further training.
- **AAO - Easy**: it now trains in the Combat Pit first and keeps its researchers studying, as AAO - Normal does. It attacks later: with more than 7 creatures of level 4, and with fighters at full health. It still builds in the original order with 5x5 rooms, takes one action per game turn, throws out only Flies and makes no Temple sacrifices.

Two new settings: "Recover from gold storage deadlocks" (on in AAO - Easy and AAO - Normal, off in My Keeper) and the Exchange only list of the Temple.

## Good to know

- With AAO installed, loading a save no longer resets the computer opponents. If you used to load a game to slow an enemy down, that trick is gone.
- A save made by an earlier AAO version after one of its own loads holds Keepers that had already been reset; they stay that way.
- Copy, rename or delete a save together with its `.aao` file. AAO removes an `.aao` file whose save is gone.

## Recommended resolution: 1920x1440 at most

1920x1440 (4:3) is the highest full screen resolution we tested that shows the whole interface. 4K starts, but the game can crash during play in Flame's software renderer (this happens with Flame alone as well).

## Updating

Extract the archive over your existing installation and open `Advanced_AI_Overhaul.exe` once. Every setting you changed yourself is kept. Settings you never touched take the new defaults, so a profile you did not edit becomes the new one. Your earlier file is backed up in `AAO\AAO_Config_Backups`. A new installation works as described in the [README](https://github.com/GeroyAnekdotov/DK2-Advanced-AI-Overhaul#readme).

## Feedback

Please report bugs and ideas on the [Issues](https://github.com/GeroyAnekdotov/DK2-Advanced-AI-Overhaul/issues/new/choose) page.

## Download

- `DK2_Advanced_AI_Overhaul_0.9.8.zip`
- SHA-256: `9DAC05A93437103500A65EAC95A3FC5D187DAA83A44CAD08BFE817B86F0B2FF1`

Created and maintained by GeroyAnekdotov. Built on Flame by DiaLight. The choice of the Keeper colour in Skirmish follows the findings of justMORTISS. Special thanks to ded_marazm_skleroz (Дед) for inspiring the live Keeper statistics overlay used during AI testing.

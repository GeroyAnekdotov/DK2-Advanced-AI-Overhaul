[![GitHub Downloads](https://img.shields.io/github/downloads/GeroyAnekdotov/DK2-Advanced-AI-Overhaul/total)](https://github.com/GeroyAnekdotov/DK2-Advanced-AI-Overhaul/releases)

# Dungeon Keeper II — Advanced AI Overhaul

Ever wished the computer Keepers in Dungeon Keeper II put up more of a fight? Advanced AI Overhaul (AAO) is a free mod that makes them smarter. They run their dungeons better, grab the important parts of the map, train a real army and attack like they mean it.

AAO builds on the game's original AI, focusing on better decisions and smarter gameplay.

## Download

For Dungeon Keeper II 1.7 (GOG or Steam) on Windows. The computer Keepers, their profiles and the Skirmish lobby are the same in both versions.

| | For whom |
|---|---|
| **[⬇ AAO 0.9.9.1 for the Flame Mod Loader](https://github.com/GeroyAnekdotov/DK2-Advanced-AI-Overhaul/releases/download/v0.9.9.1/AAO-0.9.9.1-FlameModLoader-0.5.0.zip)** (recommended) | For everyone who may want other mods or resource packs beside AAO. The Mod Manager installs it, switches it on and off, and puts the game's own files back when you remove it. Needs the [Flame Mod Loader & Mod Manager 0.5.0](https://github.com/GeroyAnekdotov/Flame-Mod-Loader/releases/tag/v0.5.0). |
| **[⬇ AAO 0.9.9.1 standalone](https://github.com/GeroyAnekdotov/DK2-Advanced-AI-Overhaul/releases/download/v0.9.9.1/DK2_Advanced_AI_Overhaul_0.9.9.1.zip)** | Everything in one archive with its own launcher, and nothing else to download. It brings its own Flame, so it cannot be combined with other code mods. |

[How to install](#installation) · [All releases](https://github.com/GeroyAnekdotov/DK2-Advanced-AI-Overhaul/releases)

![The AAO launcher: settings of the AAO - Normal profile](images/launcher.png)

## What the computer Keepers do better

- **Economy.** They mine gold and gem seams sensibly, build a Treasury next to distant mines, expand their gold storage when needed to keep construction moving, and keep their Imps on the work that matters. When gold runs short and mana is plentiful, they cast Create Gold.
- **Dungeon building.** They build compact dungeons around the Heart in a sensible order. They repair, rebuild and enlarge their rooms, reconnect the ones that were cut off, and put Guard Rooms where enemies come in.
- **Expansion.** They go after Portals, gem seams, Mana Vaults, magic items and neutral creatures, and wait until their army is ready before taking on a guarded one. They build bridges over water and lava and break through doors and traps on the way. Hero traps that fire at their land are cleared, and when there is no way to any goal, they claim free land until a new one opens.
- **Creatures.** They rescue unconscious creatures and trapped Imps, pull wounded fighters out of the Combat Pit, keep an eye on hunger, pay and mood, and convert the prisoners worth keeping. Unwanted creatures are removed gradually, one at a time, or offered in the Temple for more useful ones. Exchange only protects selected creatures from being sacrificed unless an enabled recipe can be completed, with an optional minimum number kept in the army.
- **Training and research.** They prefer the Combat Pit, train up to a target level and research the spells and rooms they need.
- **Attacks.** They take on one enemy at a time. They gather the army before an attack, drop it at the front with the Hand of Evil and send reinforcements. They use Call to Arms where the fighting is. When a battle is lost they pull back instead of sending in more creatures, then rebuild and come back. If their Dungeon Heart is attacked meanwhile, they bring home as many defenders as it needs and carry on with the attack when they can. Between battles they carry fighters home to recover and prioritise healthy, content creatures for the next attack.
- **Fair play, if you want it.** The original AI's built-in advantages, such as free room tiles and free creature levels, can be switched off.

## Keeper profiles

Pick a profile for each computer opponent in the Skirmish lobby. Different opponents in one match can use different profiles, and the original computer personalities are still there.

- **AAO - Normal**: the full AAO experience and the one to try first. It plays two actions per game turn, where the original plays one.
- **AAO - Easy**: AAO's smarter play with a familiar dungeon: the original building order, standard 5×5 rooms and one action per game turn. It only throws Flies out of its dungeon, and it waits for a bigger army before it attacks.
- **My Keeper**: build your own opponent. It starts out as the original Master Keeper, and you change what you like in the launcher. You can also start from a copy of AAO - Easy or AAO - Normal. A reset returns it to the starting point you chose.
- **AAO - Hard** (new): the competitive difficulty, for players who beat AAO - Normal. It plays a strategy of its own, inspired by experienced DK2 players: a fast opening with several rooms at once, rooms laid out to attract elite creatures, creatures exchanged in the Temple for Knights and Wizards, and a Hand of Evil that never rests. It acts up to four times per game turn, but gets no free room tiles and no free creature levels. Its settings are tuned together, so the launcher shows an overview of them instead of letting you change them. This first configuration was chosen in test matches, and its strategy will be improved in later versions.

![The overview of AAO - Hard in the launcher](images/hard.png)

In the lobby you can also choose your own colour, which is your starting position on the map (the Colour button, for the selected player), and put players into teams (click a cell of the Team column). Maps with up to five Keepers are supported. Team mates are allied from the start and win together; AAO Keepers leave an ally's dungeon alone. Colour selection works in AI vs AI too. After a match the lobby remembers your set-up, including the selected game speed.

## Saved games

Loading a saved Skirmish game no longer resets computer Keepers to their original behaviour or drains their mana. They retain their AI profiles and continue their plans. AAO also saves its own strategic memory alongside the original save, so Keepers can resume objectives and operations after loading.

Each save with an AAO Keeper has a companion `<save file>.aao` file. Copy, rename or delete the two together. The original save format is unchanged; if the companion file is missing or unusable, the save still loads and the Keepers reconstruct their plans from the game state.

## The launcher

`Advanced_AI_Overhaul.exe` starts the game and lets you change over 500 settings of AAO - Normal, AAO - Easy and My Keeper. Among them are room sizes and building order, expansion goals, which creatures to keep or convert, and how to attack. Settings can be searched, reset one by one or by section, and are backed up automatically, so you never have to edit a config file. You can export a profile to a file, or copy all its settings to another profile and adjust them there. When settings contradict each other so that a Keeper would get stuck, the launcher says so beside them; it never changes them for you. A setting that has no effect because another one is off is marked, with what it needs. The launcher also sets the display mode, window size, resolution and sound. With the Flame Mod Loader the same program only holds the settings of AAO: the Mod Manager starts the game.

Testing mode lets you watch the computer play against itself (AI vs AI) with the Observer view and a live overview of every Keeper (F11 shows or hides it; F8 opens the Strategy Inspector, which shows what one Keeper is doing and why), start every match from a new random state, and write detailed AI logs. It is off unless you switch it on.

**Cheats & Sandbox** gives you the original Dungeon Keeper II cheats for your own single-player games: extra gold and mana, reveal the map, level 10 creatures, unlock rooms, traps, doors and spells, or win the level. Use them right away, put them on Ctrl+Alt hotkeys, or apply them at the start of every match. AAO runs the game's own cheat routine, so the effects are the original ones. Cheats are off unless you switch them on, never work in network games or AI vs AI matches, and do not change the computer Keepers.

## Installation

Use one of the two ways in a game folder, not both.

### With the Flame Mod Loader (recommended)

1. Download the [Flame Mod Loader & Mod Manager 0.5.0](https://github.com/GeroyAnekdotov/Flame-Mod-Loader/releases/tag/v0.5.0), extract it into a folder of its own, not into the game, and start `FlameModManager.exe`.
2. Choose your Dungeon Keeper II. Installations from Steam and GOG are found by themselves; **Browse...** takes any other folder. The Mod Loader is installed into the game you choose, and the files it replaces are kept.
3. [Download](https://github.com/GeroyAnekdotov/DK2-Advanced-AI-Overhaul/releases/download/v0.9.9.1/AAO-0.9.9.1-FlameModLoader-0.5.0.zip) `AAO-0.9.9.1-FlameModLoader-0.5.0.zip`. Do not extract it: click **Install Mod...** and pick the ZIP file, then enable the mod.
4. Click **Start Game**, or make a desktop shortcut with **Create Shortcut**. In Skirmish, choose AAO - Normal, AAO - Easy, AAO - Hard or My Keeper for your computer opponents.

**Settings:** choose **Configure...** in the **Actions** menu of AAO. The same program as in the standalone version opens, without starting the game and without the display settings; those are under **Configure Flame...** in the Mod Manager.

**Coming from the standalone version:** the Mod Manager notices its Flame and asks before it takes its place. From then on start the game with the Mod Manager, not with the old launcher. To take your settings along, choose **More... > Import settings...** in AAO's settings and pick the game folder.

**Updating:** install the new ZIP file in the same way; your settings are kept. This package works with version 0.5.0 of the Mod Loader only: update the Mod Loader first if yours is older.

**Uninstalling:** choose **Remove Mod...** in the **Actions** menu, or **Remove Everything...** to put back every file the Mod Loader replaced, also those of a standalone version that was there before. Your settings stay in `flame\settings\aao`.

**Different from the standalone version:** the game pauses when it is in the background (there is no "Run in background"), and the settings show the icons of the DK2 World Editor only if it is installed with the game.

### Standalone

1. [Download](https://github.com/GeroyAnekdotov/DK2-Advanced-AI-Overhaul/releases/download/v0.9.9.1/DK2_Advanced_AI_Overhaul_0.9.9.1.zip) `DK2_Advanced_AI_Overhaul_0.9.9.1.zip`.
2. Extract the whole archive into your Dungeon Keeper II folder, where `DKII-DX.exe` is, keeping its folders. Allow it to replace `patch.dll`.
3. Start `Advanced_AI_Overhaul.exe` and select **Launch game**.
4. In Skirmish, choose AAO - Normal, AAO - Easy, AAO - Hard or My Keeper for your computer opponents.

If you already use Flame or another mod, back up your game folder first.

**Updating:** extract the new version over the old one and open `Advanced_AI_Overhaul.exe` once. The settings you changed are kept and your earlier file is backed up; settings you never touched take the new version's defaults. AAO - Hard always comes as the new version supplies it, unless you edited its file yourself. You can also bring settings over from another AAO installation with **More... > Import settings...**.

**Uninstalling:** delete `Advanced_AI_Overhaul.exe` and the `AAO` and `flame` folders, then restore the original `patch.dll` from your backup or with GOG Galaxy's Verify / Repair (on Steam: "Verify integrity of game files"). Keep the `AAO` folder somewhere if you want your settings later.

## Compatibility

- Tested for Dungeon Keeper II 1.7 on Windows, both the English GOG edition and the Steam edition (25 December 2026). You need your own copy of the game.
- On an isolated copy of the Steam installation, we tested the original published AAO 0.9.8 ZIP: installation, the AAO launcher, an AI vs AI Skirmish match, saving and loading, and removal with restoration of the original game files. The same download works for both editions; no separate Steam package is required.
- AAO 0.9.8 for the Flame Mod Loader was tested with the Steam edition in the same way: installation with the Mod Manager, changing settings, a short AI vs AI Skirmish match, saving and loading, and "Remove Everything", which put the original game files back.
- With the Flame Mod Loader 0.5.0, **Play** in Steam opens the Mod Manager, and **Start Game** there starts the game with AAO. With the launch option `-skip-launcher` in Steam (Properties, General), **Play** starts the game with AAO directly, and Steam shows it as running; a Skirmish match was played that way. The Steam overlay does not appear in the game with the Mod Loader. Launching the standalone version directly from the Steam client, the Steam overlay with it, and Steam's file integrity verification with AAO installed have not been tested. Long matches with the Steam edition have not been tested either. Start the game using the AAO launcher or the Mod Manager as described above.
- Needs the Microsoft DirectX 9.0c runtime (`d3dx9_43.dll`). If the game does not start after installing, install the DirectX End-User Runtime from Microsoft.
- Other editions, such as the original discs, and other languages have not been tested.
- AAO currently supports Skirmish only. Multiplayer and the campaign are not supported yet.

## Known limitations

- Only computer Keepers in Skirmish use AAO. The campaign, My Pet Dungeon and multiplayer keep the original computer players.
- In AAO - Normal, AAO - Easy and AAO - Hard the computer does not place traps and doors by itself, and does not cast Sight of Evil, which used up much of its mana. In AAO - Normal and AAO - Easy both can be switched back on in the launcher.
- AAO - Hard is at its best on maps with ordinary Portals. On maps with Hero Portals only, no elite creatures can come, and it does without that part of its strategy.
- When you watch AI vs AI, do not click inside the dungeon of your own colour. In one test such a click left something in the Hand of that Keeper, which then stopped developing for the rest of the match. Playing against the computer yourself is not affected.
- My Keeper's "Original" values are the Master Keeper's. A map that gives its computer players other values may play differently.
- The game's menus only work reliably at 640 × 480, so the launcher offers no larger menu size. The gameplay resolution is up to you.
- The recommended maximum full screen resolution is **1920 × 1440** (4:3), the highest we tested that shows the whole interface. Above it the bottom of the in-game panel is partly cut off. 4K (3840 × 2160) starts, but is not stable: the game can crash during play in Flame's software renderer, whose texture cache runs out. This happens with Flame alone as well.
- If Windows is set to run the game as administrator, the launcher asks for the rights with the usual Windows prompt when it starts the game.
- GOG Galaxy's Verify / Repair restores the game's own `patch.dll`, which turns AAO off until you extract the archive again. Steam's "Verify integrity of game files" should do the same, but we have not tested it. With the Flame Mod Loader, opening the Mod Manager repairs it.
- Team mates do not plan attacks together yet, and AAO is not used in multiplayer.
- Teams: only 2 against 2 has been played through to a team's victory. Other splits, such as 1 against 3 or three teams, are supported but have not been tried in a full match yet.
- AAO has been tested on a limited set of Skirmish maps, so results on other maps may differ.

## Feedback and bug reports

Found a bug, a strange decision or have an idea? Please **[open an issue](https://github.com/GeroyAnekdotov/DK2-Advanced-AI-Overhaul/issues/new/choose)** and pick what fits:

- **AI Behavior Report**: a computer Keeper did something strange or weak;
- **Crash / Technical Issue**: the game or the launcher crashes, will not start or does not work;
- **Feature Request**: an idea for the Keepers, the profiles or the launcher;
- **Question / Support**: help with installing or using AAO.

A short form asks for the details that help, such as the AAO version and the map. Screenshots are always welcome; in Testing mode the logs are in `AAO\logs\sessions`, and the launcher's own log is `AAO\AAO_Launcher.log`. With the Flame Mod Loader both are in `flame\settings\aao` instead; please say which version you use.

## For developers

[BUILDING.md](BUILDING.md) explains how AAO works inside, how the source is organised and how to build it. The changes of each version are in [RELEASE_NOTES.md](RELEASE_NOTES.md).

**[Dungeon Keeper II — Native Engine Reference](docs/native-engine-reference/README.md)** is the technical knowledge base AAO built along the way: the original game's computer keeper documented function by function (addresses, signatures, algorithms, known defects, verification status), the engine services it uses, and the engine mechanics behind maps, rooms, creatures, combat, heroes and cheats. Most of the keeper's functions are reconstructed in C++ and verified against the original machine code. It is written for anyone modding Dungeon Keeper II, not only for AAO, and its text is free to share and adapt under [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/).

## Credits

Created and maintained by GeroyAnekdotov. Built on [Flame](https://github.com/DiaLight/Flame) by DiaLight. The choice of the Keeper colour in Skirmish follows the findings of [justMORTISS](https://github.com/justMORTISS/Flame), who shared them for this mod. Special thanks to ded_marazm_skleroz (Дед) for inspiring the live Keeper statistics overlay used during AI testing. Dungeon Keeper II was made by Bullfrog Productions and published by Electronic Arts.

Advanced AI Overhaul is a free, non-commercial, fan-made modification for Dungeon Keeper II. Original Dungeon Keeper II artwork, graphics and World Editor icons are credited to Bullfrog Productions and Electronic Arts. All rights remain with their respective copyright holders.

Advanced AI Overhaul is not affiliated with, endorsed by or sponsored by Electronic Arts.

## Licence

Copyright © 2026 GeroyAnekdotov. The source is public for reference, but it is not open source: all rights are reserved. Third-party components keep their own licences, listed in [THIRD_PARTY_NOTICES.txt](THIRD_PARTY_NOTICES.txt).

One exception: the original text of the [Dungeon Keeper II — Native Engine Reference](docs/native-engine-reference/README.md) (`docs/native-engine-reference/`) is licensed under [Creative Commons Attribution 4.0 International (CC BY 4.0)](https://creativecommons.org/licenses/by/4.0/), with credit to GeroyAnekdotov and the Advanced AI Overhaul project. This applies only to that text; the source code, binaries and all other project materials keep the terms above, and the third-party material the reference links to keeps its own ([details](docs/native-engine-reference/README.md#licence)).

Advanced AI Overhaul @AAO_VERSION@ for the Flame Mod Loader
================================================
Created and maintained by GeroyAnekdotov. Copyright (c) 2026 GeroyAnekdotov.
https://github.com/GeroyAnekdotov/DK2-Advanced-AI-Overhaul

A new computer keeper for the Skirmish games of Dungeon Keeper II.

Installing
----------
1. Get the Flame Mod Loader & Mod Manager @LOADER_VERSION@ and choose your game in it. It needs Dungeon Keeper II 1.7; the English
   GOG and Steam editions were tested.
2. Choose "Install Mod" and pick this ZIP file, as it is. Enable the mod.
3. Choose "Start Game", or "Create Shortcut" for a shortcut on the desktop. In the Skirmish lobby,
   click a computer keeper in the list of players, then "Keeper: Master Keeper" in the middle, until it shows
   AAO - Normal, AAO - Easy, AAO - Hard or My Keeper.

This package needs exactly the version of the Mod Loader it was made for: @LOADER_VERSION@. Do not unpack it into the game folder.
If the standalone release of AAO is in the same game, the Mod Manager asks before it takes the place of its Flame.

Configuring
-----------
Choose "Configure" among the actions of the mod. AAO's configuration opens: change the settings of a profile and save
them. The game reads them at the start of every match. The original values of every setting are shown beside it.
AAO - Hard is played as supplied: the program shows an overview of it and does not change it.

Your settings are in  <game>\flame\settings\aao . They stay when you update, disable or remove the mod. To take over the settings
of a standalone release of AAO, choose "Import settings" in the menu of the program and pick that game's folder.

Without the program, copy  AAO\AAO_Behavior_Normal.default.toml  from the game folder to  flame\settings\aao\AAO_Behavior_Normal.toml
and change the copy with a text editor (in the same way for Easy and MyKeeper).

What is different from the standalone release
---------------------------------------------
The keepers, their profiles, the lobby, Observer Mode with its panel and the Strategy Inspector, cheats, saving and loading are
those of AAO @AAO_VERSION@.
- The program behind "Configure" only changes AAO's settings. The Mod Manager starts the game. The window, its size
  ("window-size", for example "fit"), the resolution and the sound are settings of Flame and of the game: "Configure Flame" in
  the Mod Manager opens those of Flame.
- Testing mode and Cheats & Sandbox are in the program and apply whenever the game starts.
- "Run in background" is not in this package, because it is a change of AAO's own version of Flame: the game pauses in the background.
- The icons of the DK2 World Editor are not in this package. The program shows them if the World Editor is installed with the
  game, and names otherwise.

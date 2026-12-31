Advanced AI Overhaul
Dungeon Keeper II - Configuration & Launcher
============================================
Created and maintained by GeroyAnekdotov. Copyright (c) 2026 GeroyAnekdotov.

Starts Dungeon Keeper II with Advanced AI Overhaul and edits how the AAO keepers play in Skirmish, without editing
their configuration files by hand. Maps, teams, game speed, Fog of War and the keepers' personalities are still chosen
in the game's own menus.

Installation
------------
The program is Advanced_AI_Overhaul.exe. It finds the game by itself:
- The release layout: Advanced_AI_Overhaul.exe in the game folder (beside DKII-DX.exe), the AAO files in its AAO
  folder. The release archive is extracted into the game folder as it is; see AAO\README.txt there.
- A development build: the program in the build folder (beside DKII-DX.exe, Play-DK2-AAO.cmd and AAO_Behavior_Normal.toml)
  or in a folder inside it.
If it cannot find the game, it asks for the folder once and remembers it in AAO_ConfigManager.ini, with the launch
options: in the AAO folder in the release layout, else beside the program. Nothing else is installed.
The program needs no administrator rights. Where Windows runs the game only as administrator, it asks for them with the
usual Windows prompt when it starts the game, and passes on every option of that start.

Its pictures and texts are files of its resource folder, AAO\Launcher in the release layout and Launcher beside the
program otherwise: art (AAO's own icons), icons (the original icons described under Pictures) and lang (the
language files). None of them is required: a missing picture shows the item's name, a missing language file the
English texts built into the program.

Keeper profiles
---------------
Four profiles, each with its own file and supplied default, chosen at the top of the window:
- AAO - Normal: AAO_Behavior_Normal.toml (AAO_Behavior_Normal.default.toml).
- AAO - Easy: AAO_Behavior_Easy.toml (AAO_Behavior_Easy.default.toml). Its own defaults, with the original room
  construction order (the Guard Room last), standard rooms of 25 tiles, and no creature expelled but Flies.
- AAO - Hard: AAO_Behavior_Hard.toml (AAO_Behavior_Hard.default.toml). The competitive opponent, with a strategy of its own
  that is tuned as a whole: the program shows an overview of it and changes none of its settings. A file changed
  outside the program is marked as modified, and the official one can be restored; a backup is kept.
- My Keeper: AAO_Behavior_MyKeeper.toml (AAO_Behavior_MyKeeper.default.toml). Your own computer opponent: every
  setting starts at its Original value, so it plays as the original Master Keeper until you change it. It can also
  start from a copy of AAO - Easy or AAO - Normal. Its reset returns to that starting point.
All four are offered for every computer keeper in the game's Skirmish lobby, beside the original personalities. When a
profile's own file is missing (the release archive holds only the defaults), the program makes it from its supplied
default when the profile is opened, and every missing one before it starts the game; the game reads the default
until then.

Launch game
-----------
- "Launch game" starts DKII-DX.exe directly, as Play-DK2-AAO.cmd of a development build does with the same options:
  you play the local keeper, every new Skirmish match starts from a new random state, and no log is written. Save your
  changes first: the button waits until there is no unsaved change.
- Display and sound apply to that start only: the display mode (the game's own setting, a window or full screen), the
  window size (when the game starts in a window: Original size, 50% or 75% of the screen, Fit to screen or the last
  used size; centred, resizable, its last size and position kept by Flame), the menu resolution (only the sizes verified to work in the original menus), the gameplay resolution (the display modes
  of this monitor) and the sound. Before the first start of an installation without flame\config.toml, a window of
  1440x1080 (smaller when the screen is) and the native 640x480 menu are written there; Flame keeps its settings in
  that file from then on.
- Testing mode shows the test options:
  - AI vs AI: the computer plays your keeper and you watch;
  - Local Keeper profile, immediately below it: who plays your keeper in AI vs AI - AAO - Easy, AAO - Normal,
    AAO - Hard, My Keeper or the original Master Keeper. Only with AI vs AI; remembered; independent of the profile being edited. The other
    computer keepers keep the personalities chosen in the lobby;
  - Observer mode (F9 switches the view), the random state, the diagnostic logs (OFF, STANDARD, FULL) with detailed
    logging of chosen AI systems, running in the background and the process priority.
  The logs go to logs\sessions of the AAO files' folder. While Testing mode is off its options are remembered and not
  applied.

What it changes
---------------
- Only the active configuration of a keeper profile.
- Before every save the previous file is copied to AAO_Config_Backups beside it (the newest 30 are kept).
  "More... > Backups" loads one back into the editor.
- After a later version is extracted over this one, the first start carries every value you changed into the new
  version's files by its name (a backup is made first); new settings start with the supplied values.
- "More... > Import settings..." copies the profiles and the launcher's choices from another AAO installation
  (its game folder or its AAO folder).
- "More... > Export settings..." saves the profile you are editing to a new file; "Import settings from a file..." loads
  such a file into the profile you are editing.
- "More... > Copy settings to profile" replaces all settings of another profile with those you are editing, after a
  question and a backup. Each profile keeps its own AAO defaults.
- Comments, the order of the file and every value you did not touch stay exactly as they were.
- The supplied files (*.default.toml, AAO_Behavior.native-equivalent.toml), the game's files and the build's checksum
  list are never changed.
- A configuration the game would reject cannot be saved: every save is checked with the game's own checker
  (aao_config_check.exe). Changes apply from the next match.

Search
------
- The search looks through every setting, Advanced ones included: names, descriptions, units and tooltips. When a match
  is in the tooltip only, the result says where. The sidebar's filter applies to the results.

Values
------
- Original: the value of the original Master Keeper of Dungeon Keeper II 1.7. A file of Original values is the
  original computer player. Some maps give the computer player their own values instead.
- AAO default: the value this version of AAO ships with for the profile (for My Keeper, its starting point).
- A gold dot marks a setting that differs from the AAO default, an orange dot an unsaved change; a marker of its own
  colour, with its own counts, a setting that differs from Original. The two are independent: an approved AAO default
  may differ from Original, and a reset to the AAO defaults keeps that marker. The sidebar's filter shows all
  settings, those different from Original, or those different from the profile's defaults. The circular arrow
  beside each setting restores the AAO default, the original value or the value before the unsaved change.
- Advanced settings holds the fine tuning. Developer options, for testing only, are listed there and found by the
  search only after "Show Developer options" is turned on; hidden or not, their values are kept.
- Room sizes go up to 100 tiles in the program, the largest size verified as safe for building and enlarging a room.
  The game reads up to 120 tiles from a file edited by hand, at your own risk.

Pictures
--------
Room and creature pictures are read from the installed game (Data\EngineTextures.WAD). Without the game, the items'
names are shown instead. The AAO icons (Launcher\art) are original artwork of Advanced AI Overhaul.

The game has no picture of gem seams, Mana Vaults, magic items, the Maiden of the Nest or the keeper spells. For these
the launcher ships sixteen small icons of the Dungeon Keeper II World Editor, and for neutral creatures a level marker,
in Launcher\icons: no editor and no extra folder is needed. A file of your own goes first: the editor's Graphics
folder in the game folder ("DK2 Editor\Graphics" or "Graphics") or beside it, and Icons\AAO_Neutral_Creature.png in
the AAO folder. These files are never changed. Without any of them an item is shown by its name.

Language
--------
Every text of the window is in Launcher\lang\en.json. A translation is a copy of it with the texts translated,
chosen with the line language=<file> in AAO_ConfigManager.ini; anything it lacks is shown in English. See
Launcher\lang\TRANSLATING.txt. This version ships English only.

Command line
------------
  --install <folder>     the game folder to edit and start
  --resources <folder>   the folder whose Data\EngineTextures.WAD gives the pictures
  --local-art <folder>   a folder searched first for the editor's icons (repeatable; not needed, they are shipped)
  --profile <name>       the keeper profile to open
  --page <name>          the page to open (launch, general, economy, rooms, expansion, creatures, training,
                         military, defence, magic, prisoners, advanced)
  --settings <file>      the file of remembered settings (default: AAO_ConfigManager.ini, see Installation)
  --self-check           check the configuration without a window: exit code 0 valid, 1 invalid, 2 not found

Requirements: Windows 10 or 11, Direct3D 9 (part of Windows).

Advanced AI Overhaul is a fan modification of Dungeon Keeper II. Dungeon Keeper II is a trademark of Electronic
Arts. The third-party components of the program are listed in THIRD_PARTY_NOTICES.txt.

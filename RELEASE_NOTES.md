# Advanced AI Overhaul 0.9.9

[![Downloads of 0.9.9 for the Flame Mod Loader](https://img.shields.io/github/downloads/GeroyAnekdotov/DK2-Advanced-AI-Overhaul/v0.9.9/AAO-0.9.9-FlameModLoader-0.5.0.zip?label=Flame%20Mod%20Loader)](https://github.com/GeroyAnekdotov/DK2-Advanced-AI-Overhaul/releases/tag/v0.9.9) [![Downloads of 0.9.9 standalone](https://img.shields.io/github/downloads/GeroyAnekdotov/DK2-Advanced-AI-Overhaul/v0.9.9/DK2_Advanced_AI_Overhaul_0.9.9.zip?label=standalone)](https://github.com/GeroyAnekdotov/DK2-Advanced-AI-Overhaul/releases/tag/v0.9.9)

The New Year release brings a new opponent, **AAO - Hard**. AAO - Normal and AAO - Easy finish their attacks better, and several crashes and freezes are gone.

## New opponent: AAO - Hard

The new competitive difficulty, for players who beat AAO - Normal. AAO - Hard plays a strategy of its own, inspired by experienced Dungeon Keeper II players:

- **A fast opening.** It builds up to three rooms at once, starts small and enlarges its rooms as the army grows. It takes neutral Portals as early as it can.
- **A better army.** It lays out rooms in the patterns that attract elite creatures, and exchanges creatures in the Temple for others, such as Knights and Wizards.
- **A busy Hand.** It carries creatures to training, research, food and pay, and sends Imps to the work that waits. It acts up to four times per game turn; AAO - Normal acts twice.
- **No artificial advantages.** It pays for every room tile and gets no free creature levels.

Choose it in the Skirmish lobby like the other profiles. Its settings are tuned together, so the launcher shows an overview and does not change them. To build an opponent of your own, use My Keeper.

This is its first configuration, chosen in test matches. It is not the final word: its strategy will be improved in later versions, and your reports help.

## Smarter AAO Keepers

These changes apply to AAO - Normal, AAO - Easy and AAO - Hard. My Keeper keeps the original behaviour.

- **Attacks go on to the end.** The Call to Arms banner follows the front instead of staying behind it, and the army gathers before it sets out. An attack no longer breaks off because the army loses sight of the enemy for a moment.
- **The Dungeon Heart is defended during an attack.** While a Call to Arms was active, nobody could be sent home. A Keeper now brings back as many defenders as it needs and gives up its attack only when they are not enough.
- **The Combat Pit is used again.** Since 0.9.7 fighters waited outside until a suitable partner was free, so many hardly trained. They now train at once.
- **Traps and guarded goals.** Hero traps that fire at a Keeper's land are destroyed. Fighters are dropped where they can see a trap, or called to it. Magic items behind traps or heroes are taken when the army is ready.
- **No dead ends.** A Keeper without a way to any goal claims free land until a new way opens, and casts Create Gold when gold runs short and mana is plentiful.
- **Better care.** The angriest creature is helped first and is taken to a Treasury that can pay it. Weakened creatures are not offered in the Temple, and Imps are no longer dropped into the Combat Pit to rescue fighters.

## Crashes and freezes

- **Fixed for every computer Keeper, the original ones included:** crashes on Onslaught and TrapTime, a freeze on Circlet, a freeze on Caverns, and several rarer crashes, some of them seen on custom maps only.
- **Fixed for AAO Keepers:** a crash on Caverns when a damaged room was enlarged, a crash on maps where rooms have to be researched first, and a Keeper that stopped developing because a creature was stuck in its Hand.

## Launcher

- **AAO - Hard has an overview page** with its built-in strategies. If its file was changed by hand, the launcher says so and can restore the official one; a backup is kept.
- **My Keeper can start from a copy** of AAO - Easy or AAO - Normal, or from the original Master Keeper as before.
- **Settings without effect are marked**, with what they need and a button that turns it on.
- **Elite creatures** can be switched on one by one in AAO - Normal, AAO - Easy and My Keeper. They are off by default.

## Updating

Your settings and saved games are kept, and no earlier default has changed. New settings start with the values this version supplies.

When you watch AI vs AI, do not click inside the dungeon of your own colour: in one test this stopped that Keeper for the rest of the match. Playing against the computer yourself is not affected.

## Two downloads, one AAO

Both packages are made from the same source, with the same Keepers, profiles and settings. [How to install them](https://github.com/GeroyAnekdotov/DK2-Advanced-AI-Overhaul#installation)

- **For the [Flame Mod Loader & Mod Manager 0.5.0](https://github.com/GeroyAnekdotov/Flame-Mod-Loader/releases/tag/v0.5.0) (recommended):** `AAO-0.9.9-FlameModLoader-0.5.0.zip`. AAO as a mod beside other mods and resource packs: install the ZIP file as it is with "Install Mod". It works with this version of the Mod Loader only. Not included: running in the background.
  SHA-256: `46539DA857CF00197773AEA2E7BAF35C01DF2BA065EDF1A0747A4E8552CD3A23`
- **Standalone:** `DK2_Advanced_AI_Overhaul_0.9.9.zip`, everything in one archive. Extract it over your existing installation and open `Advanced_AI_Overhaul.exe` once.
  SHA-256: `B5CBE3D6B4127B30D486EC36C8D8D32613EF0B07DFF0A1733225458D5F829C8C`

For Dungeon Keeper II 1.7, English GOG and Steam editions. The recommended maximum full screen resolution is 1920x1440.

Please report bugs and ideas on the [Issues](https://github.com/GeroyAnekdotov/DK2-Advanced-AI-Overhaul/issues/new/choose) page.

Created and maintained by GeroyAnekdotov. Built on Flame by DiaLight. The choice of the Keeper colour in Skirmish follows the findings of justMORTISS. Special thanks to ded_marazm_skleroz (Дед) for inspiring the live Keeper statistics overlay used during AI testing.

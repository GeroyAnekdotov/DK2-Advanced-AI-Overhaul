# Advanced AI Overhaul 0.9.8.1

[![Downloads of 0.9.8.1 for the Flame Mod Loader](https://img.shields.io/github/downloads/GeroyAnekdotov/DK2-Advanced-AI-Overhaul/v0.9.8.1/AAO-0.9.8.1-FlameModLoader-0.5.0.zip?label=Flame%20Mod%20Loader)](https://github.com/GeroyAnekdotov/DK2-Advanced-AI-Overhaul/releases/tag/v0.9.8.1) [![Downloads of 0.9.8.1 standalone](https://img.shields.io/github/downloads/GeroyAnekdotov/DK2-Advanced-AI-Overhaul/v0.9.8.1/DK2_Advanced_AI_Overhaul_0.9.8.1.zip?label=standalone)](https://github.com/GeroyAnekdotov/DK2-Advanced-AI-Overhaul/releases/tag/v0.9.8.1)

A hotfix for [0.9.8](https://github.com/GeroyAnekdotov/DK2-Advanced-AI-Overhaul/releases/tag/v0.9.8): three corrections for the computer Keepers and a lobby with room for five.

## Computer Keepers

- **Creatures training in the Combat Pit count as army again.** A Keeper took its own fighters in its Combat Pit for prisoners. It waited longer than necessary before an attack and left them at home. It now counts them, and takes them along.
- **No more attack spells because of sparring.** A Keeper could take a training fight in its Combat Pit for a battle and cast a spell such as Chicken at its own creature. Training no longer calls for attack spells or Call to Arms; real battles keep them.
- **Prisoners are dropped on a free torture device.** A Keeper dropped prisoners anywhere in the Torture Chamber, where some simply walked away. It now looks for a free Torture Wheel or Electric Chair, in another of its Torture Chambers if need be, and leaves the prisoner in the Prison while all are taken.

The first correction applies to every AAO profile. The other two belong to existing settings that are on in AAO - Normal and AAO - Easy; My Keeper keeps the original behaviour. No setting was added and no default changed.

## Skirmish lobby

- **Room for five Keepers.** On maps with five Keepers the fifth player no longer sticks out of the player table, and the Colour button no longer covers it. Maps with fewer Keepers look as before. Thanks to justMORTISS for the report.

## Two downloads, one AAO

Every release now comes in two packages made from the same source, with the same Keepers, profiles and settings. [How to install them](https://github.com/GeroyAnekdotov/DK2-Advanced-AI-Overhaul#installation)

- **For the [Flame Mod Loader & Mod Manager 0.5.0](https://github.com/GeroyAnekdotov/Flame-Mod-Loader/releases/tag/v0.5.0) (recommended):** `AAO-0.9.8.1-FlameModLoader-0.5.0.zip`. AAO as a mod beside other mods and resource packs: install the ZIP file as it is with "Install Mod". It works with this version of the Mod Loader only. Not included: running in the background.
  SHA-256: `771A0275449B8D9389A050B5C3EC907A1C3D590F64255DEA509F6F81514A1DB5`
- **Standalone:** `DK2_Advanced_AI_Overhaul_0.9.8.1.zip`, everything in one archive. Extract it over your existing installation and open `Advanced_AI_Overhaul.exe` once.
  SHA-256: `EF5D8849BB14F17403A2D3504C799CF79925DFFBCC48D6F34A02D851629D909B`

Your settings and saved games are kept in both. For Dungeon Keeper II 1.7, English GOG and Steam editions. The recommended maximum full screen resolution is 1920x1440.

Please report bugs and ideas on the [Issues](https://github.com/GeroyAnekdotov/DK2-Advanced-AI-Overhaul/issues/new/choose) page.

Created and maintained by GeroyAnekdotov. Built on Flame by DiaLight. The choice of the Keeper colour in Skirmish follows the findings of justMORTISS. Special thanks to ded_marazm_skleroz (Дед) for inspiring the live Keeper statistics overlay used during AI testing.

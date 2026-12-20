# Dungeon Keeper II — Advanced AI Overhaul

Advanced AI Overhaul (AAO) is a free gameplay mod that improves the computer-controlled Keepers in Dungeon Keeper II.

AAO builds upon the original game's AI, improving how computer opponents manage their dungeons, expand their territory, develop their armies, attack enemies and defend themselves.

The goal is to create more capable and challenging opponents that play using the game's own mechanics, rather than simply giving them more resources or stronger creatures.

A dedicated configuration launcher lets you customise computer opponents without manually editing configuration files.

## Download

**[⬇ Download Advanced AI Overhaul 0.9.0](https://github.com/GeroyAnekdotov/DK2-Advanced-AI-Overhaul/releases/download/v0.9.0/DK2_Advanced_AI_Overhaul_0.9.0.zip)** (for Dungeon Keeper II 1.7, GOG edition, on Windows) · [Release notes and earlier versions](https://github.com/GeroyAnekdotov/DK2-Advanced-AI-Overhaul/releases) · [Installation](#installation)

![The AAO Configuration & Launcher: the General page of the AAO - Normal profile](images/launcher.png)

## Key features

### Economy and resource management

- Improved gold mining and resource management.
- Better access to scattered gold and to Gem seams (infinite gold).
- Construction of local Treasuries near distant mining sites.
- More efficient use of Imps.
- Protection of mining operations from hostile creatures and traps.
- Reduced unnecessary hauling when other important work is waiting.

### Dungeon construction

- More logical room construction priorities.
- Compact dungeon layouts around the Dungeon Heart.
- Configurable room types, sizes and construction order.
- Improved room placement and expansion.
- Restoration and expansion of damaged or undersized rooms.
- Better handling of creature requests for new or larger rooms.
- Strategic Guard Room placement and remote defensive outposts.

### Strategic expansion

The Keeper evaluates important objectives instead of relying only on basic expansion behaviour.

Objectives include:

- Creature Portals.
- Gem seams (infinite gold).
- Neutral creatures.
- Magic items.
- Mana Vaults.
- Gold deposits.
- Enemy dungeons.

Players can set expansion priorities in the configuration launcher.

The Keeper considers its rooms, army readiness, obstacles and hostile forces before pursuing guarded objectives.

### Route planning

- Improved route selection across the map.
- Construction of bridges across water and lava where the map permits it.
- Destruction of blocking enemy doors and traps.
- Selection of available passages instead of unnecessary excavation.
- Better coordination between excavation, bridge construction and military operations.
- Improved completion of offensive tunnels.

### Creature management

- Configurable creature recruitment and expulsion policies.
- Creature population limits by type.
- Improved handling of hunger, wages and unhappy creatures.
- Rescue of unconscious creatures.
- Relocation of Imps to important work areas.
- Rescue of Imps trapped inside Combat Pits and Prisons.

### Training and research

- Separate training and attack readiness requirements.
- Preference for Combat Pit training when available.
- Configurable target training levels.
- Research goals for spells, spell upgrades and rooms, completed before researchers train further.
- Configurable research-capable creatures, including eligible heroes.
- Evacuation of wounded fighters from the Combat Pit.
- Optional healing during Combat Pit training.

### Military operations

AAO improves how an army is prepared, deployed and controlled during an offensive.

- Gathers fighters before an attack.
- Uses the Hand of Evil to deploy creatures near the frontline.
- Prepares access to enemy dungeons before committing the army.
- Brings reinforcements to active battles.
- Moves the frontline forward as the battle progresses.
- Uses Call to Arms to support combat at the frontline.
- Can continue an attack without Call to Arms.
- Reassesses battles after losses.
- Withdraws from failing attacks instead of continuing to send fighters into a lost battle.
- Rebuilds its forces before attempting another offensive.

### Defence and army preservation

- Improved response to threats.
- Evacuation of wounded creatures.
- Recovery of surviving fighters after combat.
- Improved assessment of hostile heroes and guarded areas.

### Prisoners and conversion

- Configurable conversion priorities for enemy creatures and heroes.
- Prioritisation of valuable prisoners.
- Optional healing of prisoners during torture to improve their chances of conversion.
- Configurable restrictions on which creatures the Keeper attempts to convert.

### Spell and mana management

- Better management of mana during attacks: the army's Call to Arms is cast only while the Keeper has at least twice its cost in mana.
- Configurable use of selected spells and magic items.

### Customisable AI advantages

The original computer player has certain built-in advantages over human players.

AAO makes selected advantages configurable, including free creature levels and room construction advantages. Players can decide which advantages they want the computer opponents to use.

## Keeper profiles

### AAO - Easy

An improved computer opponent with a familiar dungeon-building style: the original room construction order and standard room sizes, with AAO's core AI improvements.

### AAO - Normal

The recommended profile for players who want the full Advanced AI Overhaul experience.

Uses AAO's improved dungeon development, expansion, army management and creature selection policies.

### My Keeper

Create your own computer opponent. My Keeper starts with the original Master Keeper's behaviour and lets you customise its economy, construction, expansion, creatures, training and military strategy through the AAO launcher. Resetting a setting, a section or the whole profile returns it to the original behaviour.

### Profile comparison

| | AAO - Easy | AAO - Normal | My Keeper |
|---|---|---|---|
| Starting behaviour | AAO's improvements with a familiar building style | The full AAO behaviour | The original Master Keeper |
| Room construction order | Original order, Guard Room last | AAO's order | Original |
| Room sizes | 25 tiles (Guard Room 9) | AAO's sizes | Original |
| Creatures sent away | Flies only | AAO's selection | None (original) |
| Actions per game turn | 1 (original) | 2 | 1 (original) |
| Other settings | AAO - Easy's own defaults | AAO's defaults | Original |
| Reset restores | The AAO - Easy defaults | The AAO - Normal defaults | The original Master Keeper |

Each profile has its own settings file and is customised independently in the launcher.

Different computer-controlled Keepers in the same Skirmish match can use different AAO profiles. The original computer personalities remain available.

## Comparison with the original computer player

| Feature | Original Master Keeper | Advanced AI Overhaul |
|---|---|---|
| AI configuration | Built-in computer personalities | Independently customisable AAO profiles |
| Economy | Original resource management | Improved mining, local Treasuries and workforce management |
| Dungeon development | Original construction policies | Configurable room priorities, layouts, sizes and upkeep |
| Expansion | Original expansion behaviour | Ranked strategic objectives with readiness checks |
| Route planning | Original route planning | Improved routes, obstacle handling and bridge coordination |
| Creature management | Original recruitment and care | Configurable roster policies, welfare and rescue improvements |
| Training | Original training behaviour | Configurable development targets and Combat Pit safety |
| Research | Original research behaviour | Configurable researchers and research goals |
| Army deployment | Original attack behaviour | Frontline gathering, hand deployment and reinforcement policies |
| Retreat | Original retreat behaviour | Battle reassessment, organised retreat and recovery |
| Defence | Original defensive behaviour | Improved defensive reactions and strategic Guard Rooms |
| Prisoners | Original prisoner handling | Conversion priorities and optional prisoner healing |
| Spells | Original spellcasting behaviour | Configurable spell use and improved offensive mana management |
| Native AI advantages | Built-in behaviour | Selected advantages can be enabled or disabled |
| Configuration tool | No AAO configuration tool | Dedicated visual launcher and settings editor |
| AI observation | Original game functionality | Optional AI vs AI, Observer mode and diagnostic logging |

## AAO Configuration & Launcher

Advanced AI Overhaul includes a dedicated Windows application for launching the game and configuring its AI.

Features include:

- Launching Dungeon Keeper II directly.
- Selecting and editing Keeper profiles.
- More than 450 configurable AI parameters.
- Visual room construction and expansion priorities.
- Creature selection and conversion priorities.
- Searchable settings, with a filter for the settings that differ from the original Master Keeper or from the profile's defaults.
- Advanced and Developer options.
- Individual setting and section resets.
- Configuration validation and automatic backups.
- Importing settings from earlier AAO installations.
- Interface texts in a separate language file, so the launcher can be translated without changing the program (English is included; see AAO\Launcher\lang\TRANSLATING.txt).
- Separate game and menu resolution settings.
- Windowed and fullscreen modes, and the size of the game window.
- Sound on or off.

No manual configuration file editing is required for normal use.

## AI vs AI and Observer mode

AAO includes optional tools for watching and testing computer-controlled Keepers.

Testing mode allows you to:

- Let the computer control your own Keeper.
- Choose the AI profile of your local Keeper.
- Watch matches using different Observer views.
- Start every match from a new random state, or from the map's own.
- Run windowed matches in the background.
- Record detailed AI diagnostic logs.

These features are optional and disabled by default for normal gameplay.

## Compatibility

Advanced AI Overhaul is designed and tested for Dungeon Keeper II 1.7, English GOG edition, on Windows.

Other game editions, multiplayer compatibility and campaign behaviour are not guaranteed.

You must own and install Dungeon Keeper II separately.

AAO runs on Flame, which needs the Microsoft DirectX 9.0c runtime (d3dx9_43.dll). If the game does not start after installation, install the DirectX End-User Runtime from Microsoft.

## Installation

1. Download [DK2_Advanced_AI_Overhaul_0.9.0.zip](https://github.com/GeroyAnekdotov/DK2-Advanced-AI-Overhaul/releases/download/v0.9.0/DK2_Advanced_AI_Overhaul_0.9.0.zip) from the [Releases](https://github.com/GeroyAnekdotov/DK2-Advanced-AI-Overhaul/releases) page.
2. Extract the entire archive into your Dungeon Keeper II installation folder, where DKII-DX.exe is located.
3. Keep the archive's original folder structure.
4. Allow the replacement of patch.dll if prompted.
5. Start Advanced_AI_Overhaul.exe.
6. Select Launch game.
7. Enter Skirmish and choose AAO - Easy, AAO - Normal or My Keeper for your computer opponents.

If you already use Flame or another mod, back up your installation before replacing shared files.

## Updating

Extract the new version into your existing AAO installation and open Advanced_AI_Overhaul.exe once before starting the game, also if you then start DKII-DX.exe directly.

The launcher migrates compatible customised settings, creates backups and adds new settings with their appropriate default values.

You can also use More... > Import settings... to transfer settings from another AAO installation.

## Uninstalling

Back up any AAO settings you wish to keep (the AAO folder). Delete Advanced_AI_Overhaul.exe, the AAO folder and the flame folder from the game folder, and restore the game's original patch.dll from your backup or with GOG Galaxy's Verify / Repair. Do not delete an existing independent Flame installation, unrelated mods or original game data.

## Known limitations

- The AI changes apply to computer Keepers in Skirmish matches only. The campaign, My Pet Dungeon and multiplayer games keep the original computer players.
- In AAO - Easy and AAO - Normal the automatic placement of traps and doors is switched off by default (Trap and door placement chance 0). The original placement can be restored in the launcher.
- Sight of Evil is switched off by default in AAO - Easy and AAO - Normal, because it used a large share of the Keeper's mana. It can be switched on in the launcher.
- My Keeper's Original values are those of the original Master Keeper; a map that gives its computer players other values may differ.
- The original game menus work reliably only at 640 × 480; the launcher offers no larger menu resolution. The gameplay resolution is free.
- GOG Galaxy's Verify / Repair restores the game's own patch.dll, which turns AAO off until the archive is extracted again.
- Some AAO plans in progress are not stored in saved games; after loading a game the Keeper starts them again.
- The AI has been tested in AI vs AI matches on a limited set of Skirmish maps. Results on other maps may differ.

## Reporting issues

Please report issues on the [Issues](https://github.com/GeroyAnekdotov/DK2-Advanced-AI-Overhaul/issues) page.

When possible, include:

- AAO version.
- Map name.
- Keeper profiles.
- Description of the problem.
- Steps to reproduce it.
- Relevant screenshots or diagnostic logs (Testing mode writes them to the AAO\logs\sessions folder).

## For developers

This section is for those who want to read, build or change the source. Players need only the download above.

- **[BUILDING.md](BUILDING.md)**: what you need, how to fetch and patch Flame, build the game module and the launcher, and install a build for a test.
- **How AAO works.** The AAO Keeper is the original computer player of Dungeon Keeper II: the game's own AI code runs, and the parts AAO changes are rebuilt in C++ from the original machine code (`src`). With every setting at its original value, a rebuilt function makes the same decisions as the original; `tests\native_ai_equivalence.cpp` compares them with the original code. AAO's improvements are branches of those functions that the settings switch on.
- **Source layout.**

  | Folder | Contents |
  |---|---|
  | `src` | The AI code compiled into Flame's `Flame.dll` |
  | `config` | The shipped profiles; every setting is described in its comment |
  | `config-manager` | The Configuration & Launcher (C++, Dear ImGui) and its pictures and English texts |
  | `flame-patch` | AAO's changes to Flame, as a patch to a pinned Flame revision |
  | `tests` | The C++ test drivers, among them the equivalence test |
  | `tools` | The build scripts |

- **Settings.** `config\AAO_Behavior.native-equivalent.toml` sets every setting to its original value. The launcher saves a profile file only after the game's own configuration checker has accepted it.
- **Translating the launcher.** [config-manager/lang/TRANSLATING.txt](config-manager/lang/TRANSLATING.txt).
- **Changes of each version.** [RELEASE_NOTES.md](RELEASE_NOTES.md).

## Credits

Advanced AI Overhaul was created and is maintained by GeroyAnekdotov. Copyright © 2026 GeroyAnekdotov.

Advanced AI Overhaul is built on the Flame integration platform by DiaLight.

Flame: https://github.com/DiaLight/Flame

Dungeon Keeper II was developed by Bullfrog Productions and published by Electronic Arts.

Advanced AI Overhaul is a free, non-commercial, fan-made modification for Dungeon Keeper II. Original Dungeon Keeper II artwork, graphics and World Editor icons are credited to Bullfrog Productions and Electronic Arts. All rights remain with their respective copyright holders.

Advanced AI Overhaul is not affiliated with, endorsed by or sponsored by Electronic Arts.

Third-party components and their licences are listed in [THIRD_PARTY_NOTICES.txt](THIRD_PARTY_NOTICES.txt).

## Licence

The source code of Advanced AI Overhaul is publicly available for reference, but it is not released under an open-source licence: all rights are reserved by its author. The third-party components keep their own licences, listed in THIRD_PARTY_NOTICES.txt.

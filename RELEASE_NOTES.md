# Advanced AI Overhaul 0.9.7

[![Downloads of 0.9.7](https://img.shields.io/github/downloads/GeroyAnekdotov/DK2-Advanced-AI-Overhaul/v0.9.7/DK2_Advanced_AI_Overhaul_0.9.7.zip?label=downloads)](https://github.com/GeroyAnekdotov/DK2-Advanced-AI-Overhaul/releases/tag/v0.9.7)

Smarter computer Keepers in matches with several rivals, Temple sacrifices, repair of cut-off dungeons, better Combat Pit training, a live overview for observers, and a fix for a launcher start error. This release includes everything from versions 0.9.4, 0.9.5, 0.9.6 and 0.9.7; the last public release was 0.9.3.

## Computer Keepers

- **One enemy at a time.** A Keeper concentrates its army on one rival until that rival is beaten or cannot be reached, instead of opening new fronts. It still defends its home.
- **Attacks reach the front.** The army gathers where it can really fight, also on maps where the enemy Heart stands behind rock, and clears hostile creatures off its own way.
- **Creatures recover.** A fighter that is about to leave because of hunger or missing pay is looked after first and is not sent into battle.
- **Broken dungeons are repaired.** Destroyed rooms are built again, cut-off rooms get a new way, and bridges that lead nowhere are sold.
- **Unfinished tunnels are finished.** A route that was interrupted goes on from where it stopped.
- **Bridges are used properly.** Routes now lead over bridges that already stand, instead of getting stuck in front of them.
- **A way out of the Heart room.** Where it needs one, a Keeper opens a passage one tile wide through the walls around its Dungeon Heart, on any side, and leaves the other walls standing.
- **Better building.** Small Treasuries appear at distant Gems more reliably, captured Treasuries that serve nothing are sold, and a second Lair or Hatchery is not enlarged without need.
- **Combat Pit pairs.** Melee fighters spar with melee fighters; ranged fighters are placed as far from them as the arena allows.
- **Unwanted creatures leave gradually**, the lowest level first, so the army can refill in between.

## Temple sacrifices

A Keeper with a Temple can offer unwanted creatures there to obtain better ones, using the game's own recipes. You choose which creatures are unwanted before and after the Keeper has a Temple, and which recipes it may use. On in AAO - Normal, off in AAO - Easy and My Keeper.

## Prisoners

Every prisoner you allow to be converted is now tortured and healed; the categories only decide who comes first. Prisoners you mark "Never convert" no longer take up the Torture Chamber: with a Graveyard they are killed for Vampires, otherwise they stay in the Prison.

## Observer HUD

In matches you watch with Observer mode, a panel shows every Keeper's gold, mana, army, Imps, territory and Heart health. **F11** shows or hides it.

## Launcher

- **Fixed: "DKII-DX.exe could not be started (error 740)".** When Windows wants administrator rights for the game, the launcher now asks for them with the usual Windows prompt and starts the game with all your settings. The launcher itself needs no administrator rights.
- **Copy, export and import profiles.** Under **More...** you can copy all settings of one profile to another (for example Normal to Easy, then make Easy easier), export them to a file and import such a file. A replaced profile is backed up first.
- **Hints for Temple recipes**, for example when a recipe rewards a hero, who may not get along with your other creatures.
- **Better search.** It now looks through every setting, Advanced ones included, by name, description, unit and tooltip, and shows the results by category.
- New settings: Allow healing Imps, Remove unnecessary bridges, Pair melee fighters in the Combat Pit, Time between removals and the rules with a Temple.
- The settings file of AAO - Normal is now called `AAO_Behavior_Normal.toml`. The launcher carries your earlier file over and keeps the old one.

## Changed defaults (AAO - Easy and AAO - Normal)

- Both profiles: at most 15 Imps (fewer where the map says so), a new room needs its full price before it is started, no healing of Imps.
- AAO - Normal only: a 16-tile Treasury, a 25-tile Casino and Graveyard, Mana Vaults after Portals, gem seams, magic items and neutral creatures, and new rules for unwanted Rogues, Trolls and Salamanders.

Settings you changed yourself are kept.

## Known limitation: rooms that cost more than the Keeper can store

A Keeper stores gold only in its Dungeon Heart (16,000) and its Treasuries (3,000 per tile). It now waits for the full price of a room before it starts, so a room that costs more than all of its storage can never be started, and the rooms after it in the building order wait as well.

With the supplied **AAO - Normal** settings this can happen at the **Temple**: 25 tiles cost 75,000 gold, while the Heart and one 16-tile Treasury hold 64,000. As soon as the Keeper has a second Treasury, for example one next to a distant mine, it goes on normally. AAO - Easy is not affected with its supplied settings.

If you see a Keeper stop building with plenty of gold, change **one** of these for its profile in the launcher, under Rooms and construction, before the next match:

- set the Treasury size to 20 tiles or more;
- set the Temple size to 21 tiles or fewer;
- set **Gold needed to start a room** to 80% or less.

The next hotfix, 0.9.8, will make the Keeper solve this by itself.

## Recommended resolution: 1920x1440 at most

1920x1440 (4:3) is the highest full screen resolution we tested that shows the whole interface. 4K starts, but the game can crash during play in Flame's software renderer (this happens with Flame alone as well).

## Updating

Extract the archive over your existing installation and open `Advanced_AI_Overhaul.exe` once; your settings are kept. A new installation works as described in the [README](https://github.com/GeroyAnekdotov/DK2-Advanced-AI-Overhaul#readme).

## Feedback

Please report bugs and ideas on the [Issues](https://github.com/GeroyAnekdotov/DK2-Advanced-AI-Overhaul/issues/new/choose) page.

## Download

- `DK2_Advanced_AI_Overhaul_0.9.7.zip`
- SHA-256: `7D953DF51F393CADAE64D7B5681337F8248D95E40672A24AF77BD575E60741B7`

Created and maintained by GeroyAnekdotov. Built on Flame by DiaLight.

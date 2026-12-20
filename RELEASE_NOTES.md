# Advanced AI Overhaul 0.9.1

A small fix for the launcher.

## Fixed

- **Full screen at resolutions the GOG patch does not support.** When you started the game in full screen from `Advanced_AI_Overhaul.exe` at a resolution the GOG compatibility patch does not support (anything except 640x480, 800x600, 1024x768, 1280x1024 and 1600x1200), the game could quietly fall back to another resolution. The launcher now does what Flame's own launcher does: it turns the GOG patch off for that start only, so the game starts at the resolution you chose. Your `flame\config.toml` is not changed, and windowed mode and the GOG resolutions work exactly as before.
- The launcher no longer ships its own stand-in pictures for gem seams, magic items, Mana Vaults, neutral creatures and the Maiden of the Nest. The original game icons are used as before; an item without one is shown by its name.

Nothing changed in the computer Keepers' behaviour or in the profiles.

## Recommended resolution: 1920x1440 at most

- **1920x1440 (4:3) is the highest full screen resolution we tested that shows the whole interface.** Above it, the bottom of the in-game panel is partly cut off.
- **4K (3840x2160) starts, but is not stable.** During play, especially when you move the camera or open the options menu, the game can crash in Flame's software renderer: its texture cache runs out at very large resolutions. The same crash happens with Flame alone, without AAO.

The launcher still lets you pick any resolution; for now we recommend 1920x1440 or lower.

## Updating

Extract the archive over your existing installation and open `Advanced_AI_Overhaul.exe` once; your settings are kept. A new installation works as described in the [README](https://github.com/GeroyAnekdotov/DK2-Advanced-AI-Overhaul#readme).

## Feedback

Please report bugs and ideas on the [Issues](https://github.com/GeroyAnekdotov/DK2-Advanced-AI-Overhaul/issues) page.

## Download

- `DK2_Advanced_AI_Overhaul_0.9.1.zip`
- SHA-256: `361DB1F2DFCD0C17A55DE13FDD11F511B829FA23749DDEEAFA8449ECC2312227`

Created and maintained by GeroyAnekdotov. Built on Flame by DiaLight.

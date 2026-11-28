# Echo

Macro recorder / replay bot for Geometry Dash **2.2091**, ported to the Geode SDK **6.0.0**.

## Features

- **Record & replay** – inputs are stored per physics tick (GD 2.2 runs physics at a fixed 240 TPS), so playback does not depend on your FPS.
- **Both players + platformer** – jump / left / right buttons for player 1 and 2 are recorded.
- **Frame stepper** – freeze the level and advance exactly one tick at a time.
- **Speedhack** and **FPS bypass** with an on/off checkbox and a text box.
- **Tabs**: Global, Player (icon bypass, noclip, no death effect), Level (no shake), Labels (replay watermark, tick counter), Config.
- **Macro manager** – save, load and delete macros from inside the game.
- **Import** – `.txt` plain-text macros (the format of the old Echo, any FPS), Mega Hack style `.json`, and native `.echo`.

## Usage

Open the menu from the **Echo** button in the pause menu or with the keybind (default `Alt+E`).

| Action | Default key |
| --- | --- |
| Open menu | `Alt+E` |
| Toggle record | `Alt+R` |
| Toggle replay | `Alt+P` |
| Toggle frame stepper | `V` |
| Step one frame | `C` |

Recording and replay start from the **next level restart** (frame 0). Macros are stored in the mod's save folder under `macros/`.

## Credits

Based on the original Echo bot for Geometry Dash 2.1. This version is a rewrite of its core for GD 2.2 / Geode.

# Changelog

## v2.6.1
- Speedhack rewritten: it now scales time inside a CCScheduler::update hook (the usual way), so it can't be reset by the game.
- Speedhack works while recording; macros always replay at normal speed (speedhack is ignored during Replay and window counting).

## v2.6.0
- New liquid glass blue look for all Echo menus: frosted panel with glow, bright rim and gloss, glass buttons, glass tabs and checkboxes.
- FPS label now measures real rendered frames (updates twice a second) and reads `FPS: 57`.
- CPS label shows `now/avg/max CPS`, attempts show `ATT n` (same style as the Window HUD).

## v2.5.1
- Window counter: Count now closes the menus and resumes the level by itself.
- Checkpoint clock is restored by hand after loading (fixes counting stopping right away); failures are shown on screen with the reason.
- Replay toggle keeps its state after counting.
- mod.json: `gd.android`, plain `6.0.0` versions.

## v2.5.0
- Window counter: optional **Sub-tick (exp.)** mode measures the window edges to 1/16 of a tick (decimal windows like 2.483) by splitting the physics tick around the moved click.
- **Window Markers**: a ring and the window number drawn at every counted click inside the level.
- Window ms/Hz, bands and results now use the decimal window.
- Labels tab uses three columns (shorter names) to fit all labels.

## v2.4.1
- Labels: **Window Bands** (rainbow table of how many passed inputs fall in each window size: 0-1, 2, 3, 4, 5-6, 7-8, 9-12, 13-16, 17-24, 25+) and **Window ms / Hz** (top right, window of the next input in milliseconds and Hz). Both need counted windows (Window tab -> Count).

## v2.4.0
- New **Window** tab: frame window counter. For every click of the loaded macro it re-simulates from a checkpoint with the click moved earlier/later and reports how many ticks of room the click has (e.g. -2..+3 = 6 frames).
- Settings: Range (ticks to test each way) and Survive (ticks the player must stay alive after the moved click). Results can be paged, cleared and exported to JSON.
- Labels: "Next Input Window" shows the window of the upcoming click while replaying.

## v2.3.0
- EchoBot watermark is locked on; turning it off needs a premium code (new Code tab, "Buy a Code" / "I Have a Code" popup).
- Recordings are auto-saved when they end (level complete, quit or Record stopped) and named after the level.
- Experimental TPS Bypass (checkbox + text box) in the Global tab.
- tools/gen_code.py generates premium codes.

## v2.2.0
- Player tab: Safe Mode (blocks saving progress/percentages).
- Level tab: No Mirror Portal, Show Hitboxes, Hide Attempts, Hide Progress Bar, Hide Percentage.
- Labels tab: FPS, CPS, click count, attempts, level time, level name, level ID and a cheat indicator (top-left, 50% opacity).

## v2.1.0
- New tabbed menu (Global / Player / Level / Labels / Config) with a tab bar at the bottom.
- Speedhack and FPS bypass moved from the mod settings into the menu: checkbox + text box (no slider).
- Player tab: Icon Bypass, Noclip, No Death Effect. Level tab: No Camera Shake.
- Labels tab: replay watermark ("EchoBot", 50% opacity, under the percentage), tick counter, REC indicator.
- Removed the in-level Echo button; open the menu from the pause screen or with the keybind (default `Alt+E`).
- Cleaner macro list (no more overlapping rows).

## v2.0.0
- First Geode release: port of Echo to Geode SDK 6.0.0 and Geometry Dash 2.2091 (Windows, Android32, Android64).

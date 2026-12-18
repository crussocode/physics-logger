# Physics Logger (Geode mod)

Writes the real game's physics data to CSV so a port can be built from facts instead of guesses.

## Build (easiest: GitHub builds it for you)
1. Make a free GitHub repo, upload everything in this folder (keep the .github folder).
2. Go to the repo's **Actions** tab, open the latest "Build Geode Mod" run, download **Build Output**.
3. Put `anthony.physics-logger.geode` into `Geometry Dash/geode/mods/` and start the game.

If the build complains about the GD version, change `"gd": {"win": ...}` in mod.json to your game's version.

## Build locally (optional)
Install the Geode CLI and SDK, then `geode build` in this folder.

## Use
1. Open KOCMOC (layout mode copy is fine), play from the start. Dying/restarting is fine; each attempt gets its own files.
2. For a perfect recording, play your macro with Mega Hack (the logger sees the same ticks).
3. Files appear in `Geometry Dash/geode/mods/anthony.physics-logger/save/`.
   Send me: `objects.csv`, `meta.csv`, `deaths.csv`, and the `ticks_`, `moving_`, `inputs_`, `events_` files of your best attempts.

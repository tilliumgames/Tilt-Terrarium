# Tilt Terrarium (3DS homebrew)

A tiny living world on your 3DS. Top screen = a 3D glass-box diorama, bottom screen = your toolbox.

## Controls
- **Tilt the console**: peek around the scene (parallax). **Y** = recenter tilt.
- **3D slider**: adds real stereoscopic depth.
- **Stylus on bottom screen**: Raise / Dig the ground (hold), Plant (tap; tap the Plant button again to change flower/tree/shroom), Critter (tap to hatch one).
- **L / R**: switch tool. **SELECT**: preview noon / dusk / night. **START**: save & quit.
- **Blow into the mic**: wind. **Shake**: critters get scared. **Tap/drag**: they get curious. **Leave it alone**: they fall asleep.
- Day/night follows the console clock. Critters eat ripe plants, and happy pairs hatch babies with mixed genes.
- Progress is saved to `sdmc:/3ds/TiltTerrarium/save.bin` (every 30 s and on quit). When you come back after a while, the world fast-forwards.

## Building the .cia (no tools needed on your PC except one of these)
1. **GitHub (easiest, works on any PC):** create a GitHub repo, upload this whole folder, open the *Actions* tab, run **Build CIA**, download the `TiltTerrarium` artifact (contains the .cia and .3dsx).
2. **Docker:** run `./build.sh` in this folder.
3. **Manual:** install devkitPro + `3ds-dev`, put `makerom` and `bannertool` in `tools/bin/`, run `make cia`.

## Installing
Copy `TiltTerrarium.cia` to your SD card, open **FBI** on the 3DS -> SD -> select the file -> *Install and delete CIA* (or just *Install*).
Or copy `TiltTerrarium.3dsx` to `sdmc:/3ds/` and launch from the Homebrew Launcher.

## Tweaks
If tilt feels backwards, set `TILT_SIGN` to `-1.0f` at the top of `source/main.c`.

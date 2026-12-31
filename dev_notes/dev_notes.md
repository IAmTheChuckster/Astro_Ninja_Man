# developer notes — Astro Ninja Man CV1000

How this project works, why it is built this way, and what was found out along the way. Build, run and test commands are in `src/cv1000/README.md`; the list of changes to the game is in the main `README.md`.

## Current State (Build 13)

Astro Ninja Man DX runs on the CV1000-D through an NES core (`src/nes/`) and a board layer (`src/cv1000/`). Its sound is recorded from the game's own sound driver while patching (`src/sound/`) and played by the YMZ770.

Tested in MAME 0.289. On MiSTer, Build 5 was the first to boot (12/31/2026), and the TEST button is confirmed. Never tried on a real board.

## Files In and Out

- **Inputs:** `dsmbl.zip` and `Astro Ninja Man DX.nes` (CRC32 `63f66b7c`), in `roms/` for `patch.py`.
- **`u2`:** copied as it is; the game does not use it.
- **`u4`** (CPU byte order): program at 0, `.nes` file at `0x100000`, `FPGA` + length + firmware at `0x300000`. The blitter FPGA firmware comes from `0x2C60` in the original `u4`.
- **`u23` + `u24`:** 8 MB of YMZ770 recordings at 32 kHz, 8.33 of 8.39 million bytes used, so new sounds need stronger compression (`amm.h`: `TOP_BAND` and the masking offsets) first. The rate applies to the whole chip, so every recording must use it. Made by `src/sound/convert.c`, compiled to `src/sound/sound.wasm`. The web page has a copy inside and `patch.py` runs it with Node.js, so both make identical files.
- **The `.mra` decides** the output zip's name, the part names and the CRCs. `index.html` holds a copy of it.

## Making a Build

`python src/patch.py --release` compiles, then updates the `.mra`, `index.html`, `src/program.bin`, `src/sound/sound.wasm` and the root `patch.py` (a copy of `src/patch.py`; never edit it).

- **The build number only goes up when the game itself changes.** Web page, patcher and docs changes stay in the current build; the script checks this by the output files' CRCs. Number and date (MM/DD/YYYY) are in the `.mra` `<name>`.
- **Before publishing,** run the tests, and check that the web page and `patch.py` make files with the same names and CRCs.
- **Afterwards,** update the QOL Changes list in `README.md` and these notes.
- **Never commit ROM data,** built ROMs, or Cave's firmware.
- **Temporary files** stay inside the repo, in `work/` (git-ignored).

## Hardware

- **MAME is more forgiving than the hardware.** The vblank interrupt is held off at power-on (blitter register `0x24`, bit 0) until the program clears it, and the YMZ770 ignores writes for 16 ms after reset. Run `tools/test_power_on.py` on every build, and check hardware questions against the core's source (`rtl/` in ikacore_CV1k), not only MAME's.
- **Blitter lists must be 64-byte aligned** (`list_mem` in `src/cv1000/hw.c` uses 1024). The core fetches 16 longwords per block from one SDRAM row; a list that crosses rows runs dry and leaves a black screen on MiSTer, with nothing wrong in MAME.
- **A looping YMZ770 channel repeats the phrase it was started with** on MiSTer; MAME reads the phrase register again. So never queue a phrase behind a looping one. Looping songs are started by a sequence in the sound ROM (`sequence()` in `src/sound/convert.c`): intro on one channel, loop on the next, to the sample.
- **Core simulation:** `work/verilator/` (git-ignored) runs a `u4` on ikacore_CV1k itself with Verilator 5.020. `buildf.sh` builds it, `mkrom.py` makes a ROM that skips the long firmware load, `run/gof.sh` runs it and saves pictures, and `ymz/` runs the sound chip alone. One game second takes over 6 minutes. That Verilator version mishandles `[~bk_sel]` in `blit_draw.sv`; `rtlfix/` has the workaround.

## Sound

- **Numbers:** 0 to 18 are songs, 19 to 39 effects. Recording 2n is a song's intro and 2n+1 its loop; for an effect they are the driver's two effect tracks.
- **Channels:** 0-2 song, 3-4 effect track 1, 5 boss explosions, 6-7 effect track 2. On the NES an effect silenced music voices; here nothing does.
- **Hook:** `game.c` replaces the JMPs of the driver's entry table (PRG bank 62, `$8000` to `$8009`) with opcode 2 in the RAM copy of the ROM; `sound.c` handles the calls. The driver still runs, unheard, because the game reads its state.
- **Boss explosions:** sounds 25 and 31 skip the driver's priority rule. On the NES they use only the noise track, where any later effect replaces them. A boss that is not beaten in time leaves without exploding (seen with the skull); boss health seems to be `$038C`.
- **Boss warning fade:** every warning sign is one boss script (bank 45, `$B68B`; script pointer in `$0384`/`$0385`) that starts by stopping the song. `sound.c` recognises that stop and fades over 138 frames instead; the boss song starts after 144. In the scripts, `F1 F9 7C 00` stops the song and `F1 F9 55 nn` plays sound nn.

## Picture

- **Sprite limit:** `NES_ALL_SPRITES` draws all 64 sprites instead of 8 per line. Only the picture changes, not the timing.
- **Stars:** `src/nes/stars.h`, built with `NES_STARS`. 88 stars in three layers at 1/4, 1/2 and 1 1/2 pixels per step; the game's own (sprites, attribute `$22`, tiles `$E1`-`$E7`) fall at 1 and 2. Drawn right after the backdrop, only over empty background tiles, only while the game shows its own stars in states 2 and 4. NES RAM is not touched.
- **PC builds:** `nes_host_all` has both options and `mods.c`, for `test_game.py`; `nes_host` is the plain core, for `compare.py` against Mesen.

## Changes to the Game

All in `src/nes/mods.c`, made to the RAM copy of the ROM at start-up. The game state is in `$B8`, its step in `$B9`, the stage number in `$0321` (1 to 4 = stages, 5 = Quick, 6 = a red stage not seen in normal play).

- **Five stages:** the game's own stage numbers stay as they are and are played in the order 1, 2, 5, 3, 4. Tables in unused space at bank 63 `$F620` convert to the position players see. The score table stores the position, 6 = all clear.
- **Credits and TEST:** `game_input()` sits between the cabinet and the NES pad. It counts credits, redraws the menu tiles in the title picture, and handles TEST: a flag at `$F690` that the main loop checks through `$F670`, which fades out and switches to Option. In the test sessions Select is the coin and Up + Down is TEST.
- **Ground in layers:** the table at `$F4A6` picks each stage's ground routine: `$F4B4` moves three strips at 1/2, 1 and 2 pixels per frame, `$F578` one piece at 2. Now all stages use the strips, and 2 and 5 have a fourth at 3 pixels. A split must fall on a plain line (white or blank), because the scroll changes in the middle of it. It costs the simulated NES about 5 more skipped game steps in 28 seconds, on top of the original's 59.

## Known Limits

- The wobbling mid-boss death runs at half speed for about 0.6 seconds; the picture is redrawn line by line there.
- Screen fades drop single frames (about 8 to 18 per 40 seconds in the test sessions) while tiles are redrawn in new colours.
- The game has only 64 sprites and at times uses them all.
- The driver's tempo speed-up, only seen in the sound test code, is not reproduced.
- A few pixels on the status bar's top line can differ from the original.

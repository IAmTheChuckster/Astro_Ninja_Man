# Astro Ninja Man DX for the Super Famicom

Everything for the Super Famicom version lives in this folder. `game/` is the game, `sound/` the sound chip's program and a ROM with only a sound player, `preview/` the first stereo mixes.

## What the game should be

The same as the Famicom version, except:

- Quick Game is stage 3, and the old stages 3 and 4 are 4 and 5, as in the CV1000 version.
- Layered ground, extra stars and the music fade at the boss sign, as in the CV1000 version.
- Stereo music (below), which effects do not cut off.

The title screen stays stock, with no INSERT COIN and no credits. Quick Game comes off its menu, because it is stage 3 now; Option stays.

- The title menu has SUPER FAMICOM SOUND where QUICK GAME was. It opens the stereo sound player.

- Every button fires.

## The game

```
python sfc/game/build.py
```

writes `sfc/Super Astro Ninja Man.sfc` (4 MB). It needs the same tools as the sound player, below.

- `python sfc/game/build.py --release` also updates the web patcher (`index.html`), which needs only the `.nes` file. It puts `web.js` there with the compiled code and the changed bytes, none of it original game data. `web.js` repeats the steps that use the game's own data, so a change to how `build.py` lays out the ROM or packs the drums has to be made there too; the page compares the CRC32 of the result.
- `build.py` turns the game's accesses to Famicom hardware into calls and lays out the ROM. `changes.py` makes the changes to the game itself; the five stages and the ground come from `src/nes/mods.c`, which both versions share.
- `game.s`: picture and interrupts. `sprites.s`: sprites. `audio.s`: sound. `driver.s`: a second copy of the game's sound driver that only plays the songs. `menu.s`: the sound player. `stars.py`: the extra stars, one free background layer for each speed.
- ROM banks: `$80-$BF` code, `$C0-$D7` graphics, `$D8` sound code, `$D9-$F6` drums, `$F7` songs' driver, `$F8` sound player and stars, `$F9` sprite drawing.
- Bank `$80` has the cartridge header at `$FFC0-$FFFF`, so code added to PRG bank 63 cannot go there.
- The songs and their fade get a beat with every picture, from the interrupt (`beat`, `audio_beat`), so they keep their tempo when the game slows down. Effects stay with the game's steps. Only one routine may talk to the sound chip at a time, or the game hangs: `lock` counts those at work, and a beat or step that comes meanwhile waits (`beats`, `owed`).
- The sound code runs on its own stack: the game keeps its list of picture changes in the stack page, and deeper calls overwrote it.
- The drums of one song fill up to 36 KB of the sound chip's 64 KB. The next song's are sent while the game waits for the next picture. Two full sets do not always fit, so the rest of a boss's drums arrive during the fade, those needed first before the others.
- Stars only check for an empty pixel, so one can show through a black line inside a large boss.
- A dying boss bends the picture with an interrupt on every second line. That ran at a third of full speed here, so `wave` in `game.s` works out all 80 lines in the first interrupt.
- A frame's work must never start on top of an unfinished one: that overran the stack and broke the game for good (`working` in `game.s`). If the game falls behind it slows down, like the Famicom: every step gets its picture, none is skipped (skipping looked choppy).
- A picture is shown only when all its graphics are in video memory (`show`), or whole ninjas vanish for a moment. Until then the old picture stays and the game waits. `COMMIT` is the last line of the vertical blank on which showing may still begin. Graphics that the picture on screen uses are never overwritten.
- HDMA is switched on before the sending starts (`nmi`). Done after it, sending that ran into line 0 left the whole next picture black, about once in many minutes of play.
- Pause (`pause`) holds back the game's next step while the songs play on; `audio_hush` silences the effects, or one would hang on its last note; the demo has `$77` set and is left alone. `start_got` keeps a press that came while the game was too busy to look.
- `sprites.s` draws the 64 sprites without a loop, in its own bank; it keeps the last frame's graphics lookups where the banks did not change.
- The check of the 15 shots against each enemy took up to a fifth of a frame; `hits` in `game.s` does the same, faster.
- To judge speed, count passes through the game's main loop (`idle`), not `$B5`: that counter also runs on while steps are being lost.

## Stereo plan

- Pulse 1 goes left and pulse 2 right, at 80 % width (the far side is about 16 dB quieter). Triangle (bass), noise and samples (drums) stay in the centre.
- A pulse note below 200 Hz counts as bass and stays in the centre. That is decided once per note.
- A sample that ends or is cut off fades out over 2 ms, and the next one starts from zero, so neither clicks.

## Preview

`preview/stems.c` plays a song with the game's own sound driver and records each channel by itself. It uses `src/nes` and `src/sound/driver.h`. `preview/mix.py` mixes the channels to stereo.

```
gcc -O3 -ffast-math -fno-strict-aliasing -w -Isrc/nes -o work/sfc/stems sfc/preview/stems.c -lm
work/sfc/stems "roms/Astro Ninja Man DX.nes" 2 60 200 work/sfc/s2
python sfc/preview/mix.py work/sfc work/sfc/preview 2
```

## Sound player (step 1, done)

`sound/` builds a ROM that plays the game's songs and effects in stereo on the real sound chip.
It runs the game's own sound driver and turns what that writes to the NES sound chip into
settings of the Super Famicom's; `player.s` explains how.

```
python sfc/sound/build.py
```

- It writes `sfc/Sound Player.sfc`. Test ROMs go in `sfc/`; git ignores them because they hold the game's music.

- It needs your `.nes` file in `roms/`, and cc65 and gcc in WSL (cc65 unpacked in `work/cc65`).
- `Super Astro Ninja Man.mgl` starts the game on MiSTer: the `.mgl` goes in `_Super Famicom`, the ROM in `games/SNES`.
- Left and Right choose a sound, A plays it again, B stops it, X switches between stereo and mono.
- Key a drum voice off before reusing it, or the old drum clicks for 0.3 ms.

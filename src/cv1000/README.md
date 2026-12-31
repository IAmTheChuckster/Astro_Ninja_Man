# Astro Ninja Man on the CV1000-D

`../nes/` is a portable NES core for this one game; this folder is the board side. Tested in MAME 0.289 only, not on MiSTer or a real PCB.

## Build

Needs WSL Ubuntu with `gcc-sh-elf`, plus Python, Node.js and LLVM (clang with the wasm32 target) on Windows. From the repo root:

    python src/patch.py --release --mame

This takes `dsmbl.zip` and the NES ROM from `roms/`, compiles the program, converts the sound, raises the build number if it changed, and writes `work/out/astroninja1000.zip` and a MAME copy, `work/roms/dsmbl.zip`. Never commit those: they contain ROM data.

To test a change without making a new build (this set has a blank graphics ROM and the sound of the last `patch.py` run):

    wsl -d Ubuntu-24.04 -- make -C src/cv1000
    python tools/make_rom.py --nes "roms/Astro Ninja Man DX.nes" --fpga roms/dsmbl.zip

Without `--nes` the ROM shows the hardware test screen.

## Run

The game stands in for Deathsmiles MegaBlack Label. Checksum warnings are expected.

    cd emulators/mame
    ./mame.exe dsmbl -rompath ../../work/roms

`emulators/` is git-ignored. Start MAME from inside it so it finds its own settings.

Controls: button 1 = A, button 2 = B, start = Start, coin or service = one credit, TEST = Option.

## Tests

- `python tools/compare.py NAME COUNT`: the NES core on a PC against Mesen, RAM and pictures
- `python tools/test_game.py NAME COUNT`: this build in MAME against the PC core, plus speed
- `python tools/test_sound.py NAME COUNT`: logs the sound channels and records the audio in MAME
- `python tools/test_power_on.py`: start-up steps that MiSTer and the real board need but MAME does not check
- `tools/test_boot.lua`: boot, frame rate and inputs on the test screen

`tools/nes_host.c` is the PC version of the core that the first two use.

## Files

- `crt0.S`, `link.ld`: power-on setup, interrupt entry, memory layout; status block for the tests at `0x8C000800`
- `hw.c`, `cv1000.h`: FPGA loader, blitter, registers
- `game.c`: runs the core; keeps coloured tiles in video memory and draws with the blitter
- `sound.c`: plays the recordings from `../sound/` when the game calls its sound driver
- `testscreen.c`: hardware test screen

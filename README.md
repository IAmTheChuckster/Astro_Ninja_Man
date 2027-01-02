# Super Astro Ninja Man

A port of Astro Ninja Man DX (Famicom) to the Cave CV1000-D arcade board and the Super Famicom.<br>
This repository holds only source, tools and notes. **No ROM data is included**; you patch your own legally owned dump.

## About

Why did I make this? Because it's fun and for my own personal research to see the capabilities of Claude.<br>
While Claude was used I put effort in making sure there are balanced gameplay.<br>
I did all the testing and planning.

## QOL Changes

- **Five stages in one game:** Quick Game is now stage 3 of the Normal Game, and the old stages 3 and 4 are stages 4 and 5. There is one score table instead of two.
- **Coin operated:** the title screen shows INSERT COIN TO START, then NORMAL GAME once a coin is in. Each game uses one credit.
- **Option on the TEST button:** press TEST at any time to open Option, and again to leave. Pressing it during a game ends that game. You can start from any of the five stages there.
- **No sprite flicker:** the NES limit of 8 sprites on a line is gone, so characters and shots no longer blank each other out.
- **Music is never cut off by sound effects:** they play on separate channels.
- **Boss explosions always play in full:** other sound effects can no longer cut them off.
- **Clearer sound:** music and effects are recorded at 32 kHz, twice the rate of earlier builds.
- **More stars:** three extra layers fall behind the game at different speeds, in each stage's colours.
- **Boss warning:** the music fades out slowly when the sign appears, instead of stopping dead.
- **Layered ground on every stage:** the ground of stages 2, 3 and 4 now scrolls in strips at different speeds, as it already did in the others.

## Super Famicom

In development: the game runs from the title to the ending in emulators, with everything below. It also plays on a MiSTer; it has not been tried on a real console yet. The web patcher makes it from your `.nes` file alone.

- **Stereo music:** the two melody channels are spread wide left and right, while bass and drums stay in the centre.
- **Music during effects:** sound effects no longer cut off parts of the music.
- **Clean drums:** every drum sample fades out over 2 ms, so none of them click.
- **Boss warning:** the music fades out when the sign appears.
- **Five stages in Normal Game:** Quick Game is now stage 3, and the old stages 3 and 4 are 4 and 5.
- **Super Famicom Sound:** a sound player on the title menu, where QUICK GAME was. Choose any song or effect, play or stop it, and switch between stereo and mono. The rest of the title screen stays as on the Famicom, with no INSERT COIN.
- **Layered ground on every stage** and **extra background stars** in layers, as in the CV1000 version.
- **Less flicker:** the Super Famicom shows 32 sprites on a line instead of 8.
- **Every button fires:** A, B, X and Y all do the same.
- **Pause:** Start pauses the game while the music plays on, and Start again goes on.

## Patching the game

### Web Patcher

Open the **[Web Patcher](https://iamthechuckster.github.io/Super_Astro_Ninja_Man/)** (`index.html`) and drop in your files. It checks them, then lets you download the game:

- **Super Famicom:** needs `Astro Ninja Man DX.nes`. You get `Super Astro Ninja Man.sfc` and the `.mgl` that starts it on MiSTer.
- **CV1000:** needs `dsmbl.zip` (Deathsmiles MegaBlack Label) as well. You get `astroninja1000.zip` and the matching `.mra` for MiSTer.

Everything runs in your browser; nothing is uploaded.

### With Python

Put `dsmbl.zip` and `Astro Ninja Man DX.nes` in `roms/` and run `python patch.py`. It needs [Node.js](https://nodejs.org) to convert the sound. It writes the same CV1000 files as the web patcher to `work/out/`.

## Testing

Tested with MAME 0.289 and its music with a simulation of the MiSTer core's sound chip. It has not been tried on a real board<br>

## Credits

- [IAmTheChuckster](https://github.com/IAmTheChuckster) — project, testing
- [Claude](https://claude.ai) (Anthropic) — reverse engineering and web patcher code
- [ika-musume](https://github.com/ika-musume/ikacore_CV1k) — MiSTer CV1000 core

## AI Usage
Get a tissue

## Disclaimer

This repository contains a fan-made patch for research and technical analysis. The repository does not intentionally distribute the original game ROM, executable, or game assets. Users must obtain their own copy of the original game. This project is unofficial and is not affiliated with, endorsed by, or authorized by the developers of Astro Ninja Man or by Cave. All rights to the original game and its associated intellectual property remain with their respective rights holders. No license to third-party copyrighted material is granted by this repository.

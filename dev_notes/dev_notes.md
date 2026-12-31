# developer notes — Astro Ninja Man CV1000

Everything needed to rebuild this project, understand why it is built this way, and keep it updated. Add to this file whenever a patch, tool or finding changes (see [Keeping these notes updated](#keeping-these-notes-updated)).

## Current State (Build 12)

Astro Ninja Man DX runs on the CV1000-D through an NES core (`src/nes/`) and a board layer (`src/cv1000/`). Its sound is recorded from the game's own sound driver while patching (`src/sound/`) and played by the YMZ770. Tested in MAME 0.289 and in a simulation of the MiSTer core. Build 5 is confirmed to boot on MiSTer (12/31/2026), with its music stuck on the intro. The music fix in Build 6 and full-speed play are not confirmed there yet.

- **Inputs:** `dsmbl.zip` (`u2` copied as it is and unused by the game; the blitter FPGA firmware is taken from `u4` at `0x2C60`; `u23` and `u24` are checked, then replaced) and `Astro Ninja Man DX.nes` (CRC32 `63f66b7c`).
- **Output `u4`** (CPU byte order): program at 0, `.nes` file at `0x100000`, `FPGA` + length + firmware at `0x300000`.
- **Output `u23` + `u24`:** 8 MB of YMZ770 recordings, 7.3 MB used. Made by `src/sound/convert.c`, compiled to `src/sound/sound.wasm` and run by both patchers (the web page has a copy inside; `patch.py` uses Node.js), so both make identical files.
- **Sound numbers:** 0 to 18 are songs, 19 to 39 effects. Recording 2n is a song's intro and 2n+1 its loop; for an effect they are the driver's two effect tracks. The song has channels 0 to 2, the effect tracks 3 to 5 and 6 to 7. On the NES an effect silenced music voices; here nothing does.
- **Sound hook:** `game.c` replaces the JMPs of the driver's entry table (PRG bank 62, `$8000` to `$8009`) with opcode 2 in the RAM copy of the ROM; `sound.c` handles the calls. The driver still runs, unheard, because the game reads its state.
- **MAME:** test as `dsmbl` (`python src/patch.py --mame` writes `work/roms/dsmbl.zip`).
- **New build:** `python src/patch.py --release`. It compiles, raises the build number if any output file changed, and updates the `.mra`, `index.html`, `src/program.bin`, `src/sound/sound.wasm` and the root `patch.py`. Then add the README entry. The `.mra` `<name>` holds the date (MM/DD/YYYY) and build number, e.g. `(12/31/2026 B4)`. A new build is only made when the game itself changes; web page, patcher and docs changes stay in the current build.
- **MAME is more forgiving than the hardware.** The vblank interrupt is held off at power-on (blitter register `0x24`, bit 0) until the program clears it, and the YMZ770 ignores writes for 16 ms after reset. Build 3 failed on MiSTer because of the first. Run `python tools/test_power_on.py` on every build, and check hardware questions against the core's source (`rtl/` in ikacore_CV1k), not only MAME's.
- **Blitter lists must be 64-byte aligned** (`list_mem` in `src/cv1000/hw.c` uses 1024). The core fetches 16 longwords per block from one SDRAM row; Build 4's list was only 32-byte aligned, so blocks crossed rows and the fetch ran dry: black screen on MiSTer, nothing wrong in MAME.
- **A looping YMZ770 channel repeats the phrase it was started with** on MiSTer; MAME reads the phrase register again. So never queue a phrase behind a looping one. Looping songs are started by a sequence in the sound ROM (`sequence()` in `src/sound/convert.c`): intro on one channel, loop on the next, to the sample. `work/verilator/ymz/` (git-ignored) runs the core's sound chip alone.
- **Boss warning fade (Build 7):** every warning sign is one boss script (bank 45, `$B68B`; script pointer in `$0384`/`$0385`) that starts by stopping the song. `sound.c` recognises that stop and fades over 138 frames instead; the boss song starts after 144. In the scripts, `F1 F9 7C 00` stops the song and `F1 F9 55 nn` plays sound nn.
- **Sprite limit (Build 7):** `NES_ALL_SPRITES` (set for the board build) draws all 64 sprites instead of 8 per line. Only the picture changes, not the timing. The PC build `nes_host_all` has it and `mods.c` too, for `test_game.py`; `compare.py` against Mesen uses the build with the limit.
- **Ground in layers (Build 8):** `src/nes/mods.c` holds all changes to the game itself; they are made to the RAM copy of the ROM at start-up. The stage number is `$0321` (1 to 4 = stages, 5 = Quick, 6 = a red stage, probably the extra one). The table at `$F4A6` picks each stage's ground routine: `$F4B4` moves three strips at 1/2, 1 and 2 pixels per frame (stages 1, 4, 6), `$F578` one piece at 2. Now all use the strips, and 2 and 5 have a fourth at 3 pixels. A split must fall on a plain line (white or blank), because the scroll changes in the middle of it. The extra split costs CPU time on the simulated NES: about 5 more skipped game steps in 28 seconds, on top of the original's 59.
- **Five stages, credits, TEST (Build 9):** also in `src/nes/mods.c`. The game's own stage numbers in `$0321` stay as they are (Quick is 5) and are played in the order 1, 2, 5, 3, 4; tables in unused space at bank 63 `$F620` convert to the position players see. The score table stores the position, 6 = all clear. `game_input()` sits between the cabinet and the NES pad: it counts credits, redraws the menu tiles in the title picture, and handles TEST. TEST works in every game state (Build 10; before, not during a game): it sets a flag at `$F690` that the main loop checks through `$F670`, which fades out and switches to Option. In the test sessions Select is the coin and Up + Down is TEST. Game states are in `$B8`, steps in `$B9`.
- **Boss explosions (Build 11):** sounds 25 and 31 play on channel 5, which nothing else uses, and skip the driver's priority rule. On the NES they use only the noise track, where any later effect replaces them. Channels: 0-2 song, 3-4 effect track 1, 5 explosions, 6-7 effect track 2. Boss health seems to be `$038C`; a boss that is not beaten in time leaves without exploding (seen with the skull).
- **Stars (Build 12):** `src/nes/stars.h`, built with `NES_STARS`. 88 stars in three layers at 1/4, 1/2 and 1 1/2 pixels per step; the game's own (sprites, attribute `$22`, tiles `$E1`-`$E7`) fall at 1 and 2. Drawn by the blitter right after the backdrop, only over empty background tiles, only while the game shows its own stars in states 2 and 4. NES RAM is not touched.
- **Core simulation:** `work/verilator/` (git-ignored) runs a `u4` on ikacore_CV1k itself with Verilator 5.020. `buildf.sh` builds it, `mkrom.py` makes a ROM that skips the long firmware load, `run/gof.sh` runs it and saves pictures. About 0.27 million clocks per second, so one game second takes over 6 minutes. That Verilator version mishandles `[~bk_sel]` in `blit_draw.sv`; `rtlfix/` has the workaround.
- **Known limits:** the wobbling mid-boss death (session `boss_quick`, frames 3483 to 3520) takes about 20% too long per frame, so it runs at half speed for about 0.6 seconds; the picture is redrawn line by line there. The game itself has only 64 sprites and at times uses them all. the driver's tempo speed-up (only seen in the sound test code) is not reproduced. Screen fades drop single frames (about 9 to 19 per 40 seconds in the test sessions) while tiles are redrawn in new colours. A few pixels on the status bar's top line can differ from the original.
- **Next:** the extra stage as stage 3 of 5.

Build and test details are in `src/cv1000/README.md`. The checklist below is the original template's.

### File Locations & Responsibilities

| File | Location | Role |
|------|----------|------|
| `index.html` | `[repo]\index.html` | **Primary patcher (web)** — browser-based UI + patching logic. Starts as a reference copy from another project. |
| `patch.py` | `[repo]\patch.py` | **Python CLI patcher** — **required for every project**, from Build 1. Implemented in `src/patch.py` and deployed to repo root. Must mirror `index.html` exactly (same constants, patch table, interleave/checksum logic) and produce an output ZIP with the same filenames and CRCs; any divergence is a bug. The ZIPs themselves do not need to be identical. Supports `--write-web` to regenerate `index.html`'s CONFIGURATION block from the `.mra` and patch data. Ships as an empty file. |
| `mister/[game].mra` | `[repo]\mister\` | **MiSTer core definition** — the real file is placed here before the project starts (see [MRA as Source of Truth](#mra-as-source-of-truth)). `example.mra` is only there for GitHub; do not use it as a source for the game. |
| `dev_notes/dev_notes.md` | `[repo]\dev_notes\` | **These notes.** |
| `src/` | `[repo]\src\` | **Patch scripts you create** (CLI patcher, helpers, patch generators). Tracked in git. Not for ROM files. |
| `roms/` | `[repo]\roms\` | **Source romset.** Git-ignored. |
| `.claude/` | `[repo]\.claude\` | Claude temp/work files. Git-ignored. |
| `work/` | `[repo]\work\` | Your scratch folder. Git-ignored. |

## Starting a New Project

Start with the game's real `.mra` in `[repo]\mister\` and a reference web patcher from another project as `index.html`. Every game-specific value in that patcher belongs to the other game until you replace it, so work through this whole list. The constants named below live in the CONFIGURATION section at the top of `<script id="core">`.

1. **Check the `.mra`** — confirm the real core definition is in place and read the game name, ROM list, CRCs and `<rom zip="...">` from it. Also review the reference patcher's logic (interleave, footer, checksums, EEPROM handling), not just its constants, since it was written for a different game.
2. **Set the identity constants** — `GAME_NAME`, `GAME_SHORT`, `ROMSET_NAME`, `PATCHED_ZIP_NAME` (must equal the `.mra` `<rom zip="...">` value), `MRA_NAME` (must equal the `.mra` filename).
3. **Set `BUILD = 1`** — the template ships at `0`.
4. **Fill `FILES`** — name, size and CRC32 for each file in the original romset.
5. **Fill `PATCHED`** — the files that get patched, and `OUT_NAMES` — their renamed output names.
6. **Fill `PATCHES`** — byte-level patches as `[address, old hex, new hex, description]`. Add `FOOTER` and `CHECKSUM_FILL` if the game needs them.
7. **Set `MRA_TEMPLATE`** — a direct copy of the `.mra` file content.
8. **Implement `patch.py`** — see the file table above.
9. **Update the `.mra` `<name>`** — date and build number (see [MRA Date Field](#mra-date-field)).
10. **Add the source romset** to `[repo]\roms\` and run [Testing](#testing).
11. **Update `README.md`** — project details (game, patch description, MAME version tested), and replace the template bullets in Change Notes with a **Build 1** entry.
12. **Update this file's** current-state sections.

## Patcher Notes

- **File matching is by CRC32 + size, not by name.** The `.mra`'s part names generally differ from the source romset's file names — for example, a `cv1k` `.mra` may name its parts `cv01-u34fever.bin` while the MAME source ships `cv01-u34.bin`. `index.html`'s `pickEntries()` already falls back to a CRC match for exactly this case; `patch.py` must match that behaviour.
- **Names inside the output ZIP come from the `.mra`**, not from the source romset. That is what makes MiSTer able to find the parts. In the current design this is the `OUT_NAMES` map (source name → `.mra` part name).

## Testing

Run this on every project once `index.html` and `patch.py` are updated for the game.

**Phase 1: source ROM (before any patching)**

1. **Place the source romset** (`<romset>.zip`) in `[repo]\roms\`.
2. **Copy it** to `\\wsl$\Ubuntu-24.04\home\mame_dev\mame\roms\`.
3. **Run headless MAME** as `mame_dev`, using a build suited to the target hardware (PowerShell equivalent available):
   ```bash
   wsl -d Ubuntu-24.04 -u mame_dev /home/mame_dev/mame/bin/<mame_binary> <romset_name> -rompath /home/mame_dev/mame/roms -skip_gameinfo -str 10 -video none -sound none
   ```
4. **Confirm it boots and runs** — this proves the romset and MAME setup are good.

**Phase 2: patched ROM**

5. **Open `index.html`** in a browser, load the romset, check all files pass CRC/SHA-1, and download the complete romset.
6. **Run `python patch.py`** on the same source; its output ZIP must hold the same filenames and CRCs as the web patcher's.
7. **Rename for MAME** — see [Output Naming](#output-naming--build-number).
8. **Copy the renamed ZIP** to the WSL MAME roms folder and run it with the MAME setname, not the `.mra` `<setname>`.
9. **Compare to the `.mra`** — CRCs, ROM names and interleave structure match, and the gameplay patches work.
10. **Regression test** — compare source and patched behaviour (scores, mechanics, etc.), and check that MiSTer loads the `.mra` against the output ZIP.

## Patch Update Workflow

When a new patch or patcher change is made:

1. **Update `index.html`** — `FILES`, `PATCHES`, `PATCHED`, `OUT_NAMES`, `MRA_TEMPLATE`, `BUILD`, `FOOTER`, `CHECKSUM_FILL`
2. **Update `patch.py`** — apply identical changes
3. **Update `mister/[game].mra`** — keep in sync with `MRA_TEMPLATE` (CRCs, `<name>` date/build)
4. **Increment `BUILD`** — only if the game itself changed (`--release` does this); both patchers get the new number
5. **Verify** — run [Testing](#testing)
6. **Commit** — see [Commit discipline](#commit-discipline)
7. **Update `README.md` Change Notes** — add a Build entry
8. **Update this file's** current-state sections

## Output Naming & Build Number

- **Output ZIP:** named **exactly** from the `.mra` `<rom zip="...">` attribute (e.g. `dfeveronfever.zip`), with no suffixes, prefixes or build numbers. `PATCHED_ZIP_NAME` must match it, or MiSTer will not pick up the file.
- **Internal ROM names:** renamed to match the `.mra` `<part name="...">` entries (e.g. `cv01-u34.bin` → `cv01-u34fever.bin`).
- **Compression:** Deflate. The browser's default level, as used by the template's `zipItems()`, is acceptable; it does not need to be maximum or match the source ZIP.
- **MAME renaming:** MAME expects the original romset ZIP name and internal file names. Before testing in MAME, rename the output ZIP back to the MAME romset name, and its internal files too (e.g. `cv01-u34fever.bin` → `cv01-u34.bin`).
- **Output MRA:** `[game].mra`, updated each build.
- **`BUILD` constant:** starts at `0` (template) and goes up by 1 only when the game itself is modified, not for patcher or web page changes. Used only in the MRA `<name>` field and patcher UI.

## Rules

### Path Conventions (Repo-Relative Paths Only)

**All temporary and work folders live inside the repo, and repo files are referred to with repo-relative paths.** `[repo]` means the root of this repository, wherever it lives on the current machine; it is not a literal folder name.

| Rule | Correct | Wrong |
|------|---------|-------|
| Write temp/work output inside the repo | `[repo]\work\` | `d:\repo name\work\` |
| Reference a repo file in notes, docs, code or prompts | `[repo]\index.html` | `D:\GitHub\Arcade_Template\index.html` |
| Reference a repo folder | `[repo]\mister\` | `C:\Users\<you>\...\mister\` |

- **Reason:** the template is cloned into different folders on different machines, and a hardcoded path breaks it.
- **Temp/work files** go under `[repo]\.claude\` or `[repo]\work\` and are never committed.
- **In code,** resolve paths relative to the script's own location (e.g. `Path(__file__).parent / "roms"`), never the current working directory.
- **Exception:** external toolchain paths, such as the WSL MAME install, stay as written.

### MRA Date Field

All projects use the **current system date**, updated on every build. The **date format is decided during the project**; once chosen, use it consistently (e.g. `[game] (<date> Build N)`). If the patcher reads the date back from the `<name>` (the template's `mraDate()` expects `YY/MM/DD`), update that code to match.

### CRC Synchronization

When patchers produce files with new CRCs, update the `.mra` `<part>` entries to the same values. They describe the post-patch ROM files.

### MRA as Source of Truth

The `.mra` is the authoritative source for:

- Game name, manufacturer, year, category, rotation, MAME version
- Button mappings, DIP switch definitions
- ROM interleave structure, memory maps, part names and CRCs
- NVRAM/high-score configuration
- Output ZIP filename

Take patcher constants (`PATCHED_ZIP_NAME`, `MRA_NAME`, `MRA_TEMPLATE`) from the `.mra`; don't invent them separately.

## Keeping These Notes Updated

| Source | Holds | Audience |
|------|-------|----------|
| `README.md` → **Change Notes** | Concise changelog | Someone browsing the repo on GitHub |
| Commit history (`git log`) | Engineering record: what changed, why, gotchas | Someone taking over, or you returning months later |
| This file | The project *as it stands*: structure, paths, workflow, findings | Anyone working on it today |

Don't duplicate content between them.

**Ignore the template's own commits.** Commits made to the Arcade Template repo are not part of any game project's history; don't read them as build records. A project's history starts with its own first commit.

**README Change Notes entry format:**

```
### Build <N> — <date>

- What changed
- Why it changed
```

### Commit discipline

- **One build = one logical commit** where practical. If a build needs several, name the build number in each.
- **Commit messages** state *what* changed in the subject and *why* in the body, including gotchas.
- **Never commit ROM data.** Only `roms/keep` is tracked, so the folder survives a clone.

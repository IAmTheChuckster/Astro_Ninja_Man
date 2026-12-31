"""Check what the real board and MiSTer insist on at power-on but MAME does not.

  python tools/test_power_on.py [ROMPATH]      (default work/roms)

- The vblank interrupt is held off (register 0x24, bit 0) until the program
  releases it. Releasing it only inside the interrupt handler is too late.
- The sound chip ignores writes for 16 ms (one frame) after its reset ends.
"""
import pathlib, re, subprocess, sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
rompath = pathlib.Path(sys.argv[1] if len(sys.argv) > 1 else ROOT / "work/roms").resolve()
d = ROOT / "work/power_on" / rompath.name
d.mkdir(parents=True, exist_ok=True)
r = subprocess.run([ROOT / "emulators/mame/mame.exe", "dsmbl", "-noreadconfig", "-rompath", rompath, "-video", "none",
                    "-sound", "none", "-nothrottle", "-skip_gameinfo", "-seconds_to_run", "30", "-autoboot_delay", "0",
                    "-autoboot_script", ROOT / "tools/test_power_on.lua"], cwd=d, capture_output=True, text=True)
m = re.search(r"RESULT\s+(-?\d+)\s+(\d+)", r.stdout)
if not m:
    sys.exit("no result\n" + r.stdout[-400:] + r.stderr[-400:])
release, frames = int(m[1]), int(m[2])
print("PASS" if release == 0 else "FAIL", "vblank interrupt released by the start-up code")
print("PASS" if frames >= 3 else "FAIL", f"sound chip given about {frames} frames to start (needs more than 1)")
sys.exit(not (release == 0 and frames >= 3))

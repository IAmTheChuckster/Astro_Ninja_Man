"""Replay a session on the CV1000 build in MAME and compare it with the PC core.

  python tools/test_game.py NAME COUNT [--every N]

Uses the inputs in work/compare/NAME/inputs.txt (see tools/compare.py).
"""
import argparse, pathlib, shutil, subprocess, sys
import numpy as np
from PIL import Image

ROOT = pathlib.Path(__file__).resolve().parent.parent
MAME = ROOT / "emulators/mame/mame.exe"


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("name"); ap.add_argument("count", type=int); ap.add_argument("--every", type=int, default=100)
    a = ap.parse_args()
    d = ROOT / "work/game_test" / a.name
    shutil.rmtree(d, ignore_errors=True); d.mkdir(parents=True)
    src = ROOT / "work/compare" / a.name / "inputs.txt"
    pads = np.zeros(a.count + 8, np.uint8)
    for l in src.read_text().splitlines():
        t, v = map(int, l.split())
        pads[t:] = v
    pads.tofile(d / "pads.bin")
    (d / "job.lua").write_text(f"JOB={{count={a.count},every={a.every}}}\n")
    rel = d.relative_to(ROOT).as_posix()
    subprocess.run(["wsl", "-d", "Ubuntu-24.04", "--", "work/host/nes_host_all", "work/anm.nes", rel + "/pads.bin",
                    str(a.count), rel + "/h.bin", "replay", rel + "/hpics.bin"], cwd=ROOT, check=True)
    r = subprocess.run([str(MAME), "dsmbl", "-noreadconfig", "-rompath", str(ROOT / "work/roms"), "-video", "none",
                        "-sound", "none", "-nothrottle", "-skip_gameinfo", "-seconds_to_run", str(a.count // 60 + 60),
                        "-autoboot_delay", "0", "-autoboot_script", str(ROOT / "tools/test_game.lua")],
                       cwd=d, capture_output=True, text=True)
    out = r.stdout + r.stderr
    if not (d / "stats.txt").exists() or "done" not in (d / "stats.txt").read_text():
        sys.exit(f"{a.name}: FAILED, MAME exit {r.returncode}\n" + "\n".join(l for l in out.splitlines() if "CRC" not in l)[-1500:])
    st = [l.split() for l in (d / "stats.txt").read_text().splitlines()]
    c = np.fromfile(d / "c.bin", np.uint8).reshape(-1, 2052)
    idx = c[:, :4].copy().view("<u4")[:, 0] - 1
    h = np.fromfile(d / "h.bin", np.uint8).reshape(-1, 2048)
    bad = np.flatnonzero((c[:, 4:] != h[idx]).any(1))
    work = np.array([int(x[2]) for x in st if x[0] == "f"])
    missed = [int(x[3]) for x in st if x[0] == "f"][-1]
    print(f"{a.name}: {len(c)} frames logged, NES RAM identical in {len(c) - len(bad)}, gaps {sum(x[0] == 'gap' for x in st)}")
    if len(bad): print("  first differences at frames", idx[bad[:8]].tolist())
    # timer ticks per frame, measured from the board clock: 12.8 MHz * 8 / 4 / 4 is checked by --speed
    print(f"  work per frame in timer ticks: average {work.mean():.0f}, 99% {np.percentile(work, 99):.0f}, worst {work.max()}; late frames {missed}")

    pics = np.memmap(d / "hpics.bin", "<u2", "r").reshape(-1, 240, 256)
    rgb = lambda p: np.stack([p >> 10 & 31, p >> 5 & 31, p & 31], -1)
    snaps = sorted((d / "snap/dsmbl").glob("*.png"))
    at = [int(x[1]) for x in st if x[0] == "snap"]
    ok = 0
    for f, n in zip(snaps, at):
        im = np.asarray(Image.open(f).convert("RGB")) >> 3
        # the screen shows the picture finished one frame earlier, or the one before
        hit = [k for k in (n - 1, n - 2, n - 3) if k >= 0 and (im[:, 32:288] == rgb(pics[k])).all()]
        edge = not im[:, :32].any() and not im[:, 288:].any()
        ok += bool(hit) and edge
        if not hit or not edge: print(f"  screenshot {f.name} at frame {n}: no match (borders {'ok' if edge else 'dirty'})")
    print(f"  screenshots identical: {ok} of {len(at)}")
    return 0 if ok == len(at) and not len(bad) and not missed else 1


if __name__ == "__main__":
    sys.exit(main())

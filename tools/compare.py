"""Compare the NES core (PC build) with Mesen: RAM at every vblank, plus pictures.

  python tools/compare.py NAME COUNT [--every N] [--inputs FILE] [--reuse]

Inputs file: "interrupt_number buttons" per line (A1 B2 Sel4 Start8 U16 D32 L64 R128).
Everything is written to work/compare/NAME.
"""
import argparse, collections, pathlib, shutil, subprocess, sys
import numpy as np
from PIL import Image

ROOT = pathlib.Path(__file__).resolve().parent.parent
REC = 4 + 0x800


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("name"); ap.add_argument("count", type=int)
    ap.add_argument("--every", type=int, default=60)
    ap.add_argument("--inputs"); ap.add_argument("--cycles", action="store_true")
    ap.add_argument("--reuse", action="store_true", help="keep the existing Mesen log")
    a = ap.parse_args()
    d = ROOT / "work/compare" / a.name
    d.mkdir(parents=True, exist_ok=True)
    inp = d / "inputs.txt"
    if a.inputs: inp.write_bytes(pathlib.Path(a.inputs).read_bytes())
    elif not inp.exists(): inp.write_text("")
    sched = [tuple(map(int, l.split())) for l in inp.read_text().splitlines() if l.strip()]

    if not (a.reuse and (d / "m.bin").exists()):
        for f in d.glob("m*.rgb"): f.unlink()
        mdir = d / "mesen"; mdir.mkdir(exist_ok=True)       # own folder: runs can go in parallel
        if not (mdir / "Mesen.exe").exists():
            shutil.copy(ROOT / "work/mesen/Mesen.exe", mdir); (mdir / "settings.json").write_text("{}")
        (mdir / "job.lua").write_text("JOB={log=%r,count=%d,every=%d,pics=%r,cycles=%s,inputs={%s}}\n" % (
            (d / "m.bin").as_posix(), a.count, a.every, d.as_posix(), str(a.cycles).lower(),
            ",".join("{%d,%d}" % s for s in sched)))
        lua = (ROOT / "tools/mesen_log.lua").read_text().replace(
            (ROOT / "work/mesen/job.lua").as_posix(), (mdir / "job.lua").as_posix())
        (mdir / "log.lua").write_text(lua)
        r = subprocess.run([str(mdir / "Mesen.exe"), "--testrunner", "--timeout=600", "--debug.scriptWindow.allowIoOsAccess=true",
                            "--nes.ramPowerOnState=AllZeros", "--debug.scriptWindow.scriptTimeout=30",
                            str(mdir / "log.lua"), str(ROOT / "work/anm.nes")],
                           cwd=mdir, capture_output=True, text=True)
        if r.returncode: sys.exit(f"Mesen exit {r.returncode}\n{r.stdout[-1500:]}")

    for f in d.glob("h*.idx"): f.unlink()
    rel = d.relative_to(ROOT).as_posix()
    subprocess.run(["wsl", "-d", "Ubuntu-24.04", "--", "work/host/nes_host", "work/anm.nes", rel + "/inputs.txt",
                    str(int(a.count * 1.02) + 30), rel + "/h.bin", str(a.every), rel], cwd=ROOT, check=True)

    load = lambda p: (lambda b: b[:len(b) // REC * REC].reshape(-1, REC))(np.fromfile(p, np.uint8))
    m, h = load(d / "m.bin"), load(d / "h.bin")
    n = min(len(m), len(h), a.count)
    diff = m[:n, 4:] != h[:n, 4:]
    stack = int(diff[:, 0x1C0:0x200].any(1).sum())
    diff[:, 0x1C0:0x200] = False  # return addresses of wherever the CPU was waiting
    for x in (0x7A, 0x7E, 0x7F, 0x80, 0x81, 0xA0, 0xA1, 0xA2):  # joypad and interrupt scratch, caught mid-use
        diff[:, x] = False
    bad = np.flatnonzero(diff.any(1))
    print(f"{a.name}: {n} vblanks, RAM identical in {n - len(bad)} (stack bytes differ in {stack}, ignored)")
    if a.cycles:
        c = lambda q: q[:n, :4].copy().view("<u4")[:, 0].astype(int)
        dc = c(h) - c(m); w = np.flatnonzero(np.diff(dc, prepend=dc[0]))
        print("cycle offset changes:", [(int(i), int(dc[i])) for i in ([0] + list(w))[:20]])
    for i in bad[:6]:
        at = np.flatnonzero(diff[i])
        print(f"  vblank {i}: {len(at)} bytes:", " ".join(f"{x:03x}:{m[i, 4 + x]:02x}/{h[i, 4 + x]:02x}" for x in at[:12]))
    if len(bad):
        cnt = collections.Counter(np.nonzero(diff)[1].tolist())
        print("  most often different (addr:times, mesen/core):", " ".join(f"{k:03x}:{v}" for k, v in cnt.most_common(12)))

    same = total = 0
    worst = []
    for f in sorted(d.glob("m*.rgb")):
        g = d / ("h" + f.stem[1:] + ".idx")
        if not g.exists(): continue
        rgb = np.fromfile(f, "<u4").reshape(240, 256)
        ref = 0x8000 | (rgb >> 19 & 31) << 10 | (rgb >> 11 & 31) << 5 | (rgb >> 3 & 31)
        got = np.fromfile(g, "<u2").reshape(240, 256)
        w = got != ref
        total += 1; same += not w.any()
        if w.any(): worst.append((int(w.sum()), f.stem[1:], np.flatnonzero(w.any(1))))
        both = np.concatenate([ref, got], 1)
        im = np.stack([(both >> s & 31) * 255 // 31 for s in (10, 5, 0)], -1).astype(np.uint8)
        Image.fromarray(im).save(d / f"pic{f.stem[1:]}.png")
    print(f"  pictures identical: {same} of {total}")
    for k, name, rows in sorted(worst, reverse=True)[:8]:
        print(f"    picture {name}: {k} pixels differ, lines {rows[0]}-{rows[-1]} ({len(rows)} lines)")
    return 1 if len(bad) or same != total else 0


if __name__ == "__main__":
    sys.exit(main())

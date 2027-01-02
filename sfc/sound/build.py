"""Build the stereo sound player for the Super Famicom from your own .nes file.

  python sfc/sound/build.py [--nes FILE] [--start SOUND] [--out FILE]

Writes sfc/Sound Player.sfc. Needs gcc and, unpacked in work/cc65, cc65;
both run in WSL. player.s explains how the parts fit together.
"""
import argparse, pathlib, struct, subprocess
import numpy as np

ROOT = pathlib.Path(__file__).resolve().parents[2]
HERE, OUT = ROOT / "sfc/sound", ROOT / "work/sfc/player"
CPU, DSP = 1789773.0, 32000.0
SIZES = [16, 32, 64, 128, 256, 512]           # samples per cycle; the lower the note, the longer
GAIN, WIDTH = 1.85, .8                        # loudest song just below full scale; 80 % stereo
NEAR, FAR, MID = np.cos((1 - WIDTH) * np.pi / 4), np.sin((1 - WIDTH) * np.pi / 4), np.sqrt(.5)
LOW_HZ = 200                                  # a pulse note below this is bass: centre
NOISE_PERIOD = [4, 8, 16, 32, 64, 96, 128, 160, 202, 254, 380, 508, 762, 1016, 2034, 4068]
DMC_PERIOD = [428, 380, 340, 320, 286, 254, 226, 214, 190, 160, 142, 128, 106, 84, 72, 54]
DRUM_DIR, DIR, WAVES = 40, 0x300, 0x400       # in sound RAM
# the sampled drums of each PRG bank: ($4012, $4013) as the driver writes them
DRUMS = {
    14: "40/3f 06/12 0b/23 14/22 1d/31 2a/22 33/31 50/31 5d/76 00/15",
    15: "40/1c 48/1d 30/3c 00/34 0e/1b 15/6a",
    16: "00/bb 5e/1c 48/56 2f/61",
    17: "3d/34 2b/24 35/1d 21/26 00/3f 10/43",
    18: "53/2e 4e/11 6a/13 5f/29 2b/11 1c/11 21/11 00/26 0a/24 14/1d 26/11 3f/11 3a/11 30/10 35/11 49/11 44/11",
    19: "00/1c 08/4b 6f/06 1b/29 26/26 30/fa",
    20: "00/bb 2f/1c",
    21: "7b/06 27/19 1a/0d 1e/22 33/1b 73/1d 2e/12 40/12 45/13 54/1c 5c/13 61/16 67/0e 6b/1c 3a/14 4a/25 00/30 0d/31",
    22: "37/06 2d/11 19/11 05/10 39/1c 28/11 32/11 1e/11 0f/11 0a/11 23/11 00/11 14/11",
    23: "00/71 1d/2d 29/2a 34/2d 40/28 4b/2c 57/2e 6e/28 63/28",
    24: "00/5f 18/4d 2c/64 46/5c 5e/66",
    25: "38/22 0c/17 00/17 06/17 12/17 18/7f 41/42 52/30 5f/28 75/28 6a/28",
    26: "3f/5f 57/4d 6b/2d 00/f8",
    27: "1c/16 00/2b 0b/41 22/40",
    28: "11/16 6e/40 00/43 17/88 3a/cf",
}
SONG_BANK = {2: 25, 3: 23, 4: 28, 5: 27, 6: 26, 7: 24, 8: 17, 9: 18, 10: 15, 11: 14, 12: 22, 13: 21, 14: 16, 15: 19, 16: 20}
DRUM_BASE = {b: 16 if b in (8, 10, 11) else 64 for b in DRUMS}


def wsl(*cmd, **kw):
    return subprocess.run(["wsl", "-d", "Ubuntu-24.04", "--", *cmd], cwd=ROOT, check=True, **kw)


def pulse_mix(v): return 95.88 / (8128 / v + 100) if v else 0
def tnd_mix(v): return 163.67 / (24329 / v + 100) if v else 0


# ---- waves ----

def limited(x, n, top=None):
    """Shrink a finely drawn cycle to n samples without harmonics the chip cannot play."""
    f = np.fft.rfft(x)
    f[0] = 0
    f[min(n // 2, top or n):] = 0
    return np.fft.irfft(f[:n // 2 + 1], n) * n / len(x)


def waves():
    """Returns [(samples, scale)]: three pulse shapes and the triangle in six sizes, then the noises."""
    t = np.arange(32 * 512) / (32 * 512)
    step = np.floor(t * 32).astype(int)
    shapes = [((t >= .125) & (t < .25)).astype(float), ((t >= .125) & (t < .375)).astype(float),
              ((t >= .125) & (t < .625)).astype(float),
              np.where(step < 16, 15 - step, step - 16) / 15]
    out = [(limited(s, n), .45 if i < 3 else .9) for i, s in enumerate(shapes) for n in SIZES]
    bits, r = [], 1
    for _ in range(32767):
        r = r >> 1 | ((r ^ r >> 1) & 1) << 14
        bits.append(1 - (r & 1))
    bits = np.array(bits) - .5
    white = bits[:4096 * 7].reshape(-1, 7).sum(1)
    out.append((white * .25 / white.std(), .9))           # for rates faster than the chip can follow
    for k in (2, 4, 8, 16):
        out.append((np.repeat(bits[k * 1000:][:4096 // k], k), .9))
    short, r = [], 1
    for _ in range(93):
        r = r >> 1 | ((r ^ r >> 6) & 1) << 14
        short.append(1 - (r & 1))
    fine = np.repeat(np.array(short, float), 512)
    for n, top in zip(SHORT_SIZE, SHORT_TOP):
        out.append((limited(fine, n, top), .9))
    return out


SHORT_SIZE = [16, 32, 32, 64, 128, 128, 256, 256]
SHORT_TOP = [4, 7, 14, 27, 60, 64, 128, 128]
NOISE_FIRST = 4 * len(SIZES)


def noise_rates():
    """For each noise rate, long then short: wave number, pitch, loudness."""
    rows = []
    for p in NOISE_PERIOD:
        r = CPU / p
        if r > 2 * DSP:                       # several bits per sample average out
            rows.append((NOISE_FIRST, 4096, .5 / np.sqrt(r / DSP) / .25))
            continue
        k = 1 if r > 24000 else 2 if r > 8800 else 3 if r > 4000 else 4
        if p == 32: rows.append((NOISE_FIRST, 4096, .5 / np.sqrt(r / DSP) / .25)); continue
        if 32 < p <= 96: k = 1
        rows.append((NOISE_FIRST + k, r * 2 ** k / DSP * 4096, 1))
    for i, p in enumerate(NOISE_PERIOD):
        j = min(i, 7)
        rows.append((NOISE_FIRST + 5 + j, CPU / p / 93 * SHORT_SIZE[j] / DSP * 4096, 1))
    return [(w, min(int(round(h)), 0x3FFF), g) for w, h, g in rows]


def drum(prg, bank, start, length, base=64):
    """One delta-coded sample as the NES plays it, from the level it starts at to
    a 2 ms fade-out."""
    data = prg[bank * 0x2000 + start * 64:][:length * 16 + 1]
    if len(data) < length * 16 + 1 or start * 64 + length * 16 + 1 > 0x2000:
        rest = length * 16 + 1 - (0x2000 - start * 64)
        data = data[:0x2000 - start * 64] + prg[63 * 0x2000:][:rest]
    level, out = base, []
    for byte in data:
        for i in range(8):
            level += 2 if byte >> i & 1 and level <= 125 else -2 if not byte >> i & 1 and level >= 2 else 0
            out.append(tnd_mix(level) - tnd_mix(base))
    return np.array(out)


def with_tail(x, rate):
    n = int(rate * .002)
    x = np.concatenate([x, x[-1] * (.5 + .5 * np.cos(np.pi * np.arange(1, n + 1) / n))])
    return np.concatenate([x, np.zeros(-len(x) % 16 + 16)])


def brr(sounds):
    """sounds: [(samples from -1 to 1, loops)]; returns the packed bytes of each."""
    feed = b"".join(struct.pack("<II", len(x), loop) + (np.clip(x, -1, 1) * 32700).round().astype("<i2").tobytes()
                    for x, loop in sounds)
    packed = wsl("./work/sfc/player/brr", input=feed, stdout=subprocess.PIPE).stdout
    out, at = [], 0
    for x, _ in sounds:
        out.append(packed[at:at + len(x) // 16 * 9])
        at += len(x) // 16 * 9
    assert at == len(packed)
    return out


# ---- the sound chip's own program ----

SPC = bytes.fromhex("""
20 CD EF BD 8F 00 F1 8F 21 FA 8F 01 F1 8F 00 02
E4 F4 C4 00 8F 00 F5 8F 5A F7
""")
# zero page: 0 last command number, 1 ticks, 2 ticks the triangle still has to sound
def spc_program():
    code = bytearray(SPC)
    labels, fixes = {}, []
    def label(n): labels[n] = len(code)
    def op(h, target=None):
        code.extend(bytes.fromhex(h))
        if target: fixes.append((len(code), target)); code.append(0)
    label("loop")
    op("E4 FD F0", "idle")                    # timer 0: 242 ticks a second
    op("C4 01 E4 02 F0", "idle")
    op("80 A4 01 F0", "over"); op("30", "over")
    op("C4 02 2F", "idle")
    label("over"); op("8F 00 02 8F 27 F2 8F 9F F3")      # triangle out, in 2 ms
    label("idle"); op("E4 F4 64 F4 D0", "idle")
    op("64 00 F0", "loop")
    op("C4 00 E4 F5 30", "special")
    op("C4 F2 FA F6 F3")                      # register and value straight to the chip
    label("ack"); op("E4 00 C4 F4 2F", "loop")
    label("special"); op("68 81 F0", "load")
    op("68 82 F0", "burst")
    op("FA F6 02 E4 FD 2F", "ack")
    label("far"); op("2F", "loop")
    label("load"); op("8F 00 F4 8F 00 F5 8F 00 F7 8F 80 F1 5F C0 FF")   # back to the boot program
    # 32 bytes for the address in ports 2 and 3, two with each number
    label("burst"); op("E4 F6 C4 04 E4 F7 C4 05 FA 00 F4 8D 00")
    label("unit"); op("AB 00")
    label("wait"); op("E4 00 64 F4 D0", "wait")
    op("E4 F5 D7 04 FC E4 F6 D7 04 FC FA 00 F4 AD 20 D0", "unit")
    op("2F", "far")
    for at, t in fixes:
        d = labels[t] - at - 1
        assert -128 <= d < 128
        code[at] = d & 255
    return bytes(code)


# ---- tables and ROM ----

def words(name, v): return f"{name}:\n" + "".join("  .word " + ",".join(map(str, v[i:i + 16])) + "\n" for i in range(0, len(v), 16))
def octets(name, v): return f"{name}:\n" + "".join("  .byte " + ",".join(map(str, v[i:i + 32])) + "\n" for i in range(0, len(v), 32))


def pitches(steps):
    """Pitch and wave size for every timer period of a channel with this many steps a cycle."""
    pitch, size = [], []
    for p in range(2048):
        hz = CPU / (steps * (p + 1))
        s = max([i for i, n in enumerate(SIZES) if hz * n <= DSP] or [0])
        pitch.append(min(int(round(hz * SIZES[s] / DSP * 4096)), 0x3FFF))
        size.append(s)
    return pitch, size


def level(amp, scale, pan):
    return int(min(127, round(128 * GAIN * amp * pan / scale)))


def font():
    from PIL import Image, ImageDraw, ImageFont
    f = ImageFont.load_default_imagefont() if hasattr(ImageFont, "load_default_imagefont") else ImageFont.load_default()
    tiles = bytearray()
    for c in range(32, 127):
        im = Image.new("1", (8, 11)); ImageDraw.Draw(im).text((1, 0), chr(c), fill=1, font=f)
        rows = [sum(128 >> x for x in range(8) if im.getpixel((x, y))) for y in range(2, 10)]
        for r in rows: tiles += bytes((r, 0))
    tiles += bytes((0, 0) + (254, 0) * 6 + (0, 0))        # a full block for the level bars
    return bytes(tiles)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--nes", default=ROOT / "roms/Astro Ninja Man DX.nes")
    ap.add_argument("--start", type=int, default=2)
    ap.add_argument("--mono", action="store_true")
    ap.add_argument("--out", type=pathlib.Path, default=ROOT / "sfc/Sound Player.sfc")
    a = ap.parse_args()
    a.out = a.out.resolve()
    tmp = OUT / (a.out.stem.replace(" ", "_") + "_parts")
    tmp.mkdir(parents=True, exist_ok=True)
    prg = pathlib.Path(a.nes).read_bytes()[16:16 + 0x80000]
    if not (OUT / "brr").exists() or (OUT / "brr").stat().st_mtime < (HERE / "brr.c").stat().st_mtime:
        wsl("gcc", "-O3", "-o", "work/sfc/player/brr", "sfc/sound/brr.c")

    w = waves()
    jobs = [(x * s, 1) for x, s in w]
    drums = {}
    for bank, text in DRUMS.items():
        keys = [tuple(int(v, 16) for v in t.split("/")) for t in text.split()]
        drums[bank] = keys
        jobs += [(with_tail(drum(prg, bank, s, n), 33144) * 1.7, 0) for s, n in keys]
    packed = brr(jobs)

    # sound RAM: program, sample directory, waves; then the drums of the song's bank
    def block(addr, data): return struct.pack("<HH", len(data), addr) + data
    at, entries, body = WAVES, b"", b""
    for p in packed[:len(w)]:
        entries += struct.pack("<HH", at, at)
        body += p; at += len(p)
    spc = spc_program()
    assert len(spc) <= 0x100 and len(entries) <= DRUM_DIR * 4
    packs = [block(0x200, spc) + block(DIR, entries) + block(WAVES, body) + struct.pack("<HH", 0, 0x200)]
    first, i = at, len(w)
    for bank, keys in drums.items():
        at, entries, body = first, b"", b""
        for _ in keys:
            entries += struct.pack("<HH", at, at)
            body += packed[i]; at += len(packed[i]); i += 1
        assert at < 0xFFC0, (bank, hex(at))
        packs.append(block(DIR + DRUM_DIR * 4, entries) + block(first, body) + struct.pack("<HH", 0, 0x200))

    # 32 KB banks: 0 player, 1 the game's driver to run, 2-9 what it reads (one per data bank), then the sounds
    driver = bytearray(prg[62 * 0x2000:63 * 0x2000])
    n = {}
    for i in range(0x1000):                   # its code; the tables behind it stay as they are
        op, lo, hi = driver[i:i + 3]
        if op in (0x8D, 0x8E, 0x8C) and hi == 0x40 and lo < 0x18: driver[i + 2] = 8; n["chip"] = n.get("chip", 0) + 1
        elif driver[i:i + 3] == b"\xAD\x15\x40": driver[i:i + 3] = b"\xA9\x00\xEA"
        elif driver[i:i + 3] == b"\x8D\x00\x80": driver[i:i + 3] = b"\x8D\x18\x08"; n["select"] = n.get("select", 0) + 1
        elif driver[i:i + 3] == b"\x8D\x0B\x80": driver[i:i + 3] = b"\x20\x00\xA0"; n["bank"] = n.get("bank", 0) + 1
    assert n == {"chip": 50, "select": 4, "bank": 4}, n
    (tmp / "driver.bin").write_bytes(driver)
    rom = b"".join(prg[62 * 0x2000:63 * 0x2000] + prg[x * 0x2000:][:0x2000] + bytes(0x4000) for x in range(8))
    starts = []
    for p in packs:
        starts.append(0x50000 + len(rom) - 0x40000 + 0x0)
        rom += p
    starts = [s for s in starts]
    (tmp / "font.bin").write_bytes(font())
    pp, ps = pitches(16)
    tp, ts = pitches(32)
    nr = noise_rates()
    vol = lambda pan: [level(pulse_mix(v), .45, pan) for v in range(16)]
    addr = [0x10000 + s - 0x50000 + 0x40000 - 0x40000 for s in starts]
    offs, o = [], 2 * 0x8000 + 8 * 0x8000
    for p in packs:
        offs.append(o); o += len(p)
    inc = [f"START = {a.start}", f"MONO = {int(a.mono)}", f"LOW_PERIOD = {int(CPU / 16 / LOW_HZ - 1)}",
           f"DRUM_DIR = {DRUM_DIR}", f"TRI_WAVE = {3 * len(SIZES)}", f"SIZES = {len(SIZES)}",
           f"TRI_LEVEL = {level(tnd_mix(45), .9, MID)}", f"DRUM_LEVEL = {level(1, 1.7, MID)}",
           words("pulse_pitch", pp), octets("pulse_size", ps), words("tri_pitch", tp), octets("tri_size", ts),
           octets("vol_near", vol(NEAR)), octets("vol_far", vol(FAR)), octets("vol_mid", vol(MID)),
           octets("noise_wave", [x[0] for x in nr]), words("noise_pitch", [x[1] for x in nr]),
           octets("noise_level", [level(tnd_mix(2 * v), .9, MID * x[2]) for x in nr for v in range(16)]),
           words("drum_pitch", [min(0x3FFF, int(round(CPU / p / DSP * 4096))) for p in DMC_PERIOD]),
           octets("song_drums", [list(drums).index(SONG_BANK[s]) if s in SONG_BANK else 255 for s in range(40)]),
           words("drum_keys", [f"keys_{b}" for b in drums])]
    for b, keys in drums.items():
        inc.append(octets(f"keys_{b}", [len(keys)] + [v for k in keys for v in k]))
    inc += [words("pack_addr", [o % 0x8000 + 0x8000 for o in offs]), octets("pack_bank", [o // 0x8000 for o in offs])]
    (tmp / "tables.inc").write_text("\n".join(inc) + "\n")
    rel = tmp.relative_to(ROOT).as_posix()
    cc = "work/cc65/root/usr/bin/"
    wsl(cc + "ca65", "-I", rel, "--bin-include-dir", rel, "-l", rel + "/player.lst", "-o", rel + "/player.o", "sfc/sound/player.s")
    wsl(cc + "ld65", "-C", "sfc/sound/player.cfg", "-o", rel + "/code.bin", rel + "/player.o", "-Ln", rel + "/labels.txt")
    code = (tmp / "code.bin").read_bytes()
    assert len(code) == 0x10000
    rom = bytearray(code + rom)
    size = 0x80000
    while size < len(rom): size *= 2
    rom += bytes(size - len(rom))
    rom[0x7FD7] = (size // 1024).bit_length() - 1
    rom[0x7FDC:0x7FE0] = b"\xFF\xFF\0\0"
    c = sum(rom) & 0xFFFF
    rom[0x7FDC:0x7FE0] = struct.pack("<HH", c ^ 0xFFFF, c)
    a.out.write_bytes(rom)
    print(f"{a.out.name}: {size // 1024} KB, sound RAM used up to ${max(first + sum(map(len, [p])) for p in packs[1:]):04X}, waves {first - WAVES} bytes")


if __name__ == "__main__":
    main()

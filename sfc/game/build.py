"""Build Astro Ninja Man DX for the Super Famicom from your own .nes file.

  python sfc/game/build.py [--nes FILE] [--out FILE] [--release]

Writes sfc/Super Astro Ninja Man.sfc. --release also updates the web patcher, index.html,
which makes the same ROM with web.js. game.s explains how the port works; this
script patches the game's hardware accesses and lays out the ROM.
"""
import argparse, base64, importlib.util, json, pathlib, re, struct, subprocess, sys, zlib

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
import changes, stars

ROOT = pathlib.Path(__file__).resolve().parents[2]
TMP = ROOT / "work/sfc/game"
MENU = 0xF88000                               # the sound player
STARS = 0xF8C000
SOUND_BANK = 0xD8                             # the sound code; the drums follow
WEB = {"blocks": []}                         # what web.js needs, collected on the way
CROP = 8                                      # lines cut at the top (and at the bottom)
# the routines at $C000 of every bank, in the order of game.s
SHIMS = ["set_bank", "chr_a", "chr_x", "chr_y", "ctrl_a", "scroll_a", "addr_a", "addr_x", "data_a", "data_x",
         "data_y", "irq_on", "irq_off", "flush", "frame_set", "driver_bank",
         "song", "stop", "idle", "pad_1", "pad_2", "effects", "first_colour", "first_state", "wave", "hits"]
# instructions that write to the mapper, by PRG bank and offset. Most of their
# addresses look odd ($9F30 and so on), so they cannot be told from data by themselves.
MAPPER = {
    59: "135f 1362 1367 136a 1378 13a6 13a9 13ac 13c0 13c3 13c9 13cc 13d2 13d5 13db 13de",
    62: "001f 0024 002f 0034 004a 0050 005f 0065",
    63: "130c 130f 1315 1318 131e 1321 1327 132a 138b 138e 139e 13ac 13af 13ba 13c1 13c4 13d4 13e4 13e7 1411 141a 141d 1430 1439 143c 1452 1458 145b 1465 147f 1482 1488 148b 14a2 14b6 14b9 14d7 14da 14df 14e2 14e7 14ea 14ef 14f2 1505 1511 1514 152a 1530 1533 154b 1551 1554 156a 157a 157d 159c 159f 15a4 15a7 15ac 15af 15b4 15b7 15ca 15d0 15d3 15e9 1700 1720 1736 173b 173e 1786 1789 1798 179b 179e 17a8 17ab 17af 17b2 17ba 17bd 17c1 17c4 17c8 17cb 17cf 17d2 1dc1 1dde 1dfb 1e1d 1e68 1ea3 1f2d 1f32 1f60 1f65 1f82 1f85 1f8c 1f8f 1f9a 1f9f",
}
CODE_BANKS = range(56, 64)
NOT_CODE = {(62, 0x0FF9), (63, 0x0CE5), (63, 0x1733)}
STORE = {0x8D: "a", 0x8E: "x", 0x8C: "y"}


def BOSS_PACKS(b): return {b.SONG_BANK[s] for s in (3, 5, 7, 9, 11)}


def differences(old, new):
    """[[offset, hex]] of the changed bytes only, so that no original data is in it."""
    out, i = [], 0
    assert len(old) == len(new)
    while i < len(new):
        if old[i] == new[i]: i += 1; continue
        k = i
        while k < len(new) and old[k] != new[k]: k += 1
        out.append([i, bytes(new[i:k]).hex()]); i = k
    return out


def place(rom, at, data):
    """Put something of the port's own into the ROM."""
    rom[at:at + len(data)] = data
    WEB["blocks"].append([at, base64.b64encode(data).decode()])


def jsr(name): return bytes((0x20, SHIMS.index(name) * 3, 0xC0))


def patch(prg):
    """Turn hardware accesses into calls; see game.s."""
    n = 0

    def put(bank, at, new):
        prg[bank * 0x2000 + (at & 0x1FFF):][:0]
        o = bank * 0x2000 + (at & 0x1FFF)
        prg[o:o + len(new)] = new

    for bank in CODE_BANKS:
        b = bank * 0x2000
        for i in range(0x1FFE):
            op, a = prg[b + i], prg[b + i + 1] | prg[b + i + 2] << 8
            if (bank, i) in NOT_CODE or op not in (0x8D, 0x8E, 0x8C, 0x2C, 0xAD):
                continue
            r = STORE.get(op)
            new = None
            if r and 0x2000 <= a < 0x2008:
                k = a & 7
                if k == 1: new = bytes((op, 0x21, 0x08))
                elif k in (0, 5, 6, 7):
                    name = {0: "ctrl_", 5: "scroll_", 6: "addr_", 7: "data_"}[k] + r
                    assert name in SHIMS, (bank, hex(i), name)
                    new = jsr(name)
            elif r and (0x4000 <= a < 0x4014 or a in (0x4015, 0x4017)):
                new = bytes((op, a & 255 | 0x40, 0x08))
            elif r and a == 0x4014: new = b"\xEA" * 3
            elif op == 0xAD and a == 0x4015: new = b"\xA9\x00\xEA"
            elif op == 0xAD and a == 0x2002: new = b"\x9C\x04\x09"          # STZ toggle
            elif op == 0x2C and a == 0x2002: new = b"\x9C\x04\x09" if i == 0x1F38 else b"\x2C\x12\x42"
            if new:
                put(bank, i, new); n += 1
    for bank, sites in MAPPER.items():
        for i in (int(x, 16) for x in (sites + " " + changes.GROUND_MAPPER.get(bank, "")).split()):
            o = bank * 0x2000 + i
            op, a = prg[o], (prg[o + 1] | prg[o + 2] << 8) & 0xE001
            r = STORE[op]
            if a == 0x8001:
                name = "driver_bank" if bank == 62 else "set_bank" if i in (0x1F32, 0x1F65, 0x1F9F) else "chr_" + r
                assert r == "a" or name.startswith("chr_")
                new = jsr(name)
            elif a == 0xE000: new = jsr("irq_off")
            elif a == 0xE001: new = jsr("irq_on")
            else: new = bytes((op, {0x8000: 0x18, 0xC000: 0x1C, 0xC001: 0x1D, 0xA000: 0x1E, 0xA001: 0x1F}[a], 0x08))
            put(bank, i, new); n += 1
    put(63, 0xFAEF, b"\x4C" + jsr("flush")[1:])
    assert prg[63 * 0x2000 + 0x1E54] == 0x9A
    put(63, 0xFE54, b"\xEA")                  # TXS: the stack is set already
    assert prg[63 * 0x2000 + 0x1F92:][:4] == b"\x58\x20\x8D\xF9"
    put(63, 0xFF92, b"\xEA" + jsr("frame_set"))
    for at, old, name in ((0xF982, 0x06, "stop"), (0xF9D4, 0x03, "song"), (0xF9D7, 0x03, "song"), (0xF9A5, 0x03, "song"),
                          (0xF9AC, 0x03, "song"), (0xF9B3, 0x03, "song"), (0xF9BE, 0x0C, "effects")):
        o = 63 * 0x2000 + at - 0xE000
        assert prg[o] in (0x4C, 0x20) and prg[o + 1:o + 3] == bytes((old, 0x80)), hex(at)
        put(63, at + 1, jsr(name)[1:])
    assert prg[63 * 0x2000 + 0x1F22:][:5] == b"\xC5\xB5\xF0\xFC\x60"
    put(63, 0xFF22, jsr("idle") + b"\xEA")
    assert prg[63 * 0x2000 + 0x1EC6:][:4] == b"\xA2\x20\xA9\x30" and prg[63 * 0x2000 + 0x1EFA:][:5] == b"\xA9\x08\x20\x30\xFD"
    put(63, 0xF3E2, jsr("wave") + b"\x90\x01\x60\xEA\xEA")   # done: return
    assert prg[62 * 0x2000 + 0x1B07:][:5] == b"\xA0\x00\xB9\xE3\x03"
    put(62, 0x9B07, b"\x4C" + jsr("hits")[1:])
    put(63, 0xFEC6, jsr("first_colour") + b"\xEA")
    put(63, 0xFEFA, jsr("first_state") + b"\xEA\xEA")
    for at, old, name in ((0xF9F3, 0x80, "pad_1"), (0xFA0B, 0x86, "pad_2")):
        assert prg[63 * 0x2000 + at - 0xE000:][:6] == bytes((0xAD, 0x16, 0x40, 0x4A, 0x26, old))
        put(63, at, jsr(name) + b"\xEA" * 8)
    return n


def wsl(*cmd):
    subprocess.run(["wsl", "-d", "Ubuntu-24.04", "--", *cmd], cwd=ROOT, check=True)


def words(name, v): return f"{name}:\n" + "".join("  .word " + ",".join(map(str, v[i:i + 16])) + "\n" for i in range(0, len(v), 16))
def octets(name, v): return f"{name}:\n" + "".join("  .byte " + ",".join(map(str, v[i:i + 32])) + "\n" for i in range(0, len(v), 32))


def tables():
    text = (ROOT / "src/nes/palette.h").read_text()
    rgb = [int(x, 16) & 0x7FFF for x in text[text.index("{"):].replace("}", ",").split(",") if "0x" in x for x in [x.strip(" {\n;")]]
    assert len(rgb) == 64
    bgr = [(c & 31) << 10 | c & 0x3E0 | c >> 10 for c in rgb]
    attr = [a & 0xC0 | (0x10 if a & 0x20 else 0x30) | (a & 3) << 1 for a in range(256)]
    return "\n".join([f"CROP = {CROP}", "COMMIT = 252", "SPRITES = $F98000", "LAST_LINE = 259", "CHR_BANK = $C0", "OBJ_BANK = $C8", f"STARS = ${STARS:06X}", f"AUDIO = ${SOUND_BANK:02X}8000",
                      '.segment "SHIM"', "tables_start:"]) + "\n", words("rgb", bgr) + octets("attributes", attr)


def sound(prg, rom):
    """Put the sound code and data into the ROM."""
    spec = importlib.util.spec_from_file_location("sound_build", ROOT / "sfc/sound/build.py")
    b = importlib.util.module_from_spec(spec); spec.loader.exec_module(b)
    b.OUT.mkdir(parents=True, exist_ok=True)
    c = ROOT / "sfc/sound/brr.c"
    if not (b.OUT / "brr").exists() or (b.OUT / "brr").stat().st_mtime < c.stat().st_mtime:
        wsl("gcc", "-O3", "-o", "work/sfc/player/brr", "sfc/sound/brr.c")
    waves_at = b.DIR + (b.DRUM_DIR + 48) * 4    # room for the drum directories of two songs
    jobs = [(x * s, 1) for x, s in b.waves()]
    first = len(jobs)
    drums = {k: [tuple(int(v, 16) for v in t.split("/")) for t in text.split()] for k, text in b.DRUMS.items()}
    for bank, keys in drums.items():
        jobs += [(b.with_tail(b.drum(prg, bank, s, n), 33144) * 1.7, 0) for s, n in keys]
    packed = b.brr(jobs)

    def block(addr, data): return struct.pack("<HH", len(data), addr) + data
    at, entries, body = waves_at, b"", b""
    for p in packed[:first]:
        entries += struct.pack("<HH", at, at); body += p; at += len(p)
    low, end = at + 31 & ~31, 0xFFC0
    spc = b.spc_program()
    assert len(spc) <= 0x100 and len(entries) <= b.DRUM_DIR * 4
    boot = block(0x200, spc) + block(b.DIR, entries) + block(waves_at, body) + struct.pack("<HH", 0, 0x200)
    table, sizes, arrive, i, where = [], [], [], first, SOUND_BANK + 1
    for bank, keys in drums.items():
        # A boss's drums go to the high end, which fills downwards. The keys are in order
        # of first use, so stored backwards the first ones needed arrive first.
        parts = packed[i:i + len(keys)]; i += len(keys)
        body = b""; offs = [0] * len(keys)
        for k in (reversed(range(len(keys))) if bank in BOSS_PACKS(b) else range(len(keys))):
            offs[k] = len(body); body += parts[k]
        body += bytes(-len(body) % 32)
        arrive.append([3 + -(-(len(body) - o) // 32) for o in offs])
        assert low + len(body) <= end and len(keys) <= 24
        heads = [b"".join(struct.pack("<HH", base + o, base + o) for o in offs).ljust(96, b"\0") for base in (low, end - len(body))]
        data = heads[0] + heads[1] + body
        o = (where & 0x7F) * 0x8000
        rom[o:o + len(data)] = data
        table += [0x8000, where, 3 + len(body) // 32, len(body)]
        sizes.append(len(body)); where += 2
    assert where <= 0x100
    n = int(33144 * .002)
    WEB.update(drumBank=SOUND_BANK + 1, low=low, tail=[float(x) for x in .5 + .5 * b.np.cos(b.np.pi * b.np.arange(1, n + 1) / n)],
               drums=[{"from": bank, "keys": keys, "backwards": bank in BOSS_PACKS(b)} for bank, keys in drums.items()])
    names = list(drums)
    pack_of = [names.index(b.SONG_BANK[s]) if s in b.SONG_BANK else 255 for s in range(40)]
    follows = [255] * 40
    for a, z in {2: 3, 4: 5, 6: 7, 8: 9, 10: 11, 3: 15, 5: 15, 7: 15, 9: 15, 11: 15, 14: 2, 12: 14, 13: 14, 16: 14}.items(): follows[a] = z
    pp, ps = b.pitches(16); tp, ts = b.pitches(32); nr = b.noise_rates()
    vol = lambda pan: [b.level(b.pulse_mix(v), .45, pan) for v in range(16)]
    inc = [f"LOW_PERIOD = {int(b.CPU / 16 / b.LOW_HZ - 1)}", f"DIR = {b.DIR}", f"DRUM_DIR = {b.DRUM_DIR}",
           f"TRI_WAVE = {3 * len(b.SIZES)}", f"SIZES = {len(b.SIZES)}", f"DRUMS_LOW = {low}", f"DRUMS_END = {end}",
           f"TRI_LEVEL = {b.level(b.tnd_mix(45), .9, b.MID)}", f"DRUM_LEVEL = {b.level(1, 1.7, b.MID)}",
           f"FIRST_PACK = {pack_of[14]}", '.segment "TABLES"', words("packs", table), octets("song_drums", pack_of),
           octets("song_next", follows), octets("stage_song", [2, 2, 4, 6, 8, 10]),
           words("pulse_pitch", pp), octets("pulse_size", ps), words("tri_pitch", tp), octets("tri_size", ts),
           octets("vol_near", vol(b.NEAR)), octets("vol_far", vol(b.FAR)), octets("vol_mid", vol(b.MID)),
           octets("noise_wave", [x[0] for x in nr]), words("noise_pitch", [x[1] for x in nr]),
           octets("noise_level", [b.level(b.tnd_mix(2 * v), .9, b.MID * x[2]) for x in nr for v in range(16)]),
           words("drum_pitch", [min(0x3FFF, int(round(b.CPU / p / b.DSP * 4096))) for p in b.DMC_PERIOD]),
           octets("fade_curve", [255 * f * f // (84 * 84) for f in range(85)]),
           words("drum_keys", [f".loword(keys_{k})" for k in drums]),
           words("drum_arrive", [f".loword(arrive_{k})" for k in drums])]
    for k, v in zip(drums, arrive): inc.append(words(f"arrive_{k}", v))
    for k, keys in drums.items(): inc.append(octets(f"keys_{k}", [len(keys)] + [v for q in keys for v in q]))
    inc.append("boot_block: .faraddr boot_data\nboot_data: .incbin \"boot.bin\"")
    (TMP / "boot.bin").write_bytes(boot)
    (TMP / "audio.inc").write_text("\n".join(inc) + "\n")
    moved = song_driver(prg)
    (TMP / "driver.bin").write_bytes(moved)
    drv = assemble("driver")
    o = (where & 0x7F) * 0x8000
    assert where < 0x100 and len(drv) < 0x3000
    rom[o:o + len(drv)] = drv
    at = drv.index(moved)
    WEB.update(driverAt=o + at, driver=[[o + at + i, h] for i, h in differences(prg[62 * 0x2000:63 * 0x2000], moved)])
    place(rom, o, drv[:at]); place(rom, o + at + 0x2000, drv[at + 0x2000:])
    text = (TMP / "audio.inc").read_text()
    (TMP / "audio.inc").write_text(text.replace('.segment "TABLES"', f'SOUND_BANK = ${SOUND_BANK:02X}0000\nDRIVER_CALL = ${where:02X}A040\nDRIVER_ZP = $0D00\n.segment "TABLES"', 1))
    code = assemble("audio")
    o = (SOUND_BANK & 0x7F) * 0x8000
    place(rom, o, code)
    print(f"sound: {len(code)} bytes of code and tables, drums from ${low:04X}, biggest pair {max(sizes)}")


def song_driver(prg):
    """The sound driver with its memory moved, so that two can run."""
    d = bytearray(prg[62 * 0x2000:63 * 0x2000])
    size = {}                                 # instruction lengths of the 6502
    for op in range(256):
        lo = op & 31
        size[op] = 3 if op == 0x20 or lo in (0x0C, 0x0D, 0x0E, 0x19, 0x1C, 0x1D, 0x1E) else 1 if op in (0x40, 0x60, 0, 0x9A, 0xBA) or lo in (0x08, 0x0A, 0x18, 0x1A) else 2
    code = reachable(d, size)
    n = 0
    for i in sorted(code):
        op, a = d[i], d[i + 1] | d[i + 2] << 8
        if size[op] != 3: continue
        new = None
        if 0x6D8 <= a < 0x800: new = struct.pack("<BH", op, a + 0x4A8)
        elif 0xC0 <= a < 0x100: new = struct.pack("<BH", op, a + 0xD00)
        elif op == 0xAD and a == 0x4015: new = b"\xA9\x00\xEA"
        elif op in (0x8D, 0x8E, 0x8C) and 0x4000 <= a < 0x4018: new = struct.pack("<BH", op, a - 0x3800)
        elif op == 0x8D and a == 0x8000: new = b"\x8D\xE3\x09"
        elif op == 0x8D and a == 0x800B: new = b"\x20\x00\xA0"
        if new: d[i:i + 3] = new; n += 1
    print(f"songs' driver: {len(code)} instructions, {n} moved")
    return bytes(d)


def reachable(d, size):
    """Offsets of all instructions the driver can reach."""
    seen, todo = set(), [d[i + 1] | d[i + 2] << 8 for i in range(0, 0x1B, 3)]
    for a, z in ((0x10C4, 0x1192), (0x1254, 0x1274)):       # addresses for the indirect jumps
        todo += [t for t in (d[k] | d[k + 1] << 8 for k in range(a, z, 2)) if 0x8000 <= t < 0x8FD4]
    while todo:
        a = todo.pop()
        while 0x8000 <= a < 0xA000 and a - 0x8000 not in seen:
            i = a - 0x8000
            op = d[i]; seen.add(i)
            t = d[i + 1] | d[i + 2] << 8
            if op == 0x4C: todo.append(t); break
            if op == 0x20: todo.append(t)
            if op in (0x60, 0x40, 0x6C): break
            if op & 31 == 0x10: todo.append(a + 2 + (d[i + 1] ^ 0x80) - 0x80)
            a += size[op]
    return seen


def assemble(name):
    rel, cc = "work/sfc/game", "work/cc65/root/usr/bin/"
    wsl(cc + "ca65", "-g", "-I", rel, "--bin-include-dir", rel, "-l", f"{rel}/{name}.lst", "-o", f"{rel}/{name}.o", f"sfc/game/{name}.s")
    wsl(cc + "ld65", "-C", f"sfc/game/{name}.cfg", "-o", f"{rel}/{name}.bin", f"{rel}/{name}.o", "-Ln", f"{rel}/{name}_labels.txt")
    return (TMP / f"{name}.bin").read_bytes()


def release(rom):
    """Put the parts and web.js into the web patcher."""
    here = pathlib.Path(__file__).resolve().parent
    page = ROOT / "index.html"
    html = page.read_bytes().decode()
    gen = "\n".join(["// BEGIN SUPER FAMICOM, written by sfc/game/build.py --release",
                     f'const SFC_CRC = "{zlib.crc32(rom):08x}";',
                     f'const SFC_MGL = {json.dumps((ROOT / "sfc/Super Astro Ninja Man.mgl").read_text())};',
                     f"const SFC = {json.dumps(WEB, separators=(',', ':'))};",
                     (here / "web.js").read_text().rstrip(), "// END SUPER FAMICOM"]).replace("\n", "\r\n" if "\r\n" in html else "\n")
    html, n = re.subn(r"// BEGIN SUPER FAMICOM.*?// END SUPER FAMICOM", lambda _: gen, html, flags=re.S)
    assert n == 1, "index.html: Super Famicom section not found"
    page.write_bytes(html.encode())
    print(f"index.html updated, CRC32 {zlib.crc32(rom):08x}")


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--nes", default=ROOT / "roms/Astro Ninja Man DX.nes")
    ap.add_argument("--out", type=pathlib.Path, default=ROOT / "sfc/Super Astro Ninja Man.sfc")
    ap.add_argument("--release", action="store_true")
    a = ap.parse_args()
    TMP.mkdir(parents=True, exist_ok=True)
    nes = pathlib.Path(a.nes).read_bytes()
    prg, chr_ = bytearray(nes[16:16 + 0x80000]), bytearray(nes[16 + 0x80000:][:0x40000])
    stubs = changes.apply(prg, chr_, SHIMS, MENU)
    n = patch(prg)
    WEB.update(prg=differences(nes[16:16 + 0x80000], prg), chr=differences(nes[16 + 0x80000:][:0x40000], chr_))
    # Famicom tiles hold one bit plane after the other, Super Famicom tiles alternate rows
    chr_ = b"".join(bytes(chr_[t + k // 2 + (k & 1) * 8] for k in range(16)) for t in range(0, len(chr_), 16))
    head, tail = tables()
    (TMP / "tables.inc").write_text(head.split(".segment")[0])
    (TMP / "data.inc").write_text(tail)
    shim = assemble("game")
    assert len(shim) == 0x2000
    WEB["shim"] = base64.b64encode(shim).decode()
    label = {x[2].lstrip("."): int(x[1], 16) for x in map(str.split, (TMP / "game_labels.txt").read_text().splitlines())}
    page = lambda k: prg[k * 0x2000:][:0x2000]
    names = "OAM T_STAMP T_SLOT USED CACHE win S_TILE S_ZONE S_STAMP S_PREV S_LAST S_UPPER S_LOWER".split()
    at = dict(re.findall(r"^(\w+) +(?:= \$7F)(\w{4})\b", (ROOT / "sfc/game/game.s").read_text(), re.M))
    (TMP / "sprites.inc").write_text("".join(f"{n} = ${at[n]}\n" for n in names) + f"CROP = {CROP}\n"
        f"LOW_SPRITE = $80{label['low_far'] & 0xFFFF:04X}\nFIND_TILE = $80{label['find_far'] & 0xFFFF:04X}\n")
    (TMP / "attributes.inc").write_text(tail[tail.index("attributes:"):])
    sprites = assemble("sprites")
    rom = bytearray(b"".join(page(62) + page(k) + shim + page(63) for k in range(64)))
    rom += chr_
    for i in range(0, len(chr_), 16): rom += chr_[i:i + 16] + bytes(16)
    rom += bytes(0x400000 - len(rom))
    sound(nes[16:16 + 0x80000], rom)
    assert not any(rom[0x79 * 0x8000:0x7A * 0x8000])
    place(rom, 0x79 * 0x8000, sprites)
    font = 0x200000 + (13 * 64 - 0x40 + 32) * 16
    (TMP / "menu.inc").write_text("".join(f"{k} = ${v:04X}\n" for k, v in stubs.items()) + "GAME_BANK = $BB0000\n"
        f"START = $80{label['start'] & 0xFFFF:04X}\nAUDIO = ${SOUND_BANK:02X}8000\nFONT_AT = ${font & 0x7FFF | 0x8000:04X}\nFONT_BANK = ${0x80 | font >> 15:02X}\n")
    (TMP / "names.inc").write_text(changes.names())
    code = assemble("menu"); o = MENU >> 16 & 0x7F
    assert not any(rom[o * 0x8000:][:len(code)])
    place(rom, o * 0x8000, code)
    assert len(code) <= 0x4000
    o = (STARS >> 16 & 0x7F) * 0x8000 + (STARS & 0x7FFF)
    place(rom, o, stars.build())
    rom[0x7FC0:0x8000] = b"SUPER ASTRO NINJA MAN" + bytes((0x30, 0, 0x0C, 0, 0, 0, 0)) + b"\xFF\xFF\0\0" + bytes(32)
    for at, name in {0x7FEA: "vec_nmi", 0x7FEE: "vec_irq", 0x7FFC: "start"}.items():
        rom[at:at + 2] = struct.pack("<H", label[name])
    c = sum(rom) & 0xFFFF
    rom[0x7FDC:0x7FE0] = struct.pack("<HH", c ^ 0xFFFF, c)
    place(rom, 0x7FC0, bytes(rom[0x7FC0:0x8000]))
    a.out.write_bytes(rom)
    if a.release: release(rom)
    print(f"{a.out.name}: {n} accesses patched, {len(shim.rstrip(bytes(1)))} of 8192 bytes used at $C000")


if __name__ == "__main__":
    main()

"""Build Astro Ninja Man CV1000 from your own ROM files.

  python patch.py [DSMBL_ZIP] [NES_FILE] [--out DIR]

Needs Node.js, which runs the sound converter (the web page needs nothing).
Without arguments it looks in roms/ for dsmbl.zip and "Astro Ninja Man DX.nes".
Writes astroninja1000.zip and the MiSTer .mra to work/out/. The files are the
same as the web patcher's (index.html).

For development:
  --release   compile the program and publish it as a new build: the build
              number goes up by one and the date is set in the .mra, and
              index.html, src/program.bin, src/sound/sound.wasm and the root
              patch.py are updated. The number only goes up when the game's own
              files changed, not for web page or patcher changes. Needs WSL and LLVM (see src/cv1000/README.md).
  --mame      also write work/roms/dsmbl.zip, the same files under a set name
              MAME 0.289 knows.

Edit src/patch.py, not the copy in the root folder.
"""
import argparse, base64, datetime, hashlib, json, pathlib, re, shutil, struct, subprocess, sys, zipfile, zlib

ROOT = pathlib.Path(__file__).resolve().parent
if ROOT.name == "src":
    ROOT = ROOT.parent

MRA = ROOT / "mister/Astro Ninja Man CV1000.mra"   # build number, date and output CRC live here
PROGRAM = ROOT / "src/program.bin"                 # compiled src/cv1000; contains no ROM data
SOUND = ROOT / "src/sound/sound.wasm"              # compiled src/sound; contains no ROM data
PATCHED_ZIP_NAME = "astroninja1000.zip"            # must equal <rom zip="..."> in the .mra
NES = "astro ninja man dx.nes"

# Same table as FILES in index.html: size, crc32, sha1
FILES = {
    "u4":  (4194304, "77fc5ad1", "afe044fc16e9494143c876879b033caccd08cf22"),
    "u2":  (138412032, "d6b85b7a", "4674f6ad07f6a03904ca3d05060816b8fe061add"),
    "u23": (4194304, "a9536a6a", "4b9dcaf6803b1fcfdf73ae9daabc4508fec71631"),
    "u24": (4194304, "3b673326", "1ae847eb4e752fef1d72081d82344f0ad0537c31"),
    NES:   (786448, "63f66b7c", "368ca52935f7b8aaf70431c8556a0d20bc67bbc6"),
}

# u4 layout, in CPU byte order (the file has the bytes of each 16-bit word swapped).
# Same numbers in index.html and src/cv1000/cv1000.h.
NES_AT = 0x100000
FPGA_AT = 0x300000                    # "FPGA", length, firmware
FPGA_SRC, FPGA_LEN = 0x2C60, 290405   # blitter firmware in dsmbl's u4


def swap16(data):
    b = bytearray(data)
    b[0::2], b[1::2] = b[1::2], b[0::2]
    return bytes(b)


def build_u4(program, donor_u4, nes):
    if len(program) > NES_AT:
        raise SystemExit("the program is too big")
    img = bytearray(b"\xff" * len(donor_u4))
    img[:len(program)] = program
    img[NES_AT:NES_AT + len(nes)] = nes
    img[FPGA_AT:FPGA_AT + 8] = struct.pack(">4sI", b"FPGA", FPGA_LEN)
    img[FPGA_AT + 8:FPGA_AT + 8 + FPGA_LEN] = swap16(donor_u4)[FPGA_SRC:FPGA_SRC + FPGA_LEN]
    return swap16(img)


def build_sound(nes_path):
    """The game's music and effects as u23 and u24."""
    node = shutil.which("node")
    if not node:
        raise SystemExit("Node.js is needed to convert the sound; or use the web patcher, index.html")
    out = ROOT / "work/build/sound.bin"
    out.parent.mkdir(parents=True, exist_ok=True)
    subprocess.run([node, str(ROOT / "src/sound/convert.mjs"), str(nes_path), str(out)], check=True)
    rom = swap16(out.read_bytes())
    return {"u23": rom[:0x400000], "u24": rom[0x400000:]}


def build(program, src, nes_path):
    return {"u2": src["u2"], **build_sound(nes_path), "u4": build_u4(program, src["u4"], src[NES])}


def load(dsmbl, nes_path):
    """The verified input files."""
    got = {}
    with zipfile.ZipFile(dsmbl) as z:
        for name in ("u4", "u2", "u23", "u24"):
            size, crc, _ = FILES[name]
            hit = [i for i in z.infolist() if i.file_size == size and i.CRC == int(crc, 16)]
            if not hit:
                raise SystemExit(f"{dsmbl}: {name} (CRC32 {crc}) not found; this must be the dsmbl set")
            got[name] = z.read(hit[0])
    nes = pathlib.Path(nes_path).read_bytes()
    if len(nes) != FILES[NES][0] or zlib.crc32(nes) != int(FILES[NES][1], 16):
        raise SystemExit(f"{nes_path}: CRC32 {zlib.crc32(nes):08x}, expected {FILES[NES][1]}")
    got[NES] = nes
    for name, data in got.items():
        if hashlib.sha1(data).hexdigest() != FILES[name][2]:
            raise SystemExit(f"{name}: wrong SHA-1")
    return got


def crcs(files):
    return {name: f"{zlib.crc32(data):08x}" for name, data in files.items()}


def mra_crcs(mra):
    return {name: crc.lower() for name, crc in re.findall(r'<part name="(u\d+)"\s+crc="([0-9a-fA-F]{8})"', mra)}


def mra_build(mra):
    m = re.search(r"<name>[^<]*\((\d\d/\d\d/\d{4}) B(\d+)\)</name>", mra)
    return m[1], int(m[2])


def write_zip(path, files):
    path.parent.mkdir(parents=True, exist_ok=True)
    with zipfile.ZipFile(path, "w", zipfile.ZIP_DEFLATED, compresslevel=1) as z:
        for name, data in files.items():
            z.writestr(name, data)


def release(src, nes_path):
    clang = shutil.which("clang") or r"C:\Program Files\LLVM\bin\clang.exe"
    subprocess.run([clang, "--target=wasm32", "-O3", "-nostdlib", "-ffreestanding", "-fno-strict-aliasing", "-mbulk-memory",
                    "-w", "-Wl,--no-entry", "-Wl,--strip-all", "-o", str(SOUND), "src/sound/convert.c"], cwd=ROOT, check=True)
    subprocess.run(["wsl", "-d", "Ubuntu-24.04", "--", "make", "-C", "src/cv1000"], cwd=ROOT, check=True,
                   stdout=subprocess.DEVNULL)
    program = (ROOT / "work/build/program.bin").read_bytes()
    files = build(program, src, nes_path)
    new = crcs(files)
    mra = MRA.read_bytes().decode()
    number = mra_build(mra)[1]
    if mra_crcs(mra) != new:
        number += 1
        stamp = f"({datetime.date.today():%m/%d/%Y} B{number})"
        mra = re.sub(r"\(\d\d/\d\d/\d{4} B\d+\)", stamp, mra)
        for name, crc in new.items():
            mra = re.sub(rf'(<part name="{name}"\s+crc=")[0-9a-fA-F]{{8}}', rf"\g<1>{crc}", mra)
        MRA.write_bytes(mra.encode())
        print(f"new build: {stamp}")
    else:
        print(f"files unchanged, still build {number}")
    PROGRAM.write_bytes(program)
    page = ROOT / "index.html"
    html = page.read_bytes().decode()
    gen = "\r\n".join([
        "// BEGIN GENERATED by src/patch.py --release",
        f"const BUILD = {number};",
        f"const OUT_CRC = {json.dumps(new)};",
        f"const PROGRAM = {json.dumps(base64.b64encode(program).decode())};",
        f"const SOUND_WASM = {json.dumps(base64.b64encode(SOUND.read_bytes()).decode())};",
        f"const MRA_TEMPLATE = {json.dumps(mra)};",
        "// END GENERATED"])
    html, n = re.subn(r"// BEGIN GENERATED.*?// END GENERATED", lambda _: gen, html, flags=re.S)
    if n != 1:
        raise SystemExit("index.html: generated section not found")
    page.write_bytes(html.encode())
    if pathlib.Path(__file__).resolve() != ROOT / "patch.py":
        shutil.copyfile(__file__, ROOT / "patch.py")
    return files


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("dsmbl", nargs="?", default=ROOT / "roms/dsmbl.zip")
    ap.add_argument("nes", nargs="?", default=ROOT / "roms/Astro Ninja Man DX.nes")
    ap.add_argument("--out", type=pathlib.Path, default=ROOT / "work/out")
    ap.add_argument("--release", action="store_true")
    ap.add_argument("--mame", action="store_true")
    a = ap.parse_args()
    for f in (a.dsmbl, a.nes):
        if not pathlib.Path(f).is_file():
            raise SystemExit(f"{f} not found (see --help)")
    src = load(a.dsmbl, a.nes)
    out = release(src, a.nes) if a.release else build(PROGRAM.read_bytes(), src, a.nes)
    mra = MRA.read_bytes().decode()
    if crcs(out) != mra_crcs(mra):
        raise SystemExit(f"the files are {crcs(out)} but the .mra says {mra_crcs(mra)}")
    write_zip(a.out / PATCHED_ZIP_NAME, out)
    (a.out / MRA.name).write_bytes(mra.encode())
    if a.mame:   # the set MAME runs in place of the real one
        write_zip(ROOT / "work/roms/dsmbl.zip", out)
    date, number = mra_build(mra)
    print(f"build {number} ({date}), {crcs(out)} -> {a.out / PATCHED_ZIP_NAME}")


if __name__ == "__main__":
    sys.exit(main())

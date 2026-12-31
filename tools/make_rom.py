"""Pack the compiled program into a CV1000-D U4 image and a MAME stand-in set.

  python tools/make_rom.py [--nes PATH] [--fpga PATH]

--nes: your own Astro Ninja Man DX .nes file. Without it the ROM shows the
hardware test screen.

--fpga: your own CV1000-D dump (u4 file or MAME zip). The blitter FPGA
firmware is copied out of it. MAME runs without it; a real board does not.
Outputs (never commit them): work/build/u4, work/roms/dsmbl.zip
"""
import argparse, pathlib, struct, zipfile, zlib

ROOT = pathlib.Path(__file__).resolve().parent.parent
U4_SIZE, FPGA_AT, FPGA_LEN = 0x400000, 0x300000, 290405
NES_AT, NES_SIZE = 0x100000, 16 + 0x80000 + 0x40000
FPGA_SUM = 0xE1  # revision D, as identified by MAME


def swap16(data):
    b = bytearray(data)
    b[0::2], b[1::2] = b[1::2], b[0::2]
    return bytes(b)


def read_u4(path):
    if zipfile.is_zipfile(path):
        with zipfile.ZipFile(path) as z:
            names = [n for n in z.namelist() if n.lower().endswith("u4")]
            if len(names) != 1:
                raise SystemExit(f"{path}: expected one u4 file, found {names}")
            data = z.read(names[0])
    else:
        data = pathlib.Path(path).read_bytes()
    if len(data) != U4_SIZE:
        raise SystemExit(f"{path}: u4 is {len(data)} bytes; a CV1000-D u4 is {U4_SIZE}")
    return swap16(data)


def find_fpga(u4):
    at = u4.find(b"\xff\xff\xff\xff\x6a")
    while at >= 0:
        for start in range(max(0, at - 32), at + 1):
            blob = u4[start:start + FPGA_LEN]
            if len(blob) == FPGA_LEN and sum(blob) & 0xFF == FPGA_SUM:
                return blob
        at = u4.find(b"\xff\xff\xff\xff\x6a", at + 1)
    raise SystemExit("FPGA firmware (revision D) not found in that u4")


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--fpga")
    ap.add_argument("--nes")
    args = ap.parse_args()

    prog = (ROOT / "work/build/program.bin").read_bytes()
    if len(prog) > NES_AT:
        raise SystemExit("program is too big")
    img = bytearray(b"\xff" * U4_SIZE)
    img[:len(prog)] = prog
    if args.nes:
        nes = pathlib.Path(args.nes).read_bytes()
        if nes[:4] != b"NES\x1a" or len(nes) != NES_SIZE or nes[6] >> 4 != 4:
            raise SystemExit(f"{args.nes}: not a 512K+256K MMC3 .nes file")
        img[NES_AT:NES_AT + len(nes)] = nes
    if args.fpga:
        blob = find_fpga(read_u4(args.fpga))
        img[FPGA_AT:FPGA_AT + 8] = struct.pack(">4sI", b"FPGA", len(blob))
        img[FPGA_AT + 8:FPGA_AT + 8 + len(blob)] = blob
    u4 = swap16(img)
    (ROOT / "work/build/u4").write_bytes(u4)

    # Sound, if patch.py has converted it. The other chips are not used.
    snd = ROOT / "work/build/sound.bin"
    snd = swap16(snd.read_bytes()) if snd.exists() else b"\xff" * 0x800000
    out = ROOT / "work/roms/dsmbl.zip"
    out.parent.mkdir(parents=True, exist_ok=True)
    with zipfile.ZipFile(out, "w", zipfile.ZIP_DEFLATED, compresslevel=1) as z:
        z.writestr("u4", u4)
        z.writestr("u2", b"\xff" * 0x8400000)
        z.writestr("u23", snd[:0x400000])
        z.writestr("u24", snd[0x400000:])
    print(f"game {'included' if args.nes else 'NOT included (test screen)'}")
    print(f"program {len(prog)} bytes, FPGA firmware {'included' if args.fpga else 'NOT included (MAME only)'}")
    print(f"u4 crc32 {zlib.crc32(u4):08x} -> {out}")


if __name__ == "__main__":
    main()

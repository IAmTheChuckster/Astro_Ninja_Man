"""Changes to the game itself, made to the .nes data before it is turned into a
Super Famicom ROM: five stages in one game, layered ground, and the title menu.
The stages and the ground are the CV1000 version's; src/nes/mods.c explains them."""
import pathlib, re

MODS = pathlib.Path(__file__).resolve().parents[2] / "src/nes/mods.c"
CABINET = {0xF670, 0xF690, 0xFF17}            # the arcade's TEST button: not here
STUBS = 0xBA30                                # free space in bank 59
GROUND_LINES, GROUND = 0xF6A0, 0xF6B0         # free space in bank 63
GROUND_MAPPER = {63: "16b8 16bb 16c6"}        # mapper writes in the ground's new code

# compact capitals for the long menu line, 6 rows
LETTERS = {
    "S": "1111 1100 1111 0011 0011 1111", "U": "1101 1101 1101 1101 1101 1111", "P": "1111 1101 1101 1111 1100 1100",
    "E": "1111 1100 1111 1100 1100 1111", "R": "1111 1101 1101 1110 1101 1101", "F": "1111 1100 1111 1100 1100 1100",
    "A": "0110 1101 1101 1111 1101 1101", "M": "11011 11111 11111 11011 11011 11011", "I": "11 11 11 11 11 11",
    "C": "1111 1101 1100 1100 1101 1111", "O": "1111 1101 1101 1101 1101 1111", "N": "1001 1101 1111 1111 1011 1001",
    "D": "1110 1101 1101 1101 1101 1110", " ": "0 0 0 0 0 0"}


def numbers(text): return [int(x, 0) for x in re.findall(r"0x[0-9A-Fa-f]+|\b\d+\b", re.sub(r"/\*.*?\*/", "", text, flags=re.S))]


def apply(prg, chr_, shims, menu):
    """Change prg and chr_ (bytearrays). Returns the title menu's entry points for menu.s."""
    src = MODS.read_text()

    def put(bank, at, data):
        o = bank * 0x2000 + (at & 0x1FFF); prg[o:o + len(data)] = bytes(data)

    def array(name): return numbers(re.search(name + r"\[\d*\] = \{(.*?)\};", src, re.S)[1])

    table = re.sub(r"/\*.*?\*/", "", src[src.index("patches[] = {"):src.index("static uint8_t *game;")], flags=re.S)
    n = 0
    for m in re.finditer(r"\{ (\d+), (0x\w+), (\d+), \{(.*?)\} \}", table, re.S):
        bank, at, size, data = int(m[1]), int(m[2], 16), int(m[3]), numbers(m[4])
        assert len(data) == size
        if at in CABINET: continue
        put(bank, at, data); n += 1
    assert n == 22, n
    put(60, 0xA320, bytes(0x80))                                # Quick Game's score table

    for i in (2, 3, 5): put(63, 0xF4A6 + 2 * i, array("strips"))
    # its new code moves from $FFAD, where bank 0 has the Super Famicom's header
    code, at = array(r"\bcode"), GROUND
    for k, old, new in ((3, [0xBC, 0xE0, 0xFF], GROUND_LINES),):
        assert code[k:k + 3] == old; code[k + 1:k + 3] = new & 255, new >> 8
    assert code[14:20] == [0xA9, 0xD0, 0x85, 0xA4, 0xA9, 0xFF] and code[-3:] == [0x4C, 0xC9, 0xFF]
    code[15], code[19] = at + 0x23 & 255, at >> 8
    code[-2:] = at + 0x1C & 255, at >> 8
    assert all(prg[63 * 0x2000 + (k & 0x1FFF)] == 255 for k in range(GROUND_LINES, at + len(code)))
    put(63, 0xF56E, [0x4C, at & 255, at >> 8])
    put(63, at, code)
    put(63, GROUND_LINES, array("lines"))
    for tile, count, y, colour in ((0x3F7F, 8, 5, 3), (0x3F87, 8, 2, 3), (0x3F8F, 8, 3, 0), (0x3F60, 6, 5, 3), (0x3F6D, 6, 2, 3)):
        for t in range(tile, tile + count):
            chr_[t * 16 + y] = 255 * (colour & 1)
            chr_[t * 16 + y + 8] = 255 * (colour >> 1)

    def dot(x, y, colour):
        row, col = y // 8 - 22, x // 8 - 9
        t = (217 * 64 - 0x40) + (0x42, 0x60, 0x88)[row] + col
        m = 0x80 >> (x & 7)
        for p in (0, 1):
            o = t * 16 + (y & 7) + 8 * p
            chr_[o] = chr_[o] & ~m | (m if colour >> p & 1 else 0)

    for y in range(189, 197):
        for x in range(90, 178): dot(x, y, 1)
    x = 90
    for c in "SUPER FAMICOM SOUND":
        rows = LETTERS[c].split()
        for y, r in enumerate(rows):
            for k, b in enumerate(r):
                if b == "1": dot(x + k, 190 + y, 3)
        x += len(rows[0]) + 1
    assert x <= 179, x

    # the second line of the menu: fade out, then the player
    put(59, 0xBA09, [0x20, 0x54, 0xFC, 0x20, 0x7B, 0xFC, 0x5C, menu & 255, menu >> 8 & 255, menu >> 16])

    # for the player: a song or effect, the effects' work of a frame, silence
    enter, back = [0x8B, 0x0B, 0xF4, 0, 0, 0x2B, 0x4B, 0xAB, 0xE2, 0x30], [0x2B, 0xAB, 0xC2, 0x10, 0x6B]
    jsr = lambda name: [0x20, shims.index(name) * 3, 0xC0]
    parts = {"SONG": jsr("song"), "EFFECTS": jsr("effects"),
             "STOP": [0xA9, 0x0F, 0x85, 0xFF, 0xA9, 0, 0x8D, 0x52, 0x0A, 0x20, 0x00, 0x80,
                      0xA9, 0x30, 0x8D, 0x44, 0x08, 0x8D, 0x4C, 0x08, 0xA9, 0] + jsr("stop")}
    at, where = STUBS, {}
    for name, code in parts.items():
        code = enter + code + back
        where[name] = at; put(59, at, code); at += len(code)
    return where


NAMES = {1: "MUSIC", 2: "STAGE 1", 3: "STAGE 1 BOSS", 4: "STAGE 2", 5: "STAGE 2 BOSS", 10: "STAGE 3", 11: "STAGE 3 BOSS",
         6: "STAGE 4", 7: "STAGE 4 BOSS", 8: "STAGE 5", 9: "STAGE 5 BOSS", 13: "SCORE TABLE", 14: "TITLE",
         15: "STAGE CLEAR", 16: "GAME OVER"}


def names():
    return "names:\n" + "".join(f'  .byte "{NAMES.get(i, "MUSIC" if i < 17 else "SOUND EFFECT"):16}"\n' for i in range(40))

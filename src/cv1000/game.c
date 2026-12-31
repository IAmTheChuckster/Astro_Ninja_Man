/* Runs the NES core: pictures through the blitter, arcade controls as the pad. */
#include "hw.h"
#include "../nes/nes.h"
#include "../nes/palette.h"

/* Tint that turns white into each 5-bit level. */
static u8 tint5[32];
static const u16 flip_attr[4] = { 0, 0x0800, 0x0400, 0x0C00 };

static u8 rom_ram[16 + NES_PRG_SIZE + NES_CHR_SIZE] __attribute__((aligned(32)));

/* Test replay: tools/test_game.lua puts one pad byte per frame here. */
#define REPLAY       0xAC800000
#define REPLAY_MAGIC 0x5245504C

/* ---- Tiles kept in VRAM, ready coloured ----
 * Each palette in use owns a sheet with room for every tile: 1024 tiles across
 * by 16 down. Tiles are decoded into it the first time they are drawn. */
#define SHEETS     27
#define SHEET_Y(n) (640 + (n) * 128)
#define TILES      (NES_CHR_SIZE / 16)

static struct { u32 key, used; u32 pair[16]; u8 have[TILES]; } sheet[SHEETS];
static u32 frame = 1;
static int fb_x;                       /* where the NES picture starts in VRAM */

int vid_palette(int c1, int c2, int c3)
{
    u32 key = 0x80000000 | (c1 << 16) | (c2 << 8) | c3;
    u32 rgb[4];
    int i, old = 0;
    for (i = 0; i < SHEETS; i++) {
        if (sheet[i].key == key) { sheet[i].used = frame; return i; }
        if (sheet[i].used < sheet[old].used) old = i;
    }
    sheet[old].key = key;
    sheet[old].used = frame;
    rgb[0] = 0;                        /* transparent */
    rgb[1] = nes_rgb[c1];
    rgb[2] = nes_rgb[c2];
    rgb[3] = nes_rgb[c3];
    for (i = 0; i < 16; i++)
        sheet[old].pair[i] = (rgb[((i >> 1) & 1) | ((i >> 2) & 2)] << 16) | rgb[(i & 1) | ((i >> 1) & 2)];
    for (i = 0; i < TILES; i += 4) *(u32 *)(sheet[old].have + i) = 0;
    return old;
}

void vid_fill(int x, int y, int w, int h, int colour)
{
    u32 c = nes_rgb[colour];
    /* tint 0x80 is 100% of white, in steps of 1/31 */
    fill(fb_x + x, FB_Y + y, w, h, tint5[(c >> 10) & 31] << 16 | tint5[(c >> 5) & 31] << 8 | tint5[c & 31]);
}

void vid_dot(int x, int y, int w, uint16_t c)
{
    u32 *d = (u32 *)lp;
    d[0] = (0x1000 << 16) | 0xFFFF;
    d[1] = (WHITE_X << 16) | WHITE_Y;
    d[2] = ((fb_x + x) << 16) | (FB_Y + y);
    d[3] = (w - 1) << 16;
    d[4] = tint5[(c >> 10) & 31] << 16 | tint5[(c >> 5) & 31] << 8 | tint5[c & 31];
    lp += 10;
}

/* Fades change every colour at once, so this has to be quick: two pixels per
 * table lookup, indexed by the high plane in bits 5-4 and the low in 3-2. */
static void decode(int id, u32 tile)
{
    const u8 *c = nes_chr + tile * 16;
    const u8 *t = (const u8 *)sheet[id].pair;
    u32 *d = (u32 *)upload((tile & 1023) * 8, SHEET_Y(id) + (tile >> 10) * 8, 8, 8);
    int y;
#define PAIR(n) (*(const u32 *)(t + (n)))
    for (y = 8; y; y--, c++, d += 4) {
        u32 lo = c[0], hi = c[8];
        d[0] = PAIR(((hi >> 2) & 0x30) | ((lo >> 4) & 0x0C));
        d[1] = PAIR((hi & 0x30)        | ((lo >> 2) & 0x0C));
        d[2] = PAIR(((hi << 2) & 0x30) | (lo & 0x0C));
        d[3] = PAIR(((hi << 4) & 0x30) | ((lo << 2) & 0x0C));
    }
    sheet[id].have[tile] = 1;
}

void vid_tile(int id, uint32_t tile, int sx, int sy, int x, int y, int w, int h, int flip)
{
    u32 *d;
    if (!sheet[id].have[tile]) decode(id, tile);
    if (flip & VID_FLIP_X) sx = 8 - sx - w;
    if (flip & VID_FLIP_Y) sy = 8 - sy - h;
    d = (u32 *)lp;
    d[0] = ((0x1000 | ATTR_TRANSPARENT | flip_attr[flip]) << 16) | 0xFFFF;
    d[1] = (((tile & 1023) * 8 + sx) << 16) | (SHEET_Y(id) + (tile >> 10) * 8 + sy);
    d[2] = ((fb_x + x) << 16) | (FB_Y + y);
    d[3] = ((w - 1) << 16) | (h - 1);
    d[4] = NORMAL;                     /* 0080 8080 */
    lp += 10;
}

void vid_tiles_changed(int first, int count)
{
    int i, t;
    for (i = 0; i < SHEETS; i++)
        for (t = first; t < first + count; t++) sheet[i].have[t] = 0;
}

static u8 pad(u32 p, int start, int select)
{
    u8 n = 0;
    if (p & IN_A) n |= NES_A;
    if (p & IN_B) n |= NES_B;
    if (p & IN_UP) n |= NES_UP;
    if (p & IN_DOWN) n |= NES_DOWN;
    if (p & IN_LEFT) n |= NES_LEFT;
    if (p & IN_RIGHT) n |= NES_RIGHT;
    if (start) n |= NES_START;
    if (select) n |= NES_SELECT;
    return n;
}

void game(const u8 *rom)
{
    u32 i, seen;
    int back = 0;

    for (i = 0; i < sizeof rom_ram; i += 4) *(u32 *)(rom_ram + i) = *(const u32 *)(rom + i);
    game_mods(rom_ram);
    if (!nes_init(rom_ram)) return;
    for (i = 0; i < 12; i += 3) rom_ram[16 + 62 * 0x2000 + i] = 2; /* see nes_sound */
    sound_init(rom_ram);

    for (i = 0; i < 32; i++) tint5[i] = i * 4 + (i > 15);

    list_begin();
    clip_screen(0);
    load_white();
    fill(FB_X(0), FB_Y, SCREEN_W, SCREEN_H, 0);
    fill(FB_X(1), FB_Y, SCREEN_W, SCREEN_H, 0);
    list_run(FB_X(0), FB_Y);
    blit_wait();

    TMU_TSTR = 0;
    TMU_TCOR0 = 0xFFFFFFFF;
    TMU_TCNT0 = 0xFFFFFFFF;
    TMU_TCR0 = 0; /* peripheral clock / 4, counting down */
    TMU_TSTR = 1;

    ST->ram_addr = (u32)nes_ram;
    ST->magic = MAGIC_GAME;
    seen = vblanks;
    for (;;) {
        u8 in;
        u32 p1 = (u8)~PORT_D, p2 = (u8)~PORT_L, sys = (u8)~PORT_C, t = TMU_TCNT0;

        in = pad(p1, sys & IN_START1, sys & (IN_COIN1 | IN_COIN2 | IN_SERVICE));
        if ((in & GAME_TEST) == GAME_TEST) in &= ~GAME_TEST;    /* not a real stick */
        if (sys & IN_TEST) in |= GAME_TEST;
        nes_pad[1] = pad(p2, 0, 0);
        if (R32(REPLAY) == REPLAY_MAGIC) in = R8(REPLAY + 4 + frame - 1);
        game_input(in);

        sound_frame();
        list_begin();
        clip_screen(0);
        fb_x = FB_X(back) + 32;
        nes_frame(0);
        list_run(FB_X(back), FB_Y);
        blit_wait();

        t -= TMU_TCNT0;
        ST->work = t;
        if (t > ST->work_max) ST->work_max = t;
        if (vblanks != seen) ST->missed++;
        ST->p1 = p1;
        ST->sys = sys;
        ST->frames = frame++;
        while (vblanks == seen) ;
        seen = vblanks;
        ST->vblanks = seen;
        BLIT_SCROLL_X = FB_X(back);
        BLIT_SCROLL_Y = FB_Y;
        back ^= 1;
    }
}

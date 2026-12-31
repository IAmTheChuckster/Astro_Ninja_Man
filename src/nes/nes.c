/* 6502 CPU, PPU and MMC3. The unit of time is one PPU dot (3 per CPU cycle).
 * Sound registers are accepted; only the DMC's timing is modelled, because
 * the game waits for it. */
#include "nes.h"
#include "palette.h"

typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef int32_t s32;

u8 nes_ram[0x800];
u8 nes_pad[2];
u32 nes_nmi_count;

static const u8 *prg, *chr;
#ifdef NES_BLITTER
const u8 *nes_chr;
static void band_flush(void);
#endif

/* ---- machine state ---- */
static s32 clk;               /* dots since the start of the current line */
static u32 frame_base;        /* total dots, for the test hooks */
static int line;              /* 0-261, 261 is the pre-render line */
static int odd_frame;
static u8 nmi_pending, irq_line, frame_done;

static const u8 *pmap[8];     /* CPU memory in 8K pages; 0 = RAM, 4-7 = PRG */

static u8 m_sel, m_reg[8], m_latch, m_count, m_reload, m_irq_on;
static const u8 *cmap[8];     /* PPU pattern memory in 1K pages */
static u32 cbase[8];          /* the same pages as tile numbers */

static u8 nt[0x800], *ntmap[4], palram[32], oam[256];
static u8 p_ctrl, p_mask, p_status, p_oamaddr, p_w, p_x, p_buf, p_bus;
static u16 p_v, p_t;
static u8 oam_dirty, pal_dirty;
static s32 a12_low_since;     /* dot when A12 last fell, in line time */
static u8 a12;
static s32 hit_dot;           /* sprite 0 hit on this line, or -1 */
static int drawn;             /* pixels of this line already produced */

static u8 pad_strobe, pad_shift[2];

static u8 dmc_ctrl, dmc_len_reg, dmc_on, dmc_irq;
static u16 dmc_left;
static s32 dmc_next;          /* dot of the next sample fetch, in line time */

/* ---- MMC3 ---- */

static void prg_sync(void)
{
    const u8 *r6 = prg + ((m_reg[6] & 63) << 13), *fixed = prg + (62 << 13);
    pmap[4] = (m_sel & 0x40) ? fixed : r6;
    pmap[6] = (m_sel & 0x40) ? r6 : fixed;
    pmap[5] = prg + ((m_reg[7] & 63) << 13);
    pmap[7] = prg + (63 << 13);
}

static void chr_sync(void)
{
    int f = (m_sel & 0x80) ? 4 : 0, i;
    cmap[0 ^ f] = chr + ((m_reg[0] & 0xFE) << 10);
    cmap[1 ^ f] = chr + ((m_reg[0] | 1) << 10);
    cmap[2 ^ f] = chr + ((m_reg[1] & 0xFE) << 10);
    cmap[3 ^ f] = chr + ((m_reg[1] | 1) << 10);
    for (i = 0; i < 4; i++) cmap[(4 + i) ^ f] = chr + (m_reg[2 + i] << 10);
    for (i = 0; i < 8; i++) cbase[i] = (cmap[i] - chr) >> 4;
}

static void mmc3_clock(void)
{
    if (m_count == 0 || m_reload) { m_count = m_latch; m_reload = 0; }
    else m_count--;
    if (m_count == 0 && m_irq_on) irq_line = 1;
}

/* The counter only sees a rise after A12 has been low for a while. */
static void a12_set(int high, s32 when)
{
    if (high) {
        if (!a12 && when - a12_low_since > 10) mmc3_clock();
        a12 = 1;
    } else {
        if (a12) a12_low_since = when;
        a12 = 0;
    }
}

static void mirror(int horizontal)
{
    ntmap[0] = nt;
    ntmap[1] = horizontal ? nt : nt + 0x400;
    ntmap[2] = horizontal ? nt + 0x400 : nt;
    ntmap[3] = nt + 0x400;
}

/* ---- picture ---- */

#ifdef NES_BLITTER
static u16 spr_rows[64];      /* rows of each sprite to be drawn */
#endif
static u16 *out_px;           /* where this frame's pixels go */
#ifndef NES_BLITTER
static u16 rgb[32];           /* the current palette as pixels */
static u32 quad[4][256][2];   /* background palette, 4 pixels of both planes -> 4 pixels */
static u32 linebuf[(8 * 33 + 24) / 2]; /* one line of pixels; starts at the first tile */
static u8 opaque[36];         /* one bit per pixel of linebuf: background not clear */
#endif
static u8 rev8[256];          /* bits reversed, for flipped sprites */
/* The NES shows at most 8 sprites on a line and the game shares them out by
 * turns, which flickers. NES_ALL_SPRITES draws them all. Only the picture
 * changes: the timing (sprite_fetches) still sees 8. */
#ifdef NES_ALL_SPRITES
#define LINE_SPRITES 64
#else
#define LINE_SPRITES 8
#endif
static u8 line_n[240], line_spr[240][LINE_SPRITES];

static void sort_sprites(void)
{
    int i, y, h = (p_ctrl & 0x20) ? 16 : 8;
    oam_dirty = 0;
    for (y = 0; y < 240; y++) line_n[y] = 0;
    for (i = 0; i < 256; i += 4) {
        int top = oam[i] + 1, end = top + h;
#ifdef NES_BLITTER
        spr_rows[i >> 2] = 0;
#endif
        if (end > 240) end = 240;
        for (y = top; y < end; y++)
            if (line_n[y] < LINE_SPRITES) {
                line_spr[y][line_n[y]++] = i;
#ifdef NES_BLITTER
                spr_rows[i >> 2] |= 1 << (y - top);
#endif
            }
    }
}

/* Sprite row address for line y. */
static const u8 *sprite_row(const u8 *s, int y, u32 *addr)
{
    int row = y - 1 - s[0], tile = s[1];
    u32 a;
    if (p_ctrl & 0x20) {
        if (s[2] & 0x80) row = 15 - row;
        a = ((tile & 1) << 12) | ((tile & 0xFE) << 4) | ((row & 8) << 1) | (row & 7);
    } else {
        if (s[2] & 0x80) row = 7 - row;
        a = ((p_ctrl & 8) << 9) | (tile << 4) | (row & 7);
    }
    *addr = a;
    return cmap[a >> 10] + (a & 0x3FF);
}

static u8 tile_blank[NES_CHR_SIZE / 16];
#ifdef NES_STARS
#include "stars.h"
#endif

#ifndef NES_BLITTER
static void sync_pal(void)
{
    int i, g, m = (p_mask & 1) ? 0x30 : 0x3F;
    pal_dirty = 0;
    for (g = 0; g < 8; g++) {
        int changed = 0;
        for (i = 0; i < 4; i++) {
            u16 c = nes_rgb[palram[i ? g * 4 + i : 0] & m];
            if (rgb[g * 4 + i] != c) { rgb[g * 4 + i] = c; changed = 1; }
        }
        if (changed && g < 4) {
            u32 pair[16];     /* two pixels: planes in bits 3-2 (high) and 1-0 (low) */
            u16 *h = (u16 *)pair;
            const u16 *c = rgb + g * 4;
            for (i = 0; i < 16; i++) {
                h[i * 2]     = c[((i >> 1) & 1) | ((i >> 2) & 2)];
                h[i * 2 + 1] = c[(i & 1) | ((i >> 1) & 2)];
            }
            for (i = 0; i < 256; i++) {
                quad[g][i][0] = pair[((i >> 4) & 12) | ((i >> 2) & 3)];
                quad[g][i][1] = pair[((i >> 2) & 12) | (i & 3)];
            }
        }
    }
}

static u32 backdrop(void) { return ((u32)rgb[0] << 16) | rgb[0]; }

/* Background for the current line into linebuf, using the state as it is now. */
static void draw_bg(void)
{
    u32 v = p_v, clear = backdrop(), i, last = ~0u;
    u32 base = ((p_ctrl & 0x10) << 8) | (v >> 12);
    u32 coarse = v & 31, row = (v >> 5) & 31, shift = (row & 2) << 1;
    const u8 *n = ntmap[(v >> 10) & 3], *names = n + (row << 5), *attrs = n + 0x3C0 + ((row >> 2) << 3);
    u32 (*q)[2] = quad[0];
    u32 *d = linebuf;
    u8 *op = opaque;
    for (i = 33; i; i--) {
        u32 a = base | (names[coarse] << 4);
        const u8 *c = cmap[a >> 10] + (a & 0x3FF);
        u32 lo = c[0], hi = c[8];
        if (!(lo | hi)) {
            d[0] = clear; d[1] = clear; d[2] = clear; d[3] = clear;
            *op++ = 0;
        } else {
            const u32 *w;
            if ((coarse >> 1) != last) {
                last = coarse >> 1;
                q = quad[(attrs[coarse >> 2] >> (shift | (coarse & 2))) & 3];
            }
            w = q[(hi & 0xF0) | (lo >> 4)];
            d[0] = w[0]; d[1] = w[1];
            w = q[((hi & 15) << 4) | (lo & 15)];
            d[2] = w[0]; d[3] = w[1];
            *op++ = lo | hi;
        }
        d += 4;
        if (++coarse == 32) {
            coarse = 0;
            last = ~0u;
            v ^= 0x400;
            n = ntmap[(v >> 10) & 3];
            names = n + (row << 5);
            attrs = n + 0x3C0 + ((row >> 2) << 3);
        }
    }
    *op = 0;
}

/* The 8 bits starting at pixel x. */
static inline u32 window(const u8 *m, u32 x)
{
    return ((((u32)m[x >> 3] << 8) | m[(x >> 3) + 1]) >> (8 - (x & 7))) & 0xFF;
}

static void draw_sprites(u16 *px, int from, int end)
{
    static u8 taken[36];
    const u8 *list = line_spr[line];
    int k, n = line_n[line], i;
    for (k = 0; k < n; k++) {
        const u8 *s = oam + list[k];
        const u16 *pal = rgb + 0x10 + ((s[2] & 3) << 2);
        u32 a, lo, hi, m, bg, x = s[3];
        const u8 *c = sprite_row(s, line, &a);
        u16 *d;
        lo = c[0]; hi = c[8];
        m = lo | hi;
        if (!m) continue;
        if (s[2] & 0x40) { lo = rev8[lo]; hi = rev8[hi]; m = rev8[m]; }
        /* keep to the part of the line being drawn, and to the screen */
        if ((int)x < from) m = (int)x + 8 <= from ? 0 : m & (0xFF >> (from - x));
        if ((int)x + 8 > end) m = (int)x >= end ? 0 : m & (0xFF << (x + 8 - end));
        if (x < 8 && !(p_mask & 0x04)) m &= 0xFF >> (8 - x);
        m &= ~window(taken, x);
        if (!m) continue;
        taken[x >> 3] |= m >> (x & 7);
        taken[(x >> 3) + 1] |= (m << 8) >> (x & 7);
        if (list[k] == 0 || (s[2] & 0x20)) {
            bg = window(opaque, x + p_x);
            if (list[k] == 0 && hit_dot < 0 && !(p_status & 0x40)) {
                u32 h = m & bg;
                for (i = 0; h; i++, h = (h << 1) & 0xFF)
                    if ((h & 0x80) && x + i != 255) { hit_dot = x + i + 2; break; }
            }
            if (s[2] & 0x20) m &= ~bg;
        }
        d = px + x;
        for (; m & 0xFF; m <<= 1, lo <<= 1, hi <<= 1, d++)
            if (m & 0x80) *d = pal[((lo >> 7) & 1) | ((hi >> 6) & 2)];
    }
    for (i = 0; i < 36; i++) taken[i] = 0;
}

/* Produce pixels [drawn, end) of the current line. */
static void render_to(int end)
{
    int i, from = drawn;
    u16 *px = (u16 *)linebuf + p_x, *out = out_px + (line << 8);
    if (end > 256) end = 256;
    if (end <= from) return;
    drawn = end;
    if (pal_dirty) sync_pal();

    if (p_mask & 0x08) {
        draw_bg();
        if (!(p_mask & 0x02)) {
            for (i = 0; i < 8; i++) px[i] = rgb[0];
            opaque[0] = 0;
            opaque[1] &= 0xFF >> p_x;
        }
    } else {
        u32 clear = backdrop();
        for (i = 0; i < (int)(sizeof linebuf / 4); i++) linebuf[i] = clear;
        for (i = 0; i < 36; i++) opaque[i] = 0;
    }
#ifdef NES_STARS
    for (i = star_first[line]; i != 0xFF; i = star_next[i])
        if (star_free(i, p_v, p_x)) {
            int x;
            for (x = star_x[i]; x < star_x[i] + star_w[i]; x++) if (x >= from && x < end) px[x] = star_colour(i);
        }
#endif
    if ((p_mask & 0x10) && line_n[line]) draw_sprites(px, from, end);

    if (from == 0 && end == 256) {
        u32 *d = (u32 *)out;
        if (p_x & 1) {
#if __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__
#define JOIN(a, b) (((a) << 16) | ((b) >> 16))
#else
#define JOIN(a, b) (((a) >> 16) | ((b) << 16))
#endif
            const u32 *s = (const u32 *)(px - 1);
            u32 w = *s++;
            for (i = 64; i; i--) {
                u32 y = s[0], z = s[1];
                s += 2;
                d[0] = JOIN(w, y);
                d[1] = JOIN(y, z);
                w = z;
                d += 2;
            }
        } else {
            const u32 *s = (const u32 *)px;
            for (i = 32; i; i--) {
                u32 a = s[0], b = s[1], c = s[2], e = s[3];
                s += 4;
                d[0] = a; d[1] = b; d[2] = c; d[3] = e;
                d += 4;
            }
        }
    } else {
        for (i = from; i < end; i++) out[i] = px[i];
    }
}

#else /* NES_BLITTER */

/* The picture is cut into bands of lines that share one state. A band is sent
 * just before something changes, or at the end of the picture. */
static int band_top, band_end;     /* lines [top, end) not sent yet */
static u16 band_v;                 /* p_v on the first of them */
static u16 band_next;              /* p_v expected on the next line */
static u8 band_x;
static u8 pal_id[8], pal_c[32];

static u16 next_row(u16 v)
{
    if ((v & 0x7000) != 0x7000) return v + 0x1000;
    v &= 0x8FFF;
    if ((v & 0x3E0) == 29 << 5) return (v & ~0x3E0) ^ 0x800;
    if ((v & 0x3E0) == 31 << 5) return v & ~0x3E0;
    return v + 0x20;
}

static void sync_pal(void)
{
    int i, m = (p_mask & 1) ? 0x30 : 0x3F;
    pal_dirty = 0;
    for (i = 0; i < 32; i++) pal_c[i] = palram[(i & 3) ? i : 0] & m;
    for (i = 0; i < 8; i++) pal_id[i] = vid_palette(pal_c[i * 4 + 1], pal_c[i * 4 + 2], pal_c[i * 4 + 3]);
}

static void band_bg(void)
{
    u32 v = band_v, half = (p_ctrl & 0x10) >> 2;
    int y = band_top;
    while (y < band_end) {
        u32 fine = v >> 12, row = (v >> 5) & 31, coarse = v & 31, table = (v >> 10) & 3, shift = (row & 2) << 1;
        const u8 *n = ntmap[table], *names = n + (row << 5), *attrs = n + 0x3C0 + ((row >> 2) << 3);
        int h = 8 - fine, x = -band_x, i;
        if (h > band_end - y) h = band_end - y;
        for (i = 33; i; i--, x += 8) {
            u32 name = names[coarse], tile = cbase[half + (name >> 6)] + (name & 63);
            if (!tile_blank[tile]) {
                int id = pal_id[(attrs[coarse >> 2] >> (shift | (coarse & 2))) & 3];
                if (x < 0) vid_tile(id, tile, -x, fine, 0, y, 8 + x, h, 0);
                else if (x < 249) vid_tile(id, tile, 0, fine, x, y, 8, h, 0);
                else if (x < 256) vid_tile(id, tile, 0, fine, x, y, 256 - x, h, 0);
            }
            if (++coarse == 32) {
                coarse = 0;
                n = ntmap[table ^ 1];
                names = n + (row << 5);
                attrs = n + 0x3C0 + ((row >> 2) << 3);
            }
        }
        for (i = h, y += h; i; i--) v = next_row(v);
    }
}

/* Sprites from last to first, so that earlier ones end up on top. */
static void band_sprites(int behind)
{
    int i, tall = p_ctrl & 0x20;
    for (i = 63; i >= 0; i--) {
        const u8 *s = oam + i * 4;
        int top = s[0] + 1, at = s[2], x = s[3], w = 8, sx = 0, r, last;
        u32 rows = spr_rows[i];
        if (!rows || (at & 0x20) != behind || top >= band_end || top + (tall ? 16 : 8) <= band_top) continue;
        if (x > 248) w = 256 - x;
        if (x < 8 && !(p_mask & 4)) { sx = 8 - x; w = x; x = 8; if (!w) continue; }
        r = band_top > top ? band_top - top : 0;
        last = band_end - top;
        while (r < last && rows >> r) {
            /* a run of visible rows inside one 8x8 tile */
            int n = 0, limit = (r | 7) + 1, fr = (at & 0x80) ? (tall ? 15 : 7) - r : r;
            u32 a, tile;
            if (!((rows >> r) & 1)) { r++; continue; }
            if (limit > last) limit = last;
            while (r + n < limit && ((rows >> (r + n)) & 1)) n++;
            a = tall ? ((s[1] & 1) << 8) | (s[1] & 0xFE) | (fr >> 3) : ((p_ctrl & 8) << 5) | s[1];
            tile = cbase[a >> 6] + (a & 63);
            if (!tile_blank[tile])
                vid_tile(pal_id[4 + (at & 3)], tile, sx, r & 7, x, top + r, w, n, at >> 6);
            r += n;
        }
    }
}

#ifdef NES_STARS
static void band_stars(void)
{
    u32 v = band_v;
    int y, i;
    if (!star_show) return;
    for (y = band_top; y < band_end; y++, v = next_row(v))
        for (i = star_first[y]; i != 0xFF; i = star_next[i])
            if (star_free(i, v, band_x)) vid_dot(star_x[i], y, star_w[i], star_colour(i));
}
#endif

static void band_flush(void)
{
    int h = band_end - band_top;
    if (h <= 0) return;
    if (pal_dirty) sync_pal();
    vid_fill(0, band_top, 256, h, pal_c[0]);
#ifdef NES_STARS
    band_stars();
#endif
    if (p_mask & 0x10) band_sprites(0x20);
    if (p_mask & 0x08) band_bg();
    if ((p_mask & 0x0A) == 0x08) vid_fill(0, band_top, 8, h, pal_c[0]);
    if (p_mask & 0x10) band_sprites(0);
    band_top = band_end;
}

/* Add the current line, unless it is in already. */
static void render_to(int end)
{
    if (end < 256 && end < 128) { band_flush(); return; } /* mostly drawn with the new state */
    if (drawn) { if (end < 256) band_flush(); return; }
    drawn = 256;
    if (band_end != line || band_top == band_end || band_next != p_v || band_x != p_x) {
        /* p_x may already belong to this line, so the old one is kept in band_x */
        band_flush();
        band_top = line;
        band_v = p_v;
        band_x = p_x;
    }
    band_end = line + 1;
    band_next = next_row(p_v);
}
#endif

static void inc_vert(void)
{
    if ((p_v & 0x7000) != 0x7000) { p_v += 0x1000; return; }
    p_v &= 0x8FFF;
    switch (p_v & 0x3E0) {
    case 29 << 5: p_v = (p_v & ~0x3E0) ^ 0x800; break;
    case 31 << 5: p_v &= ~0x3E0; break;
    default: p_v += 0x20;
    }
}

/* Bring the picture up to date before a register change. */
static void ppu_catch_up(void)
{
    if (line < 240 && clk > 0) render_to(clk - 1);
#ifdef NES_BLITTER
    if (line < 240) band_flush();
#endif
}

static u8 *vram(u32 a) { return ntmap[(a >> 10) & 3] + (a & 0x3FF); }

static void vram_step(void)
{
    if ((p_mask & 0x18) && (line < 240 || line == 261)) inc_vert(); /* rare during display */
    else p_v = (p_v + ((p_ctrl & 4) ? 32 : 1)) & 0x7FFF;
    a12_set((p_v >> 12) & 1, clk);
}

static u8 ppu_read(u32 r)
{
    u8 d;
    switch (r) {
    case 2:
#ifndef NES_BLITTER
        if (line < 240 && !(p_status & 0x40)) {
            if (hit_dot < 0 && line_n[line] && line_spr[line][0] == 0) ppu_catch_up();
            if (hit_dot >= 0 && clk >= hit_dot) p_status |= 0x40;
        }
#endif
        d = (p_status & 0xE0) | (p_bus & 0x1F);
        p_status &= 0x7F;
        p_w = 0;
        break;
    case 4: d = oam[p_oamaddr]; break;
    case 7: {
        u32 a = p_v & 0x3FFF;
        if (a >= 0x3F00) {
            d = palram[(a & 3) ? (a & 31) : (a & 15)];
            p_buf = *vram(a);
        } else {
            d = p_buf;
            p_buf = a < 0x2000 ? cmap[a >> 10][a & 0x3FF] : *vram(a);
        }
        vram_step();
        break;
    }
    default: d = p_bus;
    }
    p_bus = d;
    return d;
}

static void ppu_write(u32 r, u32 d)
{
    p_bus = d;
    switch (r) {
    case 0:
        ppu_catch_up();
        if (!(p_ctrl & 0x80) && (d & 0x80) && (p_status & 0x80)) nmi_pending = 2;
        if ((p_ctrl ^ d) & 0x20) oam_dirty = 1;
        p_ctrl = d;
        p_t = (p_t & 0x73FF) | ((d & 3) << 10);
        break;
    case 1:
        ppu_catch_up();
        if ((p_mask ^ d) & 1) pal_dirty = 1;
        p_mask = d;
        break;
    case 3: p_oamaddr = d; break;
    case 4: oam[p_oamaddr++] = d; oam_dirty = 1; break;
    case 5:
        if (!p_w) { ppu_catch_up(); p_t = (p_t & 0x7FE0) | (d >> 3); p_x = d & 7; }
        else p_t = (p_t & 0x0C1F) | ((d & 7) << 12) | ((d & 0xF8) << 2);
        p_w ^= 1;
        break;
    case 6:
        if (!p_w) p_t = (p_t & 0x00FF) | ((d & 0x3F) << 8);
        else {
            ppu_catch_up();
            p_t = (p_t & 0x7F00) | d;
            p_v = p_t;
            a12_set((p_v >> 12) & 1, clk);
        }
        p_w ^= 1;
        break;
    case 7: {
        u32 a = p_v & 0x3FFF;
        if (a >= 0x3F00) { palram[(a & 3) ? (a & 31) : (a & 15)] = d & 0x3F; pal_dirty = 1; }
        else if (a >= 0x2000) *vram(a) = d;
        vram_step();
        break;
    }
    }
}

/* ---- DMC timing ---- */

static const u16 dmc_rate[16] = { 428, 380, 340, 320, 286, 254, 226, 214, 190, 160, 142, 128, 106, 84, 72, 54 };

static void dmc_fetch(void)
{
    clk += 4 * 3;             /* the CPU is halted while the byte is read */
    if (--dmc_left == 0) {
        if (dmc_ctrl & 0x40) dmc_left = dmc_len_reg * 16 + 1;
        else { dmc_on = 0; if (dmc_ctrl & 0x80) { dmc_irq = 1; } }
    }
    dmc_next += dmc_rate[dmc_ctrl & 15] * 8 * 3;
}

/* ---- CPU bus ---- */

static u32 io_read(u32 a)
{
    if (a < 0x4000) return ppu_read(a & 7);
    if (a == 0x4016 || a == 0x4017) {
        int i = a & 1;
        u8 d;
        if (pad_strobe) pad_shift[i] = nes_pad[i];
        d = pad_shift[i] & 1;
        pad_shift[i] = (pad_shift[i] >> 1) | 0x80;
        return 0x40 | d;
    }
    if (a == 0x4015) {
        u8 d = (dmc_on ? 0x10 : 0) | (dmc_irq ? 0x80 : 0);
        return d;
    }
    return a >> 8;            /* nothing there: open bus */
}

#ifdef NES_APU_HOOK
static void apu_write(u32 a, u32 d);
#endif

static void io_write(u32 a, u32 d)
{
    if (a >= 0x8000) {
        switch (a & 0xE001) {
        case 0x8000:
            if ((m_sel ^ d) & 0xC0) { ppu_catch_up(); m_sel = d; prg_sync(); chr_sync(); }
            m_sel = d;
            break;
        case 0x8001:
            m_reg[m_sel & 7] = d;
            if ((m_sel & 7) >= 6) prg_sync();
            else { ppu_catch_up(); chr_sync(); }
            break;
        case 0xA000: ppu_catch_up(); mirror(d & 1); break;
        case 0xC000: m_latch = d; break;
        case 0xC001: m_count = 0; m_reload = 1; break;
        case 0xE000: m_irq_on = 0; irq_line = 0; break;
        case 0xE001: m_irq_on = 1; break;
        }
        return;
    }
    if (a < 0x4000) { ppu_write(a & 7, d); return; }
#ifdef NES_APU_HOOK
    if (a < 0x4018) apu_write(a, d);
#endif
    switch (a) {
    case 0x4010: dmc_ctrl = d; if (!(d & 0x80)) dmc_irq = 0; break;
    case 0x4013: dmc_len_reg = d; break;
    case 0x4014: {
        int i;
        const u8 *p = d < 0x20 ? nes_ram + ((d & 7) << 8) : d >= 0x80 ? pmap[d >> 5] + ((d & 31) << 8) : 0;
        if (p) for (i = 0; i < 256; i++) oam[(p_oamaddr + i) & 255] = p[i];
        oam_dirty = 1;
        clk += 513 * 3;
        break;
    }
    case 0x4015:
        dmc_irq = 0;
        if (!(d & 0x10)) { dmc_on = 0; dmc_left = 0; }
        else if (!dmc_on) {
            dmc_on = 1;
            dmc_left = dmc_len_reg * 16 + 1;
            if (dmc_next < clk) dmc_next = clk;
        }
        break;
    case 0x4016:
        if (pad_strobe && !(d & 1)) { pad_shift[0] = nes_pad[0]; pad_shift[1] = nes_pad[1]; }
        pad_strobe = d & 1;
        break;
    }
}

static inline u32 rd(u32 a)
{
    if (a < 0x2000) return nes_ram[a & 0x7FF];
    if (a >= 0x8000) return pmap[a >> 13][a & 0x1FFF];
    return io_read(a);
}

static inline void wr(u32 a, u32 d)
{
    if (a < 0x2000) nes_ram[a & 0x7FF] = d;
    else io_write(a, d);
}

/* ---- 6502 ---- */

static u32 r_pc;
static u8 r_a, r_x, r_y, r_s, r_i, r_d, r_v, r_c;
static u8 r_n, r_z;           /* N is bit 7 of r_n; Z is set when r_z is 0 */

static const u8 cyc[256] = {
    7,6,2,8,3,3,5,5,3,2,2,2,4,4,6,6, 2,5,2,8,4,4,6,6,2,4,2,7,4,4,7,7,
    6,6,2,8,3,3,5,5,4,2,2,2,4,4,6,6, 2,5,2,8,4,4,6,6,2,4,2,7,4,4,7,7,
    6,6,2,8,3,3,5,5,3,2,2,2,3,4,6,6, 2,5,2,8,4,4,6,6,2,4,2,7,4,4,7,7,
    6,6,2,8,3,3,5,5,4,2,2,2,5,4,6,6, 2,5,2,8,4,4,6,6,2,4,2,7,4,4,7,7,
    2,6,2,6,3,3,3,3,2,2,2,2,4,4,4,4, 2,6,2,6,4,4,4,4,2,5,2,5,5,5,5,5,
    2,6,2,6,3,3,3,3,2,2,2,2,4,4,4,4, 2,5,2,5,4,4,4,4,2,4,2,4,4,4,4,4,
    2,6,2,8,3,3,5,5,2,2,2,2,4,4,6,6, 2,5,2,8,4,4,6,6,2,4,2,7,4,4,7,7,
    2,6,2,8,3,3,5,5,2,2,2,2,4,4,6,6, 2,5,2,8,4,4,6,6,2,4,2,7,4,4,7,7,
};

/* Run until clk reaches limit. */
static void cpu_run(s32 limit)
{
    u32 pc = r_pc, a = r_a, x = r_x, y = r_y, c = r_c, n = r_n, z = r_z, s = r_s, v = r_v;
    u32 op, ea, t;

#define FETCH() (t = pmap[pc >> 13][pc & 0x1FFF], pc++, (u32)t)
#define NZ(r) (n = z = (r))
#define PUSH(d) (nes_ram[0x100 | s] = (d), s = (s - 1) & 0xFF)
#define PULL() (s = (s + 1) & 0xFF, nes_ram[0x100 | s])
#define FLAGS() ((n & 0x80) | (v ? 0x40 : 0) | 0x20 | (r_d ? 8 : 0) | (r_i ? 4 : 0) | (z ? 0 : 2) | c)
#define SETFLAGS(p) (t = (p), n = t & 0x80, v = t & 0x40, r_d = t & 8, r_i = t & 4, z = !(t & 2), c = t & 1)
#define ZP()   (ea = FETCH())
#define ZPX()  (ea = (FETCH() + x) & 0xFF)
#define ZPY()  (ea = (FETCH() + y) & 0xFF)
#define ABS()  (ea = FETCH(), ea |= FETCH() << 8)
#define CROSS(i) (((ea & 0xFF) + (i)) >> 8 ? (clk += 3) : 0)
#define ABXR() (ABS(), CROSS(x), ea = (ea + x) & 0xFFFF)
#define ABYR() (ABS(), CROSS(y), ea = (ea + y) & 0xFFFF)
#define ABXW() (ABS(), ea = (ea + x) & 0xFFFF)
#define ABYW() (ABS(), ea = (ea + y) & 0xFFFF)
#define PTR(b) (ea = nes_ram[(b) & 0xFF] | (nes_ram[((b) + 1) & 0xFF] << 8))
#define INX_() (op = FETCH() + x, PTR(op))
#define INYR() (op = FETCH(), PTR(op), CROSS(y), ea = (ea + y) & 0xFFFF)
#define INYW() (op = FETCH(), PTR(op), ea = (ea + y) & 0xFFFF)
#define ADC(m) { u32 m_ = (m), r_ = a + m_ + c; v = (~(a ^ m_) & (a ^ r_)) & 0x80; c = r_ >> 8; a = r_ & 0xFF; NZ(a); }
#define SBC(m) ADC((m) ^ 0xFF)
#define CMP(r, m) { u32 r_ = (r) - (m); c = !(r_ >> 31); NZ(r_ & 0xFF); }
#define BR(cond) { t = FETCH(); if (cond) { u32 to = (pc + (s32)(int8_t)t) & 0xFFFF; clk += ((to ^ pc) & 0xFF00) ? 6 : 3; pc = to; } }
#define ALU(o, MODE_R) \
    case o | 0x05: ZP();   goto l_##o; case o | 0x15: ZPX(); goto l_##o; \
    case o | 0x0D: ABS();  goto l_##o; case o | 0x1D: ABXR(); goto l_##o; \
    case o | 0x19: ABYR(); goto l_##o; case o | 0x01: INX_(); goto l_##o; \
    case o | 0x11: INYR(); l_##o: t = rd(ea); goto i_##o; \
    case o | 0x09: FETCH(); i_##o: MODE_R; break;
#define RMW(o, OP) \
    case o | 0x06: ZP();   t = nes_ram[ea]; OP; nes_ram[ea] = t; break; \
    case o | 0x16: ZPX();  t = nes_ram[ea]; OP; nes_ram[ea] = t; break; \
    case o | 0x0E: ABS();  t = rd(ea); OP; wr(ea, t); break; \
    case o | 0x1E: ABXW(); t = rd(ea); OP; wr(ea, t); break;
#define ASL_ { c = t >> 7; t = (t << 1) & 0xFF; NZ(t); }
#define LSR_ { c = t & 1; t >>= 1; NZ(t); }
#define ROL_ { t = (t << 1) | c; c = t >> 8; t &= 0xFF; NZ(t); }
#define ROR_ { t |= c << 8; c = t & 1; t >>= 1; NZ(t); }
#define INC_ { t = (t + 1) & 0xFF; NZ(t); }
#define DEC_ { t = (t - 1) & 0xFF; NZ(t); }

    while (clk < limit) {
        if (nmi_pending | irq_line | dmc_irq) {
            if (nmi_pending) {
                if (--nmi_pending == 0) {
                    PUSH(pc >> 8); PUSH(pc & 0xFF); PUSH(FLAGS());
#ifdef NES_HOOKS
                    nes_on_nmi((frame_base + clk) / 3 + 7);
#endif
                    nes_nmi_count++;
                    r_i = 1;
                    pc = pmap[7][0x1FFA] | (pmap[7][0x1FFB] << 8);
                    clk += 21;
                    continue;
                }
            } else if (!r_i) {
                PUSH(pc >> 8); PUSH(pc & 0xFF); PUSH(FLAGS());
                r_i = 1;
                pc = pmap[7][0x1FFE] | (pmap[7][0x1FFF] << 8);
                clk += 21;
                continue;
            }
        }
        if (dmc_on && clk >= dmc_next) dmc_fetch();

        op = FETCH();
        clk += cyc[op] * 3;
        switch (op) {
        ALU(0x00, a |= t; NZ(a))
        ALU(0x20, a &= t; NZ(a))
        ALU(0x40, a ^= t; NZ(a))
        ALU(0x60, ADC(t))
        ALU(0xA0, a = t; NZ(a))
        ALU(0xC0, CMP(a, t))
        ALU(0xE0, SBC(t))
        case 0xEB: FETCH(); SBC(t); break;

        case 0x85: ZP();   nes_ram[ea] = a; break;
        case 0x95: ZPX();  nes_ram[ea] = a; break;
        case 0x8D: ABS();  wr(ea, a); break;
        case 0x9D: ABXW(); wr(ea, a); break;
        case 0x99: ABYW(); wr(ea, a); break;
        case 0x81: INX_(); wr(ea, a); break;
        case 0x91: INYW(); wr(ea, a); break;
        case 0x86: ZP();   nes_ram[ea] = x; break;
        case 0x96: ZPY();  nes_ram[ea] = x; break;
        case 0x8E: ABS();  wr(ea, x); break;
        case 0x84: ZP();   nes_ram[ea] = y; break;
        case 0x94: ZPX();  nes_ram[ea] = y; break;
        case 0x8C: ABS();  wr(ea, y); break;

        case 0xA2: x = FETCH(); NZ(x); break;
        case 0xA6: ZP();   x = nes_ram[ea]; NZ(x); break;
        case 0xB6: ZPY();  x = nes_ram[ea]; NZ(x); break;
        case 0xAE: ABS();  x = rd(ea); NZ(x); break;
        case 0xBE: ABYR(); x = rd(ea); NZ(x); break;
        case 0xA0: y = FETCH(); NZ(y); break;
        case 0xA4: ZP();   y = nes_ram[ea]; NZ(y); break;
        case 0xB4: ZPX();  y = nes_ram[ea]; NZ(y); break;
        case 0xAC: ABS();  y = rd(ea); NZ(y); break;
        case 0xBC: ABXR(); y = rd(ea); NZ(y); break;

        RMW(0x00, ASL_)
        RMW(0x20, ROL_)
        RMW(0x40, LSR_)
        RMW(0x60, ROR_)
        RMW(0xC0, DEC_)
        RMW(0xE0, INC_)
        case 0x0A: t = a; ASL_; a = t; break;
        case 0x2A: t = a; ROL_; a = t; break;
        case 0x4A: t = a; LSR_; a = t; break;
        case 0x6A: t = a; ROR_; a = t; break;

        case 0xE0: FETCH(); CMP(x, t); break;
        case 0xE4: ZP();  t = nes_ram[ea]; CMP(x, t); break;
        case 0xEC: ABS(); t = rd(ea); CMP(x, t); break;
        case 0xC0: FETCH(); CMP(y, t); break;
        case 0xC4: ZP();  t = nes_ram[ea]; CMP(y, t); break;
        case 0xCC: ABS(); t = rd(ea); CMP(y, t); break;

        case 0x24: ZP();  t = nes_ram[ea]; n = t; v = t & 0x40; z = a & t; break;
        case 0x2C: ABS(); t = rd(ea); n = t; v = t & 0x40; z = a & t; break;

        case 0x10: BR(!(n & 0x80)); break;
        case 0x30: BR(n & 0x80); break;
        case 0x50: BR(!v); break;
        case 0x70: BR(v); break;
        case 0x90: BR(!c); break;
        case 0xB0: BR(c); break;
        case 0xD0: BR(z); break;
        case 0xF0:
            t = FETCH();
            if (!z) {
                u32 to = (pc + (s32)(int8_t)t) & 0xFFFF;
                clk += ((to ^ pc) & 0xFF00) ? 6 : 3;
                /* "wait: CMP zp / BEQ wait": only an interrupt can end it, and those
                 * only change between calls. Skip whole passes of the loop. The value is
                 * checked again because an interrupt may have hit between CMP and BEQ. */
                if (t == 0xFC && !nmi_pending && !((to ^ pc) & 0xFF00) &&
                    pmap[to >> 13][to & 0x1FFF] == 0xC5 && nes_ram[pmap[to >> 13][(to & 0x1FFF) + 1]] == a) {
                    s32 stop = (dmc_on && dmc_next < limit) ? dmc_next : limit;
                    if (stop > clk) clk += (stop - clk) / 18 * 18;
                }
                pc = to;
            }
            break;

        case 0x4C: ABS(); pc = ea; break;
        case 0x6C: ABS(); t = rd(ea); pc = t | (rd((ea & 0xFF00) | ((ea + 1) & 0xFF)) << 8); break;
        case 0x20: ABS(); pc--; PUSH(pc >> 8); PUSH(pc & 0xFF); pc = ea; break;
        case 0x60: t = PULL(); pc = t | (PULL() << 8); pc = (pc + 1) & 0xFFFF; break;
        case 0x40: SETFLAGS(PULL()); t = PULL(); pc = t | (PULL() << 8); break;
        case 0x00:
            pc++; PUSH((pc >> 8) & 0xFF); PUSH(pc & 0xFF); PUSH(FLAGS() | 0x10); r_i = 1;
            pc = pmap[7][0x1FFE] | (pmap[7][0x1FFF] << 8);
            break;

        case 0x08: PUSH(FLAGS() | 0x10); break;
        case 0x28: SETFLAGS(PULL()); break;
        case 0x48: PUSH(a); break;
        case 0x68: a = PULL(); NZ(a); break;

        case 0xAA: x = a; NZ(x); break;
        case 0x8A: a = x; NZ(a); break;
        case 0xA8: y = a; NZ(y); break;
        case 0x98: a = y; NZ(a); break;
        case 0xBA: x = s; NZ(x); break;
        case 0x9A: s = x; break;
        case 0xE8: x = (x + 1) & 0xFF; NZ(x); break;
        case 0xCA: x = (x - 1) & 0xFF; NZ(x); break;
        case 0xC8: y = (y + 1) & 0xFF; NZ(y); break;
        case 0x88: y = (y - 1) & 0xFF; NZ(y); break;

        case 0x18: c = 0; break;
        case 0x38: c = 1; break;
        case 0x58: r_i = 0; break;
        case 0x78: r_i = 1; break;
        case 0xB8: v = 0; break;
        case 0xD8: r_d = 0; break;
        case 0xF8: r_d = 1; break;
        case 0xEA: case 0x1A: case 0x3A: case 0x5A: case 0x7A: case 0xDA: case 0xFA: break;

        /* undocumented instructions */
        case 0x04: case 0x44: case 0x64: case 0x14: case 0x34: case 0x54: case 0x74: case 0xD4: case 0xF4:
        case 0x80: case 0x82: case 0x89: case 0xC2: case 0xE2: pc++; break;
        case 0x0C: ABS(); break;
        case 0x1C: case 0x3C: case 0x5C: case 0x7C: case 0xDC: case 0xFC: ABXR(); break;
        case 0xA7: ZP();   a = x = nes_ram[ea]; NZ(a); break;
        case 0xB7: ZPY();  a = x = nes_ram[ea]; NZ(a); break;
        case 0xAF: ABS();  a = x = rd(ea); NZ(a); break;
        case 0xBF: ABYR(); a = x = rd(ea); NZ(a); break;
        case 0xA3: INX_(); a = x = rd(ea); NZ(a); break;
        case 0xB3: INYR(); a = x = rd(ea); NZ(a); break;
        case 0x87: ZP();   nes_ram[ea] = a & x; break;
        case 0x97: ZPY();  nes_ram[ea] = a & x; break;
        case 0x8F: ABS();  wr(ea, a & x); break;
        case 0x83: INX_(); wr(ea, a & x); break;
        case 0x0B: case 0x2B: FETCH(); a &= t; NZ(a); c = a >> 7; break;
        case 0x4B: FETCH(); t &= a; LSR_; a = t; break;
        case 0x6B: FETCH(); t &= a; t = (t >> 1) | (c << 7); a = t; NZ(a); c = (a >> 6) & 1; v = ((a >> 6) ^ (a >> 5)) & 1; break;
        case 0xCB: FETCH(); { u32 r_ = (a & x) - t; c = !(r_ >> 31); x = r_ & 0xFF; NZ(x); } break;
#define UN(o, OP, AFTER) \
        case o | 0x07: ZP(); goto u_##o; case o | 0x17: ZPX(); goto u_##o; case o | 0x0F: ABS(); goto u_##o; \
        case o | 0x1F: ABXW(); goto u_##o; case o | 0x1B: ABYW(); goto u_##o; case o | 0x03: INX_(); goto u_##o; \
        case o | 0x13: INYW(); u_##o: t = rd(ea); OP; wr(ea, t); AFTER; break;
        UN(0x00, ASL_, a |= t; NZ(a))
        UN(0x20, ROL_, a &= t; NZ(a))
        UN(0x40, LSR_, a ^= t; NZ(a))
        UN(0x60, ROR_, ADC(t))
        UN(0xC0, DEC_, CMP(a, t))
        UN(0xE0, INC_, SBC(t))
#ifdef NES_SOUND
        case 0x02:            /* put over the JMPs of the sound driver's entry table */
            nes_sound((pc - 1) & 15, a);
            clk += 3;
            ABS(); pc = ea;
            break;
#endif
        default: break;
        }
    }
    r_pc = pc; r_a = a; r_x = x; r_y = y; r_c = c; r_n = n; r_z = z; r_s = s; r_v = v;
}

/* ---- one scanline at a time ---- */

/* The sprite fetches at dots 257-320 are what drive the MMC3 counter. */
static void sprite_fetches(int next)
{
    int i, n = next < 240 ? line_n[next] : 0;
    for (i = 0; i < 8; i++) {
        s32 at = 257 + i * 8;
        u32 a = 0x1000;       /* empty slots read tile $FF */
        if (i < n) sprite_row(oam + line_spr[next][i], next, &a);
        else if (!(p_ctrl & 0x20)) a = (p_ctrl & 8) << 9;
        if (!a12 && !(a & 0x1000)) continue;
        a12_set(0, at);
        if (a & 0x1000) {
            cpu_run(at + 4);
            a12_set(1, at + 4);
            if (irq_line == 0 && i >= n) { /* the remaining slots are all alike */
                a12_low_since = 257 + 64;
                a12 = 0;
                return;
            }
        }
    }
    a12_set(0, 257 + 64);
}

static void end_line(int dots)
{
    clk -= dots;
    dmc_next -= dots;
    if (dmc_next < -100000) dmc_next = -100000;
    a12_low_since -= dots;
    if (a12_low_since < -100000) a12_low_since = -100000;
    frame_base += dots;
}

static void run_line(void)
{
    int rendering, dots = 341;
    hit_dot = -1;
    drawn = 0;

#ifdef NES_STARS
    if (line == 0) stars_step();
#endif
    if (line < 240) {
        cpu_run(256);
        render_to(256);
        if (hit_dot >= 0) p_status |= 0x40;
        rendering = p_mask & 0x18;
        if (rendering) {
            inc_vert();
            p_v = (p_v & 0x7BE0) | (p_t & 0x041F);
            if (oam_dirty) sort_sprites();
            sprite_fetches(line + 1);
            if (p_ctrl & 0x10) { cpu_run(325); a12_set(1, 325); a12_low_since = 341; a12 = 0; }
        }
#ifdef NES_BLITTER
    } else if (line == 240) {
        band_flush();
#endif
    } else if (line == 241) {
        cpu_run(1);
        p_status |= 0x80;
        if (p_ctrl & 0x80) nmi_pending = 2;
        frame_done = 1;
    } else if (line == 261) {
        cpu_run(1);
        p_status &= 0x1F;
        cpu_run(257);
        if (p_mask & 0x18) {
            p_v = p_t;
            if (oam_dirty) sort_sprites();
            sprite_fetches(261);
            if (p_mask & 0x18) p_v = p_t;
        }
        if ((p_mask & 0x18) && odd_frame) dots = 340;
        odd_frame ^= 1;
    }
    cpu_run(dots);
    end_line(dots);
    if (++line == 262) line = 0;
}

#ifdef NES_SOUND
int nes_bank_a000(void) { return m_reg[7] & 63; }
#endif

void nes_frame(u16 *out)
{
#ifdef NES_BLITTER
    band_top = band_end = 0;
#endif
    out_px = out;
    frame_done = 0;
    while (!frame_done) run_line();
}

int nes_init(const uint8_t *rom)
{
    int i, b;
    if (rom[0] != 'N' || rom[1] != 'E' || rom[2] != 'S' || rom[3] != 0x1A) return 0;
    if (rom[4] != 32 || rom[5] != 32 || (rom[6] >> 4) != 4) return 0;
    prg = rom + 16;
    chr = prg + NES_PRG_SIZE;
    for (i = 0; i < 256; i++) rev8[i] = 0;
    for (i = 0; i < 256; i++)
        for (b = 0; b < 8; b++) rev8[i] |= ((i >> b) & 1) << (7 - b);
    for (i = 0; i < 0x800; i++) nes_ram[i] = 0;
    pmap[0] = nes_ram;
    pmap[1] = pmap[2] = pmap[3] = nes_ram;
    m_reg[0] = 0; m_reg[1] = 2; m_reg[2] = 4; m_reg[3] = 5; m_reg[4] = 6; m_reg[5] = 7; m_reg[6] = 0; m_reg[7] = 1;
#ifdef NES_BLITTER
    nes_chr = chr;
#endif
    for (i = 0; i < NES_CHR_SIZE; i += 16) {
        u8 any = 0;
        for (b = 0; b < 16; b++) any |= chr[i + b];
        tile_blank[i >> 4] = !any;
    }
#ifdef NES_STARS
    stars_init();
#endif
    prg_sync();
    chr_sync();
    mirror(!(rom[6] & 1));
    oam_dirty = pal_dirty = 1;
    r_s = 0xFD;
    r_i = 1;
    r_z = 1;
    r_pc = pmap[7][0x1FFC] | (pmap[7][0x1FFD] << 8);
    line = 0;
    clk = 25;
    a12_low_since = 0;
    return 1;
}

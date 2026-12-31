/* More stars behind the game, in layers that fall at different speeds.
 *
 * The game's own stars are sprites with attribute $22 and tiles $E1-$E7, falling
 * at 1 and 2 pixels per frame. These are drawn by us, straight after the backdrop,
 * so they take none of the 64 sprites and nothing in the game can touch them.
 * They only show while the game shows its own, and stop when those stop. They
 * use the colours of the game's stars, so they follow the stage's colours and
 * every fade. */
#define STAR_H 208              /* lines before a star comes back at the top */
#define STAR_END 204            /* the ground starts here */
#define STAR_COLS 11            /* one star in each cell of an 11 x 8 grid */
#define STAR_DOTS 200
/* a dot is a run of 1 or 3 pixels on one line */
static u8 star_x[STAR_DOTS], star_w[STAR_DOTS], star_y[STAR_DOTS], star_kind[STAR_DOTS], star_pal[STAR_DOTS];
static int star_dots;           /* dots in use; kind: 0 far, 1 middle, 2 near */
static u32 star_time;           /* game steps so far */
static u8 star_first[256], star_next[STAR_DOTS];  /* lists of the dots on each line; $FF ends one */
static u8 star_show, star_last[256], star_seen[256], star_stamp;

static void stars_init(void)
{
    /* far: a dot, middle: two dots, near: a small cross like the game's own */
    static const u8 dots[3] = { 1, 2, 3 };
    u32 r = 0x2F6E2B1;
    int i, k;
    star_dots = 0;
    for (i = 0; i < STAR_COLS * 8; i++) {
        int x, y, kind = "\0\1\0\0\1\0\2"[(i * 3 + i / STAR_COLS) % 7];
        r = r * 1664525 + 1013904223;
        x = i % STAR_COLS * 23 + ((r >> 16) & 0xFF) % 23;
        y = i / STAR_COLS * 26 + (r >> 24) % 26;
        for (k = 0; k < dots[kind] && star_dots < STAR_DOTS; k++) {
            int wide = kind == 2 && k == 1;
            star_x[star_dots] = x + (wide ? 0 : 1);
            star_w[star_dots] = wide ? 3 : 1;
            star_y[star_dots] = y + k;
            star_pal[star_dots] = kind < 2 && i % 3 == 0 ? 3 : 1;
            star_kind[star_dots++] = kind;
        }
    }
    star_time = star_show = 0;
}

/* Once per picture, before it is drawn. */
static void stars_step(void)
{
    int i, any = 0, still = 0;
    star_stamp++;
    if (nes_ram[0xB8] == 2 || nes_ram[0xB8] == 4)       /* playing, stage clear */
        for (i = 0; i < 256; i += 4) {
            const u8 *s = oam + i;
            if (s[2] != 0x22 || (s[1] & 0xF9) != 0xE1 || s[0] >= 0xEF) continue;
            any = 1;
            if (star_seen[s[3]] == (u8)(star_stamp - 1) && star_last[s[3]] == s[0]) still = 1;
            star_last[s[3]] = s[0];
            star_seen[s[3]] = star_stamp;
        }
    else star_show = 0;
    if (any) star_show = 30;    /* they may drop out when all sprites are in use */
    else if (star_show) star_show--;
    if (!still) star_time++;
    for (i = 0; i < 240; i++) star_first[i] = 0xFF;
    if (star_show && (p_mask & 0x10)) {
        /* 1/4, 1/2 or 1 1/2 pixels per step */
        int fall[3];
        fall[0] = (star_time >> 2) % STAR_H;
        fall[1] = (star_time >> 1) % STAR_H;
        fall[2] = (star_time * 3 >> 1) % STAR_H;
        for (i = 0; i < star_dots; i++) {
            int y = star_y[i] + fall[star_kind[i]];
            if (y >= STAR_H) y -= STAR_H;
            if (y >= STAR_END) continue;
            star_next[i] = star_first[y];
            star_first[y] = i;
        }
    }
}

/* Is there no background tile at column x of the line that v points to? */
static int star_clear(u32 v, u32 fine_x, u32 x)
{
    u32 c = (v & 31) + ((x + fine_x) >> 3), row = (v >> 5) & 31, name;
    const u8 *n = ntmap[((v >> 10) & 3) ^ (c >> 5)];
    if (x < 8 && !(p_mask & 2)) return 0;
    if (!(p_mask & 8)) return 1;
    name = n[(row << 5) | (c & 31)];
    return tile_blank[cbase[((p_ctrl & 0x10) >> 2) + (name >> 6)] + (name & 63)];
}

static u16 mix(u16 a, u16 b) { return 0x8000 | (((a & 0x7BDE) + (b & 0x7BDE)) >> 1); }

/* Room for the whole of dot i? */
static int star_free(int i, u32 v, u32 fine_x)
{
    return star_clear(v, fine_x, star_x[i]) && (star_w[i] == 1 || star_clear(v, fine_x, star_x[i] + 2));
}

/* The colour of a star: far ones are a quarter backdrop. */
static u16 star_colour(int i)
{
    int m = (p_mask & 1) ? 0x30 : 0x3F;
    u16 back = nes_rgb[palram[0] & m], c = nes_rgb[palram[0x18 + star_pal[i]] & m];
    return star_kind[i] ? 0x8000 | c : mix(c, mix(c, back));
}
